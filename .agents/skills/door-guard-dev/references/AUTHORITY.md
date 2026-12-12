# 文档权威层 — doorguard 项目实例

> 本文件是文档权威层在本项目的**管理面配置**：只存路由与验证方式，不存事实内容。
> 协议正文见通用技能 `doc-authority`（~/.agents/skills/doc-authority/）；本文件随 git 入库，
> 改动有 diff 审查。2026-11-14 全仓审计（docs/DOCUMENT-AUDIT-2026-11-14.md，本地）后建立。

## 路由表（事实类型 → 唯一权威源）

| 事实类型 | 唯一权威源 | 其他地方怎么写 |
|---|---|---|
| 业务语义/规则 | 本目录 spec-*.md | 记忆/README 只放指针，不复述 |
| 接口/配置键/默认值 | 代码（services/config/cfg.h+cfg.c、各头文件） | 写键名+「默认值见 cfg.c」，不复制数字 |
| 数量/体积/耗时 | 实跑命令（ctest -N / ls -l / 脚本输出） | 带日期戳+「以实跑为准」 |
| 历史决策（何时/为何/为何回退） | docs/DEVLOG.md + git log（append-only 永不改写） | 引用带 commit 锚点 |
| 操作流程/环境 | docs/DEV_HANDBOOK.md | 记忆放指针 |
| 板上/环境状态 | 现场命令现取（readlink /root/door-guard、md5sum、ping doorguard.local） | 只存「怎么取」；存值必须带快照日期戳 |
| 事件契约 | door-guard/proto/events.h | 删事件必须 retire 旧名（见下） |
| web 路由/端点 | door-guard/services/web/web_server.c 路由表 | 文档与代码对表 |
| UI 页面清单 | door-guard/ui/presenters/*.c 的 navigator_register 调用（上限=navigator.h NAV_MAX_PAGES） | 写「N 页」必须现数 |
| 模型清单/校验 | door-guard/models/README.md + sha256sums.txt | |
| 本地层指针 | 主克隆 docs/ 下本地层文件(DEVLOG/tech/superpowers/prompts/img 等,gitignore 豁免链保留、公开仓不含) | tracked 文档指向本地层文件**合法,不加括注**;公开仓读者不可见即预期 |

## 契约文件哨兵（L2 判定：工作区 diff 命中即提示出示销账记录）

- door-guard/proto/events.h
- door-guard/proto/types.h
- door-guard/services/config/cfg.h
- door-guard/configs/default.json
- door-guard/services/web/web_server.c
- door-guard/services/web/frontend/src/api/

## 验证注册表（claim → 命令 → 期望输出子串 → 上次验证；verify 自动比对期望）

| claim | 命令 | 期望 | 上次验证 |
|---|---|---|---|
| ctest 静态注册 56 | awk '/dg_add_test\(/ {n1++} /dg_add_demo\(/ {n2++} /add_test\(NAME/ && !/\$\{name\}/ {n3++} END {print n1+n2+n3+0}' door-guard/tests/CMakeLists.txt | 56 | 2026-12-12（55+test_wifi;运行时口径=ctest -N） |
| UI 页面 17 | awk '/navigator_register\(&ops\)/{n++} END{print n+0}' door-guard/ui/presenters/*.c | 17 | 2026-12-12（+wifi_set） |
| DG_FEATURE_MAX=2048 | grep "define DG_FEATURE_MAX" door-guard/proto/types.h | 2048 | 2026-11-14 |
| face.face_dup_threshold 默认 0.50 | grep "dup_threshold" door-guard/services/config/cfg.c | 0.50 | 2026-11-14 |
| ws sink 10fps | grep "define WS_FPS" door-guard/services/stream/ws_jpeg_sink.c \| tr -s " " | WS_FPS 10 | 2026-12-12(P1 重构迁名,原 STREAM_FPS@web_stream.c 销账) |
| DOORGUARD_IP 缺省 .50 | grep "DOORGUARD_IP:-" env/env.sh | 192.168.2.50 | 2026-12-11 |

## 灭绝词汇表（现行声明命中即漂移报警；历史区命中属预期，人工判断）
- STREAM_FPS（2026-12-12 retire：P1 统一推流层重构迁名 WS_FPS@ws_jpeg_sink.c,web_stream.c 降为门面）
- EV_ENROLL_DONE（2026-11-18 retire：2026-11-18:events.h 无此事件(活契约=EV_ENROLL_RESULT),architecture.md 事件命名示例误引已销账）
- liveness（2026-11-18 retire：2026-11-18:裸词补录——architecture.md:14/:93 把已删服务当现行(cf9ca5c 删,灭绝词只录了 liveness_service 漏网);现行提法=活体=识别路径反欺骗模型 face_antispoof）

- liveness_service（2026-11-14 retire：cf9ca5c 删除空壳模块，动作活体 bad656d 弃用）
- civetweb（2026-11-14 retire：2026-09-22 退役改 mongoose 7.23）
- /api/stream/mjpeg（2026-11-14 retire：实装为 WS 二进制 JPEG 快照流）
- 192.168.2.96（2026-11-14 retire：DOORGUARD_IP 缺省已 .95）
- GT9xx@0x5D（2026-11-14 retire：「当前屏=GT9xx」旧论断失效,现屏 fts_ts;GT9xx 作为 DTS 共存驱动/早期屏历史提法属合法,不算漂移）
- DG_USE_LVGL9（2026-11-14 retire：开关与 8.3 回退通道已删，B5-3）
- auth_provider.h（2026-11-14 retire：v2 草案已废，判定走 auth_fsm）
- EV_NET_OTA_PROGRESS（2026-11-14 retire：事件已删，进度走 /api/ota/fw 轮询）
- 131KB（2026-11-14 retire：app.js 现 164,021B）
- 164,021B（2026-12-12 retire：Web 重绘后 app.js 177,758B / app.css 41,898B）
- 28 用例（2026-11-14 retire：测试计数旧口径）
- 34 用例（2026-11-14 retire：测试计数旧口径）

## 历史区白名单（append-only/审计留档，哨兵不查）

- .agents/skills/door-guard-dev/references/AUTHORITY.md
- docs/DEVLOG.md
- docs/DOCUMENT-AUDIT-2026-11-14.md
- docs/lvgl9-migration-LOG.md
- docs/REVIEW-TODO-2026-10-24.md
- docs/PENDING_DECISIONS.md
- docs/RESUME_PROJECT.md
- docs/architecture-v2-proposal.md
- docs/review-2026-10-24/
- docs/superpowers/
- docs/prompts/
- docs/tech/
- docs/img/

注意：PROJECT_PLAN.md §4.4 弃用存档块、architecture-v2-proposal 历史登记节、S60doorguard 内「已退役」注释属**活文件内的历史段落**，哨兵会命中——按「被当作现行事实才算漂移」人工判断，勿机械清零。

## 行级豁免（人工判定为合法历史说明，格式：`- 路径前缀:内容子串`；2026-11-14 首轮 triage）

- door-guard/services/web/README.md:civetweb 在 OpenSSL 3 下 WebSocket 握手必崩
- door-guard/services/web/README.md:修法见 `third_party/civetweb/dg_openssl_shim.h`
- door-guard/services/web/web_server.c:civetweb 4-worker 线程池
- door-guard/services/web/web_server.c:civetweb "状态行被吞"
- door-guard/modules/display/README.md:DG_USE_LVGL9` 开关与

## 更新日志（L2/L3 记账，append-only）

- 2026-12-11 L2 网络配置页崩溃修复(用户实报 rc=139):`page_net_set.c` row_create 对 `val_out=NULL`(WiFi 设置入口行)无条件解引用 → 判空,纯入口行不建值标签(避免默认 "Text");`POST /api/network` 应用执行由运行时 `pthread_create` 改为启动期常驻 worker(运行时零线程创建硬约束,契约 202/400/500 不变);模拟器 Xvfb 自动导航+POST 202 烟测与板上应用实测

- 2026-12-11 L2 OTA A/B 装槽安全洞:`ota_swap` 旧逻辑在缺 `.sha256` 时仍安装,scp 中断的截断包可覆盖非活动槽(本次 A/B 双槽均中招,主循环卡死);改为**缺 sha256 即丢弃**(bin→sha256→ver 三步齐全才消费),哑包实测丢弃+槽位不动;DEV_HANDBOOK §7.4 增「暂存清单铁律」。手工推板/OTA 发版验收以本节为准

- 2026-12-11 L2 WiFi 配网管理特性收尾:新事件 `EV_WIFI_SCAN_DONE`(NET 0x000D,只通知 ok/count)+ UI_EVT_WIFI_SCAN + WS `wifi_scan` 轻通知;web 4 端点 `GET /api/wifi`、`POST /api/wifi/scan|join`、`DELETE /api/wifi/networks?ssid=`;新模块 `services/wifi`(常驻 worker+队列,运行时零线程创建);凭据存储 `/userdata/doorguard/wifi_networks.json`(600/上限 8,唯一事实源,supplicant conf 仅兜底);设备端 page_wifi(注册表 UI 17、ctest 56 已同步)。验收修复 3 处:push_store 持锁自锁死(web 被看门狗判死)、select_network 不回退(join 坏 AP 永久断网)、删除不存在 ssid 由 202 改回契约 404(入队前同步预检);另修 test_mqtt 断网 offline 断言缺 br_pump 的假红。spec-network 增 §6 并修正「WiFi 暂不可用」前提/WS 六类;DEV_HANDBOOK 技术栈 WiFi 行+§8 驱动行销账+§7.2 存储两行

- 2026-11-18 L3 工作流重构+二轮审计收口：P-A 三代理审计抓出 11-14 漏网漂移并全部销账（sdk-guide 横幅、DEV_HANDBOOK 技术栈行/流转勘误+§7 新增剧本路由与 doc-authority 纪律、architecture liveness/EV_ENROLL_DONE、PROJECT_PLAN auth_provider/chrony/指纹 IC 实况/SSOT 让位 AUTHORITY、spec-auth device_config、spec-ui §4 目录树、net README、README 死指针）；灭绝词 retire liveness(裸词)+EV_ENROLL_DONE；历史区白名单补 5 项；路由表新增「本地层指针」行。
- 2026-11-14 L3 全仓审计收口：文档漂移 45 条修复（df6b1be）、PROJECT_PLAN+DEV_HANDBOOK 脱敏入库（6447c32）、AUTHORITY.md 建立、灭绝词汇表录入 11 词。
- 2026-11-14 L2 文档权威层落地:AUTHORITY.md 建立(11 灭绝词/6 注册表行/5 行级豁免);首轮 verify 抓出并修复 9 处 .96 缺省 IP 残留+PROJECT_PLAN liveness 残留销账
- 2026-11-21 L3 审查战役修复包 5 commits(14262a6..6ace9f0/主克隆 0eb09ef..258f156):PBKDF2 迭代 10000→100000(spec-database §3 同步)+web_port 域 [1024,65535]→[1,65535]+device_config 新键 had_admin/fp_mismatch(spec-network 同步)+i18n 新键 2 条+events.h auth_flags 语义增强;scan 现行声明 0,verify exit=0
- 2026-12-11 L2 v4 wifi 固件上板销账:DOORGUARD_IP 缺省 .95→.50(env.sh/restore-app.sh/两 README/freeze_probe/AUTHORITY 注册表行 6 处)+doorguard.local 口径改「DNS 已过期,以 IP 直连为准」(DEV_HANDBOOK §4/§7.2+两 README)+S60 net_govern v4 兼容(pidof udhcpc 判代,commit 335f721)+DEV_HANDBOOK §3 重写(现役 v4-wifi/B4 降留档:网络栈/依赖面缺口 librockiva+libjpeg.so.8//userdata 非独立分区/串口 COM10/os-release 版本串疑点);verify exit=0
- 2026-12-12 L2 网络配置目标网卡族显式化:新配置键 `network.net_if`("auto" 缺省/"eth"/"wifi";default.json/cfg.h/cfg.c META+默认+copy 同步)+EV_NET_CFG_SET 载荷与 bridge_net_cfg_set 现签名加 net_if+POST /api/network 增 net_if 字段(非法值 400)/GET 快照增 net_if+设备端 net_set 页第五行「网卡选择」(i18n 4 键)+前端 NetworkCard 接口选择组;选口=pick_ifname 族过滤(net_cfg_if_matches,"wifi" 仅 wlan0)→三级 rank;verify exit=0
- 2026-12-11 L1 K7 RTSP 推流链路验收事实入册:DEV_HANDBOOK §3 v4 小节新增 GStreamer/RTSP 现状行(12-11 板上实测口径+固化 commit 519140633/ffeabf425);B4 留档区 :67 为历史记录不销账

- 2026-12-12 L2 网络族往返/UI 归位/i18n 清理:`net_cfg_exclusive_plan` 纯函数(wifi 分支补 `enable_network all`+`reconnect`,修复有线→无线不自动连接;eth 分支不变)+ 扫描等待 `wpa_state` 离开 SCANNING + WiFi 设置入口迁入 net_set 并按族显隐/设备管理移除 + `dg_popup_detail` 承载长说明 + i18n 去省略号/括号(源键 276=zh 276=en 276);测试增 test_net_info N8/test_wifi W4,ctest 56/56,verify exit=0

- 2026-12-12 独立验收复验修复(L2):`dg_popup_detail` 补取消按钮、web auto 族加载 WiFi 数据、`status_is_scanning` 行首锚定、mqtt `topic_full` 有界拼接清零干净构建告警、test_vision_mode 心跳时序 flake 修复;证据=干净构建 WARNING_COUNT=0,ctest 56/56 连跑 3 次,test_vision_mode --repeat until-fail:20 全过

- 2026-12-12 独立验收闭环(第三轮 PASS):`test_widgets` 详情弹窗改独立作用域,修复干净测试构建编译失败(ops/mask/card 重复定义);测试构建告警清零(llabs/memmem 声明、未用函数、沙箱命令缓冲)。证据=全新目录测试构建 WARNING=0 + ctest 56/56×3 + vision x20 + 应用 dg-build -c WARNING=0,HEAD 47416a4 两端同步;板子 192.168.2.50 离线,真机项待补
- 2026-12-12 L2 UI 重绘(Precision Blue)落地:spec-ui §1 色值换 0x2563EB/0xEFF4FF+新增 border/text-sub/surface/chev/icon-bg+§1.1 版面 v2+Latin 字集说明;ui/README 增 dg_row/icon_font;theme.h/dg_btn/dg_row/page_device/users/menu/home + Lucide 字体生成物入库;ctest 56/56、vitest 59/59、dg-build/dg-build-pc 通过;板上 B 槽 v1.0.1-152-g4a5c1a6-dirty/md5 41a81591、web :80 200;verify exit=0
- 2026-12-12 L2 第三批 UI 契约同步:spec-ui 13 页几何/42 图标/键盘与编辑导航外观;语言表 278 键(+5-3,en 指纹管理=Fingerprints);dg_list 首列 204→250;记录页列表高 1058;doc verify exit=0
