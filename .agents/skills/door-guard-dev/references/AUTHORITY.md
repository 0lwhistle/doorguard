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

## 更新日志（L2/L3 记账，append-only；更早条目在 docs/archive/AUTHORITY-log-archive.md）

- 2026-12-12 独立验收复验修复(L2):`dg_popup_detail` 补取消按钮、web auto 族加载 WiFi 数据、`status_is_scanning` 行首锚定、mqtt `topic_full` 有界拼接清零干净构建告警、test_vision_mode 心跳时序 flake 修复;证据=干净构建 WARNING_COUNT=0,ctest 56/56 连跑 3 次,test_vision_mode --repeat until-fail:20 全过
- 2026-12-12 独立验收闭环(第三轮 PASS):`test_widgets` 详情弹窗改独立作用域,修复干净测试构建编译失败(ops/mask/card 重复定义);测试构建告警清零(llabs/memmem 声明、未用函数、沙箱命令缓冲)。证据=全新目录测试构建 WARNING=0 + ctest 56/56×3 + vision x20 + 应用 dg-build -c WARNING=0,HEAD 47416a4 两端同步;板子 192.168.2.50 离线,真机项待补
- 2026-12-12 L2 UI 重绘(Precision Blue)落地:spec-ui §1 色值换 0x2563EB/0xEFF4FF+新增 border/text-sub/surface/chev/icon-bg+§1.1 版面 v2+Latin 字集说明;ui/README 增 dg_row/icon_font;theme.h/dg_btn/dg_row/page_device/users/menu/home + Lucide 字体生成物入库;ctest 56/56、vitest 59/59、dg-build/dg-build-pc 通过;板上 B 槽 v1.0.1-152-g4a5c1a6-dirty/md5 41a81591、web :80 200;verify exit=0
- 2026-12-12 L2 第三批 UI 契约同步:spec-ui 13 页几何/42 图标/键盘与编辑导航外观;语言表 278 键(+5-3,en 指纹管理=Fingerprints);dg_list 首列 204→250;记录页列表高 1058;doc verify exit=0
- 2026-12-15 L1 工作流/目录优化:新增 dg-verify 一键门禁(env/bin;dg-test+doc-budget+doc-authority verify,可选 --full);外层/仓内旧构建与旧走查归档 archive/;SKILL.md 拆 references/workflow-guide.md(≤8KB);DEVLOG/AUTHORITY 旧条目归档(预算达标);getshot 默认 IP .50+输出仓库 tmp_walk;env/README/README/PROJECT_PLAN 口径对齐;doc-authority.sh section CR 兼容
- 2026-12-15 L1 文档/记忆同步:RESUME_PROJECT 标明 STAR 底稿非开工断点;PROJECT_PLAN 增开发门禁行+待提交待办;DEVLOG 记录 Gatekeeper PASS+记忆/文档同步;新增 workflow-skillctl-v2-dg-verify 记忆;doc-budget.mjs 修 WSL 绝对路径解析
