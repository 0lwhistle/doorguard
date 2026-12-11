/*
 * stream_core.h — 统一推流层核心(2026-12-12,RTSP 翻案重启 P1)
 *
 * 职责:worker 线程生命周期、订阅记账(聚合+分 sink)、时钟(活跃 sink 帧率
 * 最大值,订阅增减重估;决议 D1:WS=10fps/RTSP=20fps 共用一个线程,不做
 * 每 sink 独立线程)、相机取帧声明(claim;S1 硬约束:全仓唯一
 * camera_stream_preview_set 调用方)。帧派发给 enabled 且有订阅的 sink。
 * 「平时不跑」拍板(2026-10-14)延续:聚合订阅归零线程睡条件变量,零唤醒、
 * 零相机开销。传输/编码细节归 sink(core 不碰连接、不碰 JPEG)。
 */
#ifndef DG_STREAM_CORE_H
#define DG_STREAM_CORE_H

#include "stream_sink.h"

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/** sink 槽位(ws 常驻;rtsp 由 P2 挂入;测试用自定义槽) */
#define DG_STREAM_SINK_WS   0
#define DG_STREAM_SINK_RTSP 1
#define DG_STREAM_SINK_MAX  4

/**
 * 起推流服务(幂等)。逐个调 sink->start:DG_ERR_UNSUPPORTED=按配置屏蔽
 * (非致命,标记停用);其余非 DG_OK 致命(回滚已起 sink 并原样返回)。
 * 全部 sink 被屏蔽时空转成功(订阅请求按 DG_ERR_UNSUPPORTED 拒)。
 * @return DG_OK / DG_ERR_NO_MEMORY / DG_ERR_INTERNAL
 */
int stream_core_start(const dg_stream_sink_t *const *sinks, int n);

/** 停服务(join+逐 sink stop);幂等 */
void stream_core_stop(void);

/** sink idx 可用(服务在跑 && 该 sink 未被配置屏蔽);idx 越界返回 false */
bool stream_core_available(int idx);

/**
 * sink idx 订阅计数 +1(线程安全)。0→1 唤醒 worker 并重估时钟。
 * @return DG_OK / DG_ERR_UNSUPPORTED(服务未起或该 sink 被屏蔽)/ DG_ERR_BUSY
 */
int stream_core_viewer_add(int idx);

/** sink idx 订阅计数 -1:断连/退订必须配对调用(聚合归零即停车) */
void stream_core_viewer_remove(int idx);

/** 聚合订阅 >0(worker 在取帧派发);日志/诊断/发送侧短路用 */
bool stream_core_active(void);

#ifdef __cplusplus
}
#endif

#endif /* DG_STREAM_CORE_H */
