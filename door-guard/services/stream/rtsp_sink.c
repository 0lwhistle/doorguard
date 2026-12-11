/*
 * rtsp_sink.c — RTSP H264 sink 板实现(2026-12-12 P2 全量)
 *
 * 架构:gst_init 与门禁应用共存(E2 实测无冲突);rtspserver 独立 GLib 循环
 * 线程+专用 context;libgstrtspserver 走 dlsym(M2 加载边界:库缺席→本 sink
 * 降级无效+WARN,应用照常加载)。核心 gst + libgstapp 直链(v4 rootfs 现役)。
 *
 * 帧源(S2 环规则+E1 实测):core worker 派发时经 camera_latest_dmabuf() 取
 * 已旋转 NV12 → mmap→memcpy 进私有帧环(禁零拷贝 wrap mmap 指针——4 槽
 * ~133ms 重写,编码器异步消费必撕裂;E1 实测无需 DMA_BUF_IOCTL_SYNC,拷贝
 * 0.9ms/帧)→ gst_buffer_new_wrapped_full 进 appsrc。共享工厂 media 生命周期
 * =客户端有无(首客户端 media-constructed、末客户端 unprepared),天然映射
 * 「无人停推」:on_viewers 配对 camera_dmabuf_request,订阅归零旋转即停。
 *
 * 安全基线(12-11 拍板+12-12 修订):rtsp.enabled 默认 1(性能实测影响小);
 * 鉴权 fail-closed(口令未配=拒绝起听);观看会话上限 2+裸连接软顶 8;
 * digest 鉴权用户名恒 admin。实验门 DG_RTSP_E2 退役,行为由配置键驱动。
 */
#define _GNU_SOURCE
#include "rtsp_sink.h"

#include "camera.h"
#include "cfg.h"
#include "dg_log.h"
#include "err.h"
#include "stream_core.h"

#include <dlfcn.h>
#include <errno.h>
#include <glib.h>
#include <gst/gst.h>
#include <gst/app/gstappsrc.h>
#include <gst/rtsp-server/rtsp-server.h>

#include <pthread.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>

static const char *TAG = "[RTSP]";

#define RTSP_MOUNT_PATH  "/door"
#define RTSP_USER        "admin"
#define RTSP_CLIENT_CAP  8         /* 裸连接软顶(M2 拍板:accept 后鉴权前计数,
                                      只防 fd 耗尽;真观看名额走会话级上限) */
#define RTSP_MAX_SESSIONS 2        /* 拍板:真观看会话上限 2(会话池强制) */
#define RTSP_BODY_LIMIT   (64 * 1024)  /* RTSP 请求体上限(S7:旋钮显式收紧) */
#define RTSP_RING_SLOTS  3         /* 帧环:编码消费 << 50ms 周期,3 槽余量足 */
#define RTSP_MAP_CACHE   8

typedef struct {
    uint8_t *mem;                  /* NV12 帧私有缓冲(malloc) */
    atomic_int busy;               /* 已投递未归还(编码器持有;原子,N2) */
} ring_slot_t;

/* rtspserver 函数表(唯一 dlsym 面;类型走头文件,不引链接依赖) */
static struct {
    gpointer (*server_new)(void);
    void (*server_set_address)(gpointer server, const gchar *address);
    void (*server_set_service)(gpointer server, const gchar *service);
    gpointer (*server_get_mount_points)(gpointer server);
    guint (*server_attach)(gpointer server, gpointer context);
    void (*mounts_add_factory)(gpointer mounts, const gchar *path,
                               gpointer factory);
    void (*mounts_remove_factory)(gpointer mounts, const gchar *path);
    gpointer (*factory_new)(void);
    void (*factory_set_launch)(gpointer factory, const gchar *launch);
    void (*factory_set_shared)(gpointer factory, gboolean shared);
    gpointer (*media_get_element)(gpointer media);
    gpointer (*auth_new)(void);
    void (*auth_add_digest)(gpointer auth, const gchar *user,
                            const gchar *pass, gpointer token);
    void (*auth_set_supported_methods)(gpointer auth, int methods);
    gpointer (*token_new)(const gchar *first_prop, ...);
    gpointer (*permissions_new)(void);
    void (*permissions_add_role)(gpointer permissions, const gchar *role, ...);
    void (*factory_set_permissions)(gpointer factory, gpointer permissions);
    gpointer (*server_get_session_pool)(gpointer server);
    void (*session_pool_set_max_sessions)(gpointer pool, guint max);
    guint (*session_pool_cleanup)(gpointer pool);
    void (*client_set_content_length_limit)(gpointer client, guint limit);
    void (*server_set_auth)(gpointer server, gpointer auth);
    void (*client_close)(gpointer client);
} s_fn;
static void *s_lib;                /* gst 类型系统不可卸载,持到进程结束 */

static gpointer s_server, s_mounts, s_factory, s_auth, s_perm;
static GMainContext *s_ctx;
static GMainLoop *s_loop;
static pthread_t s_gst_tid;
static bool s_up;

static gpointer s_appsrc;          /* media 构造时抓取;unprepared 时撤销。
                                      受 s_src_mtx 保护(M1:取用即 +1 引用,
                                      与释放互斥,杜绝远程可触发的 UAF) */
static pthread_mutex_t s_src_mtx = PTHREAD_MUTEX_INITIALIZER;
static uint32_t s_last_seq;        /* 已编码帧 seq 去重 */
static size_t s_frame_bytes;       /* NV12 帧字节数(stride*(h+h/2)) */
static size_t s_map_len;           /* 页对齐映射长度(必须 <= 分配值) */

static ring_slot_t s_ring[RTSP_RING_SLOTS];
static pthread_mutex_t s_ring_mtx = PTHREAD_MUTEX_INITIALIZER;

/* dmabuf 映射缓存(池 4 fd 轮转;on_frame 只在 worker 线程,无锁) */
static struct {
    int fd;
    void *addr;
} s_maps[RTSP_MAP_CACHE];

/* 客户端跟踪(上限强制;回调在 gst 线程,自持锁) */
static gpointer s_clients[RTSP_CLIENT_CAP + 4];
static int s_nclients;
static pthread_mutex_t s_cli_mtx = PTHREAD_MUTEX_INITIALIZER;

/* ---- dmabuf 映射缓存(on_frame 仅 worker 线程,无锁) ---- */

static void ring_release(gpointer ud);
static void *gst_thread_main(void *arg);

static void *map_of(int fd, size_t len)
{
    for (int i = 0; i < RTSP_MAP_CACHE; i++) {
        if (s_maps[i].fd == fd)
            return s_maps[i].addr;
        if (!s_maps[i].fd) {
            void *p = mmap(NULL, len, PROT_READ | PROT_WRITE, MAP_SHARED,
                           fd, 0);
            if (p == MAP_FAILED) {
                DG_LOGW(TAG, "mmap fd=%d 失败:%s", fd, strerror(errno));
                return NULL;
            }
            s_maps[i].fd = fd;
            s_maps[i].addr = p;
            return p;
        }
    }
    DG_LOGW(TAG, "映射缓存满(>%d fd)", RTSP_MAP_CACHE);
    return NULL;
}

static void maps_clear(void)
{
    for (int i = 0; i < RTSP_MAP_CACHE; i++) {
        if (s_maps[i].addr) {
            munmap(s_maps[i].addr, s_map_len);
            s_maps[i].fd = 0;
            s_maps[i].addr = NULL;
        }
    }
}

/* ---- 帧环:每槽 1 帧 NV12,投递即 busy,编码器释放(通知回调)归环 ---- */

static bool ring_alloc(size_t bytes)
{
    pthread_mutex_lock(&s_ring_mtx);
    if (s_ring[0].mem) {
        pthread_mutex_unlock(&s_ring_mtx);
        return true;
    }
    for (int i = 0; i < RTSP_RING_SLOTS; i++) {
        s_ring[i].mem = malloc(bytes);
        if (!s_ring[i].mem) {
            for (int j = 0; j < i; j++) {
                free(s_ring[j].mem);
                s_ring[j].mem = NULL;
            }
            pthread_mutex_unlock(&s_ring_mtx);
            return false;
        }
        atomic_store(&s_ring[i].busy, 0);
    }
    pthread_mutex_unlock(&s_ring_mtx);
    return true;
}

static void ring_free(void)
{
    pthread_mutex_lock(&s_ring_mtx);
    for (int i = 0; i < RTSP_RING_SLOTS; i++) {
        free(s_ring[i].mem);
        s_ring[i].mem = NULL;
        atomic_store(&s_ring[i].busy, 0);
    }
    pthread_mutex_unlock(&s_ring_mtx);
}

static ring_slot_t *ring_take(void)
{
    pthread_mutex_lock(&s_ring_mtx);
    for (int i = 0; i < RTSP_RING_SLOTS; i++) {
        int expected = 0;
        if (atomic_compare_exchange_strong(&s_ring[i].busy, &expected, 1)) {
            pthread_mutex_unlock(&s_ring_mtx);
            return &s_ring[i];
        }
    }
    pthread_mutex_unlock(&s_ring_mtx);
    return NULL;                     /* 全 busy:编码器堆积,丢弃本帧 */
}

/* ---- rtspserver dlsym 装载(宏展开,失败即 sink 降级) ---- */

static bool load_rtspserver(void)
{
    s_lib = dlopen("libgstrtspserver-1.0.so.0", RTLD_NOW | RTLD_LOCAL);
    if (!s_lib) {
        DG_LOGW(TAG, "libgstrtspserver 缺席(%s),RTSP sink 降级无效",
                dlerror());
        return false;
    }
#define SYM(var, name)                                     \
    do {                                                   \
        *(void **)(&s_fn.var) = dlsym(s_lib, name);        \
        if (!s_fn.var) {                                   \
            DG_LOGW(TAG, "rtspserver 符号缺失:%s", name);  \
            return false;                                  \
        }                                                  \
    } while (0)
    SYM(server_new, "gst_rtsp_server_new");
    SYM(server_set_address, "gst_rtsp_server_set_address");
    SYM(server_set_service, "gst_rtsp_server_set_service");
    SYM(server_get_mount_points, "gst_rtsp_server_get_mount_points");
    SYM(server_attach, "gst_rtsp_server_attach");
    SYM(mounts_add_factory, "gst_rtsp_mount_points_add_factory");
    SYM(mounts_remove_factory, "gst_rtsp_mount_points_remove_factory");
    SYM(factory_new, "gst_rtsp_media_factory_new");
    SYM(factory_set_launch, "gst_rtsp_media_factory_set_launch");
    SYM(factory_set_shared, "gst_rtsp_media_factory_set_shared");
    SYM(media_get_element, "gst_rtsp_media_get_element");
    SYM(auth_new, "gst_rtsp_auth_new");
    SYM(auth_add_digest, "gst_rtsp_auth_add_digest");
    SYM(auth_set_supported_methods, "gst_rtsp_auth_set_supported_methods");
    SYM(token_new, "gst_rtsp_token_new");
    SYM(permissions_new, "gst_rtsp_permissions_new");
    SYM(permissions_add_role, "gst_rtsp_permissions_add_role");
    SYM(factory_set_permissions, "gst_rtsp_media_factory_set_permissions");
    SYM(server_get_session_pool, "gst_rtsp_server_get_session_pool");
    SYM(session_pool_set_max_sessions, "gst_rtsp_session_pool_set_max_sessions");
    SYM(session_pool_cleanup, "gst_rtsp_session_pool_cleanup");
    SYM(client_set_content_length_limit, "gst_rtsp_client_set_content_length_limit");
    SYM(server_set_auth, "gst_rtsp_server_set_auth");
    SYM(client_close, "gst_rtsp_client_close");
#undef SYM
    return true;
}

/* ---- gst 线程回调 ---- */

static void on_client_closed(GstRTSPClient *client, gpointer ud);

/* 末客户端离开:先撤 appsrc(断流源)再回写订阅归零(旋转即停,S3)。
 * M1:锁内摘指针、锁外释放——worker 若已持 +1 引用则对象仍活到 push 完成 */
static void on_media_unprepared(GstRTSPMedia *m, gpointer ud)
{
    (void)m;
    (void)ud;
    gpointer old;
    pthread_mutex_lock(&s_src_mtx);
    old = s_appsrc;
    s_appsrc = NULL;
    pthread_mutex_unlock(&s_src_mtx);
    if (old)
        gst_object_unref(GST_OBJECT(old));
    stream_core_viewer_remove(DG_STREAM_SINK_RTSP);
}

/* 首客户端:抓 appsrc(name=src)挂缓存,订阅 +1 唤醒 core 取帧 */
static void on_media_constructed(GstRTSPMediaFactory *f, GstRTSPMedia *m,
                                 gpointer ud)
{
    (void)f;
    (void)ud;
    GstElement *bin = GST_ELEMENT(s_fn.media_get_element(m));
    GstElement *src = gst_bin_get_by_name(GST_BIN(bin), "src");
    gst_object_unref(bin);
    if (!src) {
        DG_LOGW(TAG, "media 内未找到 appsrc(name=src)");
        return;
    }
    pthread_mutex_lock(&s_src_mtx);
    if (!s_appsrc) {
        s_appsrc = src;              /* 持有 get_by_name 的引用 */
        src = NULL;
    }
    pthread_mutex_unlock(&s_src_mtx);
    if (src)
        gst_object_unref(src);       /* 已有缓存(理论不至):退回多余引用 */
    stream_core_viewer_add(DG_STREAM_SINK_RTSP);
}

/* 裸连接软顶(M2 拍板):accept 即计数、软顶 8 只防 fd 耗尽;真观看名额由
 * 会话池 max-sessions=2 强制(哑连接不建会话,不占名额)。
 * S7:连接建立即收紧其请求体上限 */
static void on_client_connected(GstRTSPServer *srv, GstRTSPClient *client,
                                gpointer ud)
{
    (void)srv;
    (void)ud;
    s_fn.client_set_content_length_limit(client, RTSP_BODY_LIMIT);
    pthread_mutex_lock(&s_cli_mtx);
    if (s_nclients < (int)(sizeof(s_clients) / sizeof(s_clients[0])))
        s_clients[s_nclients++] = client;
    bool over = s_nclients > RTSP_CLIENT_CAP;
    pthread_mutex_unlock(&s_cli_mtx);
    if (over)
        DG_LOGW(TAG, "裸连接超软顶 %d,断开新连接", RTSP_CLIENT_CAP);
    g_signal_connect_data(client, "closed", G_CALLBACK(on_client_closed),
                          NULL, NULL, 0);
    if (over)
        s_fn.client_close(client);
}

static void on_client_closed(GstRTSPClient *client, gpointer ud)
{
    (void)client;
    (void)ud;
    pthread_mutex_lock(&s_cli_mtx);
    for (int i = 0; i < s_nclients; i++) {
        if (s_clients[i] == (gpointer)client) {
            s_clients[i] = s_clients[--s_nclients];
            break;
        }
    }
    pthread_mutex_unlock(&s_cli_mtx);
}

/* ---- sink 生命周期 ---- */

/* 配置门:enabled + 口令非空(拍板 fail-closed);返回 NULL = 不起听 */
static const dg_cfg_t *start_checks(void)
{
    const dg_cfg_t *cfg = cfg_get();
    if (!cfg || !cfg->rtsp_enabled) {
        DG_LOGI(TAG, "rtsp.enabled=0,sink 挂册待用");
        return NULL;
    }
    if (!cfg->rtsp_password[0]) {
        /* 默认开(12-12 拍板)后这是出箱常态:降 INFO,文案给配置指引 */
        DG_LOGI(TAG, "口令未配,RTSP 未开放(fail-closed;写 rtsp.password 后重启即起听)");
        return NULL;
    }
    return cfg;
}

static int build_server(const dg_cfg_t *cfg)
{
    char port[8];
    snprintf(port, sizeof(port), "%d", cfg->rtsp_port);
    s_server = s_fn.server_new();
    s_fn.server_set_address(s_server, "0.0.0.0");
    s_fn.server_set_service(s_server, port);
    s_mounts = s_fn.server_get_mount_points(s_server);
    return DG_OK;
}

/* 幅面由 DG_CAM_ROT 推(传感器 1280x720 竖装:90/270→720x1280);
 * appsrc 帧环上限 6MB;码率走拍板键 */
static int build_factory(const dg_cfg_t *cfg)
{
    int rot = camera_rotation();
    int vw = (rot % 180) ? 720 : 1280;
    int vh = (rot % 180) ? 1280 : 720;
    char launch[512];
    snprintf(launch, sizeof(launch),
             "( appsrc name=src is-live=true format=time do-timestamp=true "
             "max-bytes=6000000 "
             "caps=\"video/x-raw,format=NV12,width=%d,height=%d,"
             "framerate=20/1\" ! mpph264enc bps=%d ! h264parse ! "
             "rtph264pay name=pay0 pt=96 )",
             vw, vh, cfg->rtsp_bitrate_kbps * 1000);
    s_factory = s_fn.factory_new();
    s_fn.factory_set_launch(s_factory, launch);
    s_fn.factory_set_shared(s_factory, TRUE);
    /* role+permissions 模式(1.22 check_factory 要求 token 带 media.factory.role
     * 字符串且 factory 挂 permissions;布尔 token/连字符权限名实测 401——
     * 常量是点号 GST_RTSP_PERM_MEDIA_FACTORY_xxx=media.factory.xxx) */
    s_perm = s_fn.permissions_new();
    s_fn.permissions_add_role(s_perm, RTSP_USER,
                              GST_RTSP_PERM_MEDIA_FACTORY_ACCESS,
                              G_TYPE_BOOLEAN, TRUE,
                              GST_RTSP_PERM_MEDIA_FACTORY_CONSTRUCT,
                              G_TYPE_BOOLEAN, TRUE, NULL);
    s_fn.factory_set_permissions(s_factory, s_perm);
    g_signal_connect_data(s_factory, "media-constructed",
                          G_CALLBACK(on_media_constructed), NULL, NULL, 0);
    return DG_OK;
}

/* digest 鉴权装配(fail-closed 已由 start_checks 保证口令非空)。
 * S3 拍板:换 digest——服务端持 user/pass 算 HA1,LAN 嗅探不再得口令;
 * supported_methods 钉死 DIGEST(枚举在核心 gstrtspdefs.h,值 0x02)。
 * token 只带 role;布尔权限在 factory permissions 上(role 对齐 RTSP_USER) */
static int build_auth(const dg_cfg_t *cfg)
{
    s_auth = s_fn.auth_new();
    s_fn.auth_set_supported_methods(s_auth, GST_RTSP_AUTH_DIGEST);
    gpointer token = s_fn.token_new(GST_RTSP_TOKEN_MEDIA_FACTORY_ROLE,
                                    G_TYPE_STRING, RTSP_USER, NULL);
    s_fn.auth_add_digest(s_auth, RTSP_USER, cfg->rtsp_password, token);
    s_fn.server_set_auth(s_server, s_auth);
    return DG_OK;
}

static int start_loop(void)
{
    s_ctx = g_main_context_new();
    s_loop = g_main_loop_new(s_ctx, FALSE);
    if (!s_fn.server_attach(s_server, s_ctx)) {
        DG_LOGE(TAG, "server attach 失败(端口被占/权限?)");
        g_main_loop_unref(s_loop);
        g_main_context_unref(s_ctx);
        s_loop = NULL;
        s_ctx = NULL;
        return DG_ERR_INTERNAL;
    }
    int rc = pthread_create(&s_gst_tid, NULL, gst_thread_main, NULL);
    if (rc != 0) {
        /* S5:半失败完整回滚(context 析构连带销 watch→socket 关闭,上游核实) */
        DG_LOGE(TAG, "gst 循环线程创建失败 rc=%d", rc);
        g_main_loop_unref(s_loop);
        g_main_context_unref(s_ctx);
        s_loop = NULL;
        s_ctx = NULL;
        s_fn.mounts_remove_factory(s_mounts, RTSP_MOUNT_PATH);
        g_object_unref(s_factory);
        g_object_unref(s_mounts);
        g_object_unref(s_server);
        s_factory = s_mounts = s_server = s_auth = s_perm = NULL;
        return DG_ERR_INTERNAL;
    }
    return DG_OK;
}

/* 会话池清扫(15s,仅 gst 循环线程):急断客户端的会话上游惰性回收,
 * 12-12 实测三并发急断后新观看者被卡到进程重启——周期 cleanup 放过期会话,
 * shared media 随最后一个死会话走 unprepared,状态自愈 */
static gboolean session_sweep(gpointer pool)
{
    s_fn.session_pool_cleanup(pool);
    return TRUE;                         /* TRUE=保留定时源 */
}

static void *gst_thread_main(void *arg)
{
    (void)arg;
    g_main_loop_run(s_loop);             /* server watch 在此分发 */
    return NULL;
}

static int rtsp_start(void *ud)
{
    (void)ud;
    const dg_cfg_t *cfg = start_checks();
    if (!cfg || load_rtspserver() == false)
        return DG_ERR_UNSUPPORTED;
    /* S6:gst_init 失败会 exit 进程,配置项不应能打死整机——用 _check */
    GError *err = NULL;
    if (!gst_init_check(NULL, NULL, &err)) {
        DG_LOGE(TAG, "gst_init_check 失败:%s", err ? err->message : "?");
        g_clear_error(&err);
        return DG_ERR_INTERNAL;
    }
    int rc = build_server(cfg);
    if (rc != DG_OK)
        return rc;
    rc = build_factory(cfg);
    if (rc != DG_OK)
        return rc;
    rc = build_auth(cfg);
    if (rc != DG_OK)
        return rc;
    /* M2 拍板:真观看名额=会话池上限 2(哑连接不建会话不占名额) */
    gpointer pool = s_fn.server_get_session_pool(s_server);
    s_fn.session_pool_set_max_sessions(pool, RTSP_MAX_SESSIONS);
    GSource *sweep = g_timeout_source_new_seconds(15);
    g_source_set_callback(sweep, session_sweep, pool, NULL);
    g_source_attach(sweep, s_ctx);       /* 挂到自建 context(loop 线程分发) */
    g_source_unref(sweep);
    s_fn.mounts_add_factory(s_mounts, RTSP_MOUNT_PATH, s_factory);
    g_signal_connect_data(s_server, "client-connected",
                          G_CALLBACK(on_client_connected), NULL, NULL, 0);
    rc = start_loop();
    if (rc != DG_OK)
        return rc;
    s_up = true;
    DG_LOGI(TAG, "RTSP sink 就绪 rtsp://0.0.0.0:%d%s(20fps,digest@admin,"
                 "会话上限 %d)", cfg->rtsp_port, RTSP_MOUNT_PATH,
            RTSP_MAX_SESSIONS);
    return DG_OK;
}

static void rtsp_stop(void *ud)
{
    (void)ud;
    if (!s_up)
        return;
    s_up = false;
    s_fn.mounts_remove_factory(s_mounts, RTSP_MOUNT_PATH);
    pthread_mutex_lock(&s_cli_mtx);
    int n = s_nclients;
    gpointer list[RTSP_CLIENT_CAP + 4];
    memcpy(list, s_clients, sizeof(list));
    s_nclients = 0;
    pthread_mutex_unlock(&s_cli_mtx);
    for (int i = 0; i < n; i++)
        s_fn.client_close(list[i]);      /* 强制断开,触发 closed 出册 */
    if (s_loop)
        g_main_loop_quit(s_loop);        /* 跨线程 quit 合法 */
    pthread_join(s_gst_tid, NULL);
    pthread_mutex_lock(&s_src_mtx);
    gpointer old = s_appsrc;
    s_appsrc = NULL;
    pthread_mutex_unlock(&s_src_mtx);
    if (old)
        gst_object_unref(GST_OBJECT(old));
    /* attach watch 随 server unref 一并摘除;auth/factory 引用同收 */
    if (s_factory)
        g_object_unref(s_factory);
    if (s_mounts)
        g_object_unref(s_mounts);
    if (s_server)
        g_object_unref(s_server);
    if (s_loop)
        g_main_loop_unref(s_loop);
    if (s_ctx)
        g_main_context_unref(s_ctx);
    s_factory = s_mounts = s_server = s_auth = s_perm = NULL;
    s_loop = NULL;
    s_ctx = NULL;
    /* S4:不复位帧环状态,重启后 ring_take 返回 NULL 槽必崩——显式归零 */
    s_frame_bytes = 0;
    s_last_seq = 0;
    maps_clear();
    ring_free();
    DG_LOGI(TAG, "RTSP sink 已停");
}

/* ---- 帧派发(worker 线程)与订阅跨零 ---- */

static void rtsp_on_frame(const camera_frame_t *f, void *ud)
{
    (void)f;
    (void)ud;
    /* M1:锁内取用并 +1 引用——与 unprepared 的摘除互斥,push 期间对象必活 */
    pthread_mutex_lock(&s_src_mtx);
    gpointer src = s_appsrc;
    if (src)
        gst_object_ref(GST_OBJECT(src));
    pthread_mutex_unlock(&s_src_mtx);
    if (!src)
        return;                          /* 无客户端=media 未构造,零成本 */
    do {
        const camera_dmabuf_t *d = camera_latest_dmabuf();
        if (!d || d->seq == 0 || d->seq == s_last_seq)
            break;                       /* 未就绪/重复帧 */
        s_last_seq = d->seq;

        size_t nv12 = (size_t)d->stride * (d->h + d->h / 2);
        if (s_frame_bytes && nv12 != s_frame_bytes) {
            DG_LOGW(TAG, "幅面变更(%zu→%zu),重建帧环", s_frame_bytes, nv12);
            maps_clear();
            ring_free();
            s_frame_bytes = 0;
        }
        if (!s_frame_bytes) {
            s_frame_bytes = nv12;
            s_map_len = (nv12 + 4095) & ~(size_t)4095; /* 不得超分配值(E1) */
            if (!ring_alloc(s_frame_bytes))
                break;
        }
        void *p = map_of(d->fd, s_map_len);
        if (!p)
            break;
        ring_slot_t *slot = ring_take();
        if (!slot)
            break;                       /* 编码器堆积,丢帧保实时 */
        memcpy(slot->mem, p, nv12);      /* S2 硬规则:私有副本,E1 实测 0.9ms */
        GstBuffer *buf = gst_buffer_new_wrapped_full(
            0, slot->mem, (gssize)s_frame_bytes, 0, (gssize)nv12,
            slot, ring_release);
        gst_app_src_push_buffer(GST_APP_SRC_CAST(src), buf);
    } while (0);
    gst_object_unref(GST_OBJECT(src));   /* M1:本地引用全程配对释放 */
}

static void ring_release(gpointer ud)
{
    atomic_store(&((ring_slot_t *)ud)->busy, 0);   /* N2:原子归还 */
}

static void rtsp_on_viewers(int total, void *ud)
{
    (void)ud;
    camera_dmabuf_request(total > 0);    /* S3 计数:订阅归零旋转即停 */
}

dg_stream_sink_t rtsp_sink = {
    .name = "rtsp",
    .fps = 20,               /* 拍板:20fps@720p */
    .max_viewers = 2,        /* 拍板:客户端上限 2(core 记账层面) */
    .start = rtsp_start,
    .stop = rtsp_stop,
    .on_frame = rtsp_on_frame,
    .on_viewers = rtsp_on_viewers,
    .ud = NULL,
};
