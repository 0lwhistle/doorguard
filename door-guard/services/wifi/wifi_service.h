/*
 * wifi_service.h — WiFi 配网管理(存储 + wpa_cli 封装 + 扫描)
 *
 * 职责(2026-12-12 拍板:凭据应用侧自建存储):
 *   - 凭据存 /userdata/doorguard/wifi_networks.json(600,上限 8 条);本服务
 *     开机把存储全量推给 supplicant(先清运行态网络块再加我们的)——/etc/
 *     wpa_supplicant.conf 里的出厂块只是 app 起来前的兜底,推完即被取代;
 *   - 增/删都改存储 + 即时同步 supplicant 运行态(用户拍板诉求:加和删都
 *     必须说了算,只写 conf 文件做不到彻底删除语义);
 *   - 扫描异步(独立线程,完成发 EV_WIFI_SCAN_DONE),结果 getter 取;
 *   - wpa_cli 交互 fork+execvp 参数数组直 exec,不经 shell——SSID/PSK 天然
 *     免注入,不需要任何转义。
 *
 * 线程契约:对外接口可从任意线程调用(内部互斥);扫描在独立 worker 完成。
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

/** 启动(读存储→推送 supplicant;注册 EV 总线发布)。幂等 */
int wifi_service_start(void);

void wifi_service_stop(void);

/** 触发异步扫描(独立线程,2~5s);完成发 EV_WIFI_SCAN_DONE。忙时 DG_ERR_BUSY */
int wifi_service_scan(void);

/** 最近一次扫描结果(JSON 数组文本:[{"ssid","signal","locked"}],按信号降序、
 *  同名去重;无结果 → 空数组 "[]")。结果缓存在服务内,事件后调 */
int wifi_service_scan_json(char *out, size_t cap);

/** 已存网络(JSON 数组文本:[{"ssid"}];**不含 psk**——凭据不出服务) */
int wifi_service_store_json(char *out, size_t cap);

/** 连接/新增:upsert 存储(同 ssid 覆盖 psk)→ 推 supplicant → 立即选网。
 *  psk 空串 = 开放网络(key_mgmt NONE)。已满且为新 ssid → DG_ERR_BUSY */
int wifi_service_join(const char *ssid, const char *psk);

/** 删除已存网络(存储移除 → 重推 supplicant) */
int wifi_service_remove(const char *ssid);

/** 当前关联状态(JSON:{"state","ssid","signal"(可空)}) */
int wifi_service_status_json(char *out, size_t cap);

#ifdef __cplusplus
}
#endif

#endif /* DG_WIFI_SERVICE_H */
