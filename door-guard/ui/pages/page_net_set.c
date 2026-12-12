/*
 * page_net_set.c — 网络配置设置页(接入方式 + IP/掩码/网关)
 *
 * 交互:行点击弹屏幕键盘编辑(预填当前期望值),右上「应用」经总线发给
 * 网络族落地(net_cfg 持久化 + 后台应用);应用是异步的,按钮置「应用中」,
 * 结果回执弹窗。
 *
 * 注意:本环境可能没有 DHCP 服务器(纯静态网线直连),切回 DHCP 会拿不到
 * 地址导致失联——选择静态/DHCP 时不立即应用,攒到「应用」一次下发。
 *
 * 2026-12-12 Precision Blue 版面:单卡片六行(96 高),WiFi 行随网卡族
 * 显隐时卡片高度在 480/576 之间切换,提示跟在卡片下方 20px。
 */
#include "page_net_set.h"
#include "cfg.h"
#include "dg_log.h"
#include "events.h"
#include "bridge/bridge.h"
#include "i18n.h"
#include "navigator/navigator.h"
#include "theme.h"
#include "valid.h"
#include "widgets/dg_btn.h"
#include "widgets/dg_edit_nav.h"
#include "widgets/dg_popup.h"
#include "widgets/dg_row.h"

#include <stdio.h>
#include <string.h>

/* 期望配置草稿(应用前攒在页内;dirty 与 device_config 对比) */
static bool s_is_static;
static char s_net_if[8];                       /* 网卡族:auto/eth/wifi(2026-12-12) */
static char s_ip[16], s_mask[16], s_gw[16];
static bool s_busy;                            /* 应用进行中 */

static lv_obj_t *s_card;                       /* 六行卡片 */
static lv_obj_t *s_row_mode, *s_row_if, *s_row_ip, *s_row_mask, *s_row_gw;
static lv_obj_t *s_row_wifi;                   /* WiFi 设置入口行(按族显隐) */
static lv_obj_t *s_hint;                       /* 卡片下方提示 */
static lv_obj_t *s_btn_apply;

/* ---- 点分地址校验(UI 侧初检;最终以 net_cfg_validate 为准)----
 * 形态规则在 proto/valid(dg_valid_ipv4,一处定义);对象段取值(IP 不得为
 * 0/环回/链路本地,掩码连续,网关可空非 0)是网络语义,本页判 */

static bool quad_vals(const char *s, unsigned v[4])
{
    return dg_valid_ipv4(s) == DG_OK &&
           sscanf(s, "%u.%u.%u.%u", &v[0], &v[1], &v[2], &v[3]) == 4;
}

static bool mask_continuous(const char *s)
{
    unsigned v[4];
    if (!quad_vals(s, v))
        return false;
    uint32_t m = (v[0] << 24) | (v[1] << 16) | (v[2] << 8) | v[3];
    /* 连续性:高 1 低 0 ⟺ m 加最低置位位回绕到 0(net_cfg_mask_plen 同款) */
    return m != 0 && (uint32_t)(m + (m & (~m + 1u))) == 0;
}

static const char *v_ip(const char *t)
{
    unsigned v[4];
    if (!quad_vals(t, v) || v[0] == 0 || v[0] == 127 ||
        (v[0] == 169 && v[1] == 254))
        return _("IP 不合法");                   /* 0.x/环回/链路本地无意义 */
    return NULL;
}

static const char *v_mask(const char *t)
{
    return mask_continuous(t) ? NULL : _("掩码不合法");
}

static const char *v_gw(const char *t)
{
    if (t[0] == '\0')
        return NULL;                           /* 网关可空 = 不设默认路由 */
    unsigned v[4];
    if (!quad_vals(t, v) || (v[0] | v[1] | v[2] | v[3]) == 0)
        return _("网关不合法");
    return NULL;
}

/* ---- 点号固定输入(键盘无点号键,用户只敲数字)----
 * 预填=现值补零成 12 位;键入中 dg_ipv4_autodot 每 3 位自动插点号;
 * 确认门禁=恰好 12 位,存盘前规范化去前导零(否则 inet_pton 类解析拒收) */

static bool input_complete(const char *t)
{
    int n = 0;
    for (const char *p = t; *p; p++)
        n += (*p >= '0' && *p <= '9');
    return n == 12;
}

static const char *v_ip_input(const char *t)
{
    if (!input_complete(t))
        return _("请输满 12 位数字,点号自动补全");
    return v_ip(t);
}

static const char *v_mask_input(const char *t)
{
    if (!input_complete(t))
        return _("请输满 12 位数字,点号自动补全");
    return v_mask(t);
}

static const char *v_gw_input(const char *t)
{
    if (t[0] == '\0')
        return NULL;                           /* 清空 = 不设网关 */
    if (!input_complete(t))
        return _("请输满 12 位数字,点号自动补全");
    return v_gw(t);
}

/* ---- 草稿与 dirty ---- */

static void draft_from_cfg(void)
{
    const dg_cfg_t *c = cfg_get();
    s_is_static = c && strcmp(c->net_mode, "static") == 0;
    snprintf(s_net_if, sizeof(s_net_if), "%s",
             (c && c->net_if[0]) ? c->net_if : "auto");
    snprintf(s_ip, sizeof(s_ip), "%s", c ? c->net_ip : "");
    snprintf(s_mask, sizeof(s_mask), "%s", c ? c->net_mask : "");
    snprintf(s_gw, sizeof(s_gw), "%s", c ? c->net_gw : "");
}

static bool is_dirty(void)
{
    const dg_cfg_t *c = cfg_get();
    if (!c)
        return false;
    if (s_is_static != (strcmp(c->net_mode, "static") == 0))
        return true;
    if (strcmp(s_net_if, c->net_if[0] ? c->net_if : "auto") != 0)
        return true;
    if (s_is_static)
        return strcmp(s_ip, c->net_ip) != 0 ||
               strcmp(s_mask, c->net_mask) != 0 ||
               strcmp(s_gw, c->net_gw) != 0;
    return false;
}

/* 动态把最后可见行改为无底边;恢复时补回行分隔线 */
static void row_set_last(lv_obj_t *row, bool last)
{
    if (!row)
        return;
    if (last) {
        dg_row_set_last(row);
        return;
    }
    lv_obj_set_style_border_width(row, 1, 0);
    lv_obj_set_style_pad_bottom(row, 1, 0);
}

static void refresh_rows(void)
{
    if (!s_row_mode)
        return;
    dg_row_set_value(s_row_mode,
                     s_is_static ? _("静态地址") : _("DHCP 自动获取"));
    dg_row_set_value(s_row_if,
                     strcmp(s_net_if, "eth") == 0 ? _("有线网口")
                     : (strcmp(s_net_if, "wifi") == 0 ? _("WiFi")
                                                      : _("自动")));
    dg_row_set_value(s_row_ip, s_is_static ? (s_ip[0] ? s_ip : _("无"))
                                           : _("自动获取"));
    dg_row_set_value(s_row_mask, s_is_static ? (s_mask[0] ? s_mask : _("无"))
                                             : _("自动获取"));
    dg_row_set_value(s_row_gw, s_is_static ? (s_gw[0] ? s_gw : _("无"))
                                           : _("自动获取"));
    /* WiFi 设置入口只在 WiFi/自动族出现(2026-12-12 用户要求):选了有线
     * 网口还摆着 WiFi 管理入口,语义上自相矛盾。跟随网卡选择即时显隐。 */
    const bool wifi_visible = strcmp(s_net_if, "eth") != 0;
    if (s_row_wifi) {
        if (wifi_visible)
            lv_obj_clear_flag(s_row_wifi, LV_OBJ_FLAG_HIDDEN);
        else
            lv_obj_add_flag(s_row_wifi, LV_OBJ_FLAG_HIDDEN);
    }
    /* 卡片底边落在网关行或 WiFi 行;提示始终距卡片底 20px */
    const lv_coord_t card_h = wifi_visible ? 576 : 480;
    if (s_card)
        lv_obj_set_height(s_card, card_h);
    if (s_hint)
        lv_obj_align(s_hint, LV_ALIGN_TOP_MID, 0, 96 + card_h + 20);
    row_set_last(s_row_gw, !wifi_visible);
    row_set_last(s_row_wifi, wifi_visible);
}

/* ---- 网卡选择行(2026-12-12):显式指定配置目标,从源头避免选口歧义 ---- */

static void draft_set_if(void *ud, int idx)
{
    (void)ud;
    /* 与弹窗选项顺序一致:0=有线网口 1=WiFi 2=自动 */
    const char *fam = (idx == 0) ? "eth" : (idx == 1) ? "wifi" : "auto";
    if (strcmp(fam, s_net_if) == 0)
        return;
    snprintf(s_net_if, sizeof(s_net_if), "%s", fam);
    refresh_rows();
}

static void on_if(lv_event_t *e)
{
    (void)e;
    const char *const opts[] = { _("有线网口"), _("WiFi"), _("自动") };
    dg_popup_choice(_("网卡选择"), opts, 3, draft_set_if, NULL, NULL);
}

static void on_wifi_entry(lv_event_t *e)
{
    (void)e;
    navigator_push("wifi_set");         /* 扫描/连接/已存管理独立页 */
}

/* ---- 行点击:编辑弹窗 ---- */

static void draft_set_static(void *ud, int idx)
{
    (void)ud;
    bool want = (idx == 1);
    if (want == s_is_static)
        return;
    s_is_static = want;
    refresh_rows();
}

static void on_mode(lv_event_t *e)
{
    (void)e;
    const char *const opts[] = { _("DHCP 自动获取"), _("静态地址") };
    dg_popup_choice(_("接入方式"), opts, 2, draft_set_static, NULL, NULL);
}

static void edit_mask(void *ud, const char *text);
static void edit_gw(void *ud, const char *text);

static void edit_ip(void *ud, const char *text)
{
    (void)ud;
    char norm[16];
    if (!dg_ipv4_normalize(text, norm, sizeof(norm)))
        snprintf(norm, sizeof(norm), "%s", text);  /* 校验已拦,防御保底 */
    snprintf(s_ip, sizeof(s_ip), "%s", norm);
    refresh_rows();
}

static void on_ip(lv_event_t *e)
{
    (void)e;
    char init[16];
    dg_ipv4_pad(s_ip, init, sizeof(init));     /* 现值 → 12 位补零(点号固定) */
    const dg_popup_input_cfg_t cfg = {
        .title = _("IP 地址"), .start_alpha = false, .max_len = 15,
        .initial = init, .format = dg_ipv4_autodot,
        .validate = v_ip_input, .on_confirm = edit_ip,
    };
    dg_popup_input(&cfg);
}

static void on_mask(lv_event_t *e)
{
    (void)e;
    char init[16];
    dg_ipv4_pad(s_mask, init, sizeof(init));
    const dg_popup_input_cfg_t cfg = {
        .title = _("子网掩码"), .start_alpha = false, .max_len = 15,
        .initial = init, .format = dg_ipv4_autodot,
        .validate = v_mask_input, .on_confirm = edit_mask,
    };
    dg_popup_input(&cfg);
}

static void edit_mask(void *ud, const char *text)
{
    (void)ud;
    char norm[16];
    if (!dg_ipv4_normalize(text, norm, sizeof(norm)))
        snprintf(norm, sizeof(norm), "%s", text);
    snprintf(s_mask, sizeof(s_mask), "%s", norm);
    refresh_rows();
}

static void on_gw(lv_event_t *e)
{
    (void)e;
    char init[16];
    dg_ipv4_pad(s_gw, init, sizeof(init));     /* 空 = 清网关语义保持 */
    const dg_popup_input_cfg_t cfg = {
        .title = _("默认网关"), .start_alpha = false, .max_len = 15,
        .initial = init, .format = dg_ipv4_autodot,
        .validate = v_gw_input, .on_confirm = edit_gw,
    };
    dg_popup_input(&cfg);
}

static void edit_gw(void *ud, const char *text)
{
    (void)ud;
    char norm[16];
    if (!dg_ipv4_normalize(text, norm, sizeof(norm)))
        snprintf(norm, sizeof(norm), "%s", text);  /* 空/异常原样存 */
    snprintf(s_gw, sizeof(s_gw), "%s", norm);
    refresh_rows();
}

/* ---- 应用 ---- */

static bool apply_cfg(void)
{
    if (s_busy)
        return false;
    if (s_is_static) {
        if (v_ip(s_ip) || v_mask(s_mask) || v_gw(s_gw)) {
            dg_popup_fail(_("地址不合法,请检查"), 2000, NULL, NULL);
            return false;
        }
    }
    bridge_net_cfg_set(s_net_if, s_is_static, s_ip, s_mask, s_gw); /* C4:出站统一经桥 */
    s_busy = true;
    if (s_btn_apply) {
        dg_btn_set_label(s_btn_apply, _("应用中"));
        lv_obj_add_state(s_btn_apply, LV_STATE_DISABLED);
    }
    return true;
}

static void on_apply(lv_event_t *e)
{
    (void)e;
    if (!apply_cfg())
        return;
    dg_popup_success(_("正在应用"), 1000, NULL, NULL);
}

void page_net_set_on_result(bool ok, int err, const char *ip)
{
    (void)err;
    s_busy = false;
    if (s_btn_apply) {
        dg_btn_set_label(s_btn_apply, _("应用配置"));
        lv_obj_remove_state(s_btn_apply, LV_STATE_DISABLED);
    }
    if (ok) {
        draft_from_cfg();                        /* 草稿对齐已保存值 */
        refresh_rows();
        dg_popup_success(_("配置已应用"), 1800, NULL, NULL);
    } else {
        char buf[96];
        snprintf(buf, sizeof(buf), _("应用失败(当前 %s)"), ip ? ip : "0.0.0.0");
        dg_popup_fail(buf, 2500, NULL, NULL);
    }
}

/* ---- 装配 ---- */

static lv_obj_t *row_add(lv_obj_t *card, const char *icon, const char *label,
                         int32_t y, lv_event_cb_t cb)
{
    const dg_row_cfg_t cfg = { .icon = icon, .label = label };
    lv_obj_t *row = dg_row_create(card, &cfg, y);
    if (cb)
        dg_row_add_cb(row, cb, NULL);
    return row;
}

void page_net_set_create(lv_obj_t *parent)
{
    DG_LOGI("[NETSET]", "page create");
    lv_obj_set_style_bg_color(parent, DG_COL_BG(), 0);
    lv_obj_set_style_bg_opa(parent, LV_OPA_COVER, 0);

    const lv_coord_t line_title = lv_font_get_line_height(DG_FONT_TITLE);
    lv_obj_t *title = lv_label_create(parent);
    lv_label_set_text(title, _("网络配置"));
    lv_obj_set_style_text_font(title, DG_FONT_TITLE, 0);
    lv_obj_set_style_text_color(title, DG_COL_TEXT(), 0);
    lv_obj_set_width(title, 380);
    lv_obj_set_height(title, line_title);
    lv_label_set_long_mode(title, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_align(title, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 24);

    /* 统一编辑导航:左上返回(带未保存确认);保存退出=发出应用请求 */
    static const dg_edit_nav_ops_t ops = { .is_dirty = is_dirty,
                                           .save = apply_cfg };
    dg_edit_nav_create(parent, &ops, false);

    /* 六行单卡片:接入方式 / 网卡选择 / IP / 掩码 / 网关 / WiFi 设置 */
    s_card = dg_row_card_create(parent, 96, 576);
    s_row_mode = row_add(s_card, DG_ICON_NETWORK, _("接入方式"), 0, on_mode);
    s_row_if = row_add(s_card, DG_ICON_ROUTER, _("网卡选择"), DG_ROW_H, on_if);
    s_row_ip = row_add(s_card, DG_ICON_GLOBE, _("IP 地址"), 2 * DG_ROW_H, on_ip);
    s_row_mask = row_add(s_card, DG_ICON_NETWORK, _("子网掩码"),
                         3 * DG_ROW_H, on_mask);
    s_row_gw = row_add(s_card, DG_ICON_ROUTER, _("网关"),
                       4 * DG_ROW_H, on_gw);
    s_row_wifi = row_add(s_card, DG_ICON_WIFI, _("WiFi 设置"),
                         5 * DG_ROW_H, on_wifi_entry);

    /* 右上「应用」:190 宽给英文译文留位置 */
    s_btn_apply = dg_btn_create_lucide(parent, DG_ICON_CHECK, _("应用配置"));
    lv_obj_set_size(s_btn_apply, 190, 64);
    lv_obj_set_style_radius(s_btn_apply, DG_BTN_RADIUS, 0);
    lv_obj_align(s_btn_apply, LV_ALIGN_TOP_RIGHT, -DG_PAD, 16);
    lv_obj_add_event_cb(s_btn_apply, on_apply, LV_EVENT_CLICKED, NULL);

    /* 提示:限宽 688 居中换行(英文整句约 837px,不限宽会出屏) */
    s_hint = lv_label_create(parent);
    lv_label_set_text(s_hint, _("静态地址应用后,上位机请改用新地址访问"));
    lv_obj_set_style_text_font(s_hint, DG_FONT_SUB, 0);
    lv_obj_set_style_text_color(s_hint, DG_COL_TEXT_SUB(), 0);
    lv_obj_set_width(s_hint, DG_SCREEN_W - 2 * DG_PAD);
    lv_label_set_long_mode(s_hint, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_align(s_hint, LV_TEXT_ALIGN_CENTER, 0);

    draft_from_cfg();
    refresh_rows();
}

void page_net_set_destroy(void)
{
    s_card = NULL;
    s_row_mode = s_row_if = s_row_ip = s_row_mask = s_row_gw = NULL;
    s_row_wifi = NULL;
    s_hint = NULL;
    s_btn_apply = NULL;
    s_busy = false;
    DG_LOGI("[NETSET]", "page destroy");
}
