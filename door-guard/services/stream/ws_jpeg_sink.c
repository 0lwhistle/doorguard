/*
 * ws_jpeg_sink.c — web 监控 JPEG 快照 sink 实现(2026-12-12,自 web_stream.c
 * 平移;线程/节拍/取帧声明/订阅记账已上收 stream_core)
 *
 * 链路:core worker 派发 camera_latest() 帧(4B/像素,内存字节序 BGRA8888
 * ——板上=720×1280 竖屏,板侧转换经 core 的 claim 打开;sim 恒出帧)
 * → 等比降采样 + XRGB→RGB888 → dg_jpeg 编码 → 发布缓冲。
 * 重复帧跳过是 sink 私有职责(seq 去重);发布缓冲读写一把锁,拷贝都在锁内
 * 完成(40KB 级 memcpy,微秒级占用)。相机三缓冲的读窗口是 3 个帧周期
 * (~100ms@30fps),降采样直读只要 1~3ms,余量充足,无需重验 seq。
 */
#include "ws_jpeg_sink.h"

#include "cfg.h"
#include "dg_jpeg.h"
#include "dg_log.h"
#include "err.h"

#include <pthread.h>
#include <stdlib.h>
#include <string.h>

static const char *TAG = "[STREAM]";

#define WS_FPS        10          /* 用户拍板:固定 10fps,不做档位 */
#define WS_VIEWER_MAX 4

static int s_max_side = 640;
static int s_quality = 70;

/* 发布缓冲(锁内读写);编码暂存只由 core worker 线程触碰,无锁 */
static pthread_mutex_t s_pub_mtx = PTHREAD_MUTEX_INITIALIZER;
static uint8_t s_pub[DG_WS_JPEG_CAP];
static size_t s_pub_len = 0;
static uint32_t s_pub_seq = 0;        /* 已发布帧序号(消费者据此判断新帧) */
static uint8_t *s_rgb;                /* 降采样后 RGB888(start 按 max_side 分配) */
static uint8_t *s_enc;                /* JPEG 编码暂存 */
static uint32_t s_last_src_seq;       /* 上次编码过的相机帧 seq(重复帧跳过) */

/* 等比降采样 + XRGB8888→RGB888。目标长边 = min(源长边, s_max_side);
 * 用整数盒滤波(源盒平均),缩放比任意时抗混叠,整倍率时退化为直采 */
static void convert_frame(const uint8_t *xrgb, int sw, int sh,
                          int *dw, int *dh)
{
    int long_side = sw > sh ? sw : sh;
    int target = long_side > s_max_side ? s_max_side : long_side;
    int w = (int)((int64_t)sw * target / long_side);
    int h = (int)((int64_t)sh * target / long_side);
    if (w < 1)
        w = 1;
    if (h < 1)
        h = 1;
    *dw = w;
    *dh = h;

    for (int y = 0; y < h; y++) {
        int sy0 = (int)((int64_t)y * sh / h);
        int sy1 = (int)((int64_t)(y + 1) * sh / h);
        if (sy1 <= sy0)
            sy1 = sy0 + 1;
        uint8_t *out = s_rgb + (size_t)y * w * 3;
        for (int x = 0; x < w; x++) {
            int sx0 = (int)((int64_t)x * sw / w);
            int sx1 = (int)((int64_t)(x + 1) * sw / w);
            if (sx1 <= sx0)
                sx1 = sx0 + 1;
            unsigned r = 0, g = 0, b = 0;
            int n = 0;
            for (int sy = sy0; sy < sy1; sy++) {
                const uint8_t *p = xrgb + ((size_t)sy * sw + sx0) * 4;
                for (int sx = sx0; sx < sx1; sx++, p += 4) {
                    /* 帧内存字节序 = BGRA8888(见 camera.h camera_frame_t;
                     * 板上 RGA 用 RK_FORMAT_BGRA_8888 写出,与 LVGL 32 位
                     * 直通一致)。首版按 XRGB 读反,整画面紫屏(2026-10-14) */
                    b += p[0];
                    g += p[1];
                    r += p[2];
                    n++;
                }
            }
            out[x * 3 + 0] = (uint8_t)(r / n);
            out[x * 3 + 1] = (uint8_t)(g / n);
            out[x * 3 + 2] = (uint8_t)(b / n);
        }
    }
}

/* 单拍工作:降采样→编码→发布(重复帧/未就绪帧直接返回,零成本) */
static void ws_on_frame(const camera_frame_t *f, void *ud)
{
    (void)ud;
    /* pixels 与宽高都要判,下游 dg_jpeg_encode_rgb 不防 0 尺寸(B5-2);
     * seq==0 是相机「尚无有效帧」哨兵 */
    if (!f->pixels || f->w == 0 || f->h == 0 || f->seq == 0 ||
        f->seq == s_last_src_seq)
        return;
    s_last_src_seq = f->seq;

    int dw, dh;
    convert_frame(f->pixels, f->w, f->h, &dw, &dh);
    size_t len = 0;
    if (dg_jpeg_encode_rgb(s_rgb, dw, dh, s_quality,
                           s_enc, DG_WS_JPEG_CAP, &len) != DG_OK) {
        DG_LOGW(TAG, "JPEG 编码失败(%dx%d)", dw, dh);
        return;
    }

    pthread_mutex_lock(&s_pub_mtx);
    memcpy(s_pub, s_enc, len);
    s_pub_len = len;
    s_pub_seq++;
    pthread_mutex_unlock(&s_pub_mtx);
    /* 发送侧(web_server 的 loop 定时器)按 s_pub_seq 变化自行拉取,
     * 这里不投递——worker 与 netcore 无反向依赖 */
}

static int ws_start(void *ud)
{
    (void)ud;
    const dg_cfg_t *cfg = cfg_get();
    if (!cfg || !cfg->video_enabled) {
        DG_LOGI(TAG, "监控推流已按配置屏蔽(web.video_enabled=0)");
        return DG_ERR_UNSUPPORTED;       /* 非致命:core 标记停用继续 */
    }
    s_max_side = cfg->video_max_side;
    s_quality = cfg->video_quality;
    s_rgb = malloc((size_t)s_max_side * s_max_side * 3);
    s_enc = malloc(DG_WS_JPEG_CAP);
    if (!s_rgb || !s_enc) {
        free(s_rgb);
        free(s_enc);
        s_rgb = s_enc = NULL;
        DG_LOGE(TAG, "编码缓冲分配失败,WS sink 不可用");
        return DG_ERR_NO_MEMORY;
    }
    s_pub_len = 0;
    s_pub_seq = 0;
    s_last_src_seq = 0;
    DG_LOGI(TAG, "WS 快照 sink 就绪(时钟 %dfps,配置长边<=%d 质量 %d)",
            WS_FPS, s_max_side, s_quality);
    return DG_OK;
}

static void ws_stop(void *ud)
{
    (void)ud;
    free(s_rgb);
    free(s_enc);
    s_rgb = s_enc = NULL;
    DG_LOGI(TAG, "WS 快照 sink 已停");
}

dg_stream_sink_t ws_jpeg_sink = {
    .name = "ws",
    .fps = WS_FPS,
    .max_viewers = WS_VIEWER_MAX,
    .start = ws_start,
    .stop = ws_stop,
    .on_frame = ws_on_frame,
    .ud = NULL,
};

bool ws_jpeg_snapshot(uint8_t *dst, size_t cap, size_t *len, uint32_t *seq)
{
    pthread_mutex_lock(&s_pub_mtx);
    if (s_pub_len == 0 || s_pub_len > cap) {
        pthread_mutex_unlock(&s_pub_mtx);
        return false;
    }
    memcpy(dst, s_pub, s_pub_len);
    if (len)
        *len = s_pub_len;
    if (seq)
        *seq = s_pub_seq;
    pthread_mutex_unlock(&s_pub_mtx);
    return true;
}
