/*
 * stream_sink.h — 统一推流层 sink 接口(2026-12-12,RTSP 翻案重启 P1)
 *
 * 推流层分两半:stream_core 拥有线程/时钟/相机取帧声明(claim),sink 只管
 * 「帧到手后干什么」(JPEG 编码发布 / H264 推 RTSP)。sink 不碰相机开关——
 * 硬约束(S1,12-11 复审):camera_stream_preview_set 全仓只许 stream_core
 * 一个调用方(它是单比特按位或,两个调用方互相顶掉)。
 */
#ifndef DG_STREAM_SINK_H
#define DG_STREAM_SINK_H

#include "camera.h"

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct dg_stream_sink {
    const char *name;      /**< 诊断/日志用(如 "ws"/"rtsp") */
    int fps;               /**< 订阅期间期望帧率;core 取活跃 sink 的最大值 */
    int max_viewers;       /**< 本 sink 订阅计数上限,满则 DG_ERR_BUSY */
    /**
     * 起用 sink:分配私有资源、读自己的配置。返回 DG_ERR_UNSUPPORTED 表示
     * 「按配置屏蔽」(非致命,core 标记停用继续);其余非 DG_OK 视为致命。
     * worker 线程启动前由 core 逐个调用
     */
    int (*start)(void *ud);
    /** 停用 sink:释放私有资源(core 已 join worker) */
    void (*stop)(void *ud);
    /**
     * 帧派发(worker 线程;仅 enabled 且有订阅时调用)。f 指向相机三缓冲
     * 只读窗口, sink 不留指针——要保留自行拷贝(camera.h 同款契约)
     */
    void (*on_frame)(const camera_frame_t *f, void *ud);
    /**
     * 本 sink 订阅跨零回调(可 NULL):0→>0 时 total>0,归零时 total=0。
     * core 锁外调用(可能来自 gst/业务线程);rtsp sink 据此配对
     * camera_dmabuf_request(S3 计数),ws sink 用不到
     */
    void (*on_viewers)(int total, void *ud);
    void *ud;
} dg_stream_sink_t;

#ifdef __cplusplus
}
#endif

#endif /* DG_STREAM_SINK_H */
