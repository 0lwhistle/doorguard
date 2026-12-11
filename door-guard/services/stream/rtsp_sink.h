/*
 * rtsp_sink.h — RTSP H264 sink(2026-12-11 翻案重启 P2)
 *
 * 目标:网络推流给外部播放器/NVR(rtsp://板:8554/door),20fps@720p(拍板)。
 * 加载兼容(M2 拍板):libgstrtspserver 走 dlopen 探测,缺席→本 sink 降级
 * 无效(DG_ERR_UNSUPPORTED)+WARN,应用照常加载(rockiva 先例同款)。
 * PC/tests 构建无 gst 开发面,由 rtsp_sink_stub.c 顶替(CMake 按模式选)。
 * 安全基线(拍板):rtsp.enabled 默认 0;鉴权 fail-closed(口令未配=拒绝
 * 起听);客户端上限 2。
 */
#ifndef DG_RTSP_SINK_H
#define DG_RTSP_SINK_H

#include "stream_sink.h"

#ifdef __cplusplus
extern "C" {
#endif

/** rtsp sink 注册实体(stream_core_start 的 sinks[] 成员;字段只读) */
extern dg_stream_sink_t rtsp_sink;

#ifdef __cplusplus
}
#endif

#endif /* DG_RTSP_SINK_H */
