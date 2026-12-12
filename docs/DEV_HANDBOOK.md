# K7 门禁项目 — 软件开发手册

> 面向:在本项目上做开发的任何人(WSL 侧 / VM 侧)。
> 上次更新:2026-11-14(restart 修复注记、sdk-patches 清单按目录实况校订;原文 2026-09-17)。
> 配套文档:`PROJECT_PLAN.md`(方案与里程碑)、`sdk-guide/README.md`(SDK 资源)、`docs/tech/FLASHING.md`(烧录)、`docs/tech/TOOLCHAIN.md`(WSL 交叉编译)、`docs/DEVLOG.md`(开发日志)。

---

## 1. 项目速览

- **目标**:RK3576 人脸识别门禁(LVGL 界面 + 自组 rknn 人脸识别 + 活体检测(反欺骗模型) + 预留指纹/IC 卡)
- **硬件**:KickPi K7(RK3576,6T NPU)+ 5 寸 MIPI 屏 F050008M01(720×1280,触摸 IC 随屏组装为 FocalTech/GT9xx)+ 官方 IMX415 摄像头
- **系统**:Buildroot 无桌面 Linux(内核 6.1,vendor 分支),LVGL 直跑 DRM,无 X11/Wayland
- **技术栈已定**:UI=LVGL;取流=自写 rkaiq 3A + V4L2(MMAP)→NV12 环形缓冲,上屏=RGA→DRM(不经 RKADK,官方应用层方案未采用,见 `sdk-guide/README.md` 顶部横幅);远程推流=统一推流层(services/stream,2026-12-11 拍板):WS 二进制 JPEG 快照(10fps,网页)+RTSP H264(:8554,20fps@720p,dlopen 缺库降级);**人脸=自组 rknn(RetinaFace 检测 + ArcFace 识别,rknn-toolkit2 转换,2026-09-21 起为主线)**(ROCKIVA 备选,本版 SDK 缺 rk3576 人脸模型);数据库=SQLite;联网=以太网(主)

---

## 2. 硬件事实(实测确认)

| 项 | 结论 |
|---|---|
| 摄像头接口 | **插在 cam2 口**(I2C 总线 8,地址 0x37,驱动实体名 `m02_b_imx415 8-0037`);cam0/cam1 口未插(探测 ID=0 属正常) |
| IMX415 输出 | 3864×2192 **RAW10**,4 lane,驱动版本 00.01.08;已确认在出流(曝光寄存器在写) |
| DPHY | `csi2-dphy3` 与 cam2 的 IMX415 配对 |
| 屏 | F050008M01 已点亮,DTS 已 include 屏 dtsi(PWM 背光 + 触摸 I2C) |
| 触摸 | **IC 随屏组装不同**:当前屏 FocalTech `fts_ts`(I2C0-0038→event1,Type-B MT);早期屏为 GT9xx@0x5D。DTS 两驱动共存自动适配;应用经 touch_evdev 自动探测(2026-09-18 实测) |
| WiFi/BT | SWT6621S(SDIO);**2026-12-11 起自建 buildroot v4-wifi 固件现役,WiFi 可用且为出厂主连路**(wlan0 静态 192.168.2.50,见 §3);eth0/eth1 并存 |
| 以太网 | GMAC 内核原生,正常 |
| 串口调试 | **1500000 8N1**(不是 115200) |
| NPU | `librknnrt.so` 在板 `/usr/lib`(6.6M);实测运行时 `api=2.0.0b0 drv=0.9.8`;6 TOPS 是 **int8** 口径,FP16 图会显著更慢(实测同一检测器 int8 320 输入 6.7ms vs F16 640 输入 178ms) |
| 相机输出格式 | NV12 **1280×720, stride=1280**(= 宽,紧凑排布;日志 `mainpath 格式 … stride=1280` 可直接确认) |
| 板上可用工具 | 有 `sqlite3`;**没有 python3**(板端脚本一律用 shell/sqlite3) |
| 板上时钟(2026-10-03 实测) | **RTC=2021-01-01,SNTP 未通,REALTIME 与 MONOTONIC 差 ~1.6e12ms**。健康/心跳/超时/帧新鲜度比较**必须 MONOTONIC**(now_mono_ms);混用 REALTIME 会把开机十几秒内全部健康服务误判为断流/心跳超龄(白屏+看门狗连环误伤已实锤,DEVLOG 2026-10-03 晚)。NTP 校时步进后结论不变 |
| 指纹 WAK(2026-10-03 实测) | GPIO 94 sysfs 可读,**静息=0**,应用启动自校准得按下=1(采样 12:0);`finger.wak_active_level` 默认 **-1=自动**(fp_provider wak_calibrate),产线已知极性可写 0/1 强制。按压→电平相关性仍待真人复测;等待已带 ~1s 电平直读兜底,边沿丢失不再卡死 |
| 指纹 WAK 双向不可信(2026-10-15 定性) | 克隆模组触摸前端两个方向都会说谎:①**未按压即翻转**(悬停/掠过,press_hold_ms=500 确认窗过滤);②**持续按压中自行掉回静息**——录入抬手只认电平会「未抬手即提示请再按一次」,已改双道闸(释放指示+GetImage 成像复核,`finger.lift_timeout_ms=10s` 兜底)。结论:**WAK 只能当唤醒沿用,「手指在不在传感器上」的事实源是 GetImage 确认码** |
| 显示/渲染硬件(2026-09-22 实测) | **VOP2**:6 plane(3 Primary+3 Overlay),crtc 100(720×1280 DSI)上空闲 Overlay 132(Esmart3)/148(Cluster0)均支持 **NV12+缩放**,zpos 0..7 可写、alpha/CSC 齐;**Esmart/Cluster 均无 90° 硬件旋转**(仅 rotate-0/reflect)→ 旋转靠 RGA。**GPU**:Mali-G52(libmali-bifrost blob,EGL/GLES/OpenCL 可用,**无 Vulkan**),当前未使用。**dma_heap**:/dev/dma_heap/reserved(CMA)+ system,可导 dmabuf 给 DRM |
| LVGL8 透明陷阱(2026-11-18 注:LVGL8.3 回退通道已删(B5-3),本条转历史存档) | ①`screen_transp` 运行时开关被编译宏 **LV_COLOR_SCREEN_TRANSP**(lv_conf.h)门控,宏不开则渲染脏区前被 bg_color(白)预填,ARGB fb 永不透明;②页容器 `remove_style_all` 本透明,页面"白底"实为 screen/display 层自带(lv_disp bg_opa 默认 COVER)——透明化须三层同改(ui.c scr+disp、navigator 页容器、dg_preview 透明页) |

---

## 3. 当前固件(2026-12-11 起板上现役=自建 buildroot v4-wifi;原厂 SDK 固件 20260917-B4 降为上一代基线留档)

### 现役:自建 buildroot 固件 v4-wifi(2026-12)

- 出处:homeserver SDK(k7-custom 分支,交付 Gitea tag `fw-v4.0-wifi-skw6621s`)——构建全流程与坑表的权威源在 k7-kernel-dev 技能与交付仓 `docs/2026-12-02-buildroot-firmware-build-record.md`,本手册不复述
- WiFi:Seekwave SKW6621S(SDIO `1FFE:6621`),模块 skw_sdio_lite/swt6621s_wifi/skwbt,S36wifibt-init 自启。**坑:os-release 版本串仍写 `k7-fw-v3.0-wifi-ap6256-...`——疑未随 v4 bump,验固件代际以 `lsmod`/`/sys/bus/sdio/devices/*/uevent` 为准**
- 网络栈:`/etc/network/interfaces` 只 source interfaces.d(仅 wlan0,ifupdown 起 wpa_supplicant);**eth0/wlan0 的 DHCP 归 S41 dhcpcd 主模式独管,全系统无 udhcpc**;静态 IP 走 `/etc/dhcpcd.conf`(现 wlan0=192.168.2.50,用户配置)。WiFi 配置(`/etc/wpa_supplicant.conf`+`/etc/dhcpcd.conf`)在 rootfs 上,**重刷即失需重配**
- 依赖面差异(v4 实测,2026-12-11):v4 **缺 `librockiva.so` 与 `libjpeg.so.8`**(只带 libjpeg.so.9),而 door-guard 二进制 NEEDED 这两个——已从 dg-toolchain sysroot `usr/lib64/` 补推板上 `/usr/lib/`(md5 `63547dba…`/`85c63a7d…`,权限 644/755)。**今后重刷 v4 后都要补推这两个**;其余(rknnrt/rga/rkaiq/drm/asound/sqlite3/openssl3/curl)板上全齐
- GStreamer/RTSP 面(v4 板上 gst-inspect 实测,2026-12-11):gst 1.22.9 全套,rockchipmpp/rtp/rtsp/rtponvif/udp/rtpmanager/kms+kmssrc 插件齐;**但 rootfs 不含 libgstrtspserver,且 v4l2 插件缺 libjpeg.so.62 加载失败(v4l2src 不可用)**——运行时注入 libjpeg.so.62.3.0+libgstrtspserver-1.0+rtspclientsink+test-launch 四件后,RTSP 推流(IMX415→rkisp-vir2→mpph264enc→:8554)端到端验收通过(与门禁应用相机互斥,验时临时停应用)。固件线已固化:homeserver k7-official-sdk commit `519140633`(fragment 启 `BR2_PACKAGE_GST1_RTSP_SERVER`)+`ffeabf425`(doorguard-overlay 注 libjpeg.so.62/test-launch),**下版整包固件原生带;下版出包前重刷 v4 须随上条两项一并重推这四件**。**产品化已落地(2026-12-12,49239fd)**:应用进程内 appsrc→mpph264enc→rtspserver :8554(services/stream/rtsp_sink),与门禁应用共存不再互斥;digest 鉴权 fail-closed(rtsp.enabled 默认开=12-12 用户拍板改,口令空=拒绝起听,权限走 role+permissions 点号模型);观看会话上限 2+裸连接软顶 8;libgstrtspserver dlopen 探测降级,库缺席应用照常加载;注入件 1.22.9 与链接版同版已核;CPU 实测空闲 22%→拉流 38%(+16% 单核)。上一代 B4 小节的「预置 RTSP server」是 B4 口径,对 v4 不适用
- 分区:**/userdata 是 rootfs 内目录,非独立分区**(模型落 rootfs,重刷连模型一起没);/var/log 为 tmpfs(日志不跨重启);无 lv_demo;新增 pulseaudio/dnsmasq/chrony
- 疑点脚本确认无害:S99-auto-reboot 仅当 `/userdata/rockchip-test/` 存在才动作(板上无此目录);S01log-guardian=磁盘满时截日志
- 串口现 **COM10**(旧 COM19 已失效,重插编号会变);root 密码重刷后为用户自设(不入仓),WSL 公钥已装免密(2026-12-11)

### 上一代:原厂 SDK 固件 20260917-B4(留档,交付物仍可回刷)

- 位置:仓库 `deliverables/firmware/20260917-B4/`(update.img 一键包 + 分区五件套 + parameter.txt + md5sums)
- **烧录前必做**:`md5sum -c md5sums.txt`
- 烧录方式:①RKDevTool"升级固件"选 update.img;②"下载镜像"按地址表(见包内 README)——**改 DTS 后只需刷 boot 分区**
- **本版已知缺口**:
  1. recovery 分区为空(构建耗时长已延后)
  2. 板载 WiFi 驱动缺失(厂家 wifibt 脚本 bug,见 §8;联网用以太网)
  3. **ROCKIVA 只带了前级检测模型**(`/usr/lib/object_detection_v3_cls8.data`),
     人脸模型缺失 → `ROCKIVA_FACE_Init` 返回 -1。实测(2026-09-18,板上 strace)
     它要 `/usr/lib/face_landmark5.data`、`face_quality_v2.data`(之后还有识别模型);
     从 SDK `external/iva/librockiva/rockiva-rk3576-Linux/models/rockiva_data_rk3576/`
     拷入 /usr/lib 即可(应用降级不崩,只记 `vision_backend=ERROR` 继续跑)。
     **下一版固件(B10)应在 buildroot IVA 包里补全,别让运维手工拷模型**(2026-11-18 注:ROCKIVA 已降备选后端、主线自组 rknn,本缺口不再排期,留档)
- rootfs 内已预置:LVGL(+demo 自启,后续换 door-guard)、ROCKIVA(含模型)、RKADK、rkaiq、rknpu2、GStreamer+RTSP server、SQLite、dropbear、chrony、gdb 调试链

### B5 验收状态

| 项 | 状态 |
|---|---|
| 启动/串口/登录 | ✅ |
| 屏幕点亮 + 触摸 | ✅(LVGL demo 自启验证) |
| IMX415 探测/出流 | ✅(cam2, 3864×2192 RAW10) |
| ISP 节点定位 / 抓 NV12 帧 | ✅(见 §5;mainpath /dev/video51) |
| rknpu 驱动确认 | ✅(NPU 实测见 §2/§5) |
| 以太网 / SSH | ✅(dhcpcd 手动拉起+dropbear;自动配网待固件) |

---

## 4. 板端速查

- **网络(2026-10-14 起路由器直连 DHCP;2026-10-20 起地址稳定)**:镜像里 `/etc/network/interfaces` 的静态 .100 已注释成保底备注;出厂 `default.json` 即 `net_mode:"dhcp"`。**开机偶发"连不上"的根因是 buildroot 双 DHCP 栈赛跑**(S40 ifup 的 udhcpc 与 S41 dhcpcd 同管 eth0,client-id 不同=路由器两个租户互踢,且租约不持久→地址逐次漂移 .96→.98→.95)。已由 S60 `net_govern()` 根治:dhcpcd 停、udhcpc 独管 eth0 并以 `-r /userdata/doorguard/last_ip` 请求上次地址,**实测连续重启 IP 稳定**(当前 192.168.2.95)。DHCP 事件因 `-S` 进 syslog(`/var/log/messages`),排障先看它。mDNS `doorguard.local` 仍是稳定入口:连不上先在 Windows 侧 `ping doorguard.local` 拿新 IP(WSL 侧 mDNS 不保证解析),再核对 env/env.sh 的 DOORGUARD_IP。**注意:S60 治理只随 restore-app.sh/dg-deploy 分发,自建固件如收编应用层必须把本版 board/rootfs-overlay 带进 buildroot overlay,否则重刷退回双栈**。**2026-12-11 v4 固件起双栈病理不再适用**:v4 网络栈=interfaces.d 仅挂 wlan0(ifupdown+wpa_supplicant)+S41 dhcpcd 主模式独管 eth0/wlan0、全系统无 udhcpc;S60 `net_govern()` 已改为「`pidof udhcpc` 不存在即跳过治理」(commit 335f721,板上实证:治理行"未发现 udhcpc…跳过"、dhcpcd 4 进程存活、wlan0 静态 .50 不掉)。板现址=wlan0 静态 192.168.2.50(用户配 dhcpcd.conf;**doorguard.local DNS 已过期失效,不再可用**)
- **SSH**:`root` / 密码 **已脱敏**(2026-11-14 入库分层:口令在开发机记忆与本地 DEVLOG,不进公开仓;WSL 公钥已装,`dg-deploy` 免密)。注意 dropbear 主机钥**不持久化**,板子重启/重刷后 key 会变 → 开发机先 `ssh-keygen -R <板IP>` 再连(板换新 IP 后,旧 IP 的 known_hosts 条目同样要先删);**脚本化推板前还须 `ssh-keyscan -H <板IP> >> ~/.ssh/known_hosts` 预播种**,否则 dg-deploy 卡死在 ssh 交互确认(2026-10-20 实踩)
- **重刷/裸板后恢复应用层**:`bash board/restore-app.sh [板IP]`(WSL 侧跑)。应用层**不烘进固件**,重刷即归零,此时 `dg-deploy` 用不了(它只做已装应用的 A/B 换槽);首次安装走这个脚本(幂等),之后日常改码再用 `dg-deploy`
- 串口 **1500000 8N1**(不是 115200);dropbear 拒绝空密码;现 **COM10**(2026-12-11 实测,旧 COM19 已失效)
- **走查/取证工具**:仓库 `tools/board-walk/`(注入库/七页走查脚本/CPU 采样/导图,README 含坐标表与编译命令);LVGL 走查方法论与坑见该 README + `docs/superpowers/specs/2026-09-26-useredit-crash-debug.md` §8
- **应用侧单帧导图**:`DG_WALK_DUMP_DIR=<dir>` 启动后 `touch /tmp/dg_shot` → `<dir>/dg_screen.raw`(720x1280×4B)

```bash
dmesg | grep -i imx415        # 传感器探测/出流状态
ls /dev/video* /dev/media*    # 媒体节点(media0~8:多个 rkcif 实例 + ISP 等)
for m in /dev/media*; do echo "== $m"; media-ctl -d $m -p 2>/dev/null | grep -E "^driver|imx415|rkisp" | head -3; done
dmesg | grep -i rknpu         # NPU 驱动
ip a; ps | grep dropbear      # 网络/SSH
cat /sys/class/backlight/*/brightness   # 背光
cat /proc/bus/input/devices | grep -iA3 'fts\|goodix'  # 触摸(看实际枚举出的 IC)
/etc/init.d/S60doorguard {start|stop|restart}   # 应用自启服务;日志 /var/log/door-guard.log
#   restart 已修复可用(2026-10-14 commit 2b9fdc0:stop 末尾 trap '' TERM + 逐 pid 杀并
#   排除 $$/$PPID;旧"killall 兜底误杀调用者"的坑见 §8)
bash board/restore-app.sh               # 重刷/裸板后恢复应用层(幂等,见 §4)
grep -E "HOLDER|VISION" /var/log/door-guard.log | tail -30   # 模块状态表 + 视觉后端
DG_IVA_LOG=3 /root/door-guard     # 前台跑并开 ROCKIVA 日志(看它找哪个模型文件)
ls /usr/lib/*.data                # ROCKIVA 模型(缺人脸模型时 FACE_Init 返 -1)

# ---- 自组 rknn 路线(2026-09-21 起主线)----
ls -lh /userdata/doorguard/models/          # 视觉模型(持久分区;A/B 升级不丢)
/root/npu_probe /userdata/doorguard/models/*.rknn   # 探针:张量规格+试跑+压测
#   DG_NPU_BENCH=30 /root/npu_probe <model.rknn>     # 压测 30 次取稳态耗时
/root/rknn_det_test <model.rknn> <raw_rgb_320x320x3> 0.5   # 检测链路离线对拍
/root/rknn_rec_test <rec.rknn> f32 a.raw b.raw c.raw       # 识别链路(余弦自检)
/root/rknn_rec_test bench   # 余弦内核标量 vs NEON 对拍(2000×512,不加载模型)
grep -E "rknn 就绪|检出|1:N 最高分|录入取特征" /var/log/door-guard.log | tail -20
# 特征口径(换模型必改,否则命中被屏蔽——有意安全阀;DB 已冻结,改 JSON):
#   编辑 /userdata/doorguard/cur_config.json 的 face.model_tag 为新口径
#   (如 "rknn-arcface-r50-v1"),重启生效
```

**板端路径备忘**:应用 DB `/var/lib/door-guard/door-guard.db`;现用配置
`/userdata/doorguard/cur_config.json`(DB device_config 已冻结,新配置只进
JSON,`face_model_tag` 遗留键以 cur_config.json 的 face.model_tag 为准);
视觉模型 `/userdata/doorguard/models/`。

注意:rootfs 裁剪过,缺什么工具优先想"buildroot defconfig 里没开",回 VM 加配置重编,不要板端乱装。

---

## 5. 摄像头子系统现状(重要,接手必读)

- 板上有 **8 个 /dev/mediaX**,是 RK3576 的多 rkcif 实例 + ISP 等混排,**别假设 media0 就是摄像头**
- **已定位(2026-09-18 B6)**:IMX415(cam2 口,实体名 `m02_b_imx415 8-0037`)→ rkcif → **rkisp-vir2 = /dev/media5**,mainpath = **/dev/video51**;实体名查法 `cat /sys/class/video4linux/v4l-subdev*/name`
- 两条取流路径:
  - **rkcif 直采**:RAW10 裸帧(无 3A),仅用于验证传感器出图
  - **rkisp + rkaiq 3A**:正式成像路径,**已打通**(door-guard 在用):V4L2 单平面 NV12 1280x720 → RGA 旋转90 → 双出口:①转 XRGB → LVGL 软渲染(降级态,26~30fps);②**NV12 写 dma-heap 池 → VOP2 video plane(Overlay 132)硬件合成直通(2026-09-25 重启落地,主线态:DG_UI_PLANE=1)**——LVGL9.5 内建逐脏区透明擦除(lv_refr.c 对带 alpha display),8.3 透明擦除缺失根因已除;实测 fps 29~30、整机 CPU 28.0%(软渲染)→~21%(直通,与 v8 基线 20.9% 持平)。**时序契约(必守)**:video plane 的 atomic 提交前必须 `lv_linux_drm_wait_flip` 等驱动挂起 flip 完成,且用**阻塞 commit**(NONBLOCK 排队会把驱动 flip 挤成 EBUSY——失败的 flip 不入队,驱动 flush_wait 的 poll 永久等不到事件=主循环卡死 12s 被看门狗杀,无 core 静默死)。plane 直通关闭=自动降级软渲染(DG_UI_PLANE_FORCE_FAIL=1 可演练)。视觉(NPU)走 NV12 CPU 指针路径不变。⚠️ 3 个死坑:uAPI2 参数是传感器实体名(非 media 节点,传错段错误);aiq2.lock 死锁需"取流线程与 prepare 并发会合";librga 成功码有两个——详见 door-guard/modules/camera/README.md
- **拔相机(实体缺失)会让应用秒退(2026-10-13 实测)**:holder 里 camera 本是
  Required: No,但 `rk_aiq_uapi2_sysctl_init` 在 sensor 实体不存在时**库内空指针
  崩溃**带走整个进程(rc=139 秒退,与上面"传错实体名段错误"同族)。治理:S60 启动
  前判 `/sys/bus/i2c/devices/8-0037/driver`(DT 恒枚举设备节点,模组插上才绑驱动),
  不在位自动 `DG_AIQ=0` 裸流(指纹/IC 各自降级不受影响);正式修法
  (cam_init_thread 预检实体存在再决定走不走 3A)待做
- door-guard 相机链路开关与环境变量见 `door-guard/modules/camera/README.md`

---

## 5.5 WSL 宿主开发依赖(闲时任务新增,2026-09-18)

| 依赖 | 用途 | 安装 |
|---|---|---|
| libsdl2-dev | PC 模拟器显示(已有) | apt |
| libsqlite3-dev | 宿主跑 storage 单测 | apt(本次安装) |
| libssl-dev | 宿主跑加密单测(已有) | apt |
| sqlite3 CLI | schema/数据校验 | apt(本次安装) |
| xdotool | 模拟器交互走查(合成点击) | apt(本次安装;LVGL 30ms 采样会丢快点击,分步操作) |
| node/npx + lv_font_conv | 重新生成中文字体(门禁标签变更后跑 ui/font/gen.sh;生成产物已入库,日常无需 node) | nvm 已有 |
| 字体源 | /usr/share/fonts/truetype/droid/DroidSansFallbackFull.ttf(CJK)+ DejaVuSans(Latin);**Droid 无 ASCII 字形,必须双字体** | 系统自带 |

## 6. 编译环境(编译 VM)

> **2026-12-11 注:固件/内核全量编译已迁 homeserver** `/mnt/build/src/k7-official-sdk`(k7-custom 分支,k7-kernel-dev 技能为权威);本节 VM 流程留作历史参考(VM 侧旧 SDK 拷贝状态未复核)。


| 项 | 值 |
|---|---|
| SDK 路径 | `~/Linux/rk3576/Rk3576-SDK/rk3576_data/rk3576-linux-2026091008` |
| SDK 分支 | `k7-door-guard-dev`(基于厂家 HEAD `f06400239`) |
| 设备 defconfig | `rockchip_rk3576_kickpi_k7_buildroot_defconfig`(已绑 doorGuard) |
| Buildroot 配置 | `buildroot/configs/rockchip_rk3576_kickpi_k7_doorGuard_defconfig` |
| Buildroot 输出 | `buildroot/output/rockchip_rk3576_kickpi_k7_doorGuard/` |
| 产物 | `output/firmware/`(分区镜像);update.img 用 `RK_UPDATE=y ./build.sh firmware` 打包 |
| ESP32 模板(复用 tasker/event_bus/holder) | `/home/olwhistle/dockerNow/esp32/programs/ovs`(WSL 本地;映射表见 skill references/architecture.md) |
| 中枢仓库 | **origin** = GitHub `git@github.com:0lwhistle/doorguard.git`(2026-09-18 起,源码主仓);**gitea** = `ssh://git@<homeserver-ip>:222/olwhistle/k7_rk3576.git`(历史归档,唯一含固件/工具链大文件的远程,勿 force push 覆盖;真实地址见本地层) |

### 常用命令

```bash
./build.sh                      # 全量(all,断点续建,已完成阶段秒过)
./build.sh kernel               # 只编内核(改 DTS 后用,增量分钟级)
./build.sh firmware             # 打包分区镜像
RK_UPDATE=y ./build.sh firmware # 打包 update.img
./build.sh rootfs               # 只编 rootfs(改 buildroot 配置后用)
```

### 环境适配点(全部已固化,重装系统/换机时照做)

1. **python2 垫片**:`/usr/local/bin/python2` → `#!/bin/sh exec /usr/bin/python3 "$@"`(u-boot 检查需要)
2. **SDK 归属**:`chown -R olwhistle:olwhistle <SDK>`(构建系统内核阶段会 `sudo -u #1000` 降权,root 属主会 Permission denied)
3. **gcc-13 影子**:`/usr/local/bin/gcc|g++ → gcc-13|g++-13`(buildroot HOSTCC 硬编码 `gcc`,而系统 GCC 15 对 host 包过严)
4. **`FORCE_UNSAFE_CONFIGURE=1`**:每次 `./build.sh` 前带(host-tar/mtools 拒绝 root)
5. **swap**:/swapfile-4g(4G,重启后需 `swapon /swapfile-4g`,内存 7.2G 防编译 OOM)
6. **依赖包**:libgmp-dev libmpfr-dev libmpc-dev libelf-dev 等(apt 装过)

### SDK 修改管理(纪律)

- 一切 SDK 改动提交在 `k7-door-guard-dev` 分支
- 每次修改后:`git format-patch f06400239 -o <repo>/sdk-patches/` 导出补丁进本仓库
- 目前补丁(**8 个**,以 `ls sdk-patches/` 实况为准):**0001** buildroot 新增 K7 门禁定制配置 doorGuard;
  **0002** doorGuard 增加 IVA 人脸方案/GST-RTSP 推流/SQLite 包;**0003** device+kernel 绑定 doorGuard
  buildroot 配置、K7 使能 5 寸 MIPI 屏;**0004** 显式关闭已废弃的 HOST_GDB_PYTHON(规避 legacy 检查);
  **0005** host-cmake 修复 GCC15 下 cmcppdap 缺 cstdint;**0006** rkadk 补丁——无 .git 环境也生成
  version.h;**0007** rkadk version.h 无条件生成(buildroot local 包不打补丁、直接改源);
  **0008** rkadk configure_file 移出 if(EXISTS .git),确保 version.h 必生成

### 踩过的坑(按报错特征索引)

| 报错特征 | 原因 | 解法 |
|---|---|---|
| `Your python2 is missing` | u-boot 检查 | python2 垫片(见上 1) |
| `Permission denied` 写内核目录 | 构建降权 uid1000 | chown SDK(见上 2) |
| `gmp/mpc header is missing` | 内核宿主工具 | apt 装 dev 包(见上 6) |
| `legacy configuration in .config` | HOST_GDB_PYTHON 已废弃 | 补丁 0004(显式 unset) |
| host-cmake `uint32_t has not been declared` | GCC15 + cmcppdap | 补丁 0005 |
| host-m4 gl_xlist 隐式声明 | GCC15 过严 | gcc-13 影子(见上 3)+ 删旧 build 目录 |
| host-tar `should not run configure as root` | root 构建 | FORCE_UNSAFE_CONFIGURE=1 |
| rkadk `version.h` 找不到 | 无 .git 不生成 | 补丁 0006/0007/0008(见上补丁清单) |
| 系统内存持续 100%,shell 都 fork 不出 | buildroot -j 自动打满 | 正常现象,等;或加 swap |

---

## 7. 开发工作流

- **代码流转只经 git(2026-11-18 勘误,现行)**:Windows 克隆(`Desktop\doorguard\doorguard`)改码 → commit+push **origin**(`git@github.com:0lwhistle/doorguard.git`,master)→ WSL `/home/olwhistle/doorguard` pull → `dg-build`+`dg-deploy` 推板;push 被拒不带 merge 时 `git pull --rebase`;收尾两端 `git rev-parse HEAD` 对账。**VM 仅承担 SDK 全量固件编译(§6),不再是应用主编译机**——旧「WSL 写码→push→VM pull 编译」提法作废
- **全局剧本路由(2026-11-18)**:命中 work-playbooks 剧本卡(PB1 开发/PB2 调试/PB5 发布部署/PB7 服务器运维)时,领域规范以本手册+door-guard-dev 技能为唯一权威源:OTA 发版=§7.4(PB5 通用验收仅作补充),Windows 备用推板=§7.1,板访问=§4
- **独立验收(强制,2026-12-12 用户拍板)**:实现者不得自证通过;每轮验收/测试/走查由**未参与实现的新子智能体**执行——独立重跑构建/全量测试、构造边界反例、检查测试是否放水,输出 PASS/FAIL + 可重跑命令与真实输出,只读不改代码(细则=door-guard-dev 技能 §2)。交付的验收勾选必须引用该验收者的结论与证据
- **文档权威层纪律(doc-authority,2026-11-18)**:改对外契约(配置键/事件/端点/路径/删模块)动手前 `doc-authority.sh scan <旧符号>` → 销账 → 收尾 `verify` exit=0 + `log` 记账(协议正文见 `~/.agents/skills/doc-authority/`;项目配置=仓库 `.agents/skills/door-guard-dev/references/AUTHORITY.md`);全量 P-A 审计节奏≈每 20 commit 或两周一次
- **web 前端构建流转**:前端(`services/web/frontend/`)只能在 WSL 权威克隆构建(npm 无网须先 `npm ci`;node 须 nvm24 显式 source):Windows 提交源码 → WSL pull 构建 → WSL commit 产物;禁止 Windows 侧 npm install
- ⚠️ **Gitea 已停更(2026-09-18 历史重写)**:为上 GitHub,固件/工具链大 blob 已从历史剥离,
  本地与 Gitea 历史分叉。**VM 勿直接 pull gitea**(会撞回旧历史);等 VM 能直连 GitHub 后
  `git fetch origin && git reset --hard origin/master` 一次性切换。Gitea 旧历史是固件镜像
  (update/rootfs/boot.img 等)唯一异地副本,保留勿覆盖;换机取镜像从 Gitea 或本地盘
- **WSL 快速循环**(door-guard 应用):`source env/env.sh` → `dg-build` → `dg-deploy -r <板子IP>`;
  工具链安装/更新 `dg-tc-install`;技术细节见 `docs/tech/TOOLCHAIN.md`。
  `dg-deploy` 三档:`-all`=资源+程序(默认;S60/rootfs-overlay 变更后或首次必用) / `-app`=只走 OTA 槽(日常改码) / `-res`=只推语言包;web 前端编译进 app,无独立升级件
- SDK(19GB)**只在 VM 存一份**;SDK 改动走分支+补丁(见 §6)
- 板端部署:scp 可执行文件 / buildroot 包;固件迭代走"增量编译 → 只刷对应分区"
- VM 大文件纪律:任何 >1GB 产物 md5 连读两次一致才算有效;传输用流式
- **sysroot 重导出注意**:`buildroot/output/<cfg>/staging` 是**绝对路径软链**(指向 host/…/sysroot),
  直接 `tar czf … staging` 只会打进链接本身(WSL 解压仅 276 字节)。必须:
  `tar czfh doorguard-sysroot.tar.gz --exclude='./dev' -C <output>/<cfg>/host/aarch64-buildroot-linux-gnu/sysroot .`

---


### 7.1 Windows 侧推板(WSL 到板网络不通时的备用路径,2026-09-27 实测)

- 前提:WSL 的 ssh 私钥已拷到 Windows ~/.ssh/(git bash 可直连 root@192.168.2.95;WSL→板直连在新网段同样实测可达,2026-10-14)
- **2026-09-29 起构建目录默认在 WSL ext4**(env.sh 自动 export):交叉产物在
  `~/dg-build/aarch64-<仓库路径哈希>/door-guard`,宿主测试/PC 模拟器在
  `~/dg-build/{tests,pc}-<哈希>/`(两克隆各一份缓存不串)。dg-deploy 默认直取
  DG_BUILD_DIR;Windows 侧备用推板从这里把产物拷到 /mnt/c 改 .exe。盘内
  door-guard/build/door-guard 旧产物会被 dg-build 自动清掉(防推旧包),别再
  指望盘内 build/ 有新产物
- 产物:/home/olwhistle/doorguard/door-guard/build/door-guard 拷到 Windows 真实路径
  (/mnt/c/...);git bash 的 chmod 对 NTFS 无效,拷贝后缀改 .exe 即可过 dg-deploy
  的可执行检查,export DOORGUARD_BIN=C:/...(dg-new.exe)
- CRLF 大坑(实测致 reboot 后应用起不来):Windows 工作区 core.autocrlf=true,
  shell 脚本 checkout 即 CRLF,scp 上板后 shebang 带 
 无法执行(报 required file
  not found,且 /var/log/door-guard.log 都不会生成)。已三重防护:.gitattributes
  强制 board/rootfs-overlay、env/bin、*.sh 为 LF;dg-deploy 上传 S60 前强制
  tr -d '
';手工推文件一律先 tr -d '
'。推板后务必重启一次验证 S60 可执行
- git bash 的 /tmp 与 WSL 的 /tmp 是两个目录;跨侧中转文件放 /mnt/c 真实路径
- **ssh 远端跑 `S60doorguard restart`**:2026-10-14(commit 2b9fdc0)已修——stop 末尾
  兜底改逐 pid 杀并排除 $$/$PPID + `trap '' TERM`,restart 不再自杀(历史教训:旧
  `killall` 兜底按脚本名匹配,连调用者父 shell 一起 TERM,start 执行不到,2026-10-11
  实测)。现在可直接 restart;稳妥起见仍可拆 stop、start 两条
- dg-build 链接失败时 build/door-guard 保持旧产物,推板前核对版本串/md5

### 7.2 局域网访问(2026-10-14 随路由器直连更新)

- web 上位机:http://<板IP>(默认 80,非 root 回退 8080 时加端口)。板端 mDNS 通告
  功能仍在(开机日志「mdns 通告完成」),但 Windows 侧 doorguard.local 的 DNS 记录
  已过期失效(2026-12-11)——**现行以 IP 直连为准** http://192.168.2.50,板 IP 以
  `/etc/dhcpcd.conf`(wlan0 静态)为准,变更后同步 env/env.sh 的 DOORGUARD_IP
- **2026-12-12 板端实测 web=80**(cur_config `web=80`;8080 不监听):`http://192.168.2.50/`
  返回 200;新 UI 上线判据 = `/assets/app.css` 含 `--primary: #2563eb` 且 `index.html`
  无 `user-scalable`。WSL 侧若 `no route to host` 而 Windows 侧 ping/ssh 正常,改
  Windows 侧 curl/ssh 或按 §7.1 走手工 OTA。
- 板网络现状(v4,2026-12-11):wlan0 静态 192.168.2.50(用户配 /etc/dhcpcd.conf);
  **Seekwave 驱动带 wlan1 副口(p2p 用,无 IPv4,不会被主接口规则误选)**;用户
  dhcpcd.conf 的 wlan0 static 块与 cur_config `net_*` 是**双事实源**:web 静态生效后
  dhcpcd.conf 块仅在重启时被 dhcpcd 先应用、再被应用侧 net_cfg 开机装配覆盖,终态以
  cur_config 为准,排障时两边都要看。**多口主从(2026-12-12 注)**:dhcpcd 按 ifindex
  给 metric(eth0≈3002 < eth1≈3003 < wlan0≈3004)——插线即抢走默认路由,UI/web/mDNS/
  图标整体一致跟到有线,拔线 5s 内回落 wlan0;**UI 静态配置绑定"当时的主口"而非固定
  网卡**(插线开机后装配目标会变成 eth0,同 IP 已被其他口持有会被
  net_cfg_dup_scan 拒绝);mDNS 仅从主口通告——双口跨网段时另一侧客户端拿到的通告
  地址不可达(同 L2 无碍,产品单 LAN 场景可接受)
  eth0 无线缆由 dhcpcd 待命;net_cfg 开机按 cur_config.json → default.json 的
  network 段应用(现无覆盖,出厂 dhcp)。2026-09-27 之前的「Windows ICS 纯静态、
  切 DHCP 必失联」约束已随环境切换作废。**UI/web 配网 × v4 已实测(2026-12-11 受控
  往返,同 IP 静态→切回 DHCP)**:①静态路径全链通——`[NETCFG] 应用网络配置(static
  wlan0)` 选口修复实证生效(旧规则会选 eth0)、dhcpcd -x 正确移出管理、地址/持久化/
  回读全对,ssh 同 IP 全程不断;②**语义冲突(非 bug,双事实源固有)**:UI 切"DHCP"
  后 `dhcpcd -n` 重新纳管 wlan0,dhcpcd 会按 /etc/dhcpcd.conf 的 wlan0 static 块把
  地址重新钉回 192.168.2.50(reason=STATIC)——UI 显示 DHCP 模式但实际地址被固件
  配置钉死;想要真 DHCP 须先移除 dhcpcd.conf 的静态块,想要静态则现状自洽
- **WiFi 配网凭据**:`/userdata/doorguard/wifi_networks.json`(600,上限 8 条,
  `[{"ssid","psk"}]`)是**唯一事实源**;`/etc/wpa_supplicant.conf` 出厂块仅 app
  起来前兜底,应用启动后全量推送取代之。重刷 rootfs 即失(与 WiFi conf/模型同批);
  首跑(文件不存在)会先从 supplicant 导入现网,不会清空断网
- **WiFi 管理入口**:web `GET /api/wifi`+scan/join/DELETE,设备端 page_wifi;
  join/remove/scan 均异步入队(202),结果回 GET 拉。join 目标连不上会自动回退
  已存网络(select 后 `enable_network all`);排障时 `wpa_cli -i wlan0 status`
  与存储文件对看,psk 永不出 API

### 7.3 板上 UI 走查环境(2026-09-28 实测定版)

- **2026-12-12 UI v2 坐标**:`tools/board-walk/README.md` 已更新——主页菜单/验证
  =(189/531,1188);菜单 用户/设备/门禁/记录=(194/526,326|650);返回统一左上
  (91,48);设备管理 10 行 y=176+i*96+48;用户行首=(360,144)、添加=(668,52)、
  翻页=(275/445,1232)。设备管理 10 行×96、用户 6 条/页、菜单 308×300。
- **组件**:tools/board-walk/(注入库源码 dg_touch_inject.c、取帧脚本、
  perf 工具);板上持久目录 /root/dg_walk/(注入库 .so + walk 脚本),
  WSL 侧 /root/dg_walk/(历史截图/编译产物)。
- **搭建**:注入库在 WSL 用 dg-toolchain 编(`aarch64-none-linux-gnu-gcc
  --sysroot=$SYSROOT -shared -fPIC -O2`,细节见 tools/board-walk/README),
  经 /mnt/c 中转 scp 上板(WSL 到板网络不通)。带 `DG_WALK_DUMP_DIR=
  /root/dg_walk LD_PRELOAD=/root/dg_walk/dg_touch_inject_v4.so` 拉起应用
  即走查模式;触摸命令写 /tmp/dg_touch(`P x y`/`R` 逐行追加),帧导出
  `touch /tmp/dg_shot`。
- **走查↔生产切换**:板上 /root/dg_walk/walk_start.sh(停 S60→重拉
  rkaiq→带注入拉应用)/ walk_stop.sh(killall→S60 正常拉起),两脚本
  已随 2026-09-28 会话放板上。
- **脚本时序铁律(2026-09-28 实测)**:①方式选择弹窗 5s 超时——UID 确认
  到点「密码」间隔用 `sleep 2`(walk_login v7 的 sleep 8 会让登录静默
  失败回主页,walk_pages3 才是对的);②**菜单 15s 无操作自动回主页**——
  多页走查必须单趟脚本内一口气完成,ssh 分步交互必被超时打断;③弹窗键盘
  键入全速写(tap 后 sleep ≤0.05)。
- **取证以日志为准**:`grep '\[PAGE\]' /var/log/door-guard.log` 是导航
  真值(/tmp/dg_inject.log 是注入时间线);帧导出在 DIRECT 双缓冲交替时
  可能取到旧帧,截图与日志矛盾时信日志。raw→png 用 PIL
  `Image.frombytes("RGB",(720,1280),data,"raw","BGRX")` 半尺寸直读。
- **测试账号**:走查账号见本地层记录,口令不入仓;产线/交付前必须删除
  板库走查账号(role=1 管理员,auth_flags=5)。

### 7.4 固件自动升级(MQTT OTA)生产部署(2026-10-15 定版,板上全链实测)

> 完整技术细节(两侧实现/硬契约/验收成果/运维手册)= `docs/tech/MQTT_OTA.md`;本节只留部署速查。
> **主从声明(2026-11-18)**:OTA 发版的唯一领域权威源=本节(点分 tag 铁律+回滚清 retain);work-playbooks PB5 发布部署卡的通用验收仅作补充,与本章冲突时以本节为准。

- **服务器组件**(homeserver `<homeserver-ip>`,内网地址不入公开仓,docker,`--restart unless-stopped`):
  - `mosquitto-doorguard`:eclipse-mosquitto:2,端口 1883,账号 `doorguard`,
    口令只在服务器 `/opt/mosquitto/config/dg.pass`(600 root);配置/数据/日志
    挂 `/opt/mosquitto/{config,data,log}`。注意 **passwd 文件属主须 1883:1883**
    (实测 root:600 会让 mosquitto 循环崩溃 exit 13)。
  - `nginx-doorguard`:nginx:alpine,端口 8088 → 只读挂载 `/opt/doorguard-fw`
    (静态直出,定长 Content-Length,满足 ota_http 硬契约)。
  - 服务器 ssh:root 免密已配(WSL 公钥经 sudo 写入;root 密码登录不可用;
    服务器各账号口令另册管理,不入仓)。
- **板端配置**:`/userdata/doorguard/cur_config.json` 增 `mqtt` 段
  (enabled/uri=mqtt://<homeserver-ip>:1883/topic_prefix=doorguard/账号口令)+
  `network.ota_auto_update: 1`;改后 S60 **stop/start 拆两条**重启。
- **发版**:`source env/env.sh && dg-build -c`(版本注入须 -c)→ `dg-ota-publish`
  (env/bin/,点分校验+上传+retained 公告一条龙;broker 口令全程留在服务器侧)。
  发版须打点分 tag 或 `--version x.y.z`——git describe 哈希/同点分重发都不会
  触发升级。
- **验收链**:服务器 `mosquitto_sub -t doorguard/status` 见 online(retain)→
  板日志 `[OTA-UPD] 发现新版本→立即下载→暂存就绪` → `readlink /root/door-guard`
  换槽且 sha256 与产物一致 → `doorguard/ota/state` 终态 staged;升级后重收
  retained 公告应「不比当前新,忽略」(无升级循环)。
- **暂存清单铁律(2026-12-11)**:`ota_watch` 只消费**同时带 `.sha256` 清单**的
  `ota_staged.bin`;scp 中断留下的截断包缺清单即丢弃。旧实现在无 sha 时也直接
  装槽,曾把 A/B 双槽先后覆盖成残包(主循环卡死、需整机重启清 ISP)。手工推板
  必须 bin → `.sha256` → `.ver` 三步齐全。
- **回滚演练注意**:发坏包测回滚时,**公告被消费后立即清 retain**
  (`mosquitto_pub -r -n -t doorguard/ota/version`)——否则 FAILED 后重启的进程
  重收 retained 坏公告会反复下载形成循环。

### 7.5 公网 OTA 部署(雨云服务器,2026-11-21 起主用;内网 homeserver 保留备用)

> 定位:产品外网环境的 OTA 通道。设备代码零改动(mqtt.uri 指向公网即可);
> 发布侧经环境变量切换目标,`dg-ota-publish` 一条龙两端通用。

- **服务器**:ssh 别名 `rainyun-ota`(~/.ssh/config:IP/端口 60222/用户 ops/密钥
  cloud_ops;服务器同机跑 1Panel 生产服务,**勿动 openresty/gitea/rustdesk/frps**)。
  系统级 mosquitto(1883)+docker `nginx-doorguard`(8089)。
- **端口口径**:分发=**8089**(非内网 8088——雨云 8088 已被另一项目 OFD 的
  python http.server 占用,8088 不可动);broker=1883(与内网口径一致)。
- **mosquitto 基线(2026-11-21 收紧)**:`allow_anonymous false`(原 true,
  原为另一项目 ofd.conf 所设);账号 `doorguard`(口令只存服务器
  `/opt/mosquitto/config/dg.pass`,600 root,发布侧经 `sudo cat` 读取);
  ACL=doorguard 用户仅 `doorguard/#`;保留 ofd 账号(仅 ofd/updates)。
- **分发**:`/opt/doorguard-fw`(属主 ops,发布 scp 直写)+ nginx 容器只读挂载
  8089→80;硬契约同内网(定长 Content-Length/Range 206 断点续传,已实测)。
- **发布侧**(env/env.sh 2026-11-21 起缺省=公网):`DG_FW_HOST=rainyun-ota`/
  `DG_FW_PORT=8089`/`DG_FW_PUBLIC_HOST=103.236.53.238`(公告 URL 主机名与 ssh
  别名解耦——设备解析不了 ssh 别名)/`DG_MQTT_PUB_INNER=系统 mosquitto_pub+
  sudo cat dg.pass`。内网回退=显式覆盖:`DG_FW_HOST=root@<homeserver-ip>
  DG_FW_PORT=8088 DG_FW_PUBLIC_HOST=<homeserver-ip> DG_MQTT_PUB_INNER="docker
  exec mosquitto-doorguard mosquitto_pub -h 127.0.0.1 -u doorguard -P \$(cat
  /opt/mosquitto/config/dg.pass)"`(单次前缀即可)。
- **板端切换**(2026-11-21 预置,板离线待执行):`cur_config.json` 的 mqtt 段
  uri→`mqtt://103.236.53.238:1883`、username/password→doorguard 账号(口令
  与雨云 dg.pass 同源)、S60 stop/start 重启;观察日志 `[MQTT]` 连接成功+
  `doorguard/status` retained online。
- **安全基线与例外**:公网明文 MQTT(1883)+明文 HTTP 下载——设备/发布侧均无
  TLS 能力(ota_http 仅 http;mongoose 无 TLS 编译开关),完整性依赖四层校验
  (公告 sha256 流式比对+S60 装槽前 sha256sum -c)+ broker 强口令+ACL topic
  隔离;若需抗 MITM 需给 mongoose 开 TLS(8883)+ota_http 实现 https,记待办。
- **验收证据(2026-11-21)**:发布链端到端(v1.0.1-84 基线公告 retained 可读、
  URL=公网 IP、Content-Length 8167168 精确对拍、Range 64B 206);Windows 外网
  curl 8089 直连 200。板端切换与真升级(v1.0.1-85 测试包)待板在线补验。


## 8. 已知问题与待办

| 问题 | 状态 | 计划 |
|---|---|---|
| ~~SWT6621S WiFi 驱动编译失败(`skw_platform_data.h` 未拷入内核)~~ **已解决(2026-12-11)**:自建 buildroot `v4-wifi` 驱动编译通过并现役,WiFi 配网管理已上板 | 已闭环 | — |
| recovery 镜像未构建(独立 buildroot 全量,耗时 1h+) | 延后 | 空闲时段补;不阻塞功能 |
| LVGL demo 自启占用屏幕(/etc/init.d/S00-lv_demo) | **已禁用**(板上运行 door-guard 前提;mv 为 disabled-S00-lv_demo) | B10 固件收编为 door-guard 自启 |
| ISP 节点定位 / rkaiq 3A 起流 | ✅ 完成(B6,§5) | — |
| ROCKIVA 上板验证 | 搁置(备选;自组 rknn 已为主线) | 需厂商补 rk3576 人脸模型 |
| ~~触摸输入:无输入节点~~ **已解决(2026-09-18)**:touch_evdev 接入,当前屏 fts_ts 工作正常;仅剩方向/灵敏度人工校验(偏转配 DG_TOUCH_* env) | 已闭环 | — |
| 门控 GPIO:继电器引脚未确认(勿在未知引脚写 direction,已致板挂起一次) | 待硬件确认 | 引脚确认后 gpio_hal 对拍 |
| /dev/fb0(rockchipdrmfb)mmap EBUSY | 已绕行 | 显示走 DRM dumb-buffer(lv_drivers) |
| web 监听端口重启后 80/8080 不定(80 绑定失败即回退 8080,mongoose 启动竞态) | 待查 | 绑定重试或固定端口;web_test/文档端口以设备实际为准 |
| 应用层不烘进固件(重刷 rootfs 即归零,dg-deploy 也救不回) | 有恢复路径(`board/restore-app.sh`,2026-10-11) | B10 把应用层收编进固件,重刷不再丢 |
| `/etc/init.d/S60doorguard restart` 自杀坑(旧:stop 末尾 `killall` 兜底连调用者父进程一起 TERM,`start` 永不执行) | **已修复**(2026-10-11 实测确认坑;2026-10-14 commit 2b9fdc0 修复:stop 末尾 `trap '' TERM` + 逐 pid 杀并排除 $$/$PPID) | **可直接用 restart**;历史教训:按名 killall 的兜底必须排除自身与调用方 |
| `[W][CFG] web_port=80 越界[1024,65535],回退 80`——校验区间排除 80 而回退值又是 80 | **已修复**(2026-11-21 审查:META 下界放宽到 1,80 合法不再 WARN,改回 80 也不再被拒) | — |
| IC 读卡(RC522)挂起 | 已落地暂挂起待硬件(`iccard.enabled=0` + S60 flag 双门控;判据 rc522_wr_test ≥45/50) | 恢复三步=配置置 true + `touch /userdata/doorguard/.iccard_enable` + 推板重启(机制注释见 S60doorguard) |
| `RetinaFace_rk3576_i8.rknn`(检测模型)不在 git,唯一副本 WSL `/root/reinface/out/` | 单点脆弱 | 备份进 gitea(唯一收大文件的远程) |
