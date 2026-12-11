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

## P2 落地要点(12-12,拍板决议全并入)

- **帧源**:camera_latest_dmabuf → mmap→memcpy 进 3 槽帧环(S2 硬规则;E1 实测
  无需 DMA_BUF_IOCTL_SYNC,拷贝 0.9ms/帧)→ wrapped_full 投 appsrc;
  mpph264enc 吃系统内存 NV12(板上试管实测)
- **鉴权**:digest(admin/口令)fail-closed——口令未配=拒绝起听;supported
  methods 钉死 DIGEST(S3 拍板,LAN 嗅探不得口令);权限走 role+permissions
  点号模型(1.22 check_factory 要求,连字符布尔 token 实测 401)
- **安全残余(12-12 审查 S1 记档)**:RTSP 面无按 IP 限速/锁定/失败审计——
  rtspserver 不暴露该钩子,与 web 面 5 次/60s 先例不对齐是有意取舍(LAN 威胁
  模型+fail-closed 口令兜底;默认开=12-12 拍板,性能实测 +16% 单核);
  **部署指引:口令用 ≥12 字符随机串**。哑连接软顶 8 只防 fd 耗尽,不承诺抗
  LAN DoS
- **加载边界(M2)**:libgstrtspserver dlsym 18 符号,库缺席→UNSUPPORTED 降级,
  应用照常加载;核心 gst+gstapp 直链(v4 rootfs 现役)
- **S3 计数**:camera 锁存改 atomic 计数,latest_dmabuf 变纯读取;dg_preview
  三处配对声明;rtsp sink 经 on_viewers 跨零回调配对 request——订阅归零旋转即停
- **观看名额 2**:会话池 max-sessions 强制(M2 拍板:哑连接不占名额);
  另有裸连接软顶 8(accept 级,防 fd 耗尽)
- 20fps@720p,幅面由 DG_CAM_ROT 推,码率键 rtsp.bitrate_kbps
