/*
 * page_web_set.c — Web 管理页(spec-ui §3.3 设备管理 + spec-network §1)
 *
 * 内容:web 服务状态与局域网访问地址(只读显示)、当前账号、改账号/改口令。
 *
 * 为什么口令要输两次:口令是掩码输入,且这是远程管理入口——打错一位
 * 就再也登不进上位机(只能到设备上重设)。二次确认把误触挡在保存之前。
 *
 * 动作一律经 bridge 发事件(net 模块落地),失败原因由 presenter 弹窗显示;
 * 本页不发业务判断,也不直接读凭据。
 *
 * 2026-12-12 Precision Blue 版面:信息卡 A 三个两行式无箭头行,默认密码
 * 提示条(ERR_BG),操作卡 B 两个带箭头行,底部限宽提示。
 */
#include "page_web_set.h"
#include "bridge/bridge.h"
#include "dg_log.h"
#include "i18n.h"
#include "theme.h"
#include "valid_ui.h"
#include "widgets/dg_edit_nav.h"
#include "widgets/dg_popup.h"
#include "widgets/dg_row.h"

#include <stdio.h>
#include <string.h>

static lv_obj_t *s_row_status = NULL;
static lv_obj_t *s_row_url = NULL;
static lv_obj_t *s_row_user = NULL;
static lv_obj_t *s_warn = NULL;
static lv_timer_t *s_poll = NULL;

/* 2s 跟随刷新:状态经 EV_NET_WEB_STATE 回执渲染(page_web_set_show) */
static void poll_timer_cb(lv_timer_t *t)
{
    (void)t;
    bridge_web_state_req();
}

/* 待改的账号:空串 = 保持当前账号(只改口令) */
static char s_new_user[32] = "";
static char s_first_pwd[32] = "";
static int  s_pending = 0;                 /* 0 无 / 1 等新口令 / 2 等确认口令 */

/* ---- 口令二次确认流程 ---- */

static void ask_pwd_confirm(void);

static void on_pwd_first(void *ud, const char *text)
{
    (void)ud;
    snprintf(s_first_pwd, sizeof(s_first_pwd), "%s", text);
    s_pending = 2;
    ask_pwd_confirm();
}

static void on_pwd_second(void *ud, const char *text)
{
    (void)ud;
    s_pending = 0;
    if (strcmp(s_first_pwd, text) != 0) {
        dg_popup_fail(_("两次输入的密码不一致"), 2000, NULL, NULL);
        memset(s_first_pwd, 0, sizeof(s_first_pwd));
        return;
    }
    /* 提交给 net 模块(net 侧再跑一遍合法性 + 落库) */
    bridge_web_set(s_new_user, s_first_pwd);
    memset(s_first_pwd, 0, sizeof(s_first_pwd));
    dg_popup_success(_("正在保存"), 800, NULL, NULL);
}

static void on_popup_cancel(void *ud)
{
    (void)ud;
    s_pending = 0;
    memset(s_first_pwd, 0, sizeof(s_first_pwd));
    memset(s_new_user, 0, sizeof(s_new_user));
}

static void ask_pwd_confirm(void)
{
    dg_popup_input_cfg_t cfg = {
        .title = _("请再次输入新密码"),
        .mask_text = true,
        .start_alpha = true,               /* 口令常含字母 */
        .max_len = 31,
        .validate = dg_ui_valid_pwd,
        .on_confirm = on_pwd_second,
        .on_cancel = on_popup_cancel,
    };
    dg_popup_input(&cfg);
}

static void ask_pwd(void)
{
    s_pending = 1;
    dg_popup_input_cfg_t cfg = {
        .title = _("请输入新密码"),
        .mask_text = true,
        .start_alpha = true,
        .max_len = 31,
        .validate = dg_ui_valid_pwd,
        .on_confirm = on_pwd_first,
        .on_cancel = on_popup_cancel,
    };
    dg_popup_input(&cfg);
}

/* ---- 按钮 ---- */

/* 改账号:先输账号,再走口令二次确认(账号与口令一起保存——
 * 存储层一次写入,避免账号改了口令没改的中间态) */
static void on_edit_user(void *ud, const char *text)
{
    (void)ud;
    snprintf(s_new_user, sizeof(s_new_user), "%s", text);
    ask_pwd();
}

static void on_edit_user_click(lv_event_t *e)
{
    (void)e;
    dg_popup_input_cfg_t cfg = {
        .title = _("请输入新账号"),
        .mask_text = false,
        .start_alpha = true,
        .max_len = 31,
        .validate = dg_ui_valid_uid,
        .on_confirm = on_edit_user,
        .on_cancel = on_popup_cancel,
    };
    dg_popup_input(&cfg);
}

/* 只改口令:账号保持不变(空串 = net 侧沿用当前账号) */
static void on_edit_pwd_click(lv_event_t *e)
{
    (void)e;
    s_new_user[0] = '\0';
    ask_pwd();
}

/* ---- 页面 ---- */

static lv_obj_t *info_row_add(lv_obj_t *card, const char *icon,
                              const char *label, int32_t y)
{
    const dg_row_cfg_t cfg = { .icon = icon, .label = label,
                               .no_chevron = true };
    return dg_row_create(card, &cfg, y);
}

static lv_obj_t *action_row_add(lv_obj_t *card, const char *icon,
                                const char *label, int32_t y,
                                lv_event_cb_t cb)
{
    const dg_row_cfg_t cfg = { .icon = icon, .label = label };
    lv_obj_t *row = dg_row_create(card, &cfg, y);
    dg_row_add_cb(row, cb, NULL);
    return row;
}

void page_web_set_create(lv_obj_t *parent)
{
    DG_LOGI("[WEBSET]", "page create");
    lv_obj_set_style_bg_color(parent, DG_COL_BG(), 0);
    lv_obj_set_style_bg_opa(parent, LV_OPA_COVER, 0);

    const lv_coord_t line_title = lv_font_get_line_height(DG_FONT_TITLE);

    lv_obj_t *title = lv_label_create(parent);
    lv_label_set_text(title, _("Web 管理"));
    lv_obj_set_style_text_font(title, DG_FONT_TITLE, 0);
    lv_obj_set_style_text_color(title, DG_COL_TEXT(), 0);
    lv_obj_set_width(title, 380);
    lv_obj_set_height(title, line_title);
    lv_label_set_long_mode(title, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_align(title, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 24);

    /* 纯浏览页:只有返回,无保存概念 */
    dg_edit_nav_create(parent, NULL, false);

    /* 卡片 A:服务状态 / 访问地址 / 当前账号(两行式,无箭头) */
    lv_obj_t *card_a = dg_row_card_create(parent, 96, 288);
    s_row_status = info_row_add(card_a, DG_ICON_GLOBE, _("服务状态"), 0);
    s_row_url = info_row_add(card_a, DG_ICON_LINK, _("访问地址"), DG_ROW_H);
    s_row_user = info_row_add(card_a, DG_ICON_USER, _("当前账号"),
                              2 * DG_ROW_H);
    /* 先占住副行高度,异步状态回来时不会把单行撑成两行造成跳动 */
    dg_row_set_sub(s_row_status, "");
    dg_row_set_sub(s_row_url, "");
    dg_row_set_sub(s_row_user, "");
    dg_row_set_last(s_row_user);

    /* 默认密码提示条:ERR_BG 底、圆角 16、ALERT + 红字 */
    s_warn = lv_obj_create(parent);
    lv_obj_remove_style_all(s_warn);
    lv_obj_clear_flag(s_warn, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_clear_flag(s_warn, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(s_warn, DG_SCREEN_W - 2 * DG_PAD, 56);
    lv_obj_align(s_warn, LV_ALIGN_TOP_MID, 0, 400);
    lv_obj_set_style_bg_color(s_warn, DG_COL_ERR_BG(), 0);
    lv_obj_set_style_bg_opa(s_warn, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(s_warn, 16, 0);
    lv_obj_set_style_pad_hor(s_warn, 16, 0);
    lv_obj_set_style_pad_column(s_warn, 8, 0);
    lv_obj_set_flex_flow(s_warn, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(s_warn, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    lv_obj_t *warn_ico = lv_label_create(s_warn);
    lv_obj_clear_flag(warn_ico, LV_OBJ_FLAG_CLICKABLE);
    lv_label_set_text(warn_ico, DG_ICON_ALERT);
    lv_obj_set_style_text_font(warn_ico, DG_FONT_ICON, 0);
    lv_obj_set_style_text_color(warn_ico, DG_COL_ERR(), 0);
    lv_obj_t *warn_txt = lv_label_create(s_warn);
    lv_obj_clear_flag(warn_txt, LV_OBJ_FLAG_CLICKABLE);
    lv_label_set_text(warn_txt, _("默认密码,请尽快修改"));
    lv_obj_set_style_text_font(warn_txt, DG_FONT_SUB, 0);
    lv_obj_set_style_text_color(warn_txt, DG_COL_ERR(), 0);
    lv_obj_add_flag(s_warn, LV_OBJ_FLAG_HIDDEN);

    /* 卡片 B:修改账号 / 修改密码(带箭头) */
    lv_obj_t *card_b = dg_row_card_create(parent, 488, 192);
    action_row_add(card_b, DG_ICON_USER_PEN, _("修改账号"), 0,
                   on_edit_user_click);
    lv_obj_t *row_pwd = action_row_add(card_b, DG_ICON_KEY, _("修改密码"),
                                       DG_ROW_H, on_edit_pwd_click);
    dg_row_set_last(row_pwd);

    /* 底部提示:限宽 688 可换行 */
    lv_obj_t *hint = lv_label_create(parent);
    lv_label_set_text(hint, _("账号 3~31 位，密码 4~31 位；修改后上位机需重新登录"));
    lv_obj_set_style_text_font(hint, DG_FONT_SUB, 0);
    lv_obj_set_style_text_color(hint, DG_COL_TEXT_SUB(), 0);
    lv_obj_set_width(hint, DG_SCREEN_W - 2 * DG_PAD);
    lv_label_set_long_mode(hint, LV_LABEL_LONG_WRAP);
    lv_obj_align(hint, LV_ALIGN_TOP_MID, 0, 704);

    /* 首发请求由 show(on_enter)承担;2s 定时器跟随刷新(C6-3:create 里
     * 再直调一次是三连发) */
    s_poll = lv_timer_create(poll_timer_cb, 2000, NULL);
}

void page_web_set_destroy(void)
{
    if (s_poll) {
        lv_timer_delete(s_poll);
        s_poll = NULL;
    }
    DG_LOGI("[WEBSET]", "page destroy");
    s_row_status = s_row_url = s_row_user = s_warn = NULL;
    s_pending = 0;
    memset(s_first_pwd, 0, sizeof(s_first_pwd));
    memset(s_new_user, 0, sizeof(s_new_user));
}

void page_web_set_show(bool running, const char *url, const char *user,
                       bool pwd_default)
{
    if (s_row_status)
        dg_row_set_sub(s_row_status, running ? _("运行中") : _("未运行"));
    if (s_row_url)
        dg_row_set_sub(s_row_url, (url && url[0]) ? url : _("未获取到地址"));
    if (s_row_user)
        dg_row_set_sub(s_row_user, (user && user[0]) ? user : "-");
    if (s_warn) {
        if (pwd_default)
            lv_obj_clear_flag(s_warn, LV_OBJ_FLAG_HIDDEN);
        else
            lv_obj_add_flag(s_warn, LV_OBJ_FLAG_HIDDEN);
    }
}
