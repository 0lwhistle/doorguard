/*
 * presenter_wifi.c — WiFi 设置页展示器
 *
 * on_evt 把扫描完成(UI_EVT_WIFI_SCAN 经 bridge 入队)转给页面刷新列表;
 * 扫描/连接/删除请求由页面直调 wifi_service(与 net_set 页直发总线同款分工)。
 */
#include "presenter_wifi.h"
#include "navigator/navigator.h"
#include "pages/page_wifi.h"
#include "ui_events.h"

static void wifi_on_evt(const ui_evt_t *evt)
{
    if (evt->kind != UI_EVT_WIFI_SCAN)
        return;
    page_wifi_on_scan_done(evt->wifi_scan.ok);
}

void presenter_wifi_register(void)
{
    static const navigator_page_t ops = {
        .name = "wifi_set",
        .create = page_wifi_create,
        .destroy = page_wifi_destroy,
        .on_evt = wifi_on_evt,
    };
    navigator_register(&ops);
}
