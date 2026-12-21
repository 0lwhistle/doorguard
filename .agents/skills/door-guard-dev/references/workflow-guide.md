# door-guard 工作流细则（SKILL.md 的按需展开）

> 2026-12-15 从 SKILL.md 拆出（doc-budget 红线 ≤8KB）；SKILL 只留开工速查，细节按需读本文件。

## A. 独立验收门禁（全局宪法 14 + 本技能 §2 强制）

任何交付的验收/测试/走查都**不得由实现者本人下结论**。主会话完成实现后，必须新开一个**未参与设计与实现**的苛刻独立智能体（不得复用设计/实现阶段子代理）：
1. 向它说清功能、业务、需求；输入=变更 diff、验收清单、构建/复现命令、边界条件清单；不暗示"已通过"；
2. 验收者独立重跑构建与全量宿主测试（WSL ctest/实际测试器），逐条边界验证，优先构造反例（空值/重复/模式往返/断网/并发/掉电恢复），并检查测试本身是否放水（断言是否真会红、SKIP 是否吞掉失败）；
3. 只读不改代码；输出 PASS/FAIL 清单 + 可重跑命令与真实输出；报告简短、有针对性（≤10 行）；
4. 主会话按 FAIL 修复后，再派**新的**验收智能体复验；实现者与验收者不得循环互认；
5. 交付末尾的验收勾选必须引用验收智能体的结论与证据（命令输出/报告文件路径）。板上实测类验收同样适用。
6. 模板：`~/.agents/skills/agent-bus/roles/gatekeeper.md`；team plan 的 acceptance_gate 字段。

## B. 环境速查细则

- 一键门禁：`source env/env.sh && dg-verify`（默认 dg-test + doc-budget + doc-authority verify；`--full` 加 dg-build + dg-test --web；`--no-test` 文档快检）。
- 工具链：`~/dg-toolchain`（gcc-arm-10.3 + 与固件同源 sysroot），细节见 `docs/tech/TOOLCHAIN.md`。
- 人脸识别 = 自组 rknn 主线（RetinaFace 检测 + ArcFace 识别，模型在板 `/userdata/doorguard/models/`）；ROCKIVA 为备选（本版 SDK 缺 rk3576 人脸模型）。动视觉前先读 `services/vision/README.md`，里面记着两条"无报错但全错"的坑（ArcFace 必须 f32 归一化、模型目标平台须匹配）。
- 板端：SSH root 登录（WSL 公钥已装免密；重刷后 root 密码用户自设，不入仓）；固件现役=自建 buildroot v4-wifi（2026-12，Seekwave SKW6621S，细节权威=DEV_HANDBOOK §3）；wlan0 静态 192.168.2.50（dhcpcd 主模式栈，S60 net_govern 已兼容跳过，commit 335f721）；doorguard.local DNS 已过期失效，连不上直接看板上 `/etc/dhcpcd.conf` 或问用户现 IP。
- 代码流转只经 git：更改一律推 **origin = GitHub** `git@github.com:0lwhistle/doorguard.git`（master）；禁止跨机复制目录。`gitea` remote 是 2026-09-18 历史重写前旧归档（唯一含固件大文件的远程），平时不推、勿 force 覆盖。
- 固件/内核/rootfs 全量编译在 **homeserver** `/mnt/build/src/k7-official-sdk`（k7-custom 分支，权威=k7-kernel-dev 技能）；WSL 只跑 door-guard 交叉编译（dg-build）与宿主测试。

## C. 工作目录与归档（2026-12-15 清理）

- 权威写码仓：`C:\Users\86151\Desktop\doorguard\doorguard`（Windows 克隆，origin=GitHub master）；WSL 编译克隆：`/home/olwhistle/doorguard`
- 外层工作区：`C:\Users\86151\Desktop\doorguard\`（非 git；目录地图见其 README.md）——`archive/` 放旧走查/旧固件包/旧构建；`kernal_driver/`、`thesis-pack/` 保留原位
- 走查截图默认输出：仓库根 `tmp_walk/`（gitignored；`tools/board-walk/getshot.sh` 已改默认到此，勿再写外层）
- WSL 构建缓存默认在 `~/dg-build/<类>-<hash>`（ext4）；仓库内旧 Windows 构建目录已移 `archive/old-builds-win/`，勿往仓库根堆临时产物

## D. 业务硬规则速记（细则以 references/ 为准）

- 用户上限 2000；user_id 唯一；人脸特征/指纹特征/IC 卡号跨用户唯一（重复→添加失败，错误码区分重复类型）；密码可重复（ID+密码验证），新用户必须设置密码，否则禁止添加。
- 权限三级：普通(0)/管理员(1，可多个)/黑名单(2)；黑名单走任何验证路径都失败。
- 普通模式默认 1:N 人脸，只检索"开启人脸验证且非黑名单"用户；1.5s 未命中或黑名单→红框+红色失败弹窗。
- 管理员验证模式（点"菜单"进入）只认管理员；5s 内无人脸且未点"验证"→自动回普通模式。
- 点"验证"：弹窗输入用户 ID → 按该用户开启的方式选 1:1 人脸/指纹/密码/IC 卡；每步 5s 无操作自动回普通模式。
- 弹窗期间：摄像头推流与脸框照常显示，但 1:N 匹配必须挂起（标志位管理，见 spec-auth-business.md）。
- 每次验证动作（任何方式、成功或失败）都写 access_logs，供菜单查询页与上位机查询。
- 细则权威：references/spec-auth-business.md、spec-database.md、spec-ui.md、spec-network.md。

## E. ESP32 模板复用（2026-09-20 随 v2 迁移落位）

tasker / event_bus / holder 已移植到 `door-guard/components/`（pthread port；dg_log 在 `components/logger/`），组件↔模板映射见 references/architecture.md §2.1。新增核心组件放 `components/<name>/`：公共 API 与 port 层分离、附 README（原模块出处/改动点/使用示例）、跑通自带测试；只取概念与接口形态，不复制 ESP-IDF 依赖；FreeRTOS API 换 pthread/Linux 等价物。
