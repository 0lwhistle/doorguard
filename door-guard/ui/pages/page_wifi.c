/*
 * page_wifi.c — WiFi 设置页(扫描/连接/已存管理;2026-12-12)
 *
 * 交互:进入即自动扫描;扫描列表点条目 → 加密网弹密码输入(屏幕键盘)、开放
 * 网直接加入;手动添加 = 先 SSID 后密码两步输入;已存网络区逐条删除(确认
 * 弹窗)。扫描在 wifi_service 独立线程,完成经 UI_EVT_WIFI_SCAN 回执刷新。
 *
 * v1 取舍:密码输入明文显示(屏幕本机操作场景;web 侧经 HTTPS 缺位同样
 * 明文,暴露级与登录口令一致);隐藏网络(不广播 SSID)暂不支持,走手动添加。
 *
 * 2026-12-12 Precision Blue 版面:当前连接卡 + 扫描结果滚动卡 + 已存网络滚动卡;
 * 行高 96,滚动窗口内层矩形裁剪,滚动条常显。
 */
#include "page_wifi.h"
#include "dg_log.h"
#include "i18n.h"
#include "theme.h"
#include "widgets/dg_btn.h"
#include "widgets/dg_chip.h"
#include "widgets/dg_edit_nav.h"
#include "widgets/dg_popup.h"
#include "widgets/dg_row.h"
#include "wifi/wifi_service.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

static lv_obj_t *s_row_cur;                /* 当前连接行 */
static lv_obj_t *s_scan_list;              /* 扫描结果滚动窗口 */
static lv_obj_t *s_store_list;             /* 已存网络滚动窗口 */
static lv_obj_t *s_btn_scan;
static bool s_busy_join;                   /* join 进行中防重入 */

static char s_join_ssid[33];               /* 两步输入的草稿(ssid→psk) */

static void on_manual_add(lv_event_t *e);

/* ---- 刷新 ---- */

static void refresh_status(void)
{
    if (!s_row_cur)
        return;
    wifi_status_t st;
    wifi_service_status_get(&st);
    dg_row_set_value(s_row_cur, st.ssid[0] ? st.ssid : _("未连接"));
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

/* ---- 滚动窗口与行 ---- */

/* 卡片内的滚动窗口:同尺寸内层容器,左右 24 内边距让分隔线缩进,
 * 行宽 638;样式先清空,再显式补回 5px 圆角滚动条 */
static lv_obj_t *scroll_window_create(lv_obj_t *card)
{
    lv_obj_t *win = lv_obj_create(card);
    lv_obj_remove_style_all(win);
    lv_obj_set_size(win, LV_PCT(100), LV_PCT(100));
    lv_obj_align(win, LV_ALIGN_TOP_LEFT, 0, 0);
    lv_obj_set_style_bg_opa(win, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(win, 0, 0);
    lv_obj_set_style_pad_hor(win, DG_ROW_PAD_HOR, 0);
    lv_obj_set_style_pad_ver(win, 0, 0);
    lv_obj_set_style_pad_row(win, 0, 0);
    lv_obj_set_flex_flow(win, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(win, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START,
                          LV_FLEX_ALIGN_START);
    lv_obj_set_scroll_dir(win, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(win, LV_SCROLLBAR_MODE_ON);
    lv_obj_set_style_width(win, 5, LV_PART_SCROLLBAR);
    lv_obj_set_style_radius(win, LV_RADIUS_CIRCLE, LV_PART_SCROLLBAR);
    lv_obj_set_style_bg_color(win, DG_COL_CHEV(), LV_PART_SCROLLBAR);
    lv_obj_set_style_bg_opa(win, LV_OPA_40, LV_PART_SCROLLBAR);
    lv_obj_set_style_pad_all(win, 7, LV_PART_SCROLLBAR);
    return win;
}

/* 窗口内的行:宽度撑满 638,左右 padding 归零(缩进由窗口给) */
static lv_obj_t *row_add(lv_obj_t *list, const char *icon, const char *label,
                         bool chevron)
{
    const dg_row_cfg_t cfg = { .icon = icon, .label = label,
                               .no_chevron = !chevron };
    lv_obj_t *row = dg_row_create(list, &cfg, 0);
    lv_obj_set_style_pad_hor(row, 0, 0);
    return row;
}

/* 空结果/提示用的单行占位(96 高,文字左侧垂直居中) */
static void empty_row_add(lv_obj_t *list, const char *text)
{
    lv_obj_t *row = lv_obj_create(list);
    lv_obj_remove_style_all(row);
    lv_obj_clear_flag(row, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_clear_flag(row, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(row, LV_PCT(100), DG_ROW_H);
    lv_obj_t *l = lv_label_create(row);
    lv_obj_clear_flag(l, LV_OBJ_FLAG_CLICKABLE);
    lv_label_set_text(l, text);
    lv_obj_set_style_text_font(l, DG_FONT_CN, 0);
    lv_obj_set_style_text_color(l, DG_COL_TEXT(), 0);
    lv_obj_align(l, LV_ALIGN_LEFT_MID, 0, 0);
}

static void rebuild_scan_list(void)
{
    if (!s_scan_list)
        return;
    lv_obj_clean(s_scan_list);
    int n = wifi_service_scan_count();
    if (n == 0) {
        /* 空结果首行提示;手动添加入口仍在末行,不能因扫描无结果而消失 */
        empty_row_add(s_scan_list, _("无扫描结果,请重新扫描"));
    }
    for (int i = 0; i < n; i++) {
        wifi_scan_item_t it;
        if (wifi_service_scan_item(i, &it) != DG_OK)
            continue;
        lv_obj_t *row = row_add(s_scan_list, DG_ICON_WIFI, it.ssid, false);
        dg_chip_create(row, it.locked ? _("加密") : _("开放网络"),
                       it.locked ? DG_CHIP_NEUTRAL : DG_CHIP_PRIMARY);
        lv_obj_t *sig = lv_label_create(row);
        lv_obj_clear_flag(sig, LV_OBJ_FLAG_CLICKABLE);
        lv_label_set_text(sig, it.signal);
        lv_obj_set_style_text_font(sig, DG_FONT_SUB, 0);
        lv_obj_set_style_text_color(sig, DG_COL_TEXT_SUB(), 0);
        dg_row_add_cb(row, on_scan_item, (void *)(intptr_t)i);
    }
    /* 末行:手动添加入口 */
    lv_obj_t *add = row_add(s_scan_list, DG_ICON_PLUS, _("手动添加"), true);
    dg_row_add_cb(add, on_manual_add, NULL);
}

static void on_remove_confirm(void *ud, int idx)
{
    (void)ud;
    char ssid[33];
    if (wifi_service_store_item(idx, ssid, sizeof(ssid)) == DG_OK)
        wifi_service_remove(ssid);
    refresh_status();
    lv_obj_clean(s_store_list);          /* 下一页重建;此处简单置空提示 */
    empty_row_add(s_store_list, _("已删除"));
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
        empty_row_add(s_store_list, _("无已存网络"));
        return;
    }
    for (int i = 0; i < n; i++) {
        char ssid[33];
        if (wifi_service_store_item(i, ssid, sizeof(ssid)) != DG_OK)
            continue;
        lv_obj_t *row = row_add(s_store_list, DG_ICON_WIFI, ssid, true);
        dg_row_add_cb(row, on_store_item, (void *)(intptr_t)i);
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

    const lv_coord_t line_title = lv_font_get_line_height(DG_FONT_TITLE);
    const lv_coord_t line_cn = lv_font_get_line_height(DG_FONT_CN);
    const lv_coord_t line_sub = lv_font_get_line_height(DG_FONT_SUB);

    lv_obj_t *title = lv_label_create(parent);
    lv_label_set_text(title, _("WiFi 设置"));
    lv_obj_set_style_text_font(title, DG_FONT_TITLE, 0);
    lv_obj_set_style_text_color(title, DG_COL_TEXT(), 0);
    lv_obj_set_width(title, 380);
    lv_obj_set_height(title, line_title);
    lv_label_set_long_mode(title, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_align(title, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 24);

    static const dg_edit_nav_ops_t ops = { .is_dirty = NULL, .save = NULL };
    dg_edit_nav_create(parent, &ops, false);

    /* 卡片 A:当前连接(SSID 超宽打点,无箭头) */
    lv_obj_t *card_cur = dg_row_card_create(parent, 96, 96);
    const dg_row_cfg_t cur_cfg = { .icon = DG_ICON_WIFI,
                                   .label = _("当前连接"),
                                   .no_chevron = true };
    s_row_cur = dg_row_create(card_cur, &cur_cfg, 0);
    dg_row_set_last(s_row_cur);
    refresh_status();

    /* 标题行:扫描结果 + 扫描按钮(190×64,中心 609,240) */
    lv_obj_t *h1 = lv_label_create(parent);
    lv_label_set_text(h1, _("扫描结果"));
    lv_obj_set_style_text_font(h1, DG_FONT_CN, 0);
    lv_obj_set_style_text_color(h1, DG_COL_TEXT(), 0);
    lv_obj_align(h1, LV_ALIGN_TOP_LEFT, DG_PAD, 240 - line_cn / 2);

    s_btn_scan = dg_btn_create_light_lucide(parent, DG_ICON_REFRESH, _("扫描"));
    lv_obj_set_size(s_btn_scan, 190, 64);
    lv_obj_set_style_radius(s_btn_scan, DG_BTN_RADIUS, 0);
    lv_obj_align(s_btn_scan, LV_ALIGN_TOP_RIGHT, -DG_PAD, 208);
    lv_obj_add_event_cb(s_btn_scan, on_scan, LV_EVENT_CLICKED, NULL);

    /* 卡片 B:扫描结果滚动列表 */
    lv_obj_t *card_scan = dg_row_card_create(parent, 280, 384);
    s_scan_list = scroll_window_create(card_scan);

    /* 标题行:已存网络 + 点按条目删除 */
    lv_obj_t *h2 = lv_label_create(parent);
    lv_label_set_text(h2, _("已存网络"));
    lv_obj_set_style_text_font(h2, DG_FONT_CN, 0);
    lv_obj_set_style_text_color(h2, DG_COL_TEXT(), 0);
    lv_obj_align(h2, LV_ALIGN_TOP_LEFT, DG_PAD, 720 - line_cn / 2);

    lv_obj_t *h2_hint = lv_label_create(parent);
    lv_label_set_text(h2_hint, _("点按条目删除"));
    lv_obj_set_style_text_font(h2_hint, DG_FONT_SUB, 0);
    lv_obj_set_style_text_color(h2_hint, DG_COL_TEXT_SUB(), 0);
    lv_obj_align(h2_hint, LV_ALIGN_TOP_RIGHT, -DG_PAD, 720 - line_sub / 2);

    /* 卡片 C:已存网络滚动列表 */
    lv_obj_t *card_store = dg_row_card_create(parent, 760, 384);
    s_store_list = scroll_window_create(card_store);

    rebuild_scan_list();
    rebuild_store_list();
    wifi_service_scan();                 /* 进页即扫 */
}

void page_wifi_destroy(void)
{
    s_row_cur = NULL;
    s_scan_list = s_store_list = NULL;
    s_btn_scan = NULL;
    s_busy_join = false;
    DG_LOGI("[WIFINET]", "page destroy");
}
