/*
 * web_stream.h — web 监控推流对外 API(2026-10-14 定版;2026-12-12 起为
 * 统一推流层门面,语义逐项不变)
 *
 * 实现:线程/时钟/订阅记账/相机取帧声明在 services/stream/stream_core,
 * JPEG 编码发布在 stream/ws_jpeg_sink,本文件只剩 API 适配(spec-network
 * 「监控视频实时推流」条是行为口径的权威源)。web_server 是唯一发送方
 * (loop 定时器按 seq 变化拉快照),本模块绝不碰连接。订阅驱动、无人停拍
 * 的「平时不跑」拍板不变;断连/判死的退订路径见 web_server 在线检测。
 *
 * 用户拍板(2026-10-14,沿用):总开关 web.video_enabled 默认开;帧率固定
 * 10fps 不做档位;设备端不做"远程预览中"提示。
 */
#ifndef DG_WEB_STREAM_H
#define DG_WEB_STREAM_H

#include "stream/ws_jpeg_sink.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** 发布缓冲容量(640 长边 q95 最坏情况的余量;发送侧按此分配拷贝缓冲)。
 * 兼容别名——容量真身在 stream/ws_jpeg_sink.h(DG_WS_JPEG_CAP) */
#define DG_WEB_STREAM_JPEG_CAP DG_WS_JPEG_CAP

/** 起推流服务(幂等)。配置 web.video_enabled=0 时空转启动,订阅请求被拒 */
int web_stream_start(void);

/** 停推流服务(join);幂等 */
void web_stream_stop(void);

/** ws sink 可用(配置开 && 服务在跑);false 时 video_on 应显式拒绝 */
bool web_stream_available(void);

/**
 * 订阅计数 +1(loop 线程或任意线程调用;线程安全)。
 * 0→1 时打开相机取帧开关;计数上限 4(web 单会话策略下实际 ≤1)。
 * @return DG_OK / DG_ERR_UNSUPPORTED(配置关闭或服务未起)/ DG_ERR_BUSY
 */
int web_stream_viewer_add(void);

/** 订阅计数 -1:连接断开/video_off 时必须配对调用(归零即停编码) */
void web_stream_viewer_remove(void);

/** 推流在跑(聚合订阅 >0;日志/诊断/发送侧短路用) */
bool web_stream_active(void);

/**
 * 取最新已编码 JPEG(loop 线程的周期定时器调用;测试直调)。
 * @param seq 出参,帧序号(自增,未变=无新帧);可空
 * @return true=拷出有效帧 / false=尚无帧
 */
bool web_stream_snapshot(uint8_t *dst, size_t cap, size_t *len, uint32_t *seq);

#ifdef __cplusplus
}
#endif

#endif /* DG_WEB_STREAM_H */
