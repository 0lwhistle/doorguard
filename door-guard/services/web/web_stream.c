/*
 * web_stream.c — web 监控推流对外门面(2026-12-12 起)
 *
 * P1 重构(统一推流层)后职责只剩「web 侧 API → stream_core 适配」:线程/
 * 时钟/订阅记账/相机取帧声明在 services/stream/stream_core,编码与发布缓冲
 * 在 stream/ws_jpeg_sink。对外 API(web_server 调用面)与 2026-10-14 版语义
 * 逐项保持:返回码、订阅上限、快照拉取契约都不变。本门面的 API 语义只对应
 * DG_STREAM_SINK_WS 槽位;rtsp sink(2026-12-11 翻案重启)同册注册,起停
 * 生命周期随本门面统一进出 stream_core,但其订阅/快照另有通道不经此处。
 */
#include "web_stream.h"

#include "stream/rtsp_sink.h"
#include "stream/stream_core.h"
#include "stream/ws_jpeg_sink.h"

static const dg_stream_sink_t *const s_sinks[] = { &ws_jpeg_sink, &rtsp_sink };

int web_stream_start(void)
{
    return stream_core_start(s_sinks,
                             (int)(sizeof(s_sinks) / sizeof(s_sinks[0])));
}

void web_stream_stop(void)
{
    stream_core_stop();
}

bool web_stream_available(void)
{
    return stream_core_available(DG_STREAM_SINK_WS);
}

int web_stream_viewer_add(void)
{
    return stream_core_viewer_add(DG_STREAM_SINK_WS);
}

void web_stream_viewer_remove(void)
{
    stream_core_viewer_remove(DG_STREAM_SINK_WS);
}

bool web_stream_active(void)
{
    return stream_core_active();
}

bool web_stream_snapshot(uint8_t *dst, size_t cap, size_t *len, uint32_t *seq)
{
    return ws_jpeg_snapshot(dst, cap, len, seq);
}
