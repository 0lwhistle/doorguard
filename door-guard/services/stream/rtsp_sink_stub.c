/*
 * rtsp_sink_stub.c — RTSP sink 宿主替身(PC/sim/tests 构建无 gst 开发面)
 *
 * 行为契约与真实现一致:start 一律 DG_ERR_UNSUPPORTED(能力不可用),core
 * 标记停用,聚合记账只看 ws。宿主测试(test_stream)因此与板上「rtsp 被
 * 配置屏蔽」的路径完全同构。
 */
#include "rtsp_sink.h"

#include "err.h"

#include <stddef.h>

static int stub_start(void *ud)
{
    (void)ud;
    return DG_ERR_UNSUPPORTED;
}

static void stub_stop(void *ud)
{
    (void)ud;
}

static void stub_on_frame(const camera_frame_t *f, void *ud)
{
    (void)f;
    (void)ud;
}

dg_stream_sink_t rtsp_sink = {
    .name = "rtsp",
    .fps = 20,               /* 拍板:20fps@720p */
    .max_viewers = 2,        /* 拍板:客户端上限 2 */
    .start = stub_start,
    .stop = stub_stop,
    .on_frame = stub_on_frame,
    .ud = NULL,
};
