# PROJECT_PLAN 历史进度存档(原 §一「项目快照」叙事,2026-12-11 瘦身轮整体移入)

> 本文件=原 PROJECT_PLAN §一 的历史进度叙事(⑤a-⑤h 修复史、⑦⑧⑨ 迭代记录、旧行数/阈值口径)。删旧不删史,只移不删;事实以当时 DEVLOG 条目与 git 历史为准,现值以现行 PROJECT_PLAN §一 现状表 + `.agents/skills/door-guard-dev/references/AUTHORITY.md` 路由表指向的权威源为准。tracked 入公开仓(内容与本仓其余文档同级,无敏感项)。


> 2026-11-18 注:本节为立项期以来的**历史叙事混排**(⑤a-⑤h 修复史、旧行数/阈值口径),现行事实以 AUTHORITY 路由表指向的权威源与 DEVLOG 各条为准;整体瘦身为现状表另排任务。

| 项 | 状态 |
|---|---|
| 开发板 | KickPi **K7**(RK3576,6 TOPS NPU,4×A72+4×A53) |
| 屏幕 | 官方 5 寸 MIPI **F050008M01**(720×1280,触摸 IC 随屏批次而异,当前 fts_ts 已接入) |
| 摄像头 | 官方 **IMX415**(800万,MIPI CSI,DTS 默认已启用 cam0/1/3) |
| 官方 SDK | `/home/olwhistle/Linux/rk3576/Rk3576-SDK/rk3576_data/rk3576-linux-2026091008` |
| SDK 状态 | ✅ 已解压(19GB,171206 文件),`git fsck --full` 全量校验通过,HEAD=`f06400239` |
| Armbian SDK | `Rk3576-SDK/Armbian/kickpi-armbian` 仅作参考,主线用官方 SDK |
| 编译机 | 同一台 Ubuntu VM:8 核 / 内存 7.2G(编译时 make -j 限 6)/ 磁盘 291G 可用 |
| 磁盘 | SATA SSD 直连(已通过 6GB×3 写读一致性认证)。**历史教训:USB 桥接时代大文件静默损坏**,大文件纪律见第六节 |
| 当前进度 | **2026-09-21:人脸识别主线已切到自组 rknn 并上板跑通。**① **自组 rknn 视觉链路**(RetinaFace 检测 + ArcFace 识别;模型与实测见 `door-guard/models/README.md`):检测 320×320 i8 **6.7ms/帧**、识别 112×112 **56ms**、特征 **512 维 float32 = 2048B**(`DG_FEATURE_MAX` 已 512→2048,BLOB 免迁移);板上**检测黄框跟随 ✅**、**离线解码对拍 ✅**(分数 0.999、关键点解剖正确)、`vision_backend READY`;第三后端实现 `vision_rknn.c`,整体见 `door-guard/services/vision/README.md`。② **ROCKIVA 搁置为备选**:本版 SDK 快照 `rockiva_data_rk3576` 只发布前级检测一个文件(rk3588/rv1126 目录才有人脸件),需厂商渠道补模型;`vision_rockiva.c` 保留,缺模型时自行降级 ERROR 不影响其余业务。③ **NPU 库落位** `drv/npu/`(架构预留位):rknn 运行时薄封装 + RGA letterbox;全仓唯一 include `<rknn_api.h>` 的文件;附 `tools/npu_probe`(模型探针)与 `tools/rknn_det_test`、`rknn_rec_test`(离线对拍,不必等人站镜头前)。④ **UI 按用户反馈重做**:用户管理改为**编辑页模板**(添加/编辑同一页、姓名/权限/密码/人脸/指纹/IC 卡全字段、缺项显示“无”、全部多语言)、弹窗补取消、按钮去图标改文字、脸框 LOST 600ms 滞回防闪。⑤ **测试 28/28 绿**(新增 `test_rknn_face`/`test_npu_pre`/`test_enroll_flow`);交叉编译零告警。⑤b **2026-09-21 追加**:①修**连续命中循环**(1:N 持续上报 + FSM 无重复触发闸 → 反复开门/弹窗/日志把 UI 拖垮 = 主页面卡死与脸框闪烁的真凶;改为后端“一次在场只放行一次”);②**人脸质量体系**落位(`face_quality.c`:清晰度 Laplacian 方差/人脸像素/检测分,阈值走配置,已接入识别路径,19 项宿主测试);③**头像加密入库**(users 表加 avatar BLOB + 幂等迁移 + AES-256-CTR,独立存取接口,尺寸 160×160)。**UI 侧(拍摄页/头像显示)未做** → 见 `docs/tech/CAPTURE_AVATAR_HANDOFF.md`(唯一交接事实源)。⑤c **2026-09-21 再追加(拍摄录入 + 头像 UI 全量落地)**:①**同帧成对缓存**(vision_rknn `s_cap+s_snap` 一把锁:特征与 160×160 对齐大图同帧);②**拍摄时编码**(点击拍摄才编一次,`modules/jpeg/dg_jpeg` libjpeg 薄封装,先入 vision_service **照片槽**再 submit_feature,事件契约未动);③enroll 按同一 seq 取头像落库;④**拍摄页** `page_capture`(实时预览+质量实时提示 EV_VISION_QUALITY+不合格禁拍+拍/取消/重拍/回看,NAV_MAX_PAGES 9→10);⑤**头像显示** `ui/widgets/dg_avatar`(DB 解密→libjpeg 解码→lv_img_dsc_t;列表 40 缩略图/编辑页预览;清人脸/删用户随行消失,`db_user_clear_face` 连带清 avatar);⑥测试 30/30 绿(test_jpeg 新增、test_enroll_flow 扩头像链路),交叉编译零告警。⑤d **2026-09-21 三追加(主页状态栏 + 超时逻辑重做)**:主页左上时钟/右上网络图标(绿 WiFi/红 WiFi+红叉,net_info 只读轮询);**触摸按下沿钩子**(display→EV_UI_TOUCH,修复「只有待机页触摸算操作→菜单待久了回主页秒进待机」的根因);待机倒计时仅主页面计时+回主页重置;**菜单 15s 无操作自动回主页**(可配置 ui.menu_timeout_s,设备管理页与待机超时一起可调、即改即生效);门禁设置页待机超时迁往设备管理页;切页统一关弹窗。测试 30/30(FSM 新增 F10b)。⑤e **2026-09-22(用户六项反馈集中修,30/30 绿零告警)**:①**视觉推理移出主循环**——vision_rknn 新增 worker 线程(主循环回调只投单槽信箱,新帧顶旧帧立即归还),修复「有人脸时 UI 卡死/脸框时有时无/整机卡死卡帧」的总根因;②**FSM 在场判定闸**(window_done):1.5s 判定窗一次在场只判一次、FACE_LOST 撤销未决窗——路过不再误弹「验证失败」+垃圾日志;补上 access 对 EV_VISION_FACE_LOST 的缺失订阅;③**头像歪斜修复**:识别 ROI 改正方形整体平移夹取(消除 rw≠rh 各向异性挤压致对齐歪斜),新增对齐旋转角诊断日志;④**死机兜底**:主循环心跳监控线程(10s 无心跳退出交 S60 重拉)+ 预览三缓冲防撕裂 + 画布按 seq 去重;⑤**UI 层次感**(scrim 衬底 chip/半透明白描边/次要文字降透明度/菜单宫格卡片化/去冗余红叉);⑥**文档全面对齐**(default.json 死键清除、config/README 双文件模型、DEV_HANDBOOK、spec-database/network、models/README 等,详见 DEVLOG 2026-09-22 条)。⑥ **遗留**(见 DEVLOG 各条“下一步”):**拍摄录入/头像与主页状态栏、超时逻辑的板上人工验收**(代码已推板,真人对镜头逐条过)、质量阈值板上标定、1:N 阈值与查重阈值的余弦标定、指纹/IC 硬件接入、开机自动配网与 WiFi 驱动。⑤f **2026-09-22(深夜)video plane 直通预览落地**:NV12 经 dma-heap/RGA 旋转直送 VOP2
Overlay plane(zpos=0 underlay),预览 30fps 零 CPU(整机 CPU 降至单核 20%);fb 换 ARGB、
LVGL 改 direct+原位补丁;dg_preview 控件双模(plane/软渲染自动降级);透明根页面
(主页/拍摄页)+ navigator 页容器默认不透明底;lv_color_mix alpha 真实混合补丁。
硬件结论:Esmart/Cluster 均无 90° 硬件旋转(RGA 预旋转),VOP2 plane/Mali/dma_heap
详见 DEV_HANDBOOK §2;排查坑与验收数据见 DEVLOG 2026-09-22(深夜)。⑤f 后记:同日深夜发现 LVGL8.3 透明层"擦除语义缺失"(人脸框残影堆积、待机不透明
黑底不落 fb),修复三轮未果,已按授权回退显示架构至 full_refresh(27fps 无残影基线
恢复);video plane 全套实现保留 git f519b1e,**LVGL9.5 迁移方案已立**
(docs/superpowers/specs/2026-09-22-lvgl95-migration-plan.md),迁移后重启。⑦ **2026-09-27(LVGL9.5 迁移完成 + 六项问题闭环,31/31 绿,板上 a4d8b9d)**:**三 bug 定案**(core 取证链全打通):管理员认证被在场闸挡死(d15e70f 删)、点带头像用户编辑页段错误(v9 lv_color_t=3B 与 cf=XRGB8888 不一致,cf 改 RGB888)、拍摄页点完成崩(navigator 销毁顺序改 destroy→删树 7e09fa7);**拍摄头像改取景框直裁**(ddcae64,屏中央 400² 四角括号+等比裁剪入库,弃对齐 warp,黑边/过小/填充从机制消除);**录入查重阈值 0.9→0.75 + 查重分数日志 + web 可调**(f74d06a,真机确认拦截;S8 测试锁 update 排除自身语义 a221f28);**Web 上位机全功能**(a275a1f:用户 CRUD/系统设置/记录查询,与设备端同源校验,API 验收 28/28 脚本入库 tests/web/api_test.sh);**字体四档化**(b4b909e,16→26/30/40,theme token);**UI 文案改造**(a4d8b9d:简短明确/术语统一「NTP 校时」「密码」/标点规范,语言表 138 键同步)。⑤g **2026-09-23 LVGL9.5 迁移:C1/C2 [DONE]、C3 过半 [WIP]**(全程
见 docs/lvgl9-migration-LOG.md):9.5 vendored 为 door-guard/third_party/lvgl9,
开关(默认 ON,OFF=回退 8.3);板上=v9 内置 DRM atomic 后端(fps 27~30 vs 基线 27),
sim=自写 SDL;ui/ 全量迁移+v9 image 描述符(magic+stride)+字体 v9 工具重生成;
test_widgets/test_i18n 迁 v9,**31/31 全绿零告警**;板上部署修两真 bug:libc free
释放 tlsf 内存→lv_free、**dg_btn 内容行容器吞 CLICKED**(v9 lv_obj 默认 CLICKABLE);
注入触摸走真实 evdev 链:按下沿唤醒✓、完整管理员登录流✓、切页无残影✓;S60 秒退
回滚实战生效。**C3 收尾 2026-09-25 [BLOCKED]**:七页真机走查+残影专项✓(图
deliverables/lvgl9-c3-board-walkthrough/50~58);修 menu 宫格内容容器吞 CLICKED
(dg_btn 同款,C2 责任);性能:fps 29~30✓、切页响应 50/79ms、NEON 生效
(NONE 37.1%→NEON 28.0%)✓;**整机 CPU 28.0% vs v8 实测 20.9%,超「≤基线 20%」
判据 → [BLOCKED] 待裁决**(绝对值 0.28 核不阻塞产品;归因/建议见迁移 LOG 顶部)。
板端 B 槽=v9 NEON 最终版(md5 3ce8bcab,生产运行中)、A 槽=v8 回退位。
**处置已立项 2026-09-25 晚**:实测 28% 中 ~25pp 为预览软渲染一条链(关取流对比),
9.5 渲染核心已内建透明擦除(lv_refr.c:1038)——video plane 直通重启方案定稿
(docs/superpowers/specs/2026-09-25-video-plane-v9-restart-plan.md),实施后 CPU
实测定案转正。⑤h **2026-09-25/26 video plane 直通重启落地:阶段 A/B [DONE]、
C3 解卡转正**(commit 1c497ce/7b68570/aa4f7d3):阶段 A=display ARGB 化+
screen 透明(DG_UI_PLANE=1 开关,关=主线零影响)——9.5 内建逐脏区透明擦除
板上实证:无流主页透明洞 alpha=0 占 95.12%、4 轮急速往返零残影;阶段 B=
video plane 接通(f519b1e 实现移植,fd/crtc/ui_plane 经 lv_linux_drm 新访问器
同 fd atomic;**必守时序契约**:video 提交前 lv_linux_drm_wait_flip 等驱动挂起
flip+阻塞 commit——NONBLOCK 排队会把驱动 flip 挤成 EBUSY→flush_wait 永久
poll=主循环卡死 12s 被看门狗静默杀);实测直通 fps 29~30 cost≈0ms、整机 CPU
28.0%→~21%(与 v8 基线 20.9% 持平,预览软渲染 25pp 回归消除)、待机三态
(透明洞→100% 黑屏 hide→唤醒恢复)、DG_UI_PLANE_FORCE_FAIL 降级演练过;
show 属性 id 缓存(每帧 16+ ioctl→0)。阶段 C 七页走查✓(排查插曲:首夜
「user_edit 打开必死」经 8 轮对照系**当晚手工改库**所致——恢复原库+应用同款
storage 路径重建用户后全过,与 9.5/plane/ARGB 无关;手册
docs/superpowers/specs/2026-09-26-useredit-crash-debug.md);走查工具入库
tools/board-walk/。⑧ **2026-09-27(网络配置+NTP+键盘+实时刷新,32/32 绿,板上
baseline-59+)**:**网络配置功能**(web GET/POST /api/network + 设备端 net_set 页,
双入口统一 network_request:持久化 cur_config net_* 四键 + 后台线程应用;
modules/net/net_cfg 与 dhcpcd 协调,开机 net_cfg 服务按 cfg=static 自动恢复;
0.0.0.0 兜底统一展示);**EV_NET_ADDR 事件**(5s loop 监视地址变化 → WS `net`
推送/NTP 补同步);**NTP 完善**(开机 30s 重试+地址变化补同步;TZ=CST-8 修显示
慢 8 小时);**主页 IP 显示**;**运行时长 WS 实时推送**(5s);**编辑页统一导航**
(返回左上/保存右上/dirty 退出确认/删除行最下/特征按钮修改录入文案);**键盘三修**
(切换失效/删除键溢出/空格无字);**web 默认端口 80**(doorguard.local 免端口直达,
非 root 回退 8080);**GB2312 全集字体**(16/26/30px,web 录中文名设备端可显示,
应用 5.1→10.6MB);**CRLF 推板坑三重防护**(.gitattributes/dg-deploy tr -d/
Windows 侧推板方法入手册 §7.1)。⑨ **2026-09-27(续七:web 触摸端"按下变大"修复
+ API 全量验收,前端 45/45·web 67/67·api 28/28·ctest 32/32 全绿)**:根因=浏览器
触摸行为而非 CSS——双击按钮触发页面缩放、iOS 聚焦 14px 输入框自动放大、tap 后
hover 抬升/提亮残留;修法=viewport maximum-scale=1+user-scalable=no、html 全局
touch-action: manipulation(兼消 300ms 点按延迟)、text-size-adjust 100%+
tap-highlight 透明、.btn/.card hover 包 @media (hover: hover)。顺修 device.spec
存量 5 败(refresh 并行两请求,桩改 URL 分发;补 80 端口省略断言)。验收全程
WSL 宿主 sim:web_test.sh 67 项(静态/鉴权/405/日志分页/NTP+WS/账号/OTA/mDNS
报文级/登录风控)+ api_test.sh 28 项(用户 CRUD/门禁设置校验)+ vitest 45 +
frontend_check + ctest 32。**坑**:root 跑 sim 绑 80 不回退,须先给
sim/data/cur_config.json 种 network.web_port=8080。⑩ **2026-09-27(续十三:UI
色彩规范+编辑全字段草稿化,33/33 绿,交叉编译零告警)**:**色彩**(用户反馈
「字体要黑色不然看不清/删除相关用红色」):浅底控件按下变主蓝时文字/图标
同步转白(dg_btn 浅色变体+菜单宫格卡);DG_OPA_TEXT_DIM 50→70;**删除类一律
红色**(dg_btn_create_danger 红底白字/DG_COLOR_ERR_DARK/dg_popup_choice_ex
red_mask 红色选项——删除用户行、删除确认与清除人脸选项)。**全字段草稿化**
(用户反馈「编辑不要立即落盘,预览,点保存才落盘」):enroll 服务改两段式
——采集回执 OK=草稿就绪不落库(特征+头像暂存服务内单槽);UI 保存=
commit_draft(查重落库一次完成,DUP_FACE 保存时报草稿保留),直接退出=
discard_draft 安全擦除;清除人脸改草稿标志同步清;dirty 全覆盖(字段/ADD
待建/人脸草稿/清除标志);编辑页「已拍摄,未保存」「待清除,未保存」+
内存头像预览(dg_avatar_decode);测试改写(test_enroll_flow 7 段、e2e commit
语义);直调登记 proposal §1。⑪ **2026-09-27(续十四:设备重启双入口,
34/34 绿,交叉编译零告警)**:sysctl 服务(services/sysctl+modules/sysctl)
为重启唯一执行点——UI/web 均发 EV_SYS_REBOOT{delay_ms},服务去重后分离线程
延迟执行;原语 sync→system("reboot")(busybox 经 init 干净关停)→失败兜底
reboot() 系统调用;宿主构建 DG_SYSCTL_FAKE 模拟(root 跑 sim 防真重启);
入口①设备管理页红色「重启设备」+红色确认;入口②web POST /api/system/reboot
(202 后 1s 执行)+概览页按钮;test_sysctl 新增(34/34),api_test 补 4 用例,
前端 vitest 45/45+frontend_check 过;坑:pages/ 产物 CRLF 破坏资源表长度
(eol=lf 补属性),WSL npm 无网→前端构建只能在权威克隆(Windows 提交源码→
WSL pull 构建产物→WSL 提交产物)。 |

---


## 五、固件编译计划(2026-09 立项期存档,2026-12-11 自 PROJECT_PLAN 移入)


> 编译机 = 本 VM。SDK 顶层 `./build.sh`;板级 defconfig 位于
> `device/rockchip/.chips/rk3576/rockchip_rk3576_kickpi_k7_buildroot_defconfig`
> (K7 的 DTS:`rk3576-kickpi-k7-linux`;Buildroot 根配置:`buildroot/configs/rockchip_rk3576_kickpi_k7_doorGuard_defconfig`)。

| Phase | 内容 | 验收标准 |
|---|---|---|
| B1 | 环境自检:依赖包(git ssh make gcc 等按 SDK docs)、外网连通、磁盘/内存 | 自检脚本全绿 |
| B2 | **Buildroot 定制配置生效**:配置文件已建(SDK 分支 `k7-door-guard-dev`,补丁 `sdk-patches/0001+0002`):去 weston/chromium,加 lvgl(带 DRM 后端)/中文 locale/gdb+strace/dropbear,启用 `BR2_PACKAGE_RKADK`+`RKADK_USE_AIQ`、`BR2_PACKAGE_IVA`(RK3576,官方人脸)、`BR2_PACKAGE_GST1_RTSP_SERVER`(推流)、`BR2_PACKAGE_SQLITE`(数据库);B2 时确认 `RK_BUILDROOT_CFG` 绑定方式使 doorGuard 配置被选用 | `buildroot/output/*/` 下 menuconfig 可见 LVGL/RKADK/RKAIQ/IVA/SQLITE/GST1_RTSP_SERVER 开启、weston 关闭 |
| B3 | **屏幕使能**:K7 DTS 加 include 5 寸 dtsi;顺带确认触摸节点 | kernel 编过,dtb 里能反查 panel/gt9xx 节点 |
| B4 | 全量编译:`./build.sh` 选 K7 buildroot 配置 → uboot+kernel+rootfs+镜像(首次需外网拉依赖,预计 1~3h,`make -j6`) | `output/` 产出镜像;**镜像 md5 连读两次一致** |
| B5 | 烧录验证:USB(Maskrom/Loader)烧录;串口 1500000 8N1 + SSH(dropbear) | 验收清单:登录✓ dmesg 无异常✓ rknpu 驱动✓ media-ctl 有 IMX415 拓扑✓ 屏亮✓ 触摸有 event✓ |
| B6 | 摄像头出图:rkaiq 起 3A,v4l2 抓帧存图人工确认成像 | NV12 抓帧图正常曝光/色彩 |
| B7 | NPU 单项:ROCKIVA 人脸 demo 上板(检测/注册/1:N 检索) | 检测出框,检索返回正确 ID |
| B8 | 应用整合:door-guard 骨架 + LVGL 上屏 + 预览上屏 | 预览+UI 同屏,触摸可操作 |
| B9 | 人脸全链路:注册→识别→开门→日志 | 端到端 <1s,误识/拒识标定 |
| B10 | 指纹/读卡器接入 → 产品化裁剪(去调试包/只读根文件系统/数据分区分离/签名) | 按各自验收 |

> 决策记录(2026-09-17):**直接采用 Buildroot 作为唯一 rootfs 路线**(放弃 Ubuntu 过渡方案)。
> 依据:Buildroot 片段体系完整覆盖本项目全部需求——`lvgl.config`(自带 DRM 后端)、
> `multimedia/camera.config`(rkaiq)、`npu2.config`、`gpu/gpu.config`、`network/network.config`
> (dropbear)、`tools/gdb.config`,RKADK 包自动拉起 rockit/rkaiq 视觉链。
> 用户有开发基础,接受"缺包改配置重编 rootfs"的迭代方式,换取从第一天就是产品形态。

---

