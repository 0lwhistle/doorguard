# RK3576 K7 人脸识别门禁系统 — 项目方案与执行手册

> 更新:2026-11-18(文档权威层落地后口径勘误)。本文档=**方案与里程碑总览,不再是唯一事实来源**——事实权威源分工见 `.agents/skills/door-guard-dev/references/AUTHORITY.md` 路由表(接口/配置键=代码;业务语义=references/spec-*.md;操作流程=docs/DEV_HANDBOOK;历史决策=DEVLOG+git log)。
> 每次会话开工先恢复时间线(本地层 `docs/DEVLOG.md` 顶部 `head -n 30`;公开仓无此文件),再读本文档恢复方案上下文;完成阶段后更新"进度快照"。

---
## 一、项目快照(每次开工先看这里)

> 2026-12-11 瘦身:本节原为 14.4KB 历史叙事(⑤a-⑤h/⑦⑧⑨),整体移 [docs/PROJECT_PLAN-history.md](PROJECT_PLAN-history.md);现值以 AUTHORITY 路由表指向的权威源与 DEVLOG 各条为准,本节只留现状。

| 项 | 现状(2026-12-12 复核) |
|---|---|
| 固件 | 自建 buildroot **v4-wifi**(Seekwave SKW6621S;细节权威=DEV_HANDBOOK §3;固件构建线=k7-kernel-dev 技能,homeserver SDK k7-custom 分支) |
| 网络 | wlan0 静态 **192.168.2.50**(dhcpcd 主模式栈;S60 net_govern 已判代兼容 commit 335f721);doorguard.local 已失效;web 端口 **80** |
| 应用 | door-guard **v1.0.1-152-g4a5c1a6-dirty**(md5 41a81591)运行于槽 B;四模型 rknn 视觉链就绪;预览 28-30fps |
| UI | **Precision Blue 重绘**(2026-12-12):Web 8 页 + 设备主页/菜单/设备管理/用户列表;设备 10 行×96、用户 6 条/页、Lucide 图标字体;板端目视验收进行中 |
| 数据 | **空库 0 用户 + web 默认 admin**(12-11 v4 重刷后,用户拍板「配置我到时候再做」;模组 3 条旧指纹已按 0/N 口径去孤儿清空) |
| OTA | 公网雨云主用+内网备用双通道(权威=DEV_HANDBOOK §7.4/§7.5);TLS 待办 |
| 测试 | ctest 静态注册 56(以 AUTHORITY 注册表行与 `ctest -N` 实跑为准) |
| 开发门禁 | **2026-12-15**：WSL `dg-verify` 一键门禁（ctest 56 + doc-budget + doc-authority verify；`--full` 加 build/web）；目录/预算/记忆整理完成（外层地图见 `Desktop\doorguard\README.md`；技能细则见 `references/workflow-guide.md`） |
| 硬件 | IMX415 相机(driver bound)/AS608 桌面指纹模组/继电器 GPIO0_A0;IC 读卡已放弃(11-18 拍板) |
| 编译 | door-guard 应用=WSL `~/dg-toolchain`(dg-build);固件/内核/Qt=homeserver `/mnt/build/src/k7-official-sdk`(k7-custom 分支,权威=k7-kernel-dev 技能) |

**当前待办/风险**:①用户侧业务配置自理(账号/口令/质量阈值板上标定);②net_cfg 静态 IP 应用路径 v4 未验;③提示音 ALSA×pulseaudio 共存待走查;④TLS OTA;⑤RetinaFace 物体闪框未结案;⑥毕设材料线(11-18 已交付 thesis-pack);⑦UI 重绘板端目视验收 + `web_test.sh` 字节一致待跑；⑧工作流/目录优化改动待 git 提交（dg-verify / workflow-guide / 文档/脚本改动，见 `git status`）。

## 二、产品定义

- 人脸识别门禁:刷脸(1:N)+ 活体检测(单目 RGB,反欺骗模型;2026-10-25 拍板,原动作指令式弃用)→ 开锁
- 5 寸触摸屏显示:摄像头实时预览 + 识别结果 + 动作引导动画/文字
- 模块化:指纹模块(UART)**已接入**(services/verify/fingerprint,2026-10-01 板上全链跑通);IC 读卡器**已落地暂挂起**(iccard.enabled=0,硬件待查);与流程详见 DEV_HANDBOOK §8 与各自 README
- 系统:**Buildroot 无桌面 Linux**(LVGL 直跑 DRM,无 X11/Wayland),开发期即产品形态

---

## 三、总体架构

### 3.1 软件分层(架构 v2,2026-09-20;细则见 docs/architecture-v2-proposal.md)

```
┌─────────────────────────────────────────────────────┐
│  UI 层:ui/(LVGL;bridge 事件桥 + presenters + pages)  │
│  只发/收事件,不做业务决策;验证流程=主页弹窗流          │
├─────────────────────────────────────────────────────┤
│  服务层 services/(注册进 registry,线程归属表见 v2 §3.3)│
│   capture   取流:rkaiq 3A + V4L2 → NV12 环形缓冲      │
│   vision    检测→质量闸门→识别→1:N 检索(后端可插拔)     │
│   (活体 = 反欺骗模型,在 vision 识别管线内逐帧出分)        │
│   verify    认证编排 + face/fingerprint/ic/password    │
│   access    门控决策、继电器、日志唯一出口               │
│   enroll    用户/特征录入(查重)                        │
│   config    配置服务(M2 落地 default/cur 双文件)        │
│   web/ota/mdns/ntp  网络服务族(基于 modules/net)       │
│   database/ui(M2 规划未落地:WAL 已有;单写者队列未实现) │
├─────────────────────────────────────────────────────┤
│  模块层 modules/(注册进 holder)                        │
│   camera  display  sqlite  net(net_info)             │
│   touch/as608 已接入,mfrc522 随硬件接入                │
├─────────────────────────────────────────────────────┤
│  驱动层 drv/(总线级薄封装,可替换,sim 同接口)            │
│   uart  gpio  npu(i2c/spi/pwm 随硬件接入)              │
├─────────────────────────────────────────────────────┤
│  组件层 components/:tasker event_bus holder logger     │
│         (registry 待 M2;机制层,pthread port)          │
│  契约层 proto/:events types valid err(唯一横切层)      │
├─────────────────────────────────────────────────────┤
│  平台层:官方 SDK(kernel-6.1 + rkaiq + rknpu2 + rga    │
│          + mpp + libmali + buildroot rootfs)           │
└─────────────────────────────────────────────────────┘
```

- 依赖白名单与跨服务调用规则(只读直调登记制)见 proposal §1;M2 待落地项:
  registry 装配、看门狗+降级矩阵、config 双文件、database 单写者队列+特征缓存。

### 3.2 数据流

```
IMX415 ─MIPI→ RKISP(rkaiq 3A)→ NV12 帧
   ├─① RGA 缩放 ─→ DRM video plane(屏幕预览,零拷贝)
   ├─② 检测:RGA letterbox 320×320 → RetinaFace@NPU(6.7ms)→ 解码/NMS → 脸框
   ├─②b 识别(每 300ms):NV12 原分辨率裁人脸 ROI → 5 点对齐 112×112 →
   │      (x-127.5)/127.5 → ArcFace@NPU(56ms)→ 512 维 → 余弦 1:1/1:N
   ├─③ 反欺骗模型 face_antispoof(MiniFASNet×2)在 vision 识别管线内逐帧出分,
   │      疑似假体 → FSM 多模态二次验证
   └─④ 远程预览已实装 = 统一推流层(services/stream)双 sink:WS 二进制 JPEG
          快照流(10fps,订阅驱动,网页端)+ RTSP H264(appsrc→mpph264enc→
          rtspserver :8554,20fps@720p,digest 鉴权 fail-closed,dlopen 缺库
          降级;默认开=2026-12-12 拍板,性能实测 +16% 单核;板上验收通过)
比对/活体结果 → access_service → GPIO 继电器开锁 + SQLite 日志
事件总线 → LVGL UI 刷新(预览叠加框、结果、动作提示)
```

### 3.3 关键设计原则

1. **认证编排(2026-11-18 勘误)**:旧 `auth_provider` 统一接口提案已废(未实施);现行=事件总线 + `services/access/auth_fsm` 注入式状态机,face/fingerprint/ic/password 各 provider 在 verify 服务内注册,access 只面向 FSM——后接新认证方式零改动。
2. **帧只拷一次**:ISP→RGA→NPU/RGA→DRM 全程零拷贝(drmPrime/dma-buf),CPU 不碰像素。
3. **UI 与视觉解耦**:UI 订阅事件总线,不直接调视觉模块;视觉不依赖 UI。
4. **模块独立成静态库**,main 只做装配,便于单元测试与替换。

### 3.4 应用代码目录(door-guard/,2026-09-20 v2 迁移后实况)

```
door-guard/
├── app/            main.c、装配(初始化后转看门狗:待 M2)
├── ui/             LVGL 界面(bridge/presenters/pages/widgets/navigator/lang/font)
├── services/       access alarm capture config enroll mdns mqtt ntp ota
│                   sysctl verify vision web(13 个;liveness 已删)
├── modules/        camera display sqlite net(net_info+netcore);touch/as608 已接,mfrc522 待接
├── drv/            uart gpio **npu**(rknn 薄封装 npu_model + RGA letterbox npu_pre)
├── components/     tasker event_bus holder logger timeutil registry(M2 已落;timeutil 2026-09-28 收编,共 6 组件)
├── proto/          events/types/valid/err(跨层契约,唯一横切层)
├── third_party/    lvgl9、lvgl_lib、mongoose 7.23、stb、cjson、
│                   Silent-Face-Anti-Spoofing、AS608 资料(清单以实际目录为准)
├── models/         视觉模型清单(README+sha256;**二进制不入库**,板上放
│                   /userdata/doorguard/models)
├── tools/          npu_probe(模型探针)、rknn_det_test / rknn_rec_test(离线对拍)
├── tests/          ctest 静态注册 **56**(36 dg_add_test+17 add_test+3 demo,
│                   宿主 gcc;以 `ctest -N` 实跑为准)
├── sim/            PC 模拟器素材
└── configs/        default.json 模板 + 设备 /userdata/doorguard/cur_config.json(现用)
```

---

## 四、各模块技术要点

### 4.1 显示(LVGL + DRM)

- **LVGL 9.x**,直接跑 DRM:首版用 CPU 渲染(720×1280 单 UI 层,CPU 足够),后期可切 GPU。
- **双平面显示**:`video plane`(NV12,放摄像头预览)+ `UI plane`(ARGB8888, LVGL,叠在上层)——预览零拷贝,UI 半透明叠加,这是门禁机的标准做法。
- 触摸:当前屏为 `fts_ts` 驱动(IC 随屏批次而异,早期 GT9xx 0x5D 表述已过时)→ `/dev/input/eventX` → LVGL evdev 输入,已接入。
- **屏幕使能(已完成)**:DTS 已 include 5 寸屏 dtsi,板上屏亮/触摸均在用——早期"当前未 include 任何屏,需加一行"为立项时快照,勿再操作。
- 应用为自研 `door-guard`(非 SDK 骨架 `app/lvgl_demo` 改造;LVGL9 直跑 DRM,已完成)。

### 4.2 摄像头(IMX415)

- 通路:IMX415 → CSI → RKISP;3A 用 `external/camera_engine_rkaiq`,IQ 文件在
  `external/camera_engine_rkaiq/rkaiq/iqfiles/`(imx415_*.xml,按板端 ISP 版本选子目录,烧录后实测确认)。
- **底座备选:RKADK**(`app/rkadk`,Rockchip 应用开发套件):已封装 VI(取流)/VO(显示)/VENC/播放器,
  自带 `rkadk_stream_test / rkadk_disp_test / rkadk_ui_test` 等 15 个 example 和中英文开发指南 PDF。
  **实际未采用**:capture/display 为自写 rkaiq+V4L2(`modules/camera`)与 LVGL9 内置 DRM 后端
  (`modules/display/display_drm_v9.c`);RKADK 未进应用,仅作 SDK 参考,不够用的层次再下沉到
  rockit MPI(`external/samples`,见 `sample_demo_vi_venc.c` 等)或裸 V4L2。
- 画质调优:`rkaiq_tool_server` + PC 端 IQ Tool 在线调曝光/色彩/降噪,导出 IQ xml 随固件发布。
- **远程预览(已实装)**:统一推流层 services/stream 双 sink——WS 二进制 JPEG 快照
  流(10fps 订阅驱动,web 门面 services/web/web_stream.c)+ RTSP H264(:8554,
  20fps@720p,basic 鉴权 fail-closed 默认关,dlopen 缺库降级;2026-12-11 拍板重启
  推翻 arch-v2 §10-3,12-12 板上验收)。上屏预览走 modules/camera→LVGL DRM(§4.1),
  远程预览与其共享 camera 取流源。

### 4.3 人脸识别:自组 rknn 方案(主线,2026-09-21 切换;ROCKIVA 备选)

**主线 —— rknn-toolkit2 + rknn_model_zoo 自组(RetinaFace + ArcFace),已上板跑通**

| 环节 | 模型 | 输入 | 板上实测 | 出处 |
|---|---|---|---|---|
| 检测 | `RetinaFace_rk3576_i8.rknn` | 320×320×3 **I8**(归一化烤进图,喂原始 U8) | **6.7 ms/帧** | zoo `examples/RetinaFace`,按 rk3576+i8 **重转** |
| 识别 | `w600k_r50.rknn`(ArcFace-R50) | 112×112×3 **F16**,须喂 `(x-127.5)/127.5` 的 **F32** | **56 ms** | InsightFace model zoo |
| 特征 | 512 维 float32 = **2048 B** | — | 余弦比对 | `DG_FEATURE_MAX` 已 512→2048(BLOB 免迁移) |

- **两个必须记住的实测结论**(否则会踩无报错的坑,详见 models/README §⑤ 与 DEVLOG):
  1. RetinaFace 原始 `RetinaFace.rknn` 是 **RK3588 模型**,本板驱动直接拒收,必须按 rk3576 重转;
  2. ArcFace **未烤归一化**——直接喂 uint8 会让所有 embedding 高度相似(cos(脸,纯色)≈0.79),
     识别永不命中且**无任何报错**;必须喂 F32 预归一化(实测 cos(同人,变暗)=0.98、cos(脸,纯色)=0.11)。
- **分层**:`drv/npu/`(rknn 薄封装 + RGA letterbox)、`services/vision/rknn_face.c`(解码/NMS/5 点对齐/余弦,
  纯 C 宿主可测)、`services/vision/vision_rknn.c`(契约装配与事件发布)。
- **换检测器/换模型**:解码规则随模型走,新增解码函数即可;RetinaFace 与 SCRFD 两套解码**均已实现**(`rknn_face.c`)。
- **阈值**(`face.match_threshold` 1:N/1:1、`face.face_dup_threshold` 查重,见 cfg.c 键表):余弦分度与 ROCKIVA 不同,
  查重默认 **0.50**(0.9→0.75→0.50 演进;0.50 是 0.42 之上的安全带),**仍须按板上 2s 节流日志“1:N 最高分”实测标定**(遗留)。

**备选 —— 官方 ROCKIVA(2026-09-17 原定方案,2026-09-21 搁置)**

- 采用 `external/iva` 的 ROCKIVA(检测+关键点+1:N 检索一体,模型自带),`librockiva` 预编译库 + `BR2_PACKAGE_IVA*` 已启用。
- **搁置原因**:本项目所用的 SDK 快照里 `models/rockiva_data_rk3576` **只有前级检测一个文件**
  (`object_detection_v3_cls8.data`),人脸件(`face_landmark5.data`/`face_quality_v2.data`/识别模型)
  仅在 rk3588/rv1126 目录存在;`iva.tar` 内亦无。**须走 Kickpi 厂商渠道补 rk3576 模型包**。
- `vision_rockiva.c` 保留可用(缺模型时自行返回失败降级,不阻塞其余业务);
  补到模型后按 `docs/tech/B7_FACE_HANDOFF.md` §2.4 拷贝即联调。
- 版本对齐:烧录后 `dmesg | grep rknpu` 查驱动版本(`npu_hal_version()` 亦打印 api/drv 版本)。

### 4.4 活体检测(单目 RGB,动作指令式)

> **⚠️ 2026-10-25 用户拍板修订:本节「动作指令式」方案弃用,勿再实施。**
> 活体以**检测模型**为准(face_antispoof/MiniFASNet,已集成:识别路径逐帧出分,
> 命中携带疑似假体标记 → FSM 发起二次验证;恒启用,模型加载失败自动放行)。
> 当日曾按本节实施动作活体(点头/摇头几何判定)并推板,已整体回退(revert
> bad656d)——回退原因:方案选型错误 + 真人首测动作收不了步。改动行为级方案
> 前先与用户确认。

- **状态机**:待机 → 检出人脸(稳定 N 帧)→ 下发随机动作序列(2~3 个,每个限时 1.5~2s)→ 逐项判定 → 全过则放行进入识别比对;任一超时/不符 → 失败重来。
- 动作集:点头 / 摇头 / 左转头 / 右转头 / 张嘴(+眨眼可选)。
- **判定器**:
  - 头部姿态:由 5 关键点几何估计 yaw/pitch(左右眼-鼻尖水平距比、鼻-眼垂直比),滑动窗口平滑;
    摇头=yaw 振荡过阈;左/右转=yaw 定向偏移;点头=pitch 先增后回。
  - 张嘴:需要嘴部 landmark(首版可用"框高变化+嘴部区域纹理变化"过渡,二期接 98 点 landmark rknn 模型)。
- **能力边界(明确写入产品需求)**:可防静态照片、基础屏幕重放(随机动作+限时);**不能**防高清屏定向重放、高仿真头模。若量产安全等级要求高,升级路径:IR 双目模组(rgb+ir 交叉活体),架构上活体=识别管线内反欺骗模型(face_antispoof),升级=换模型/加模组(2026-11-14 权威层销账:liveness_service 接口提法随 cf9ca5c 删除失效;本段能力边界仍为现行产品需求,其余小节为弃用存档)。
- 防体验作弊:动作顺序随机、限时、动作间强校验(未按指令做即失败)。

### 4.5 指纹模块(已接入,2026-10-01 板上全链跑通)

- 实装:AS608 光学模组(UART,3.3V TTL),识别在模组内完成不占 NPU;落位 `services/verify/fingerprint/`(协议契约 docs/tech/FINGERPRINT_PROTOCOL.md 与 AS608 笔记均在本地层 docs/tech/)。
- 板上数量一致性策略已固化(0/N 清模组、N/0 清板端、读失败绝不折算 0,`fp_sync.c` 纯判定+测试);克隆模组上传/下载为空实现,**回灌永久不可行**;WAK 只当唤醒用,「手指在不在」的事实源=GetImage 确认码(2026-10-15 定性)。

### 4.6 IC 读卡器(已落地,暂挂起待硬件)

- 实装:RC522(SPI,自写驱动),落位 `drv/iccard` + `services/verify/ic`;协议契约=docs/tech/ICCARD_PROTOCOL.md(本地层)。
- **挂起中(2026-10-14 起)**:`iccard.enabled=0` + S60 flag 门控;硬件待查=线缆边际接触(判据 tools/rc522_wr_test ≥45/50);恢复三步=配置置 true+touch flag+推板重启(见 DEV_HANDBOOK §8 与记忆)。

### 4.7 门控与存储

- 开锁:sysfs GPIO(`drv/gpio/gpio_hal`)+ `modules/relay` 包装(`relay_door_pulse`/`relay_reset`/`relay_level`,脉冲时长可配);门磁反馈输入可选。
- 记录:SQLite(`BR2_PACKAGE_SQLITE=y` 已启用)存开门日志/告警/特征库;校时=**应用内 SNTP**(rootfs 常驻 chrony 已停用;板 RTC 无电池,校时结论见 DEV_HANDBOOK §2)

### 4.8 网络与联网(门禁必需,已核实)

- **以太网**:RK3576 GMAC 内核原生支持;DHCP 由 dhcpcd(`network.config` 已启用)
- **WiFi**:wifibt 片段已启用,作备选链路
- **时间同步**:**应用内 SNTP**——门禁日志强依赖正确时间,rootfs 常驻 chrony 已停用(spec-network §3 拍板),部署时在配置指定 NTP 服务器
- **远程运维**:dropbear(SSH)+ SFTP(`network.config` 已启用)
- **管理面**:局域网 Web 管理接口**已上线**(2026-09-27:用户 CRUD/人脸/指纹/密码/IC 管理、日志查询、OTA 槽;规格见 references/spec-network.md);SSH+配置文件为运维通道

---

## 五、固件编译计划

> 2026-09 立项期 B1-B9 计划已整体执行完毕(仅 B7 被自组 rknn 取代),2026-12-11 瘦身轮移 docs/PROJECT_PLAN-history.md;现行编译入口=DEV_HANDBOOK §6 与 door-guard-dev 技能「环境速查」。
## 六、工程纪律(本机踩坑固化)

> 大文件双读/流式传输/内存排查细则的权威源=DEV_HANDBOOK §6-§7;本节为速览,冲突时以手册为准。

1. **大文件双读校验**:任何 >1GB 的产物(镜像/压缩包),`md5sum` 连读两次一致才算有效——本机 USB 时代曾 5 读 5 值,烧坏镜像排查代价极高。
2. **大文件传输用流式**(tar 管道/直接解压),不做"先拷包再解压"的中转。
3. **若再出现文件异常**:第一时间跑 `sudo memtester 4G 1` 排查内存(此疑点未最终排除),再查盘。
4. 编译并发 `make -j6`(内存 7.2G,防 OOM)。
5. SDK 改动(git 管理):rootfs 脚本、DTS 的修改都在 git 分支上做,可回退可 diff。
6. 烧录线/USB 口固定一套,烧录失败先查线再查板。

---

## 七、风险登记

| 风险 | 等级 | 对策 |
|---|---|---|
| Buildroot 缺包/配置遗漏导致迭代重编 | 中(已接受) | doorGuard defconfig 一次配全常用工具;缺啥补 defconfig 重编 rootfs;复杂探索性工作放 PC 交叉环境 |
| 单目 RGB 活体防不住高级重放 | 中(产品定位相关) | 已声明边界;升级路径=IR 双目模组或换反欺骗模型(活体=识别管线内 face_antispoof,见 §4.4 修订注) |
| i8 量化后识别阈值漂移 | 中 | 量化后必做 ROC 标定,阈值进配置文件 |
| 编译机内存 7.2G 偏小 | 低 | -j6;必要时加 swap |
| 触摸/屏幕排线硬件差异 | 低 | dtsi 与官方屏一一对应;不亮先查排线 |
| IMX415 IQ 效果(色偏/噪点) | 低 | rkaiq IQ xml 可调;先默认后调优 |
