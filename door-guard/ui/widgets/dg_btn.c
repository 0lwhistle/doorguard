/*
 * dg_btn.c — 统一按钮实现
 *
 * 文字对比度(2026-09-27 用户反馈「字体要黑色/白色,不然看不清」):
 * 深底按钮白字、浅底按钮黑字之外,**按下换底色时文字必须跟着换色**——
 * 浅底按钮按下变主蓝,深色字不改白色就成了蓝底黑字,几乎不可读。
 * 通过给 label 挂 LV_STATE_PRESSED 文字样式实现,创建时一次到位。
 *
 * 2026-12-12:新增 Lucide 图标字体变体与 ghost。内置 LV_SYMBOL_* 仍走
 * Montserrat(旧页面不动);DG_ICON_* 走 dg_font_icons_32。两套不能混用。
 */
#include "dg_btn.h"
#include "theme.h"

static void style_init(lv_obj_t *btn, lv_color_t bg, lv_color_t bg_pressed)
{
    /* 按下态要下传到子 label/图标,否则蓝底黑字(LVGL 9.5 需显式 TRICKLE) */
    lv_obj_add_flag(btn, LV_OBJ_FLAG_STATE_TRICKLE);
    lv_obj_set_size(btn, LV_PCT(100), DG_BTN_H);
    lv_obj_set_style_radius(btn, DG_RADIUS, 0);
    lv_obj_set_style_bg_color(btn, bg, 0);
    lv_obj_set_style_bg_color(btn, bg_pressed, LV_PART_MAIN | LV_STATE_PRESSED);
    lv_obj_set_style_shadow_width(btn, 0, 0);
    /* 半透明白描边:实心控件顶部加一道高光边,轻推层次感(不引入阴影,
     * 全屏重绘架构下阴影是渲染税) */
    lv_obj_set_style_border_width(btn, 2, 0);
    lv_obj_set_style_border_color(btn, DG_COL_BG(), 0);
    lv_obj_set_style_border_opa(btn, DG_OPA_CARD_LINE, 0);
}

/* 内容行(图标 + 文本):rest_color 常态字色,pressed_color 按下态字色 */
static lv_obj_t *content_row_create(lv_obj_t *btn, const char *icon,
                                    const char *label, lv_color_t rest_color,
                                    lv_color_t pressed_color,
                                    const lv_font_t *icon_font)
{
    lv_obj_t *row = lv_obj_create(btn);
    lv_obj_remove_style_all(row);
    /* v9 行为差异(2026-09-23 板端实测):lv_obj 默认 CLICKABLE,内容行会
     * 命中测试胜出并吞掉 CLICKED(行内 label 已被 v9 置为不可点击,但行
     * 本身不是),点在按钮正中时按钮回调收不到事件——行必须不可点击 */
    lv_obj_clear_flag(row, LV_OBJ_FLAG_CLICKABLE);
    /* 按下态要穿到图标/文字 label:TRICKLE 只传给直接子对象,中间容器
     * 自己也必须带这个标志,否则蓝底黑字(2026-12-12 实测) */
    lv_obj_add_flag(row, LV_OBJ_FLAG_STATE_TRICKLE);
    lv_obj_set_size(row, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_center(row);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_column(row, 12, 0);

    if (icon && *icon) {
        lv_obj_t *sym = lv_label_create(row);
        lv_label_set_text(sym, icon);
        lv_obj_set_style_text_color(sym, rest_color, 0);
        lv_obj_set_style_text_color(sym, pressed_color, LV_STATE_PRESSED);
        lv_obj_set_style_text_font(sym, icon_font, 0);
    }
    lv_obj_t *txt = lv_label_create(row);
    lv_label_set_text(txt, label);
    lv_obj_set_style_text_color(txt, rest_color, 0);
    lv_obj_set_style_text_color(txt, pressed_color, LV_STATE_PRESSED);
    lv_obj_set_style_text_font(txt, DG_FONT_CN, 0);
    return row;
}

lv_obj_t *dg_btn_create(lv_obj_t *parent, const char *icon, const char *label)
{
    lv_obj_t *btn = lv_button_create(parent);
    style_init(btn, DG_COLOR_PRIM(), DG_COLOR_DARKC());
    content_row_create(btn, icon, label, DG_COL_BG(), DG_COL_BG(),
                       &lv_font_montserrat_28);
    return btn;
}

lv_obj_t *dg_btn_create_light(lv_obj_t *parent, const char *icon, const char *label)
{
    lv_obj_t *btn = lv_button_create(parent);
    /* 按下变主蓝:字与图标同步转白(浅底黑字的按下态不再不可读) */
    style_init(btn, DG_COL_BG_LIGHT(), DG_COLOR_PRIM());
    content_row_create(btn, icon, label, DG_COL_TEXT(), DG_COL_BG(),
                       &lv_font_montserrat_28);
    return btn;
}

lv_obj_t *dg_btn_create_danger(lv_obj_t *parent, const char *icon, const char *label)
{
    lv_obj_t *btn = lv_button_create(parent);
    /* 删除/清除等破坏性操作专用:红底白字,按下加深(仍白字) */
    style_init(btn, DG_COL_ERR(), DG_COL_ERR_DARK());
    content_row_create(btn, icon, label, DG_COL_BG(), DG_COL_BG(),
                       &lv_font_montserrat_28);
    return btn;
}

/* ---- Lucide 图标字体变体 ---- */

lv_obj_t *dg_btn_create_lucide(lv_obj_t *parent, const char *icon, const char *label)
{
    lv_obj_t *btn = lv_button_create(parent);
    style_init(btn, DG_COLOR_PRIM(), DG_COLOR_DARKC());
    content_row_create(btn, icon, label, DG_COL_BG(), DG_COL_BG(), DG_FONT_ICON);
    return btn;
}

lv_obj_t *dg_btn_create_light_lucide(lv_obj_t *parent, const char *icon, const char *label)
{
    lv_obj_t *btn = lv_button_create(parent);
    style_init(btn, DG_COL_BG_LIGHT(), DG_COLOR_PRIM());
    content_row_create(btn, icon, label, DG_COL_TEXT(), DG_COL_BG(), DG_FONT_ICON);
    return btn;
}

lv_obj_t *dg_btn_create_danger_lucide(lv_obj_t *parent, const char *icon, const char *label)
{
    lv_obj_t *btn = lv_button_create(parent);
    style_init(btn, DG_COL_ERR(), DG_COL_ERR_DARK());
    content_row_create(btn, icon, label, DG_COL_BG(), DG_COL_BG(), DG_FONT_ICON);
    return btn;
}

/* 白底描边 + 黑字 + 蓝图标;按下整块变主蓝,字/图标转白,描边转主蓝 */
lv_obj_t *dg_btn_create_outline_lucide(lv_obj_t *parent, const char *icon, const char *label)
{
    lv_obj_t *btn = lv_button_create(parent);
    lv_obj_set_size(btn, LV_PCT(100), DG_BTN_H);
    lv_obj_set_style_radius(btn, DG_RADIUS, 0);
    lv_obj_set_style_bg_color(btn, DG_COL_BG(), 0);
    lv_obj_set_style_bg_color(btn, DG_COLOR_PRIM(), LV_PART_MAIN | LV_STATE_PRESSED);
    lv_obj_set_style_border_width(btn, 1, 0);
    lv_obj_set_style_border_color(btn, DG_COL_BORDER(), 0);
    lv_obj_set_style_border_color(btn, DG_COLOR_PRIM(), LV_PART_MAIN | LV_STATE_PRESSED);
    lv_obj_set_style_shadow_width(btn, 0, 0);
    lv_obj_add_flag(btn, LV_OBJ_FLAG_STATE_TRICKLE);
    lv_obj_t *row = content_row_create(btn, icon, label, DG_COL_TEXT(), DG_COL_BG(),
                                       DG_FONT_ICON);
    if (icon && *icon) {
        lv_obj_t *sym = lv_obj_get_child(row, 0);
        if (sym) {
            lv_obj_set_style_text_color(sym, DG_COLOR_PRIM(), 0);
            lv_obj_set_style_text_color(sym, DG_COL_BG(), LV_STATE_PRESSED);
        }
    }
    return btn;
}

lv_obj_t *dg_btn_create_ghost(lv_obj_t *parent, const char *icon, const char *label)
{
    lv_obj_t *btn = lv_button_create(parent);
    lv_obj_set_size(btn, LV_PCT(100), DG_BTN_H);
    lv_obj_set_style_radius(btn, DG_RADIUS + 6, 0);
    lv_obj_set_style_bg_color(btn, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(btn, LV_OPA_50, 0);
    lv_obj_set_style_bg_color(btn, lv_color_black(), LV_PART_MAIN | LV_STATE_PRESSED);
    lv_obj_set_style_bg_opa(btn, LV_OPA_70, LV_PART_MAIN | LV_STATE_PRESSED);
    lv_obj_set_style_shadow_width(btn, 0, 0);
    /* LVGL 没有 backdrop blur:纯色半透明 + 1px 白边(2026-12-12) */
    lv_obj_set_style_border_width(btn, 1, 0);
    lv_obj_set_style_border_color(btn, lv_color_white(), 0);
    lv_obj_set_style_border_opa(btn, LV_OPA_30, 0);
    content_row_create(btn, icon, label, DG_COL_BG(), DG_COL_BG(), DG_FONT_ICON);
    return btn;
}

void dg_btn_set_label(lv_obj_t *btn, const char *label)
{
    if (!btn || !label)
        return;
    /* 结构约定(见 content_row_create):btn → 行容器 → [图标 label?] + 文本 label,
     * 文本 label 必是行容器的最后一个子对象 */
    lv_obj_t *row = lv_obj_get_child(btn, 0);
    uint32_t n = row ? lv_obj_get_child_cnt(row) : 0;
    if (n == 0)
        return;
    lv_obj_t *txt = lv_obj_get_child(row, n - 1);
    if (txt && lv_obj_check_type(txt, &lv_label_class))
        lv_label_set_text(txt, label);
}