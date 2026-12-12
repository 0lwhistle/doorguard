/*
 * page_device_data.c — 设备数据页(设备管理 → 关于设备 → 设备数据;2026-10-11)
 *
 * 四个破坏性操作(清指纹/清用户/清数据/复位配置),全部 danger 行 + 二次确认。
 * 交互:点击 → dg_popup_choice_ex 确认 → on_pick 里 s_pending_op 先记后发
 * (bridge_data_op),回执经 UI_EVT_DATA_OP_RESULT 由 presenter 转回本页,
 * 按 s_pending_op 配对——陈旧或他页的回执一律丢弃。
 * 结果弹窗在本页发(与 about 页同款):收到回执即弹,不持有任何控件指针;
 * 页面销毁时把 s_pending_op 归 -1,迟到的回执自然不匹配、不会弹到别的页上。
 * 2026-12-12 第三批重排:提示条 + 4 个 danger 行(方案 §5.10)。
 */
#include "page_device_data.h"
#include "dg_log.h"
#include "err.h"                         /* DG_OK:回执成功判定 */
#include "bridge/bridge.h"
#include "i18n.h"
#include "navigator/navigator.h"
#include "theme.h"
#include "widgets/dg_btn.h"
#include "widgets/dg_popup.h"
#include "widgets/dg_row.h"

#include <stdint.h>

/* 最后发出的 op:回执按它配对(页面销毁归 -1,见上) */
static int32_t s_pending_op = -1;

static void on_back(lv_event_t *e)
{
    (void)e;
    navigator_back();
}

/* 确认「清除」:op 经 ud 带入(与多选弹窗的 (void *)(intptr_t) 同款打包) */
static void confirm_pick(void *ud, int idx)
{
    if (idx != 0)
        return;
    int32_t op = (int32_t)(intptr_t)ud;
    s_pending_op = op;               /* 先记后发:回执可能极快回来 */
    bridge_data_op(op);
}

/* 统一的二次确认弹窗:标题区分动作,唯一选项红底(破坏性) */
static void ask_clear(const char *title, int32_t op)
{
    const char *const opts[] = { _("清除") };
    dg_popup_choice_ex(title, opts, 1, 1u << 0, confirm_pick, NULL,
                       (void *)(intptr_t)op);
}

static void on_finger_clear(lv_event_t *e)
{
    (void)e;
    ask_clear(_("确认清除所有指纹?"), DG_DATA_OP_FINGER_CLEAR);
}

static void on_user_clear(lv_event_t *e)
{
    (void)e;
    ask_clear(_("确认清除所有用户?"), DG_DATA_OP_USER_CLEAR);
}

/* ALL_CLEAR 确认:正文单独承载「保留什么」,不把长括号塞进标题/按钮 */
static void all_clear_ok(void *ud)
{
    (void)ud;
    s_pending_op = DG_DATA_OP_ALL_CLEAR;   /* 先记后发:回执可能极快回来 */
    bridge_data_op(DG_DATA_OP_ALL_CLEAR);
}

static void on_all_clear(lv_event_t *e)
{
    (void)e;
    /* P2(2026-11-21 审查):ALL_CLEAR 边界=清用户+恢复默认配置,
     * 通行记录与 Web 账号保留(审计连续性),文案明示防运维误判已脱敏 */
    dg_popup_detail(_("确认清除所有数据"), _("通行记录与Web账号保留"),
                    true, all_clear_ok, NULL);
}

static void on_cfg_reset(lv_event_t *e)
{
    (void)e;
    ask_clear(_("确认恢复默认配置?"), DG_DATA_OP_CFG_RESET);
}

void page_device_data_on_result(const ev_sys_data_op_t *ev)
{
    if (ev->op != s_pending_op)
        return;                      /* 陈旧/他页回执:丢弃 */
    s_pending_op = -1;
    if (ev->err == DG_OK)
        dg_popup_success(_("已清除"), 1500, NULL, NULL);
    else
        dg_popup_fail(_("操作失败"), 1500, NULL, NULL);
}

/* 顶部提示条:ERR_BG 底 + ALERT 图标 + 红字 */
static void warn_bar_create(lv_obj_t *parent)
{
    lv_obj_t *bar = lv_obj_create(parent);
    lv_obj_remove_style_all(bar);
    lv_obj_clear_flag(bar, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_clear_flag(bar, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(bar, DG_SCREEN_W - 2 * DG_PAD, 64);
    lv_obj_align(bar, LV_ALIGN_TOP_MID, 0, 96);
    lv_obj_set_style_bg_color(bar, DG_COL_ERR_BG(), 0);
    lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(bar, 16, 0);
    lv_obj_set_style_pad_hor(bar, DG_ROW_PAD_HOR, 0);
    lv_obj_set_style_pad_column(bar, 12, 0);
    lv_obj_set_flex_flow(bar, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(bar, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);

    lv_obj_t *ico = lv_label_create(bar);
    lv_label_set_text(ico, DG_ICON_ALERT);
    lv_obj_set_style_text_font(ico, DG_FONT_ICON, 0);
    lv_obj_set_style_text_color(ico, DG_COL_ERR(), 0);

    lv_obj_t *txt = lv_label_create(bar);
    lv_label_set_text(txt, _("清除后不可恢复"));
    lv_obj_set_style_text_font(txt, DG_FONT_SUB, 0);
    lv_obj_set_style_text_color(txt, DG_COL_ERR(), 0);
}

void page_device_data_create(lv_obj_t *parent)
{
    DG_LOGI("[DEVICE_DATA]", "page create");
    lv_obj_set_style_bg_color(parent, DG_COL_BG(), 0);
    lv_obj_set_style_bg_opa(parent, LV_OPA_COVER, 0);

    lv_obj_t *title = lv_label_create(parent);
    lv_label_set_text(title, _("设备数据"));
    lv_obj_set_style_text_font(title, DG_FONT_TITLE, 0);
    lv_obj_set_style_text_color(title, DG_COL_TEXT(), 0);
    lv_obj_set_width(title, 380);
    lv_obj_set_height(title, 44);
    lv_obj_set_style_text_align(title, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(title, LV_LABEL_LONG_DOT);
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 24);

    lv_obj_t *back = dg_btn_create_light_lucide(parent, DG_ICON_ARROW_LEFT,
                                                _("返回"));
    lv_obj_set_size(back, 150, 64);
    lv_obj_align(back, LV_ALIGN_TOP_LEFT, DG_PAD, 16);
    lv_obj_add_event_cb(back, on_back, LV_EVENT_CLICKED, NULL);

    warn_bar_create(parent);

    /* 4 个 danger 行,行中心 224 / 320 / 416 / 512 */
    lv_obj_t *card = dg_row_card_create(parent, 176, 384);

    const struct {
        const char *icon;
        const char *label;
        lv_event_cb_t cb;
    } ROWS[] = {
        { DG_ICON_TRASH,      _("清除所有指纹"), on_finger_clear },
        { DG_ICON_TRASH,      _("清除所有用户"), on_user_clear },
        { DG_ICON_TRASH,      _("清除所有数据"), on_all_clear },
        { DG_ICON_ROTATE_CCW, _("恢复默认配置"), on_cfg_reset },
    };

    lv_obj_t *rows[sizeof(ROWS) / sizeof(ROWS[0])] = { 0 };
    for (size_t i = 0; i < sizeof(ROWS) / sizeof(ROWS[0]); i++) {
        const dg_row_cfg_t cfg = {
            .icon = ROWS[i].icon,
            .label = ROWS[i].label,
            .danger = true,
        };
        lv_obj_t *row = dg_row_create(card, &cfg, (int32_t)i * DG_ROW_H);
        dg_row_add_cb(row, ROWS[i].cb, NULL);
        rows[i] = row;
    }
    dg_row_set_last(rows[sizeof(ROWS) / sizeof(ROWS[0]) - 1]);
}

void page_device_data_destroy(void)
{
    s_pending_op = -1;               /* 迟到的回执不再弹到别的页上 */
    DG_LOGI("[DEVICE_DATA]", "page destroy");
}
