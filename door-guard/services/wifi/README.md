# services/wifi — WiFi 配网管理(2026-12-12)

存储+wpa_cli 封装+异步扫描,服务于「网络配置目标网卡族显式化」特性:用户在
net_set 页/web 选 **wifi 族**后,凭据与连接管理都在这里。

## 事实源与生命周期

- **凭据存储 = `/userdata/doorguard/wifi_networks.json`**(600 权限,上限
  `WIFI_STORE_MAX 8` 条,格式 `[{"ssid","psk"}]`)——**唯一事实源**。应用启动
  (`wifi_service_start`)把存储全量推给 supplicant(先 `list_networks→
  remove_network` 清运行态块再加我们的);`/etc/wpa_supplicant.conf` 里的出厂
  块从此只是 app 起来前的兜底,推完即被取代,**conf 文件本身不动**
- supplicant 生命周期仍归 rootfs(S40 ifupdown 起、S41 dhcpcd 管地址)——本
  服务不拉起/不杀进程,与 net_cfg 的 dhcpcd 分工一致
- 增/删都改存储 → 即时重推 supplicant(删除语义由"重推=无它"保证,conf 落盘
  机制不参与——拍板记录:用户点名应用侧存储)
- **psk 永不出服务**:`store_json`/`store_item` 只给 ssid;web 响应里没有 psk
- **候选网络回退**:join 后 `select_network` 目标网络,随后 `enable_network all`
  ——select 会 disable 其余网络块,不回退的话目标不可用即永久断网(2026-12-11
  板测:join 不存在 AP 后 60s 不回连,串口手工 enable 才救回)

## wpa_cli 交互

`run_wpa_cli`:**fork+execvp 参数数组直 exec,不经 shell**——SSID/PSK 作为
argv 逐项传入,内核 exec 语义天然无注入面(单引号转义都不需要)。绝对路径
`/usr/sbin/wpa_cli`,控制口由 `/etc/wpa_supplicant.conf` 的 `ctrl_interface`
提供(板上实测在)。单次调用 **5s 硬超时+SIGKILL**——supplicant 忙时 wpa_cli
会卡住,不设上限会拖死调用方(板上实证)。

## 并发模型

启动期建一个**常驻 worker + 请求队列**(`WIFI_Q_MAX`),scan/join/remove 一律
入队串行执行;公共入口立即返回(HTTP 202)。**运行时严禁 pthread_create**——
板上实测运行时建线程崩在 libc(栈 `handle_wifi_join → pthread_create →
SIGSEGV`),启动期建线程不受影响。存储读写与 wpa_cli 慢调用分离:锁内只做
快照,避免堵住 netcore loop(详见 `wifi_service.c` push_store 注释)。

## 扫描

异步(常驻 worker 队列,一次一个):`scan` → `scan_results` 行解析(表头跳过/制表符切
列/同名去重保最强/隐藏网络跳过 v1/加密标志 PSK·EAP·WEP)→ 条目数组单源 →
`EV_WIFI_SCAN_DONE{ok,count}` 发布。结果经 `scan_json`(web 用)或
`scan_count/scan_item`(设备端 UI 用,免 cJSON)取。

## 接口

```c
int  wifi_service_start(void);            // 读存储→推 supplicant;幂等
void wifi_service_stop(void);
int  wifi_service_scan(void);             // 异步;忙时 DG_ERR_BUSY
int  wifi_service_scan_json/item/count(); // 结果读取(web=JSON/UI=平铺)
int  wifi_service_store_json/item/count();// 已存列表(psk 不出)
int  wifi_service_join(ssid, psk);        // upsert→重推→立即选网;满 8 条 DG_ERR_BUSY(入队前预检)
int  wifi_service_remove(ssid);           // 存储移除→重推;不存在 DG_ERR_NOT_FOUND(入队前预检)
int  wifi_service_status_json/get();      // wpa_state + 当前 ssid
```

## 使用示例(设备端页直调)

```c
wifi_service_scan();                      // 进页即扫
presenter_wifi on_evt(UI_EVT_WIFI_SCAN) → page_wifi_on_scan_done(ok);
wifi_service_join("HomeAP", "passw0rd");  // psk 空 = 开放网络
```

真实用例:`ui/pages/page_wifi.c`(设备端)、`services/web/web_server.c`(GET /
api/wifi 系列端点)。测试:`tests/test_wifi.c`(解析判定表;wpa_cli fork/exec
路径属板上验收)。
