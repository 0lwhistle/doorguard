/*
 * ws_jpeg_sink.h — web 监控 JPEG 快照 sink(2026-12-12)
 *
 * stream_core 派发帧 → 降采样 → dg_jpeg 编码 → 发布双缓冲;web_server 的
 * loop 定时器经 ws_jpeg_snapshot() 拉取发送(连接只在 loop 线程被碰的老契约
 * 不变)。帧率/订阅上限等拍板口径见 stream_core.h 与本 sink 内注释。
 */
#ifndef DG_WS_JPEG_SINK_H
#define DG_WS_JPEG_SINK_H

#include "stream_sink.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** 发布缓冲容量(640 长边 q95 最坏情况的余量;发送侧按此分配拷贝缓冲) */
#define DG_WS_JPEG_CAP (128 * 1024)

/** ws sink 注册实体(stream_core_start 的 sinks[] 成员;字段只读) */
extern dg_stream_sink_t ws_jpeg_sink;

/**
 * 取最新已编码 JPEG(loop 线程的周期定时器调用;测试直调)。
 * @param seq 出参,帧序号(自增,未变=无新帧);可空
 * @return true=拷出有效帧 / false=尚无帧
 */
bool ws_jpeg_snapshot(uint8_t *dst, size_t cap, size_t *len, uint32_t *seq);

#ifdef __cplusplus
}
#endif

#endif /* DG_WS_JPEG_SINK_H */
