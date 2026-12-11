/*
 * page_wifi.h — WiFi 设置页(扫描/连接/已存管理;2026-12-12)
 *
 * 展示器(presenter_wifi)把 UI_EVT_WIFI_SCAN 转给 page_wifi_on_scan_done;
 * 扫描/连接/删除请求由页面直接调 wifi_service(与 net_set 直发总线同款分工)。
 */
#ifndef DG_PAGE_WIFI_H
#define DG_PAGE_WIFI_H

#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

void page_wifi_create(lv_obj_t *parent);
void page_wifi_destroy(void);

/** 扫描完成回执(UI_EVT_WIFI_SCAN):刷新扫描列表+状态行 */
void page_wifi_on_scan_done(bool ok);

#ifdef __cplusplus
}
#endif

#endif /* DG_PAGE_WIFI_H */
