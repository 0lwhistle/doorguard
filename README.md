# RK3576 K7 人脸识别门禁 — 全栈自研

KickPi K7(RK3576,6 TOPS NPU)+ 5 寸 MIPI 屏(F050008M01,720×1280)+ IMX415 摄像头。
从 Buildroot 固件裁剪、DTS 屏幕触摸使能、交叉编译工具链,到 NPU 人脸识别链路
(检测 + 识别 + 反欺骗活体)、LVGL9 无桌面 UI、SQLite 业务存储、Vue3 Web 上位机、
OTA A/B 升级与 MQTT 接入,单仓打通固件 → 驱动 → 算法 → 应用 → 上位机全栈。

界面为 **Precision Blue** 设计:设备端 13 页 + Web 上位机 8 页统一主蓝
`#2563EB`、白卡片 + 1px 描边、Lucide 图标字体,无阴影/无持续装饰动画,
适配 720×1280 触摸屏与 RK3576 CPU 渲染预算(LVGL 内存池峰值 ≤100.5KB/256KB)。

## 界面实拍

**设备端**(720×1280,LVGL9,模拟器与板端同构)

| 主页(1:N 人脸检测) | 功能菜单 |
|---|---|
| ![主页](deliverables/ui-walkthrough-v2/01_home.png) | ![菜单](deliverables/ui-walkthrough-v2/02_menu.png) |
| **设备管理(10 行)** | **用户管理(6 条/页)** |
| ![设备管理](deliverables/ui-walkthrough-v2/03_device.png) | ![用户管理](deliverables/ui-walkthrough-v2/04_users.png) |
| **用户编辑(行内动作 + 验证方式 chip)** | **记录查询(11 条/页)** |
| ![用户编辑](deliverables/ui-walkthrough-v2/05_user_edit.png) | ![记录查询](deliverables/ui-walkthrough-v2/06_logs.png) |
| **设备数据(危险行)** | **人脸识别设置(滑条卡片)** |
| ![设备数据](deliverables/ui-walkthrough-v2/07_device_data.png) | ![人脸设置](deliverables/ui-walkthrough-v2/08_face_set.png) |
| **Web 管理** | **指纹管理(英文界面)** |
| ![Web 管理](deliverables/ui-walkthrough-v2/09_web_set.png) | ![指纹管理](deliverables/ui-walkthrough-v2/10_fingerprint_en.png) |

**Web 上位机**(Vue3,1440 宽,设备概览 / 用户 / 记录 / 设置 / 固件 / 监控 / 账号)

![Web 设备概览](deliverables/ui-walkthrough-v2/web-dashboard.png)

更多截图见 `deliverables/ui-walkthrough-v2/`;真机(板上实拍)走查截图在
`deliverables/lvgl9-c3-board-walkthrough/`(**本地层目录,不入公开仓**)。

## 核心成果与验证

- **NPU 三模型推理链**:RetinaFace 检测(6.7ms/帧)+ ArcFace 识别(56ms)+
  MiniFASNet 反欺骗活体,RKNN 量化部署 + RGA 硬件预处理,512 维特征
  1:N / 1:1 检索;
- **门禁业务全覆盖**:人脸 / 密码 / 指纹三因子录入与验证、2000 用户容量、
  权限管理与门禁日志,敏感字段加密存储(特征/头像 BLOB AES-256-CTR +
  口令 PBKDF2,DB 文件非整库加密);
- **设备端 UI**:13 页全部重排(用户编辑/门禁/记录/网络/WiFi/Web/人脸/
  显示/指纹/关于/设备数据/拍摄/待机),自制控件 `dg_row` / `dg_chip` /
  `dg_slider` / `dg_list` 两行信息行;42 个 Lucide 图标;正文四档字体
  (16/26/30/40);按住态、禁用态、英文长文案打点均过模拟器逐页走查;
- **Web 上位机**:8 页(登录/概览/用户/记录/设置/固件/监控/账号),
  移动端两行导航,WS 实时事件与设备快照;
- **MQTT 无感 OTA**:retain 版本公告 + LWT 上下线感知 → 定长直链下载 →
  流式 SHA256 校验 → A/B 双槽原子切换;坏包 15 秒内 3 次秒退自动回滚,
  已通过真实升级与坏包回滚双重演练;
- **单仓全栈交付**:Buildroot 裁剪 / DTS 屏幕触摸适配 / 交叉编译工具链 /
  应用 / LVGL9 UI / Vue3 Web 上位机 / 部署脚本,`source env/env.sh` 后
  `dg-*` 一条命令完成编译、测试、部署;
- **质量门禁**:`dg-test` 56/56(`test_widgets` 123 条断言、`test_i18n`
  覆盖 42 图标与四档字形);Web vitest 59/59;设备端第三批经四轮独立
  只读验收(前 3 轮 FAIL 均修复)第四轮 PASS;契约文档
  `doc-authority verify` 0 漂移。

## 快速开始

需 WSL2(Linux)+ 工程内工具链与 SDK(大二进制不入库,获取方式见
`sdk-guide/`)。`env/env.sh` 需要按本机路径配置(模板与说明见 `env/README.md`)。

```bash
git clone git@github.com:0lwhistle/doorguard.git
cd doorguard
source env/env.sh

dg-build          # ARM 交叉编译(产物 $DG_BUILD_DIR/door-guard)
dg-build-pc       # PC 模拟器(SDL2,720×1280)
dg-test           # 全量测试(ctest,56 项)
dg-verify         # 一键门禁(单测+doc-budget+doc-authority verify; --full 加 build/web)
dg-deploy -all <板IP>   # 语言包 + S60 + 程序,OTA A/B 切槽
```

板端跑 v4 WiFi 固件(`wlan0` 静态地址、Web 端口 80),部署与板上验收口径见
`docs/DEV_HANDBOOK.md` §7。

## 仓库内容

```
├── board/                   板端 rootfs 定制(S60 开机服务脚本)
├── env/                     WSL 编译/部署/OTA/测试脚本(source env/env.sh 后 dg-* 直接可用)
├── door-guard/              门禁应用源码(LVGL9 UI / 业务服务 / 内嵌 Web 上位机)
│   ├── ui/                  LVGL9 页面、控件、字体、语言表、导航与 bridge
│   ├── services/            门禁/录入/网络/OTA/推流/Web 等服务
│   ├── proto/               协议与校验(与上下位机共用口径)
│   └── tests/               单元/集成测试(ctest)
├── deliverables/            产物:UI 走查截图(v2=当前 Precision Blue)
│                            + 固件/工具链包元数据(大二进制不进 git)
├── docs/                    工程文档(DEV_HANDBOOK / DEVLOG / 计划;设计中稿为本地层)
├── sdk-guide/               官方 SDK 开发资源指南(阅读地图)
├── sdk-patches/             对官方 SDK 的全部修改,以 git patch 管理
└── tools/                   板上走查/性能取证工具与活体模型转换脚本
```

## 文档

- `docs/DEV_HANDBOOK.md`:构建/部署/板上运维的权威操作手册;
- `docs/DEVLOG.md`:逐批落地记录(含 UI 重绘三批、测试与验收过程);
- `PROJECT_PLAN.md`:需求与里程碑;
- `.agents/skills/door-guard-dev/references/spec-ui.md`:UI 契约(色值 token、
  版面几何、控件与键盘规范),改 UI 前必读。
