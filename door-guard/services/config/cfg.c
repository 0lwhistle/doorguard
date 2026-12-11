/*
 * cfg.c — 配置服务(架构 v2 M2①)
 *
 * 数据流:代码内置默认 → default.json(出厂模板) → cur_config.json(现用,稀疏覆盖)
 * 唯一事实:内存里的 cur JSON 树;快照由「默认两层 + cur 树」重算,外部只读。
 * set/reset 改树 → 刷快照 → 防抖原子落盘;DB device_config 仅首启迁移读一次(v2 决议:冻结)。
 * 持久化原子性:临时文件 → fsync → rename;中途掉电最多丢最近一次未防抖改动,不损坏文件。
 */
#include "cfg.h"
#include "cJSON.h"
#include "dg_log.h"
#include "storage.h"
#include "tasker.h"

#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <fcntl.h>
#include <unistd.h>

static const char *TAG = "[CFG]";

/* 按容量截断拷贝(显式语义,免 snprintf 截断告警) */
static void copy_cstr(char *dst, size_t cap, const char *src)
{
    size_t n = strnlen(src, cap - 1);
    memcpy(dst, src, n);
    dst[n] = '\0';
}

/* ---- 业务键元表:set/reset/迁移/json 加载共用,四操作不各写一份 ---- */

typedef enum { CK_INT, CK_DBL, CK_STR } cfg_kind_t;

typedef struct {
    const char *key;        /* 对外键名(cfg_set 与 DB 迁移键一致) */
    const char *json_path;  /* json 文件内路径 */
    cfg_kind_t kind;
    double lo, hi;          /* INT/DBL 合法域;STR = 最大长度-1 */
} cfg_meta_t;

static const cfg_meta_t META[] = {
    { "door_open_ms",         "access.door_open_ms",      CK_INT, 1000, 10000 },
    { "pwd_fail_lock_n",      "access.pwd_fail_lock_n",   CK_INT,    1,    10 },
    { "pwd_fail_lock_s",      "access.pwd_fail_lock_s",   CK_INT,   10,  3600 },
    { "face_dup_threshold",   "face.face_dup_threshold",  CK_DBL, 0.30,  1.00 },
    { "face_match_threshold", "face.match_threshold",     CK_DBL, 0.30,  1.00 },
    { "min_face_px",         "face.min_face_px",          CK_INT,   40,   400 },
    { "blur_min",            "face.blur_min",             CK_DBL,  0.0, 50000 },
    { "det_score_min",       "face.det_score_min",        CK_DBL, 0.30,  1.00 },
    { "det_threshold",       "face.det_threshold",        CK_DBL, 0.30,  0.95 },
    { "lost_hold_ms",        "face.lost_hold_ms",         CK_INT,    0,  2000 },
    { "antispoof_threshold",  "face.antispoof_threshold", CK_DBL,  0.0,  1.00 },
    { "standby_timeout_s",    "ui.standby_timeout_s",     CK_INT,   15,    60 },
    { "menu_timeout_s",       "ui.menu_timeout_s",        CK_INT,    5,   120 },
    { "brightness",           "ui.brightness",            CK_INT,   10,   100 },
    { "language",             "ui.language",              CK_STR,    0,    15 },
    { "ntp_server",           "network.ntp_server",       CK_STR,    0,    63 },
    { "web_port",             "network.web_port",         CK_INT, 1, 65535 },
    { "ota_url",              "network.ota_url",          CK_STR,    0,   127 },
    { "ota_auto_update",      "network.ota_auto_update",  CK_INT,    0,     1 },
    { "device_name",          "device.name",              CK_STR,    0,    31 },
    { "net_mode",             "network.net_mode",         CK_STR,    0,     7 },
    { "net_if",               "network.net_if",           CK_STR,    0,     7 },
    { "net_ip",               "network.net_ip",           CK_STR,    0,    15 },
    { "net_mask",             "network.net_mask",         CK_STR,    0,    15 },
    { "net_gw",               "network.net_gw",           CK_STR,    0,    15 },
};

#define META_N (sizeof(META) / sizeof(META[0]))

static const cfg_meta_t *meta_find(const char *key)
{
    for (size_t i = 0; i < META_N; i++)
        if (!strcmp(META[i].key, key))
            return &META[i];
    return NULL;
}

/* 业务键合法域对外暴露(范围唯一事实源;web 滑条/校验从这里取) */
bool cfg_meta_range(const char *key, double *lo, double *hi)
{
    if (!key || !lo || !hi)
        return false;
    const cfg_meta_t *m = meta_find(key);
    if (!m || m->kind == CK_STR)
        return false;
    *lo = m->lo;
    *hi = m->hi;
    return true;
}

/* ---- 状态:双缓冲快照(读端拿稳定指针)+ cur/def JSON 树 + 互斥 ---- */

static cJSON *s_def_root;          /* 出厂模板树(常驻,只读) */
static cJSON *s_cur_root;          /* 现用配置树(唯一可变事实) */
static char   s_cur_path[256];
static dg_cfg_t s_buf[2];          /* 双缓冲:重建写另一份,切换后旧读者仍持一致快照 */
static int      s_idx;             /* 读端无锁读(单写者互斥下 int 读原子) */
static bool     s_dirty;
static pthread_mutex_t s_mu = PTHREAD_MUTEX_INITIALIZER;

static const char *json_seg(const char *path, char *seg, size_t cap,
                            const char **next)
{
    const char *dot = strchr(path, '.');
    size_t n = dot ? (size_t)(dot - path) : strlen(path);
    if (n == 0 || n >= cap)
        return NULL;
    memcpy(seg, path, n);
    seg[n] = '\0';
    *next = dot ? dot + 1 : NULL;
    return seg;
}

/* 按 "a.b.c" 路径取节点;中途非对象/缺失返回 NULL */
static const cJSON *json_path_get(const cJSON *root, const char *path)
{
    const cJSON *node = root;
    while (node && path && *path) {
        char seg[32];
        const char *next;
        if (!cJSON_IsObject(node) || !json_seg(path, seg, sizeof(seg), &next))
            return NULL;
        node = cJSON_GetObjectItemCaseSensitive(node, seg);
        path = next;
    }
    return node;
}

/* 按 "a.b.c" 路径定位父对象(逐级创建);返回持有最后一段名的父对象 */
static cJSON *json_parent_of(cJSON *root, const char *path, char *last_seg,
                             size_t cap, bool create)
{
    cJSON *node = root;
    while (path) {
        char seg[32];
        const char *next;
        if (!json_seg(path, seg, sizeof(seg), &next))
            return NULL;
        if (!next) {
            snprintf(last_seg, cap, "%s", seg);
            return node;
        }
        cJSON *child = cJSON_GetObjectItemCaseSensitive(node, seg);
        if (!child) {
            if (!create)
                return NULL;
            child = cJSON_CreateObject();
            if (!child || !cJSON_AddItemToObject(node, seg, child))
                return NULL;
        } else if (!cJSON_IsObject(child)) {
            if (!create)
                return NULL;
            cJSON_DeleteItemFromObjectCaseSensitive(node, seg);
            child = cJSON_CreateObject();
            if (!child || !cJSON_AddItemToObject(node, seg, child))
                return NULL;
        }
        node = child;
        path = next;
    }
    return NULL;
}

static bool json_set_num(cJSON *root, const char *path, double v)
{
    char seg[32];
    cJSON *parent = json_parent_of(root, path, seg, sizeof(seg), true);
    if (!parent)
        return false;
    cJSON *item = cJSON_GetObjectItemCaseSensitive(parent, seg);
    if (item)
        cJSON_SetNumberValue(item, v);
    else {
        item = cJSON_CreateNumber(v);
        if (!item || !cJSON_AddItemToObject(parent, seg, item)) {
            cJSON_Delete(item);
            return false;
        }
    }
    return true;
}

static bool json_set_str(cJSON *root, const char *path, const char *s)
{
    char seg[32];
    cJSON *parent = json_parent_of(root, path, seg, sizeof(seg), true);
    if (!parent)
        return false;
    cJSON *item = cJSON_GetObjectItemCaseSensitive(parent, seg);
    if (item)
        cJSON_SetValuestring(item, s);
    else {
        item = cJSON_CreateString(s);
        if (!item || !cJSON_AddItemToObject(parent, seg, item)) {
            cJSON_Delete(item);
            return false;
        }
    }
    return true;
}

static bool json_del(cJSON *root, const char *path)
{
    char seg[32];
    cJSON *parent = json_parent_of(root, path, seg, sizeof(seg), false);
    if (!parent)
        return true;                        /* 路径本就不存在 = 已是默认 */
    cJSON_DeleteItemFromObjectCaseSensitive(parent, seg);
    return true;
}

/* ---- 校验辅助(越界回退当前层值并 WARN,绝不崩) ---- */

static int clamp_int(int v, double lo, double hi, int cur, const char *key)
{
    if (v < (int)lo || v > (int)hi) {
        DG_LOGW(TAG, "%s=%d 越界[%d,%d],回退 %d", key, v, (int)lo, (int)hi, cur);
        return cur;
    }
    return v;
}

static double clamp_dbl(double v, double lo, double hi, double cur, const char *key)
{
    if (v < lo || v > hi) {
        DG_LOGW(TAG, "%s=%.3f 越界[%.2f,%.2f],回退 %.2f", key, v, lo, hi, cur);
        return cur;
    }
    return v;
}

/* ---- 内置默认(出厂文件缺失/损坏时的兜底;与 default.json 保持一致) ---- */

static void defaults_apply(dg_cfg_t *c)
{
    memset(c, 0, sizeof(*c));
    c->door_open_ms = 3000;
    c->pwd_fail_lock_n = 5;
    c->pwd_fail_lock_s = 60;
    /* 查重阈值 0.50:板上实测本管线(检测框直裁,无五点对齐)同人跨拍摄
     * 余弦只有 0.40~0.60(1:N 日志:同人 0.40~0.55,陌生人 0.07~0.27),
     * 旧值 0.75/0.90 在此分布下拦不住任何同人重复——"不同用户录同一张脸
     * 也能过"即此。0.50 = match_threshold(0.42) 之上的安全带;阈值仍可
     * web 调,日志有"查重余弦"逐次落值可再标定(2026-10-03) */
    c->face_dup_threshold = 0.50;
    c->face_match_threshold = 0.42;      /* 与 default.json face.match_threshold 一致 */
    c->face_min_px = 80;                /* 人脸框较小边 ≥80px 才做识别 */
    c->face_blur_min = 50.0;            /* 清晰度下限(板上标定,见日志"清晰度") */
    c->face_det_score_min = 0.70;       /* 检测分数下限 */
    c->face_det_threshold = 0.60;       /* 检测器出框阈值(空场景幻检 0.5x) */
    c->face_lost_hold_ms = 200;         /* LOST 滞回:防单帧漏检闪框(2026-09-26 起
                                           从代码魔数 600 提为配置,默认收紧到 200) */
    /* liveness/antispoof 两开关已删:活体=反欺骗模型恒启用(cfg.h 删除注) */
    c->antispoof_threshold = 0.50;       /* 真脸分数下限(降级方案下可调严) */
    /* 后端名/口径留空 = 用"第一个注册的后端"+该后端自带口径:同一份模板在
     * PC(sim)与板上(rockiva)都成立,不用两套配置 */
    c->face_backend[0] = '\0';
    snprintf(c->face_model_dir, sizeof(c->face_model_dir), "/usr/lib");
    c->face_model_tag[0] = '\0';
    c->standby_timeout_s = 30;
    c->menu_timeout_s = 15;
    c->brightness = 100;                 /* 出厂全亮;用户在屏幕显示页调整 */
    snprintf(c->language, sizeof(c->language), "zh-CN");
    c->web_port = 80;    /* 2026-09-27 起默认 80:URL 免带端口;非 root 回退 8080 */
    c->video_enabled = 1;    /* 2026-10-14 用户拍板默认开(token 门禁+局域网) */
    c->video_max_side = 640;
    c->video_quality = 70;
    c->rtsp_enabled = 1;     /* 2026-12-12 用户拍板改默认开(实测增量仅 +16% 单核);
                                fail-closed 独立生效:口令空仍拒绝起听,出箱不裸奔 */
    c->rtsp_port = 8554;
    c->rtsp_password[0] = '\0';          /* 空 = fail-closed 拒绝起听 */
    c->rtsp_bitrate_kbps = 4096;
    snprintf(c->ntp_server, sizeof(c->ntp_server), "ntp.aliyun.com");
    c->ota_url[0] = '\0';
    c->ota_auto_update = 0;              /* 自动升级默认关:升级是重大动作,部署侧显式开 */
    snprintf(c->device_name, sizeof(c->device_name), "Doorguard");
    snprintf(c->net_mode, sizeof(c->net_mode), "dhcp");
    snprintf(c->net_if, sizeof(c->net_if), "auto");
    c->net_ip[0] = '\0';
    c->net_mask[0] = '\0';
    c->net_gw[0] = '\0';
    c->relay_gpio_line = 0;
    snprintf(c->relay_gpio_chip, sizeof(c->relay_gpio_chip), "/dev/gpiochip0");
    c->fp_baud = 57600;
    c->fp_wak_gpio = 94;
    c->fp_wak_active = -1;  /* -1=自动:启动采样静息电平定极性(fp_provider);
                               板上按压极性未验收前,自动档比猜 0/1 更可靠 */
    c->fp_press_hold_ms = 500;  /* 2026-10-13 用户拍板:短保持=假按压(见 cfg.h) */
    c->fp_lift_timeout_ms = 10000;  /* 抬手确认兜底:成像判释放的等待上限(见 cfg.h) */
    snprintf(c->fp_uart_dev, sizeof(c->fp_uart_dev), "/dev/ttyS8");
    snprintf(c->iccard_dev_path, sizeof(c->iccard_dev_path), "/dev/dg_iccard0");
    /* 2026-10-19 起默认 0:读卡链路挂起,业务与 UI 同关。旧配置缺此段时
     * 若默认 1,IC 入口会「复活」(板上实测 cur_config.json 无 iccard 段) */
    c->iccard_enabled = 0;
    /* MQTT:默认整链路关(见 cfg.h 注;broker 未定,先立配置面与服务骨架) */
    c->mqtt_enabled = 0;
    c->mqtt_uri[0] = '\0';
    c->mqtt_client_id[0] = '\0';
    snprintf(c->mqtt_topic_prefix, sizeof(c->mqtt_topic_prefix), "doorguard");
    c->mqtt_username[0] = '\0';
    c->mqtt_password[0] = '\0';
    c->mqtt_allow_remote_open = 0;
    /* 音频:默认开,后端打不开自动降级(硬件接入前 = 静默跳过,不报障) */
    c->audio_enabled = 1;
    snprintf(c->audio_device, sizeof(c->audio_device), "default");
    c->audio_volume = 80;
    snprintf(c->audio_prompt_dir, sizeof(c->audio_prompt_dir),
             "/userdata/doorguard/audio");
}

/* ---- 元表驱动:json → 快照(键缺失走默认,类型错 WARN 回退) ----
 * 按元表定位字段用显式映射而非 offsetof 魔法,编译器可查;12 个键一次列全 */
static void table_field_set(dg_cfg_t *c, const cfg_meta_t *m, const cJSON *item)
{
    if (m->kind == CK_INT) {
        int v = cJSON_IsBool(item) ? (cJSON_IsTrue(item) ? 1 : 0) : item->valueint;
        int cur;
        /* 当前值(下层已应用的)作为越界回退目标 */
        if (!strcmp(m->key, "door_open_ms"))              cur = c->door_open_ms;
        else if (!strcmp(m->key, "pwd_fail_lock_n"))      cur = c->pwd_fail_lock_n;
        else if (!strcmp(m->key, "pwd_fail_lock_s"))      cur = c->pwd_fail_lock_s;
        else if (!strcmp(m->key, "standby_timeout_s"))    cur = c->standby_timeout_s;
        else if (!strcmp(m->key, "menu_timeout_s"))       cur = c->menu_timeout_s;
        else if (!strcmp(m->key, "brightness"))           cur = c->brightness;
        else if (!strcmp(m->key, "lost_hold_ms"))         cur = c->face_lost_hold_ms;
        else if (!strcmp(m->key, "web_port"))             cur = c->web_port;
        else if (!strcmp(m->key, "ota_auto_update"))      cur = c->ota_auto_update;
        else if (!strcmp(m->key, "min_face_px"))          cur = (int)c->face_min_px;
        else return;
        v = clamp_int(v, m->lo, m->hi, cur, m->key);
        if (!strcmp(m->key, "door_open_ms"))              c->door_open_ms = v;
        else if (!strcmp(m->key, "pwd_fail_lock_n"))      c->pwd_fail_lock_n = v;
        else if (!strcmp(m->key, "pwd_fail_lock_s"))      c->pwd_fail_lock_s = v;
        else if (!strcmp(m->key, "standby_timeout_s"))    c->standby_timeout_s = v;
        else if (!strcmp(m->key, "menu_timeout_s"))       c->menu_timeout_s = v;
        else if (!strcmp(m->key, "brightness"))           c->brightness = v;
        else if (!strcmp(m->key, "lost_hold_ms"))         c->face_lost_hold_ms = v;
        else if (!strcmp(m->key, "web_port"))             c->web_port = v;
        else if (!strcmp(m->key, "ota_auto_update"))      c->ota_auto_update = v;
        else if (!strcmp(m->key, "min_face_px"))          c->face_min_px = (int32_t)v;
    } else if (m->kind == CK_DBL) {
        if (!cJSON_IsNumber(item))
            return;
        double v = item->valuedouble;
        if (!strcmp(m->key, "face_dup_threshold"))
            c->face_dup_threshold = clamp_dbl(v, m->lo, m->hi, c->face_dup_threshold, m->key);
        else if (!strcmp(m->key, "blur_min"))
            c->face_blur_min = clamp_dbl(v, m->lo, m->hi, c->face_blur_min, m->key);
        else if (!strcmp(m->key, "det_score_min"))
            c->face_det_score_min = clamp_dbl(v, m->lo, m->hi, c->face_det_score_min, m->key);
        else if (!strcmp(m->key, "det_threshold"))
            c->face_det_threshold = clamp_dbl(v, m->lo, m->hi, c->face_det_threshold, m->key);
        else if (!strcmp(m->key, "face_match_threshold"))
            c->face_match_threshold = clamp_dbl(v, m->lo, m->hi, c->face_match_threshold, m->key);
        else if (!strcmp(m->key, "antispoof_threshold"))
            c->antispoof_threshold = clamp_dbl(v, m->lo, m->hi, c->antispoof_threshold, m->key);
    } else { /* CK_STR */
        if (!cJSON_IsString(item) || !item->valuestring)
            return;
        if (strlen(item->valuestring) > (size_t)m->hi) {
            DG_LOGW(TAG, "%s 超长(>%d),回退", m->key, (int)m->hi);
            return;
        }
        if (!strcmp(m->key, "language"))
            copy_cstr(c->language, sizeof(c->language), item->valuestring);
        else if (!strcmp(m->key, "ntp_server"))
            copy_cstr(c->ntp_server, sizeof(c->ntp_server), item->valuestring);
        else if (!strcmp(m->key, "ota_url"))
            copy_cstr(c->ota_url, sizeof(c->ota_url), item->valuestring);
        else if (!strcmp(m->key, "device_name"))
            copy_cstr(c->device_name, sizeof(c->device_name), item->valuestring);
        else if (!strcmp(m->key, "net_mode"))
            copy_cstr(c->net_mode, sizeof(c->net_mode), item->valuestring);
        else if (!strcmp(m->key, "net_if"))
            copy_cstr(c->net_if, sizeof(c->net_if), item->valuestring);
        else if (!strcmp(m->key, "net_ip"))
            copy_cstr(c->net_ip, sizeof(c->net_ip), item->valuestring);
        else if (!strcmp(m->key, "net_mask"))
            copy_cstr(c->net_mask, sizeof(c->net_mask), item->valuestring);
        else if (!strcmp(m->key, "net_gw"))
            copy_cstr(c->net_gw, sizeof(c->net_gw), item->valuestring);
    }
}

static void json_apply_table2(dg_cfg_t *c, const cJSON *root)
{
    for (size_t i = 0; i < META_N; i++) {
        const cJSON *item = json_path_get(root, META[i].json_path);
        if (item)
            table_field_set(c, &META[i], item);
    }
}

/* json-only 键(部署参数/硬件参数,不进 set/迁移) */

/* 布尔读法:json 里 true/false 与 0/1 都收(出厂模板习惯写 true/false,
 * 表驱动那边 cJSON_IsBool 特判同款,META 表 §table_field_set 注) */
static int json_bool(const cJSON *item, int dflt)
{
    if (cJSON_IsBool(item))
        return cJSON_IsTrue(item) ? 1 : 0;
    if (cJSON_IsNumber(item))
        return item->valueint ? 1 : 0;
    return dflt;
}

static void json_apply_extra(dg_cfg_t *c, const cJSON *root)
{
    const cJSON *item;

    if ((item = json_path_get(root, "face.backend")) &&
        cJSON_IsString(item) && item->valuestring)
        copy_cstr(c->face_backend, sizeof(c->face_backend), item->valuestring);
    if ((item = json_path_get(root, "face.model_dir")) &&
        cJSON_IsString(item) && item->valuestring)
        copy_cstr(c->face_model_dir, sizeof(c->face_model_dir), item->valuestring);
    if ((item = json_path_get(root, "face.model_tag")) &&
        cJSON_IsString(item) && item->valuestring)
        copy_cstr(c->face_model_tag, sizeof(c->face_model_tag), item->valuestring);
    if ((item = json_path_get(root, "access.relay_gpio_line")) &&
        cJSON_IsNumber(item))
        c->relay_gpio_line = item->valueint;
    if ((item = json_path_get(root, "access.relay_gpio_chip")) &&
        cJSON_IsString(item) && item->valuestring)
        copy_cstr(c->relay_gpio_chip, sizeof(c->relay_gpio_chip), item->valuestring);
    if ((item = json_path_get(root, "finger.uart_dev")) &&
        cJSON_IsString(item) && item->valuestring)
        copy_cstr(c->fp_uart_dev, sizeof(c->fp_uart_dev), item->valuestring);
    if ((item = json_path_get(root, "finger.baud")) &&
        cJSON_IsNumber(item))
        c->fp_baud = item->valueint;
    if ((item = json_path_get(root, "finger.wak_gpio")) &&
        cJSON_IsNumber(item))
        c->fp_wak_gpio = item->valueint;
    if ((item = json_path_get(root, "finger.wak_active_level")) &&
        cJSON_IsNumber(item))
        c->fp_wak_active = item->valueint;
    if ((item = json_path_get(root, "finger.press_hold_ms")) &&
        cJSON_IsNumber(item))
        c->fp_press_hold_ms = item->valueint;   /* 越界钳制在 fp_provider 侧 */
    if ((item = json_path_get(root, "finger.lift_timeout_ms")) &&
        cJSON_IsNumber(item))
        c->fp_lift_timeout_ms = item->valueint; /* 越界钳制在 fp_provider 侧 */
    if ((item = json_path_get(root, "iccard.dev_path")) &&
        cJSON_IsString(item) && item->valuestring)
        copy_cstr(c->iccard_dev_path, sizeof(c->iccard_dev_path), item->valuestring);
    if ((item = json_path_get(root, "iccard.enabled")) != NULL)
        c->iccard_enabled = json_bool(item, c->iccard_enabled);
    if ((item = json_path_get(root, "mqtt.enabled")) != NULL)
        c->mqtt_enabled = json_bool(item, c->mqtt_enabled);
    if ((item = json_path_get(root, "mqtt.uri")) &&
        cJSON_IsString(item) && item->valuestring)
        copy_cstr(c->mqtt_uri, sizeof(c->mqtt_uri), item->valuestring);
    if ((item = json_path_get(root, "mqtt.client_id")) &&
        cJSON_IsString(item) && item->valuestring)
        copy_cstr(c->mqtt_client_id, sizeof(c->mqtt_client_id), item->valuestring);
    if ((item = json_path_get(root, "mqtt.topic_prefix")) &&
        cJSON_IsString(item) && item->valuestring)
        copy_cstr(c->mqtt_topic_prefix, sizeof(c->mqtt_topic_prefix),
                  item->valuestring);
    if ((item = json_path_get(root, "mqtt.username")) &&
        cJSON_IsString(item) && item->valuestring)
        copy_cstr(c->mqtt_username, sizeof(c->mqtt_username), item->valuestring);
    if ((item = json_path_get(root, "mqtt.password")) &&
        cJSON_IsString(item) && item->valuestring)
        copy_cstr(c->mqtt_password, sizeof(c->mqtt_password), item->valuestring);
    if ((item = json_path_get(root, "mqtt.allow_remote_open")) != NULL)
        c->mqtt_allow_remote_open = json_bool(item, c->mqtt_allow_remote_open);
    if ((item = json_path_get(root, "audio.enabled")) != NULL)
        c->audio_enabled = json_bool(item, c->audio_enabled);
    if ((item = json_path_get(root, "audio.device")) &&
        cJSON_IsString(item) && item->valuestring)
        copy_cstr(c->audio_device, sizeof(c->audio_device), item->valuestring);
    if ((item = json_path_get(root, "audio.volume")) && cJSON_IsNumber(item))
        c->audio_volume = item->valueint;
    if (c->audio_volume < 0)
        c->audio_volume = 0;
    if (c->audio_volume > 100)
        c->audio_volume = 100;
    if ((item = json_path_get(root, "audio.prompt_dir")) &&
        cJSON_IsString(item) && item->valuestring)
        copy_cstr(c->audio_prompt_dir, sizeof(c->audio_prompt_dir),
                  item->valuestring);
    if ((item = json_path_get(root, "network.video_enabled")) != NULL)
        c->video_enabled = json_bool(item, c->video_enabled);
    if ((item = json_path_get(root, "network.video_max_side")) &&
        cJSON_IsNumber(item))
        c->video_max_side = item->valueint;
    if (c->video_max_side < 160)
        c->video_max_side = 160;
    if (c->video_max_side > 1280)
        c->video_max_side = 1280;
    if ((item = json_path_get(root, "network.video_quality")) &&
        cJSON_IsNumber(item))
        c->video_quality = item->valueint;
    if (c->video_quality < 10)
        c->video_quality = 10;
    if (c->video_quality > 95)
        c->video_quality = 95;
    if ((item = json_path_get(root, "rtsp.enabled")) != NULL)
        c->rtsp_enabled = json_bool(item, c->rtsp_enabled);
    if ((item = json_path_get(root, "rtsp.port")) && cJSON_IsNumber(item))
        c->rtsp_port = item->valueint;
    if (c->rtsp_port < 1024)             /* 非特权区起步,避误配 80 撞 web */
        c->rtsp_port = 8554;
    if (c->rtsp_port > 65535)
        c->rtsp_port = 8554;
    if ((item = json_path_get(root, "rtsp.password")) &&
        cJSON_IsString(item) && item->valuestring)
        copy_cstr(c->rtsp_password, sizeof(c->rtsp_password),
                  item->valuestring);
    if ((item = json_path_get(root, "rtsp.bitrate_kbps")) &&
        cJSON_IsNumber(item))
        c->rtsp_bitrate_kbps = item->valueint;
    if (c->rtsp_bitrate_kbps < 256)
        c->rtsp_bitrate_kbps = 256;
    if (c->rtsp_bitrate_kbps > 16384)
        c->rtsp_bitrate_kbps = 16384;
}

/* 快照重建:默认两层 → cur 层;写入另一份缓冲后切换(读端持旧快照不受影响) */
static void snapshot_rebuild(void)
{
    dg_cfg_t *dst = &s_buf[s_idx ^ 1];
    defaults_apply(dst);
    json_apply_table2(dst, s_def_root);
    json_apply_extra(dst, s_def_root);
    json_apply_table2(dst, s_cur_root);
    json_apply_extra(dst, s_cur_root);
    /* 端口冲突错位(N1):rtsp_port 撞 web_port 则让位——web 是主通道 */
    if (dst->rtsp_port == dst->web_port)
        dst->rtsp_port = (dst->web_port == 8554) ? 8555 : 8554;
    s_idx ^= 1;
}

/* ---- 原子落盘:临时文件 → fsync → rename ---- */

static int mkdirs_parents(char *path /*会被改写*/)
{
    for (char *p = path + 1; *p; p++) {
        if (*p != '/')
            continue;
        *p = '\0';
        if (mkdir(path, 0755) != 0 && errno != EEXIST)
            return DG_ERR_IO;
        *p = '/';
    }
    return DG_OK;
}

static int atomic_write(const char *path, const char *data)
{
    char tmp[288];
    snprintf(tmp, sizeof(tmp), "%s.tmp", path);
    FILE *f = fopen(tmp, "wb");
    if (!f)
        return DG_ERR_IO;
    size_t n = strlen(data);
    if (fwrite(data, 1, n, f) != n || fflush(f) != 0 || fsync(fileno(f)) != 0) {
        fclose(f);
        remove(tmp);
        return DG_ERR_IO;
    }
    fclose(f);
    /* S2(12-12 安全审查):cur 配置含明文口令(rtsp/mqtt),收权到 owner-only——
     * 0644 世界可读在任何 umask 下都被收紧 */
    if (chmod(tmp, 0600) != 0) {
        remove(tmp);
        return DG_ERR_IO;
    }
    if (rename(tmp, path) != 0) {
        remove(tmp);
        return DG_ERR_IO;
    }
    /* fsync 父目录(C1-7):rename 的目录项改动也要落盘,掉电后 rename 才保证持久 */
    {
        char dir[288];
        snprintf(dir, sizeof(dir), "%s", path);
        char *slash = strrchr(dir, '/');
        int dfd = -1;
        if (slash && slash != dir) {
            *slash = '\0';
            dfd = open(dir, O_RDONLY | O_DIRECTORY);
        } else if (slash == dir) {
            dfd = open("/", O_RDONLY | O_DIRECTORY);
        }
        if (dfd >= 0) {
            fsync(dfd);
            close(dfd);
        }
    }
    return DG_OK;
}

/* 持锁版落盘(调用方必须已持 s_mu;cfg_load 迁移分支在锁内使用) */
static int flush_locked(void)
{
    if (!s_dirty || !s_cur_path[0])         /* 无路径 = 仅内存模式,无处可写 */
        return DG_OK;
    char *txt = cJSON_Print(s_cur_root);    /* 带缩进:文件给人读/现场排查 */
    int rc = txt ? atomic_write(s_cur_path, txt) : DG_ERR_NO_MEMORY;
    free(txt);
    if (rc == DG_OK)
        s_dirty = false;
    else
        DG_LOGW(TAG, "现用配置落盘失败(%s),保留内存值稍后重试", s_cur_path);
    return rc;
}

int cfg_flush(void)
{
    pthread_mutex_lock(&s_mu);
    int rc = flush_locked();
    pthread_mutex_unlock(&s_mu);
    return rc;
}

/* ---- 防抖落盘(tasker 单次任务;重复 set 先取消重排) ---- */

static enum task_t flush_task_fn(void *ctx)
{
    (void)ctx;
    (void)cfg_flush();
    return TASK_OK;
}

static void flush_schedule(void)
{
    static struct task_node node;
    int rc = tasker_init();                 /* 幂等:测试等未显式初始化场景由此拉起 */
    if (rc == TASK_OK) {
        tasker_cancel_by_name("cfg_flush");
        rc = tasker_task_init_li(&node, 500, 1, "cfg_flush", flush_task_fn, NULL);
        if (rc == TASK_OK)
            rc = tasker_enqueue(&node);
    }
    if (rc != TASK_OK) {
        /* tasker 不可用:同步兜底,绝不丢改动 */
        DG_LOGW(TAG, "防抖任务排不上(%d),同步落盘", rc);
        (void)cfg_flush();
    }
}

/* ---- 首启迁移:DB device_config 已知业务键 → cur(一次性;此后 DB 冻结) ---- */

static int migrate_from_db(void)
{
    int migrated = 0;
    char v[256];

    for (size_t i = 0; i < META_N; i++) {
        const cfg_meta_t *m = &META[i];
        if (db_config_get(m->key, v, sizeof(v)) != DG_OK || !v[0])
            continue;
        if (m->kind == CK_INT) {
            int n;
            if (sscanf(v, "%d", &n) != 1 || n < (int)m->lo || n > (int)m->hi)
                continue;                   /* 非法值不迁移,回落默认 */
            if (!json_set_num(s_cur_root, m->json_path, n))
                return DG_ERR_NO_MEMORY;
        } else if (m->kind == CK_DBL) {
            double d;
            if (sscanf(v, "%lf", &d) != 1 || d < m->lo || d > m->hi)
                continue;
            if (!json_set_num(s_cur_root, m->json_path, d))
                return DG_ERR_NO_MEMORY;
        } else {
            if (strlen(v) > (size_t)m->hi)
                continue;
            if (!json_set_str(s_cur_root, m->json_path, v))
                return DG_ERR_NO_MEMORY;
        }
        migrated++;
    }
    return migrated;
}

/* ---- 解析 json 文件;失败返回 NULL(调用方 WARN) ---- */

static cJSON *parse_file(const char *path)
{
    FILE *f = fopen(path, "rb");
    if (!f)
        return NULL;
    /* 全量读入:固定 4KB 会把超长配置静默截断 → 解析失败按空重建 → 下次
     * set 把用户配置整份覆盖丢失(B2-1);上限 4MB 兜住损坏/异常文件防 OOM */
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (sz <= 0 || sz > 4 * 1024 * 1024) {
        fclose(f);
        return NULL;
    }
    char *buf = malloc((size_t)sz + 1);
    if (!buf) {
        fclose(f);
        return NULL;
    }
    size_t n = fread(buf, 1, (size_t)sz, f);
    fclose(f);
    buf[n] = '\0';
    cJSON *root = cJSON_Parse(buf);
    free(buf);
    return root;
}

int cfg_load(const char *default_path, const char *cur_path)
{
    /* NULL 路径 = 不读对应文件(纯内置默认;测试与最小装配用) */
    if (!default_path || !cur_path) {
        pthread_mutex_lock(&s_mu);
        cJSON_Delete(s_def_root);
        s_def_root = cJSON_CreateObject();
        cJSON_Delete(s_cur_root);
        s_cur_root = cJSON_CreateObject();
        s_cur_path[0] = '\0';
        if (!s_def_root || !s_cur_root) {
            pthread_mutex_unlock(&s_mu);
            return DG_ERR_NO_MEMORY;
        }
        snapshot_rebuild();
        pthread_mutex_unlock(&s_mu);
        return DG_OK;
    }

    pthread_mutex_lock(&s_mu);
    snprintf(s_cur_path, sizeof(s_cur_path), "%s", cur_path);

    /* 1. 出厂模板(缺失/坏 → 内置默认,WARN 不拒启) */
    cJSON_Delete(s_def_root);
    s_def_root = parse_file(default_path);
    if (!s_def_root) {
        DG_LOGW(TAG, "出厂模板 %s 缺失或损坏,全部使用内置默认", default_path);
        s_def_root = cJSON_CreateObject();
        if (!s_def_root) {
            pthread_mutex_unlock(&s_mu);
            return DG_ERR_NO_MEMORY;
        }
    }

    /* 2. 现用配置:不存在 → 首启迁移(DB 业务键一次性导出,此后只写本文件) */
    cJSON_Delete(s_cur_root);
    s_cur_root = parse_file(cur_path);
    int load_rc = DG_OK;
    if (!s_cur_root) {
        FILE *probe = fopen(cur_path, "rb");
        if (probe) {                        /* 文件在但解析失败:视为空并 WARN */
            fclose(probe);
            DG_LOGW(TAG, "现用配置 %s 解析失败,按空处理(下次改动覆盖)", cur_path);
            /* 解析失败绝不置 s_dirty:脏标记会让空配置先一步落盘,
             * 用户还没动过就被整份清掉(B2-1) */
        } else {
            char dir[256];
            snprintf(dir, sizeof(dir), "%s", cur_path);
            if (mkdirs_parents(dir) != DG_OK)
                DG_LOGW(TAG, "配置目录创建失败:%s", dir);
            s_cur_root = cJSON_CreateObject();
            if (s_cur_root) {
                int n = migrate_from_db();
                if (n < 0) {
                    cJSON_Delete(s_cur_root);
                    s_cur_root = cJSON_CreateObject();
                    load_rc = DG_ERR_NO_MEMORY;
                } else if (n > 0) {
                    DG_LOGI(TAG, "首启迁移:DB device_config → %s(%d 项,此后 DB 冻结)",
                            cur_path, n);
                }
                s_dirty = true;
                if (flush_locked() != DG_OK && load_rc == DG_OK)
                    load_rc = DG_ERR_IO;    /* 内存值可用,仅落盘失败 */
            }
        }
        if (!s_cur_root) {
            s_cur_root = cJSON_CreateObject();
            if (!s_cur_root) {
                pthread_mutex_unlock(&s_mu);
                return DG_ERR_NO_MEMORY;
            }
        }
    }

    /* 3. 快照:内置默认 → 模板 → 现用 */
    snapshot_rebuild();
    s_dirty = false;                        /* 迁移分支内已自行落盘 */
    pthread_mutex_unlock(&s_mu);

    const dg_cfg_t *c = cfg_get();
    DG_LOGI(TAG, "配置就绪: door=%dms standby=%ds face_dup=%.2f face_match=%.2f "
                 "web=%d lang=%s(反欺骗恒启用)",
            c->door_open_ms, c->standby_timeout_s, c->face_dup_threshold,
            c->face_match_threshold, c->web_port, c->language);
    return load_rc;
}

const dg_cfg_t *cfg_get(void)
{
    return &s_buf[s_idx];
}

/* ---- set / reset:改 cur 树 → 刷快照 → 防抖落盘 ---- */

static int language_valid(const char *v)
{
    return !strcmp(v, "zh-CN") || !strcmp(v, "en-US");
}

int cfg_set_int(const char *key, int value)
{
    const cfg_meta_t *m = meta_find(key);
    if (!m || m->kind != CK_INT)
        return DG_ERR_PARAM;
    if (value < (int)m->lo || value > (int)m->hi) {
        DG_LOGW(TAG, "cfg_set %s=%d 越界[%d,%d],拒绝", key, value,
                (int)m->lo, (int)m->hi);
        return DG_ERR_PARAM;
    }

    pthread_mutex_lock(&s_mu);
    bool ok = json_set_num(s_cur_root, m->json_path, value);
    if (ok) {
        s_dirty = true;
        snapshot_rebuild();
    }
    pthread_mutex_unlock(&s_mu);
    if (!ok)
        return DG_ERR_NO_MEMORY;
    flush_schedule();
    return DG_OK;
}
int cfg_set_dbl(const char *key, double value)
{
    const cfg_meta_t *m = meta_find(key);
    if (!m || m->kind != CK_DBL)
        return DG_ERR_PARAM;
    if (value < m->lo || value > m->hi) {
        DG_LOGW(TAG, "cfg_set %s=%.3f 越界[%.2f,%.2f],拒绝", key, value,
                m->lo, m->hi);
        return DG_ERR_PARAM;
    }

    pthread_mutex_lock(&s_mu);
    bool ok = json_set_num(s_cur_root, m->json_path, value);
    if (ok) {
        s_dirty = true;
        snapshot_rebuild();
    }
    pthread_mutex_unlock(&s_mu);
    if (!ok)
        return DG_ERR_NO_MEMORY;
    flush_schedule();
    return DG_OK;
}

int cfg_set_str(const char *key, const char *value)
{
    const cfg_meta_t *m = meta_find(key);
    if (!m || m->kind != CK_STR || !value)
        return DG_ERR_PARAM;
    if (!language_valid(value) && !strcmp(key, "language"))
        return DG_ERR_PARAM;                /* 语言是枚举,其余字符串只查长度 */
    if (strlen(value) > (size_t)m->hi)
        return DG_ERR_PARAM;

    pthread_mutex_lock(&s_mu);
    bool ok = json_set_str(s_cur_root, m->json_path, value);
    if (ok) {
        s_dirty = true;
        snapshot_rebuild();
    }
    pthread_mutex_unlock(&s_mu);
    if (!ok)
        return DG_ERR_NO_MEMORY;
    flush_schedule();
    return DG_OK;
}

int cfg_reset_key(const char *key)
{
    const cfg_meta_t *m = meta_find(key);
    if (!m)
        return DG_ERR_PARAM;

    pthread_mutex_lock(&s_mu);
    (void)json_del(s_cur_root, m->json_path);
    s_dirty = true;
    snapshot_rebuild();
    pthread_mutex_unlock(&s_mu);
    flush_schedule();
    return DG_OK;
}

int cfg_reset_all(void)
{
    pthread_mutex_lock(&s_mu);
    cJSON_Delete(s_cur_root);
    s_cur_root = cJSON_CreateObject();
    if (!s_cur_root) {
        pthread_mutex_unlock(&s_mu);
        return DG_ERR_NO_MEMORY;
    }
    s_dirty = true;
    snapshot_rebuild();
    pthread_mutex_unlock(&s_mu);
    return cfg_flush();                     /* 恢复出厂是低频重操作,同步落盘 */
}
