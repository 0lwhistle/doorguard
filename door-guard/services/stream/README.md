# stream 统一推流层(2026-12-11 RTSP 翻案重启)

> 翻案依据:2026-12-11 拍板(推翻 arch-v2 §10-3「RTSP 暂缓」——前提消失:固件线
> 519140633+ffeabf425 下版固件原生带 rtspserver)。行为口径权威源=spec-network
> 「监控视频实时推流」条;本 README 讲构成与接线。

## 构成

```
services/stream/
├── stream_sink.h    sink 接口(start/stop/on_frame;S1 硬约束:camera_stream_
│                    preview_set 全仓只许 core 调用,sink 不碰相机开关)
├── stream_core.c/h  线程/时钟/订阅记账/相机取帧声明(claim)。时钟=D1 决议
│                    (活跃 sink 帧率最大值:WS-only 10fps,RTSP 在看 20fps,
│                    订阅增减重估;聚合归零 park 无人零开销)
├── ws_jpeg_sink.c/h ws sink:降采样→dg_jpeg→发布双缓冲,web_server loop
│                    定时器拉取发送(老契约不变);配置 web.video_*
└── rtsp_sink.c/h    (P2 落位,暂缺)
```

## 对外接线

- web 门面 `services/web/web_stream.c`:API 逐项保持 2026-10-14 版(返回码/
  上限 4/快照拉取契约不变),web_server.c 零改动
- 测试 `tests/test_stream.c`:门面全链 + core 直测(fake sink 聚合记账/BUSY)

## P2 计划要点(拍板决议见计划 v2)

- dlopen 边界:libgstrtspserver 缺席→rtsp 能力降级无效+WARN,应用照常加载
- 相机模块 s_dbuf_requested 锁存→计数式(订阅归零旋转即停)
- dmabuf 帧必须 mmap→立即 memcpy→编码私有副本(禁零拷贝 wrap mmap 指针)
- 鉴权 fail-closed(口令未配=拒绝起听)、客户端上限 2、默认关
- 20fps@720p,分辨率跟随预览源不降档
