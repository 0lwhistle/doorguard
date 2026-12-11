/*
 * rtsp_sink.c — RTSP H264 sink 板实现(2026-12-12)
 *
 * 阶段:E2 骨架(2026-12-12)。试验管 videotestsrc→mpph264enc→rtph264pay
 * 验证 gst_init 与门禁应用线程共存 + rtspserver 独立 GLib 循环线程 + 客户端
 * 连断回调回写 stream_core 订阅记账。相机帧接入(appsrc+dmabuf memcpy,
 * E1 结论:无需 SYNC,拷贝 0.9ms/帧)在下一步。
 *
 * 加载边界(M2 拍板):核心 gst(gstreamer/glib/gobject 板上现役,直链);
 * libgstrtspserver v4 rootfs 缺席→dlopen 探测失败即 DG_ERR_UNSUPPORTED
 * 降级,应用照常加载。安全基线(拍板:默认关+鉴权强制)在配置键化时落位,
 * 本骨架经 DG_RTSP_E2 环境门显式开启,默认不起听。
 *
 * 线程契约:GLib 回调(media-constructed/unprepared)在 gst 线程触发,回写
 * stream_core 订阅计数(带锁,契约允许任意线程)。共享工厂下 media 生命周期
 * =客户端有无(首客户端 construct、末客户端 removed),天然映射「无人停推」。
 * 已知留账:per-客户端上限 2(拍板)需 server 侧 client 过滤,P2 全量补。
 */
#include "rtsp_sink.h"

#include "dg_log.h"
#include "err.h"
#include "stream_core.h"

#include <dlfcn.h>
#include <glib.h>
#include <gst/gst.h>
#include <gst/rtsp-server/rtsp-server.h>

#include <pthread.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

static const char *TAG = "[RTSP]";

#define RTSP_MOUNT_PATH "/door"
#define RTSP_PORT       "8554"

/* rtspserver 函数表(唯一 dlsym 面;结构体/枚举走头文件,不引链接依赖) */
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
} s_fn;
static void *s_lib;                      /* gst 类型系统不可卸载,持到最后 */

static gpointer s_server, s_mounts, s_factory;
static GMainContext *s_ctx;
static GMainLoop *s_loop;
static pthread_t s_gst_tid;
static bool s_up;

static void *gst_thread_main(void *arg)
{
    (void)arg;
    g_main_loop_run(s_loop);             /* 附着的 server watch 在此分发 */
    return NULL;
}

/* 共享工厂生命周期回调(gst 线程):首客户端 constructed=订阅+1;末客户端
 * 离开 media unprepared=订阅-1 归零停车。信号名以板上 lib 实测为准
 * (strings libgstrtspserver:media-constructed/unprepared,无 media-removed) */
static void on_media_unprepared(GstRTSPMedia *m, gpointer ud)
{
    (void)m;
    (void)ud;
    stream_core_viewer_remove(DG_STREAM_SINK_RTSP);
}

static void on_media_constructed(GstRTSPMediaFactory *f, GstRTSPMedia *m,
                                 gpointer ud)
{
    (void)f;
    (void)ud;
    g_signal_connect_data(m, "unprepared", G_CALLBACK(on_media_unprepared),
                          NULL, NULL, 0);
    stream_core_viewer_add(DG_STREAM_SINK_RTSP);
}

static bool load_rtspserver(void)
{
    s_lib = dlopen("libgstrtspserver-1.0.so.0", RTLD_NOW | RTLD_LOCAL);
    if (!s_lib) {
        DG_LOGW(TAG, "libgstrtspserver 缺席(%s),RTSP sink 降级无效",
                dlerror());
        return false;
    }
    static const struct {
        const char *name;
        void **slot;
    } syms[] = {
        { "gst_rtsp_server_new", (void *)&s_fn.server_new },
        { "gst_rtsp_server_set_address", (void *)&s_fn.server_set_address },
        { "gst_rtsp_server_set_service", (void *)&s_fn.server_set_service },
        { "gst_rtsp_server_get_mount_points", (void *)&s_fn.server_get_mount_points },
        { "gst_rtsp_server_attach", (void *)&s_fn.server_attach },
        { "gst_rtsp_mount_points_add_factory", (void *)&s_fn.mounts_add_factory },
        { "gst_rtsp_mount_points_remove_factory", (void *)&s_fn.mounts_remove_factory },
        { "gst_rtsp_media_factory_new", (void *)&s_fn.factory_new },
        { "gst_rtsp_media_factory_set_launch", (void *)&s_fn.factory_set_launch },
        { "gst_rtsp_media_factory_set_shared", (void *)&s_fn.factory_set_shared },
    };
    for (size_t i = 0; i < sizeof(syms) / sizeof(syms[0]); i++) {
        *syms[i].slot = dlsym(s_lib, syms[i].name);
        if (!*syms[i].slot) {
            DG_LOGW(TAG, "rtspserver 符号缺失:%s", syms[i].name);
            return false;
        }
    }
    return true;
}

static int rtsp_start(void *ud)
{
    (void)ud;
    if (!getenv("DG_RTSP_E2")) {
        DG_LOGI(TAG, "E2 门未开(DG_RTSP_E2),sink 挂册待 P2");
        return DG_ERR_UNSUPPORTED;       /* 默认关(拍板);配置键化即替换 */
    }
    if (!load_rtspserver())
        return DG_ERR_UNSUPPORTED;

    gst_init(NULL, NULL);
    s_server = s_fn.server_new();
    s_fn.server_set_address(s_server, "0.0.0.0");
    s_fn.server_set_service(s_server, RTSP_PORT);
    s_mounts = s_fn.server_get_mount_points(s_server);

    s_factory = s_fn.factory_new();
    s_fn.factory_set_launch(
        s_factory,
        "( videotestsrc is-live=true ! "
        "video/x-raw,width=720,height=1280,framerate=20/1 ! "
        "mpph264enc ! h264parse ! rtph264pay name=pay0 pt=96 )");
    s_fn.factory_set_shared(s_factory, TRUE);
    g_signal_connect_data(s_factory, "media-constructed",
                          G_CALLBACK(on_media_constructed), NULL, NULL, 0);
    s_fn.mounts_add_factory(s_mounts, RTSP_MOUNT_PATH, s_factory);

    /* rtspserver 要 GLib 主循环分发连接;应用没有 glib loop,自建独立循环
     * 线程 + 专用 context(与 mongoose/netcore 线程域隔离) */
    s_ctx = g_main_context_new();
    s_loop = g_main_loop_new(s_ctx, FALSE);
    if (!s_fn.server_attach(s_server, s_ctx)) {
        DG_LOGE(TAG, "server attach 失败(:8554 被占/权限?)");
        g_main_loop_unref(s_loop);
        g_main_context_unref(s_ctx);
        s_loop = NULL;
        s_ctx = NULL;
        return DG_ERR_INTERNAL;
    }
    int rc = pthread_create(&s_gst_tid, NULL, gst_thread_main, NULL);
    if (rc != 0) {
        DG_LOGE(TAG, "gst 循环线程创建失败 rc=%d", rc);
        g_main_loop_unref(s_loop);
        g_main_context_unref(s_ctx);
        s_loop = NULL;
        s_ctx = NULL;
        return DG_ERR_INTERNAL;
    }
    s_up = true;
    DG_LOGI(TAG, "E2 试验管就绪 rtsp://0.0.0.0:%s%s(videotestsrc 20fps)",
            RTSP_PORT, RTSP_MOUNT_PATH);
    return DG_OK;
}

static void rtsp_stop(void *ud)
{
    (void)ud;
    if (!s_up)
        return;
    s_up = false;
    s_fn.mounts_remove_factory(s_mounts, RTSP_MOUNT_PATH);
    if (s_loop)
        g_main_loop_quit(s_loop);        /* 跨线程 quit 合法 */
    pthread_join(s_gst_tid, NULL);
    /* attach watch 随 server unref 一并摘除,不单独 g_source_remove */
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
    s_factory = s_mounts = s_server = NULL;
    s_loop = NULL;
    s_ctx = NULL;
    DG_LOGI(TAG, "RTSP sink 已停");
}

/* E2 阶段:帧源是 videotestsrc(工厂 launch 自产),相机帧派发不经过本 sink */
static void rtsp_on_frame(const camera_frame_t *f, void *ud)
{
    (void)f;
    (void)ud;
}

dg_stream_sink_t rtsp_sink = {
    .name = "rtsp",
    .fps = 20,               /* 拍板:20fps@720p */
    .max_viewers = 2,        /* 拍板:客户端上限 2(per-client 限制 P2 全量补) */
    .start = rtsp_start,
    .stop = rtsp_stop,
    .on_frame = rtsp_on_frame,
    .ud = NULL,
};
