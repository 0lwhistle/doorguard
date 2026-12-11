/*
 * page_wifi.c — WiFi 设置页(扫描/连接/已存管理;2026-12-12)
 *
 * 交互:进入即自动扫描;扫描列表点条目 → 加密网弹密码输入(屏幕键盘)、开放
 * 网直接加入;手动添加 = 先 SSID 后密码两步输入;已存网络区逐条删除(确认
 * 弹窗)。扫描在 wifi_service 独立线程,完成经 UI_EVT_WIFI_SCAN 回执刷新。
 *
 * v1 取舍:密码输入明文显示(屏幕本机操作场景;web 侧经 HTTPS 缺位同样
 * 明文,暴露级与登录口令一致);隐藏网络(不广播 SSID)暂不支持,走手动添加。
 */
#include "page_wifi.h"
#include "dg_log.h"
#include "i18n.h"
#include "theme.h"
#include "widgets/dg_btn.h"
#include "widgets/dg_edit_nav.h"
#include "widgets/dg_popup.h"
#include "wifi/wifi_service.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

static lv_obj_t *s_status;                 /* 当前连接行 */
static lv_obj_t *s_scan_list;              /* 扫描结果滚动容器 */
static lv_obj_t *s_store_list;             /* 已存网络容器 */
static lv_obj_t *s_btn_scan;
static bool s_busy_join;                   /* join 进行中防重入 */

static char s_join_ssid[33];               /* 两步输入的草稿(ssid→psk) */

/* ---- 刷新 ---- */

static void refresh_status(void)
{
    if (!s_status)
        return;
    wifi_status_t st;
    wifi_service_status_get(&st);
    if (st.ssid[0])
        lv_label_set_text_fmt(s_status, "%s: %s", _("当前连接"), st.ssid);
    else
        lv_label_set_text(s_status, _("未连接"));
}

static void join_confirm(void *ud, const char *text)
{
    (void)ud;
    wifi_service_join(s_join_ssid, text ? text : "");
    s_busy_join = false;
    refresh_status();
    dg_popup_success(_("已发起连接"), 1500, NULL, NULL);
}

static void on_scan_item(lv_event_t *e)
{
    if (s_busy_join)
        return;
    long idx = (long)(intptr_t)lv_event_get_user_data(e);
    wifi_scan_item_t it;
    if (wifi_service_scan_item((int)idx, &it) != DG_OK)
        return;
    snprintf(s_join_ssid, sizeof(s_join_ssid), "%s", it.ssid);
    if (!it.locked) {
        join_confirm(NULL, "");
        return;
    }
    const dg_popup_input_cfg_t cfg = {
        .title = _("密码"), .start_alpha = true, .max_len = 63,
        .initial = "", .format = NULL, .validate = NULL,
        .on_confirm = join_confirm,
    };
    dg_popup_input(&cfg);
}

static void rebuild_scan_list(void)
{
    if (!s_scan_list)
        return;
    lv_obj_clean(s_scan_list);
    int n = wifi_service_scan_count();
    if (n == 0) {
        lv_obj_t *empty = lv_label_create(s_scan_list);
        lv_label_set_text(empty, _("无扫描结果,请重新扫描"));
        lv_obj_set_style_text_color(empty, DG_COL_TEXT(), 0);
        return;
    }
    for (int i = 0; i < n; i++) {
        wifi_scan_item_t it;
        if (wifi_service_scan_item(i, &it) != DG_OK)
            continue;
        lv_obj_t *row = dg_btn_create_light(s_scan_list, NULL, it.ssid);
        lv_obj_set_size(row, DG_SCREEN_W - 2 * DG_PAD - 24, 88);
        lv_obj_t *tag = lv_label_create(row);
        /* 文字标记代替图标:锁形/眼睛符号会被当成「表情符号」,且字体
         * 覆盖不稳定;加密/开放两个字直接可读 */
        lv_label_set_text_fmt(tag, "%s %s",
                              it.locked ? _("加密") : _("开放网络"),
                              it.signal);
        lv_obj_set_style_text_color(tag, DG_COL_TEXT(), 0);
        lv_obj_align(tag, LV_ALIGN_RIGHT_MID, -12, 0);
        lv_obj_add_event_cb(row, on_scan_item, LV_EVENT_CLICKED,
                            (void *)(intptr_t)i);
    }
}

static void on_remove_confirm(void *ud, int idx)
{
    (void)ud;
    char ssid[33];
    if (wifi_service_store_item(idx, ssid, sizeof(ssid)) == DG_OK)
        wifi_service_remove(ssid);
    refresh_status();
    lv_obj_clean(s_store_list);          /* 下一页重建;此处简单置空提示 */
    lv_obj_t *tip = lv_label_create(s_store_list);
    lv_label_set_text(tip, _("已删除"));
    lv_obj_set_style_text_color(tip, DG_COL_TEXT(), 0);
}

static void on_store_item(lv_event_t *e)
{
    long idx = (long)(intptr_t)lv_event_get_user_data(e);
    char ssid[33];
    if (wifi_service_store_item((int)idx, ssid, sizeof(ssid)) != DG_OK)
        return;
    const char *const opts[] = { _("删除") };
    dg_popup_choice(ssid, opts, 1, on_remove_confirm, NULL, (void *)(intptr_t)idx);
}

static void rebuild_store_list(void)
{
    if (!s_store_list)
        return;
    lv_obj_clean(s_store_list);
    int n = wifi_service_store_count();
    if (n == 0) {
        lv_obj_t *empty = lv_label_create(s_store_list);
        lv_label_set_text(empty, _("无已存网络"));
        lv_obj_set_style_text_color(empty, DG_COL_TEXT(), 0);
        return;
    }
    for (int i = 0; i < n; i++) {
        char ssid[33];
        if (wifi_service_store_item(i, ssid, sizeof(ssid)) != DG_OK)
            continue;
        lv_obj_t *row = dg_btn_create_light(s_store_list, NULL, ssid);
        lv_obj_set_size(row, DG_SCREEN_W - 2 * DG_PAD - 24, 88);
        lv_obj_add_event_cb(row, on_store_item, LV_EVENT_CLICKED,
                            (void *)(intptr_t)i);
    }
}

/* ---- 动作 ---- */

static void on_scan(lv_event_t *e)
{
    (void)e;
    int rc = wifi_service_scan();
    if (rc == DG_ERR_BUSY) {
        /* 已在队列:这次点按不是失败,保持「扫描中」等回执 */
        if (s_btn_scan)
            dg_btn_set_label(s_btn_scan, _("扫描中"));
        return;
    }
    if (rc != DG_OK) {
        /* 服务未就绪等真失败:复位按钮,别永久停在「扫描中」 */
        if (s_btn_scan)
            dg_btn_set_label(s_btn_scan, _("扫描"));
        dg_popup_fail(_("扫描失败,请重试"), 1500, NULL, NULL);
        return;
    }
    if (s_btn_scan)
        dg_btn_set_label(s_btn_scan, _("扫描中"));
}

static void add_ssid_confirm(void *ud, const char *text)
{
    (void)ud;
    if (!text || !text[0])
        return;
    snprintf(s_join_ssid, sizeof(s_join_ssid), "%s", text);
    const dg_popup_input_cfg_t cfg = {
        .title = _("密码"), .start_alpha = true, .max_len = 63,
        .initial = "", .format = NULL, .validate = NULL,
        .on_confirm = join_confirm,
    };
    dg_popup_input(&cfg);                /* 开放网络:清空即 key_mgmt NONE */
}

static void on_manual_add(lv_event_t *e)
{
    (void)e;
    const dg_popup_input_cfg_t cfg = {
        .title = _("SSID"), .start_alpha = true, .max_len = 32,
        .initial = "", .format = NULL, .validate = NULL,
        .on_confirm = add_ssid_confirm,
    };
    dg_popup_input(&cfg);
}

void page_wifi_on_scan_done(bool ok)
{
    if (s_btn_scan)
        dg_btn_set_label(s_btn_scan, _("扫描"));
    if (!ok)
        dg_popup_fail(_("扫描失败,请重试"), 1800, NULL, NULL);
    rebuild_scan_list();
    rebuild_store_list();                /* join/remove 后已存列表可能已变 */
    refresh_status();
}

/* ---- 装配 ---- */

void page_wifi_create(lv_obj_t *parent)
{
    DG_LOGI("[WIFINET]", "page create");
    lv_obj_set_style_bg_color(parent, DG_COL_BG(), 0);
    lv_obj_set_style_bg_opa(parent, LV_OPA_COVER, 0);

    lv_obj_t *title = lv_label_create(parent);
    lv_label_set_text(title, _("WiFi 设置"));
    lv_obj_set_style_text_font(title, DG_FONT_TITLE, 0);
    lv_obj_set_style_text_color(title, DG_COL_TEXT(), 0);
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 24);

    static const dg_edit_nav_ops_t ops = { .is_dirty = NULL, .save = NULL };
    dg_edit_nav_create(parent, &ops, false);

    s_status = lv_label_create(parent);
    lv_obj_set_style_text_font(s_status, DG_FONT_CN, 0);
    lv_obj_set_style_text_color(s_status, DG_COL_TEXT(), 0);
    lv_obj_align(s_status, LV_ALIGN_TOP_MID, 0, 96);
    refresh_status();

    s_btn_scan = dg_btn_create(parent, LV_SYMBOL_REFRESH, _("扫描"));
    lv_obj_set_size(s_btn_scan, 150, 64);
    lv_obj_align(s_btn_scan, LV_ALIGN_TOP_LEFT, DG_PAD, 140);
    lv_obj_add_event_cb(s_btn_scan, on_scan, LV_EVENT_CLICKED, NULL);

    lv_obj_t *btn_add = dg_btn_create(parent, LV_SYMBOL_PLUS, _("手动添加"));
    lv_obj_set_size(btn_add, 150, 64);
    lv_obj_align(btn_add, LV_ALIGN_TOP_RIGHT, -DG_PAD, 140);
    lv_obj_add_event_cb(btn_add, on_manual_add, LV_EVENT_CLICKED, NULL);

    lv_obj_t *h1 = lv_label_create(parent);
    lv_label_set_text(h1, _("扫描结果"));
    lv_obj_set_style_text_font(h1, DG_FONT_SUB, 0);
    lv_obj_set_style_text_color(h1, DG_COL_TEXT(), 0);
    lv_obj_align(h1, LV_ALIGN_TOP_LEFT, DG_PAD, 224);

    s_scan_list = lv_obj_create(parent);
    lv_obj_set_size(s_scan_list, DG_SCREEN_W - 2 * DG_PAD - 8, 380);
    lv_obj_align(s_scan_list, LV_ALIGN_TOP_MID, 0, 252);
    lv_obj_set_flex_flow(s_scan_list, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_bg_opa(s_scan_list, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(s_scan_list, 0, 0);
    lv_obj_set_style_pad_all(s_scan_list, 4, 0);

    lv_obj_t *h2 = lv_label_create(parent);
    lv_label_set_text(h2, _("已存网络"));
    lv_obj_set_style_text_font(h2, DG_FONT_SUB, 0);
    lv_obj_set_style_text_color(h2, DG_COL_TEXT(), 0);
    lv_obj_align(h2, LV_ALIGN_TOP_LEFT, DG_PAD, 648);

    /* 操作提示单独成行,不塞进标题括号里 */
    lv_obj_t *h2_hint = lv_label_create(parent);
    lv_label_set_text(h2_hint, _("点按条目删除"));
    lv_obj_set_style_text_font(h2_hint, DG_FONT_SUB, 0);
    lv_obj_set_style_text_color(h2_hint, DG_COL_TEXT(), 0);
    lv_obj_set_style_text_opa(h2_hint, DG_OPA_TEXT_DIM, 0);
    lv_obj_align(h2_hint, LV_ALIGN_TOP_RIGHT, -DG_PAD, 648);

    s_store_list = lv_obj_create(parent);
    lv_obj_set_size(s_store_list, DG_SCREEN_W - 2 * DG_PAD - 8, 260);
    lv_obj_align(s_store_list, LV_ALIGN_TOP_MID, 0, 676);
    lv_obj_set_flex_flow(s_store_list, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_bg_opa(s_store_list, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(s_store_list, 0, 0);
    lv_obj_set_style_pad_all(s_store_list, 4, 0);

    rebuild_scan_list();
    rebuild_store_list();
    wifi_service_scan();                 /* 进页即扫 */
}

void page_wifi_destroy(void)
{
    s_status = s_scan_list = s_store_list = s_btn_scan = NULL;
    s_busy_join = false;
    DG_LOGI("[WIFINET]", "page destroy");
}
