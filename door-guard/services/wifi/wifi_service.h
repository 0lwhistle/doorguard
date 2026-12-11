/*
 * wifi_service.h — WiFi 配网管理(存储 + wpa_cli 封装 + 扫描)
 *
 * 职责(2026-12-12 拍板:凭据应用侧自建存储):
 *   - 凭据存 /userdata/doorguard/wifi_networks.json(600,上限 8 条);本服务
 *     开机把存储全量推给 supplicant(先清运行态网络块再加我们的)——/etc/
 *     wpa_supplicant.conf 里的出厂块只是 app 起来前的兜底,推完即被取代;
 *   - 增/删都改存储 + 即时同步 supplicant 运行态(用户拍板诉求:加和删都
 *     必须说了算,只写 conf 文件做不到彻底删除语义);
 *   - 扫描异步(常驻 worker 串行执行,完成发 EV_WIFI_SCAN_DONE),结果 getter 取;
 *   - wpa_cli 交互 fork+execvp 参数数组直 exec,不经 shell——SSID/PSK 天然
 *     免注入,不需要任何转义。
 *
 * 线程契约:对外接口可从任意线程调用(内部互斥);扫描/增删统一入队,由启动期
 * 建好的常驻 worker 串行执行(板上实测运行时 pthread_create 会崩,严禁新开线程)。
 * 地址(IP/掩码/网关)不归本服务——仍走 net_cfg(net_if 族 + dup_scan 防护)。
 */
#ifndef DG_WIFI_SERVICE_H
#define DG_WIFI_SERVICE_H

#include <stdbool.h>
#include <stddef.h>

#include "err.h"

#ifdef __cplusplus
extern "C" {
#endif

/** WiFi 已存条目上限(超限后 join 新 SSID 拒绝,提示先删) */
#define WIFI_STORE_MAX 8

/** 当前关联状态(UI 展示用平铺结构;JSON 版走 status_json) */
typedef struct {
    char state[24];                       /**< wpa_state(COMPLETED/SCANNING/...) */
    char ssid[33];                        /**< 当前关联 SSID(空 = 未关联) */
} wifi_status_t;

/** 扫描结果条目(信号 dBm,值越大越强) */
typedef struct {
    char ssid[33];
    char signal[8];
    bool locked;                          /**< 加密网络(PSK/EAP/WEP) */
} wifi_scan_item_t;

/** 启动(读存储→推送 supplicant;注册 EV 总线发布)。幂等 */
int wifi_service_start(void);

void wifi_service_stop(void);

/** 触发异步扫描(独立线程,2~5s);完成发 EV_WIFI_SCAN_DONE。忙时 DG_ERR_BUSY */
int wifi_service_scan(void);

/** 最近一次扫描结果(JSON 数组文本:[{"ssid","signal","locked"}],按信号降序、
 *  同名去重;无结果 → 空数组 "[]")。结果缓存在服务内,事件后调 */
int wifi_service_scan_json(char *out, size_t cap);

/** 扫描结果平铺读取(UI 层免 cJSON):idx 越界 → DG_ERR_NOT_FOUND */
int wifi_service_scan_count(void);
int wifi_service_scan_item(int idx, wifi_scan_item_t *out);

/** 已存网络平铺读取(只有 ssid;psk 永不出服务) */
int wifi_service_store_count(void);
int wifi_service_store_item(int idx, char *ssid, size_t cap);

/** 已存网络(JSON 数组文本:[{"ssid"}];**不含 psk**——凭据不出服务) */
int wifi_service_store_json(char *out, size_t cap);

/** 连接/新增:upsert 存储(同 ssid 覆盖 psk)→ 推 supplicant → 立即选网。
 *  psk 空串 = 开放网络(key_mgmt NONE)。已满且为新 ssid → DG_ERR_BUSY */
int wifi_service_join(const char *ssid, const char *psk);

/** 删除已存网络(存储移除 → 重推 supplicant);ssid 不在列表 → DG_ERR_NOT_FOUND */
int wifi_service_remove(const char *ssid);

/** 当前关联状态(JSON:{"state","ssid"(可空)};UI 用平铺版 status_get) */
int wifi_service_status_json(char *out, size_t cap);

/** 当前关联状态(平铺版,wpa_cli status 直读) */
int wifi_service_status_get(wifi_status_t *out);

#ifdef __cplusplus
}
#endif

#endif /* DG_WIFI_SERVICE_H */
