# 网络功能规格(web 上位机 / OTA / NTP / mDNS)

> 前提:2026-12-11 起板端现役 v4-wifi 固件,WiFi 已可用且是出厂主连路(wlan0 静态
> 192.168.2.50);eth0/eth1 并存,主口跟随默认路由(§4)。WiFi 配网管理见 §6。

## 1. web 上位机(HTTP + WebSocket)

- 板上起内嵌 HTTP 服务(mongoose 7.23,跑在 `modules/net/netcore` 统一事件循环,
  2026-09-22 起 civetweb 退役;端口默认 **80**(2026-09-27:URL 免带端口,root 绑定
  无权限问题;非 root 环境(PC 模拟器)绑定失败自动回退 **8080** 并经 `mdns_set_port()`
  同步通告),进 cur_config.json(cfg 键 `network.web_port`),
  OTA 上传端点同端口)。前端是 **Vue 3 单页应用**(`services/web/frontend/`,Vite 构建),
  产物同步到 `pages/` 再经 `gen_pages.sh` 生成资源表 `web_pages.c`,**两者都入库**:
  固件构建机不需要 node,只有改前端时才要 `./build_frontend.sh`
- 前端分层纪律(由 `tests/web/frontend_check.py` 自动检查):
  `views → stores → api → components`,组件纯展示(props/emits,不得 import store/api,
  不得直接 fetch);色值只取 `styles/tokens.css`(与设备端 `ui/theme.h` 同源)
- 前端用 hash 路由:设备端只提供固定资源表,不需要为前端路由配服务端回退;
  未知路径回落到单页应用,`/api/` 前缀才回 JSON 404
- 路由(方法严格校验,改状态接口只接受 POST,不符回 405)。**下表为现行路由节选**——未列入条目(如 /api/users CRUD、/api/access_set、/api/users/ic_set|ic_clear、/api/users/pwd、/api/ota/fw 系列)以 `web_server.c` 路由表为准:

  | 方法 | 路径 | 鉴权 | 说明 |
  |---|---|---|---|
  | GET | `/` `/app.css` `/app.js` `/favicon.ico` | 否 | 单页应用与资源 |
  | POST | `/api/login` | 否 | 账号+口令 → `{token,expires_in,user,pwd_default}`。会话 TTL 用墙钟 time(NULL)(**有意例外**,2026-11-21 审定:绝对过期语义,NTP 步进会使步进前签发的会话立即过期需重登;登录风控锁定已用单调钟,见 web_auth.c) |
  | POST | `/api/logout` | token | 注销当前 token |
  | GET | `/api/device` | token | 版本(固件 git describe)/运行时长(读 `/proc/uptime`)/用户数/日志数/IP/接口名/mDNS 名与地址/账号/默认口令标记/NTP 状态/库占用与分区余量/指纹两侧数量不一致标记 `fp_mismatch`(2026-11-21:fp_provider 置位,数量恢复一致自动清 false) |
  | GET | `/api/network` | token | 网络配置快照:`{ifname,ip,netmask,gateway,have_ip,online,mode,net_if,configured?}`——实际地址来自 net_info,**未拿到统一 `0.0.0.0`**;mode=dhcp/static(持久化配置),net_if=auto/eth/wifi(配置目标网卡族,2026-12-12),静态时附 `configured`(期望值) |
  | POST | `/api/network` | token | 应用网络配置:`{mode:"dhcp",net_if?}` 或 `{mode:"static",net_if?,ip,netmask,gateway(可空)}`——`net_if`="auto"(缺省)/"eth"/"wifi",非法值回 400。校验(点分/连续掩码)→ 持久化 cfg → 回 **202** → 后台线程应用(net_cfg_apply,system 与 dhcpcd 协调);完成后经 WebSocket `net` 事件推新地址。改 IP 会切走本连接,前端必须提示用新地址重访 |
  | GET | `/api/wifi` | token | WiFi 管理快照:`{status:{state,ssid},networks:[{ssid}](psk 永不回传),scan:[{ssid,signal,locked}]}` |
  | POST | `/api/wifi/scan` | token | 触发异步扫描(202;忙时也 202 附 note)——完成经 WS `wifi_scan` 轻通知,结果回 GET 拉 |
  | POST | `/api/wifi/join` | token | `{ssid(1~32B),psk(8~63 或空=开放)}` → 202;已存满 8 条回 400 |
  | DELETE | `/api/wifi/networks?ssid=` | token | 从存储移除并重推 supplicant(404=不在列表) |
  | GET | `/api/logs` | token | `from,to,user_id,page,page_size(≤100)` 分页 JSON,字段与 access_logs 一致 |
  | POST | `/api/ntp` | token | 异步触发(202),结果经 WebSocket 回 |
  | POST | `/api/account` | token + 旧口令 | 改账号/口令,成功后**吊销全部会话** |
  | POST | `/api/system/reboot` | token | **远程重启**(2026-09-27):202 受理后延迟 1s 发布 `EV_SYS_REBOOT` → sysctl 服务执行(与设备端「重启设备」同一入口);重启期间门禁与上位机短暂不可用 |
  | POST | `/api/ota/upload` | token | 流式收包 + sha256 校验(§2) |
  | POST | `/api/users/face_clear` | token | 清除已录人脸(保留用户),受理制(经 enroll 服务,异步) |
  | POST | `/api/users/face_set` | token | **人脸录入/重录(2026-10-04)**:原始 JPEG 走 body(`Content-Type: image/jpeg`,服务端硬顶 512KB、SOI 前置校验),uid 走 query。受理制:`202 {seq}` → vision worker 异步提取(检测→质量闸→对齐→ArcFace,与拍摄流同口径;解压炸弹防线=先探尺寸选缩放倍率再分配缓冲)→ 查重落库(置位+头像)→ 结果经 WS `enroll` 消息(seq 配对)。前端负责降采样(canvas 重编码,最长边 ≤1024,顺带抹 EXIF);错误码 FACE_NONE/MULTI/QUALITY 对应"未检测到/多张/质量不合格" |
  | GET | `/api/ws` | `?token=` | WebSocket 推送六类 JSON 消息:`auth`(验证事件)/ `enroll`(录入回执,kind/seq/ok/err/msg,2026-10-04 起)/ `ntp`(校时结果)/ `net`(地址变化,web 轮询与 5s 监视触发)/ `uptime`(运行时长,5s 周期,概览实时显示)/ `wifi_scan`(WiFi 扫描完成轻通知 {ok,count},结果回 GET /api/wifi 拉);另有一路**二进制 JPEG 帧**(监控推流,须客户端上行 `video_on` 订阅,见下方专条)与订阅回执 `video` |

- **实时门禁状态**:WebSocket 推送每次验证事件(时间/ID/姓名/方式/结果,与 access_logs 字段一致)、
  NTP 结果、网络地址变化、运行时长(5s)。总线回调入队 + netcore_post,由 loop 线程排空并逐连接
  `mg_ws_send`——**不依赖客户端轮询**,且连接只在 loop 线程被碰(连接表无锁)。
  周期推送在无 WS 客户端时跳过,不占推送队列
- **监控视频实时推流(2026-10-14 实装,取代 2026-09-20 的占位决议)**:实现=
  `services/web/web_stream`(独立线程)+ WS 二进制帧,RTSP/HTTP-MJPEG 仍不做。
  链路:worker 10fps 拉 `camera_latest()`(XRGB;板上经 `camera_stream_preview_set`
  按位或开 RGA 转换,与 UI 软渲染回退互不顶掉)→ 等比降采样(长边≤
  `network.video_max_side`,默认 640;板上竖屏 720×1280 → 360×640)→
  `dg_jpeg` 编码(`network.video_quality`,默认 70)→ 发布缓冲 → loop 100ms
  定时器按 seq 变化 `mg_ws_send(OP_BINARY)` 逐订阅连接发送。客户端上行仅
  `video_on`/`video_off` 文本(受理回执 `{"type":"video",ok,msg}`);**订阅是
  连接级状态**,断开自动退订,无人订阅时 worker 停拍+释放相机取帧(整机零开销)。
  配置:`network.video_enabled`(默认开,2026-10-14 用户拍板;关=video_on 拒)/
  `video_max_side`/`video_quality`;帧率固定 10fps 不做档位(用户拍板);
  设备端不做"远程预览中"提示(用户拍板)。**页面按钮触发(用户拍板):打开
  页面不推,点「开始监控」才订阅;**worker 无人订阅时睡条件变量(零唤醒)。
  **在线检测**(用户拍板"退出网页必须停车"):订阅连接每 2s 发 WS Ping(浏览器
  按 RFC6455 自动回 Pong,mongoose 上报 MG_EV_WS_CTL),5s 无任何入帧判死
  `is_closing`——CLOSE→退订→停车;正常关页走同一条 CLOSE 路径。
  前端:VideoView 开始/停止按钮管理订阅意图(重连按意图重发),Blob objectURL
  刷 img,断流 2s 回等待态,停止即清帧,截图=保存当前帧。
  架构登记:web_stream → camera 只读直调(architecture-v2 §1,2026-10-14)。
  测试:`tests/test_stream.c`(sim 相机全链:降采样/编码/节流/退订/开关);
  WS 发送侧与真机画面板上手验
  【2026-12-11 翻案】上文「RTSP 仍不做」废止:固件线原生带 rtspserver 后拍板重启,
  归统一推流层 services/stream 双 sink(WS JPEG 照旧 + RTSP H264 :8554,dlopen
  缺库降级,digest 鉴权 fail-closed,20fps@720p;**默认开=2026-12-12 用户拍板**
  (性能实测 +16% 单核,原 12-11 安全基线为默认关);HTTP-MJPEG 仍不做口径不变。
- **单会话策略(2026-09-22)**:web 管理页同一时刻只允许一个管理员在线——
  登录成功即吊销其余全部会话(新登录必胜,崩溃浏览器不占坑);被踢方下一个
  请求 / WS 重连得 401,由前端路由守卫送回登录页
- **账号管理**:
  - 设备菜单 → 设备管理 → **Web 管理**:显示服务状态与局域网访问地址、当前账号,
    可改账号 / 改口令(口令掩码输入 + 二次确认;账号与口令一起保存)
  - 上位机 → 账号安全:改账号/口令需**旧口令**,成功后前端强制重新登录
  - 凭据存 device_config(账号明文 + PBKDF2 salt/hash),**首启默认 admin/admin 并置
    默认口令标记**,UI 与上位机均提示尽快修改;账号/口令合法性走 `proto/valid.h` 同一份规则
  - 登录风控:同一来源连错 5 次锁定 60 秒(429 + Retry-After),锁定表内存维护、重启解锁
- 监控视频实时推流:~~占位~~ → **2026-10-14 已实装**,实现口径见下方
  "监控视频实时推流(2026-10-14 实装)"条目(RTSP 已于 2026-12-11 翻案重启,见该条末注)
- 安全:除登录与静态资源外全部校验 token(X-Auth-Token;WebSocket 因浏览器无法加头用
  `?token=`);未授权 WS 连接显式回 401 再拒;口令走 PBKDF2 同款
- mDNS:局域网通告 `<host>.local`(A 记录)并公告 `_http._tcp` 服务(PTR/SRV/TXT),
  host 取 device_config `mdns_host`(默认 `doorguard`)。实现在
  `services/mdns/`(自实现,avahi 不在 rootfs),细节见该模块 README:
  探测防重名 → 通告 → 应答(组播/legacy 单播)→ IP 变化重通告 → 关机 goodbye

## 2. OTA 远程升级(A/B 分区,应用层 HTTP 流式)

目标:主机侧脚本即可完成升级,板子校验后自动重启,失败可回退。

### 2.1 分区方案(前置设计任务)

当前 parameter.txt 只有单一 rootfs(grow),**无 A/B 无 recovery**。需先改分区规划(方案先行,
与 PROJECT_PLAN 固件 Phase 联动),二选一:

- **方案 A(推荐)**:应用级 A/B —— door-guard 应用+其依赖放独立 `app_a`/`app_b` 只读分区,
  rootfs 不动;boot 切换用 uboot env(`boot_app` A/B + `bootcount` 限次回退)
- **方案 B**:rootfs 级 A/B —— 改动大(两份 rootfs 空间、uboot altbootcmd),留作后续

### 2.2 升级流程(2026-09-22 与实现对齐:ota_service.h / web_server.c / env/bin/dg-ota-upload)

```
主机脚本 dg-ota-upload <板IP> <升级包>
  → POST /api/ota/upload 流式上传(与 web 上位机同一 mongoose 监听、同一
    端口同 web;MG_EV_HTTP_HDRS + MG_EV_READ 增量喂入,按 ota_can_accept()
    限流,64MB 包不进内存;落盘暂存 /tmp/ota_staging.bin,支持断点续传)
  → manifest 字段走 HTTP 请求头:X-OTA-Version / X-OTA-Size / X-OTA-SHA256
    (大小预检超 MAX 拒收;sha256 流式校验;不符即弃并报错)
  → 提交:校验闭环到暂存文件为止,**不写真实分区**(分区写入与 uboot env
    方案见 docs/tech/OTA_PLAN.md:boot_app=b、upgrade_ok、bootcount 回滚约定)
升级包:单文件流(镜像/固件包本体),manifest 信息由请求头携带
- web 升级包槽(2026-10-05):.ota 全量包走 /api/ota/fw/upload(收整个
  包文件,X-OTA-Size/-Offset)→ /api/ota/fw(状态)→ DELETE(弃包)→
  /api/ota/fw/apply(提取交装);格式契约 services/ota/ota_package.h,
  打包 env/bin/dg-ota-pack。真升级重启只能板上人工验收——api_test 里
  只做「空槽 apply→409」,并且全脚本在板上跑必须屏蔽已授权 reboot 用例
  (sim 是假重启,板上真重启,内存会话全失,后续用例全 401,实测坑)
```

- 监听在 door-guard 应用内(不是独立守护)。`ota_port` 独立端口方案已废弃
  (2026-09-22:配置字段删除,OTA 复用 web 端口)——实现里从未起过 9000
  监听,属文档先行、实现收窄
- 极端慢盘时收包缓冲顶到 mongoose `MG_MAX_RECV_SIZE`(3MB)会显式断连,
  客户端以 X-OTA-Offset 续传重试(有界失败 + 可恢复,不阻塞事件循环)
- 主机脚本放仓库 `env/bin/dg-ota-upload`(bash+curl,`--progress-bar` 流式)
- 升级前后动作:版本号写 access/设备信息接口,web 上位机可见当前版本与 A/B 槽位

### 2.3 校验清单(实现自测)

- [ ] 断电中途:写坏 B 分区,A 启动不受影响
- [ ] sha256 不符:拒写/拒切,返回明确错误
- [ ] 升级包比 B 分区大:开始前预检大小即拒绝
- [ ] 升级中其它接口仍可用(上传不阻塞验证业务,低优先级 IO)

## 3. NTP 时间校正

触发时机(四种,全部要求设备已联网):

1. **开机自动**:后台启动即检查 eth0/eth1/wlan0;在线立即执行一次,未在线
   则每 30s 重试(上限 ~5 分钟),之后仍由"地址变化补同步"兜底
2. **地址变化补同步**:EV_NET_ADDR(DHCP 拿到地址/应用静态配置)且本次运行
   从未同步成功过 → 自动补一次(已成功过则不再跟,避免续租刷同步)
3. 菜单页 → 设备管理 → **NTP 时间矫正** 按钮手动触发
4. web 上位机 → 设备管理 → **NTP 时间矫正** 按钮手动触发

实现(2026-09-22 起为**应用内 SNTP 客户端**,mongoose `mg_sntp_connect`,跑在
netcore 统一事件循环):成功 `settimeofday` 步进写系统时间;服务器地址 `ntp_server`
进 cur_config.json(cfg 键 `network.ntp_server`)。未联网(`net_info_is_online`)时触发直接失败返回,按钮置灰提示。
**rootfs 侧需停用 chrony 常驻**(随固件 Phase 落地):两个东西同时调系统时间会打架;
chrony 是持续 slew,SNTP 是一次步进,门禁场景接受步进(时间回拨对 access_logs
展示顺序的影响以落库 ts 为准,界面查询按时间段过滤,不受影响)。

装配要求(**踩过的坑**,仍然有效):`ntp_service_start()` 必须在 main 的 holder 表里注册。
只 include 头不初始化时 `s_running=false`,触发请求会被静默丢弃——表现是"按钮点了没反应",
既不报错也没有结果事件。上位机侧的触发是异步的(POST 立即回 202,结果走 WebSocket)。

## 4. 网络配置(IP/掩码/网关,2026-09-27)

- 配置键:cur_config.json(cfg 键 `network.net_mode`("dhcp" 默认 /"static")+ `net_if`
  ("auto" 缺省/"eth"/"wifi",2026-12-12 配置目标网卡族显式化——pick_ifname 先按族
  过滤再走三级选口,"wifi" 只认 wlan0(wlan1=p2p 副口排除),族内无候选明确报错
  不静默回落)+ `net_ip`/`net_mask`/`net_gw`)
  (点分;gw 空串 = 不下发默认路由)。**配置 = 期望值**,实际地址永远以 net_info 读取为准
- 应用:`modules/net/net_cfg`——静态先 `dhcpcd -x <if>` 释放租约并移出 dhcpcd 管理
  (否则 dhcpcd 会按租约周期覆盖手动地址),再 `ip addr add ip/plen` + `ip route replace default`;
  回 DHCP 则清残留后 `dhcpcd -n <if>`(主进程不在才补后台实例)。应用目标接口
  (`net_cfg_rank_pick` 三级规则,2026-12-11 v4 wifi 兼容)= ①默认路由属主
  (`net_info_default_route_ifname`,metric 最小的 dest=0 行)②首个 UP+RUNNING
  (载波在位)③首个 UP 兜底——**不要求已有地址**(静态首次应用/开机恢复恰
  发生在无地址时,primary 的"有 IPv4"是展示口径;但 eth0/eth1 空口不得压过
  载波在位的 wlan0);主接口展示规则同两级(属主优先,退"首个有 IPv4")。
  **重复地址防护(2026-12-11)**:静态应用前 `net_cfg_dup_scan` 检查目标 IP
  是否已被非目标口持有——命中即拒绝(DG_ERR_STATE,日志点名占用口),配置仍
  已持久化(先存后用),拔线/改址后由开机装配接管;目标口自持=幂等重放放行
- 装配:main 服务表 `net_cfg`(依赖 config):cfg=static 才开机应用一次;
  dhcp(默认)不干预——开机配网仍由 rootfs S41dhcpcd 负责
- 展示兜底:**任何一项取不到统一显示 `0.0.0.0`**(web /api/device、/api/network、
  主页状态栏、设备管理页弹窗)。主接口无地址时 `net_info_read` 返回 DG_OK 且
  `have_ip=false`,各展示层直接渲染不再各自兜底
- **双入口**(2026-09-27 起设备端屏幕也可设置):web `POST /api/network` 与设备端
  网络配置页(`EV_NET_CFG_SET` 总线事件,UI 不直调 net_cfg)统一汇入 web_server 的
  `network_request()`:持久化 → 后台线程应用 → 应用结果回执(设备端 `EV_NET_CFG_RESULT`
  弹窗 / web 走 `EV_NET_ADDR` → WS)。静态环境(无 DHCP 服务器)严禁切 DHCP——地址
  释放后拿不回,只能人工恢复
- 实时性:web loop 内 5s 定时(net_watch)对比地址快照,变化才发布 EV_NET_ADDR →
  WebSocket `net` 事件(前端立即重取快照)+ NTP 补同步 + UI 设备页;应用静态配置的
  结果由 apply 线程直接发布同一事件(web apply_worker)。地址没变不推送(续租不刷屏)
- 设备端 UI:主页网络图标旁小字 IP(调试);设备管理页"网络配置"按钮弹窗显示当前
  接口/IP/掩码/网关/模式(只读)。**屏幕上不做地址编辑**——数字键盘配 IP 不现实,
  设置入口在上位机(网络配置卡片:DHCP/静态切换 + 三输入框 + 应用)
- 测试:`tests/test_net_info.c`(宿主):掩码转前缀判定表、请求校验、net_info_read
  兜底语义。apply() 会真改宿主网络,不进单测——推板后板上验收

## 5. MQTT 上位机通道(2026-10-04,默认关闭)

> 细则(主题表/配置键/扩展接口/重连策略)唯一事实源:`services/mqtt/README.md`;
> 本节只记规格要点,不复表。

- 定位:设备 ↔ 平台消息干道。跑 netcore 统一事件循环(mongoose `mg_mqtt`),
  与 web/OTA/NTP/mDNS 同一传输层;**默认关**(cfg `mqtt.enabled=0`),
  broker 地址(`mqtt.uri`)属部署参数
- 主题方案:`<prefix>/status`(retain 上线/LWT 离线)、`<prefix>/event/auth`
  (验证动作转发,与 access_logs 同口径)、`<prefix>/cmd/+` → `<prefix>/rsp/<name>`
  (内置 ping/status/open;open 默认拒,`mqtt.allow_remote_open` 显式授权且
  只发 EV_MQTT_CMD 交总线——开门必须走 access 流程留痕,消费端待接入)
- 扩展口:`mqtt_publish_json()`(任意业务上报,邮箱投递宁丢不堵)+
  `mqtt_cmd_register()`(命令处理器注册)+ EV_MQTT_CMD(事件式消费);
  线程契约:mg_* 只在 loop 线程,业务侧永不阻塞
- 健壮性:断线退避重连(5→60s,连上复位);keepalive 30s + 半开检测
  (3×keepalive 无入包强制重连);停服主动发 offline retain 告别
- 测试:`tests/test_mqtt.c`(宿主,测试内起最小 broker:握手/命令往返/
  上报/净化/停服告别全覆盖)

### 5.1 MQTT OTA(2026-10-05,services/ota/ota_update)

- 控制面在 MQTT,固件本体走 HTTP 直链(公告携带 url;https/chunked 显式
  拒绝,须定长直链)。主题契约见 services/ota/README.md:`ota/version`
  retain 公告 / `ota/query` 手动检查 / `ota/state` 状态可见性
- 通道侧新扩展口 `mqtt_sub_register(suffix, fn)`(非 cmd 的平台单向推送;
  重连后统一补订,retained 消息消费方容忍重复)
- 交接边界:ota_finish 校验闭环即止,S60 ota_watch 装非活动槽+原子切换+
  秒退回滚——与 web 上传(dg-ota-upload)同一暂存面
- UI:设备管理 → 关于设备(名称/版本/构建日期/最新版本/发布日期/说明;
  检查更新=MQTT 在线才可点;自动更新=cfg `network.ota_auto_update`;
  立即更新仅 AVAILABLE 且自动关时出现)
- 版本比较:点分数字前缀逐段(v 前缀/第 3 段后缀忽略)——**发版须递增
  tag 或纯 x.y.z**,git describe 的 -N-gxxx 增量不参与比较
- 测试:`tests/test_ota_update.c`(传输注入零网络依赖)+ `test_alarm.c`
  (远程报警上报,`<p>/event/alarm`,触发源待接入但出口已收口)

## 6. WiFi 配网管理(2026-12-12,services/wifi)

- **凭据存储=唯一事实源**:`/userdata/doorguard/wifi_networks.json`(600,
  上限 8 条,`[{"ssid","psk"}]`)。应用启动把存储全量推给 supplicant(先
  remove_network 清运行态块再加);`/etc/wpa_supplicant.conf` 的出厂块只是
  app 起来前的兜底,推送后即被取代。**首次运行**(存储文件不存在)先导入
  supplicant 现网再推送,避免升级后清空当场断网
- **wpa_cli 交互**:fork+execvp 参数数组直 exec,不经 shell(SSID/PSK 天然
  免注入);单次 5s 硬超时+SIGKILL(supplicant 忙时 wpa_cli 会卡);set_network
  的 ssid/psk 必须 `quote_wpa` 双引号包裹(裸串被当 HEX)
- **并发**:启动期建一个常驻 worker + 请求队列,scan/join/remove 全部入队
  (HTTP 立即 202);**严禁运行时 pthread_create**(板上实测崩在 libc)。
  存储读写只做快照,wpa_cli 慢调用在锁外,避免堵住 netcore loop
- **选网**:join 后 `select_network` 立即连目标;select 会 disable 其余网络块,
  故随后 `enable_network all` 留回退(否则目标 AP 连不上即永久断网,
  2026-12-11 板测+串口救援实证)
- **API 契约**:join 已存满 8 条 → 400;删除不存在的 ssid → 404;两者均在
  入队前同步预检,不靠 worker 事后判定。psk 永不出现在任何 API 响应
- 事件:`EV_WIFI_SCAN_DONE`(NET 0x000D,只通知 {ok,count},结果经
  wifi_service_scan_json/item 取);UI_EVT_WIFI_SCAN
- 测试:`tests/test_wifi.c`(扫描解析/引号/转义纯逻辑);wpa_cli 真链路属板上验收

