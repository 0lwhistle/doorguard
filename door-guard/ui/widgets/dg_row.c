/*
 * dg_row.c — 设置行实现(2026-12-12 Precision Blue 第三批)
 *
 * 结构:行(透明底 + 下边框) → 图标块 / 文字列(主标签 + 副标签)/ 值 / 动作文字 / 箭头
 * 懒建标记:每个懒建对象用 user_data 挂一个模块内哨兵地址,供后续按标记查找
 */
#include "dg_row.h"
#include "../theme.h"

#include <string.h>

/* 哨兵地址:只用于本模块内部对象标记,不解引用 */
static const char s_tag_val;
static const char s_tag_sub;
static const char s_tag_act;
static const char s_tag_chev;
static const char s_tag_box;

static lv_obj_t *find_tag(lv_obj_t *root, const void *tag)
{
    if (!root)
        return NULL;
    uint32_t n = lv_obj_get_child_count(root);
    for (uint32_t i = 0; i < n; i++) {
        lv_obj_t *c = lv_obj_get_child(root, i);
        if (!c)
            continue;
        if (lv_obj_get_user_data(c) == tag)
            return c;
        lv_obj_t *deep = find_tag(c, tag);
        if (deep)
            return deep;
    }
    return NULL;
}

static lv_obj_t *row_textcol(lv_obj_t *row)
{
    return lv_obj_get_child(row, 1);
}

lv_obj_t *dg_row_create(lv_obj_t *parent, const dg_row_cfg_t *cfg, int32_t y)
{
    const lv_coord_t line_cn = lv_font_get_line_height(DG_FONT_CN);
    const lv_coord_t line_sub = lv_font_get_line_height(DG_FONT_SUB);
    const bool danger = cfg && cfg->danger;

    lv_obj_t *row = lv_obj_create(parent);
    lv_obj_remove_style_all(row);
    lv_obj_set_size(row, LV_PCT(100), DG_ROW_H);
    lv_obj_align(row, LV_ALIGN_TOP_MID, 0, y);
    lv_obj_set_style_bg_opa(row, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(row, 1, 0);
    lv_obj_set_style_border_color(row, DG_COL_BORDER(), 0);
    lv_obj_set_style_border_side(row, LV_BORDER_SIDE_BOTTOM, 0);
    lv_obj_set_style_pad_hor(row, DG_ROW_PAD_HOR, 0);
    lv_obj_set_style_pad_column(row, 16, 0);
    /* 旧版行内容区比 96 少 2px(底部描边外的 1px 余量),补 1px 让已验收
     * 设备管理页逐像素不变(D1 门禁只允许圆角抗锯齿差异) */
    lv_obj_set_style_pad_bottom(row, 1, 0);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);

    /* 图标块:52×52,圆角 14 */
    lv_obj_t *tile = lv_obj_create(row);
    lv_obj_remove_style_all(tile);
    lv_obj_clear_flag(tile, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_clear_flag(tile, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(tile, 52, 52);
    lv_obj_set_style_radius(tile, 14, 0);
    lv_obj_set_style_bg_color(tile, danger ? DG_COL_ERR_BG() : DG_COL_ICON_BG(), 0);
    lv_obj_set_style_bg_opa(tile, LV_OPA_COVER, 0);
    lv_obj_set_flex_flow(tile, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(tile, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);

    lv_obj_t *ico = lv_label_create(tile);
    lv_obj_clear_flag(ico, LV_OBJ_FLAG_CLICKABLE);
    lv_label_set_text(ico, cfg && cfg->icon ? cfg->icon : "");
    lv_obj_set_style_text_font(ico, DG_FONT_ICON, 0);
    lv_obj_set_style_text_color(ico, danger ? DG_COL_ERR() : DG_COLOR_PRIM(), 0);

    /* 文字列:主标签 + 懒建副标签 */
    lv_obj_t *col = lv_obj_create(row);
    lv_obj_remove_style_all(col);
    lv_obj_clear_flag(col, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_clear_flag(col, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_flex_grow(col, 1);
    lv_obj_set_height(col, line_cn);   /* 显式高度:内容自算会得到异常值 */
    lv_obj_set_style_pad_row(col, 2, 0);
    lv_obj_set_flex_flow(col, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(col, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START,
                          LV_FLEX_ALIGN_START);

    lv_obj_t *lbl = lv_label_create(col);
    lv_obj_clear_flag(lbl, LV_OBJ_FLAG_CLICKABLE);
    lv_label_set_text(lbl, cfg && cfg->label ? cfg->label : "");
    lv_obj_set_style_text_font(lbl, DG_FONT_CN, 0);
    lv_obj_set_style_text_color(lbl, danger ? DG_COL_ERR() : DG_COL_TEXT(), 0);
    lv_obj_set_width(lbl, LV_PCT(100));
    lv_obj_set_height(lbl, line_cn);
    lv_label_set_long_mode(lbl, LV_LABEL_LONG_DOT);

    /* 值:懒显示,最宽 300,超长打点 */
    lv_obj_t *val = lv_label_create(row);
    lv_obj_clear_flag(val, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_text_font(val, DG_FONT_SUB, 0);
    lv_obj_set_style_text_color(val, DG_COL_TEXT_SUB(), 0);
    lv_obj_set_height(val, line_sub);
    lv_obj_set_style_max_width(val, 300, 0);
    lv_label_set_long_mode(val, LV_LABEL_LONG_DOT);
    lv_obj_add_flag(val, LV_OBJ_FLAG_HIDDEN);
    lv_obj_set_user_data(val, (void *)&s_tag_val);

    /* 箭头 */
    lv_obj_t *chev = lv_label_create(row);
    lv_obj_clear_flag(chev, LV_OBJ_FLAG_CLICKABLE);
    lv_label_set_text(chev, DG_ICON_CHEVRON_RIGHT);
    lv_obj_set_style_text_font(chev, DG_FONT_ICON, 0);
    lv_obj_set_style_text_color(chev, DG_COL_CHEV(), 0);
    lv_obj_set_user_data(chev, (void *)&s_tag_chev);
    if (cfg && cfg->no_chevron) {
        lv_obj_add_flag(chev, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(row, LV_OBJ_FLAG_USER_2);   /* 恢复可用时不放回箭头 */
    }
    if (danger)
        lv_obj_add_flag(row, LV_OBJ_FLAG_USER_1);   /* 供 set_enabled 恢复红色 */

    return row;
}

void dg_row_set_value(lv_obj_t *row, const char *value)
{
    lv_obj_t *val = find_tag(row, &s_tag_val);
    if (!val)
        return;
    if (!value || !*value) {
        lv_obj_add_flag(val, LV_OBJ_FLAG_HIDDEN);
        return;
    }
    const char *cur = lv_label_get_text(val);
    if (!cur || strcmp(cur, value) != 0)
        lv_label_set_text(val, value);
    lv_obj_clear_flag(val, LV_OBJ_FLAG_HIDDEN);
}

void dg_row_set_sub(lv_obj_t *row, const char *text)
{
    lv_obj_t *col = row_textcol(row);
    if (!col)
        return;
    lv_obj_t *sub = find_tag(row, &s_tag_sub);
    if (!text) {
        if (sub) {
            lv_obj_add_flag(sub, LV_OBJ_FLAG_HIDDEN);
            lv_obj_set_height(col, lv_font_get_line_height(DG_FONT_CN));
        }
        return;
    }
    if (!sub) {
        sub = lv_label_create(col);
        lv_obj_clear_flag(sub, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_style_text_font(sub, DG_FONT_SUB, 0);
        lv_obj_set_style_text_color(sub, DG_COL_TEXT_SUB(), 0);
        lv_obj_set_width(sub, LV_PCT(100));
        lv_obj_set_height(sub, lv_font_get_line_height(DG_FONT_SUB));
        lv_label_set_long_mode(sub, LV_LABEL_LONG_DOT);
        lv_obj_set_user_data(sub, (void *)&s_tag_sub);
    }
    lv_obj_set_height(col, lv_font_get_line_height(DG_FONT_CN) + 2 +
                              lv_font_get_line_height(DG_FONT_SUB));
    const char *cur = lv_label_get_text(sub);
    if (!cur || strcmp(cur, text) != 0)
        lv_label_set_text(sub, text);
    lv_obj_clear_flag(sub, LV_OBJ_FLAG_HIDDEN);
}

lv_obj_t *dg_row_sub_box(lv_obj_t *row)
{
    lv_obj_t *box = find_tag(row, &s_tag_box);
    if (box)
        return box;
    box = lv_obj_create(row);
    lv_obj_remove_style_all(box);
    lv_obj_clear_flag(box, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_clear_flag(box, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(box, LV_OBJ_FLAG_IGNORE_LAYOUT);
    lv_obj_set_pos(box, DG_ROW_PAD_HOR, DG_ROW_H);
    lv_obj_set_width(box, DG_SCREEN_W - 2 * DG_PAD - 2 - 2 * DG_ROW_PAD_HOR);
    lv_obj_set_height(box, LV_SIZE_CONTENT);
    lv_obj_set_style_pad_all(box, 0, 0);
    lv_obj_set_style_pad_row(box, 8, 0);
    lv_obj_set_style_pad_column(box, 8, 0);
    lv_obj_set_flex_flow(box, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_set_flex_align(box, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    lv_obj_set_user_data(box, (void *)&s_tag_box);
    return box;
}

void dg_row_set_action(lv_obj_t *row, const char *text, bool danger)
{
    lv_obj_t *act = find_tag(row, &s_tag_act);
    if (!text || !*text) {
        if (act)
            lv_obj_add_flag(act, LV_OBJ_FLAG_HIDDEN);
        return;
    }
    if (!act) {
        act = lv_label_create(row);
        lv_obj_clear_flag(act, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_style_text_font(act, DG_FONT_SUB, 0);
        lv_obj_set_height(act, lv_font_get_line_height(DG_FONT_SUB));
        lv_obj_set_user_data(act, (void *)&s_tag_act);
        /* 动作文字排在箭头前一个位置 */
        lv_obj_t *chev = find_tag(row, &s_tag_chev);
        if (chev)
            lv_obj_move_to_index(act, lv_obj_get_index(chev));
    }
    lv_obj_set_style_text_color(act, danger ? DG_COL_ERR() : DG_COLOR_PRIM(), 0);
    const char *cur = lv_label_get_text(act);
    if (!cur || strcmp(cur, text) != 0)
        lv_label_set_text(act, text);
    lv_obj_clear_flag(act, LV_OBJ_FLAG_HIDDEN);
}

void dg_row_set_chevron(lv_obj_t *row, bool show)
{
    lv_obj_t *chev = find_tag(row, &s_tag_chev);
    if (!chev)
        return;
    if (show)
        lv_obj_clear_flag(chev, LV_OBJ_FLAG_HIDDEN);
    else
        lv_obj_add_flag(chev, LV_OBJ_FLAG_HIDDEN);
}

void dg_row_set_enabled(lv_obj_t *row, bool enabled)
{
    if (!row)
        return;
    lv_obj_t *tile = lv_obj_get_child(row, 0);
    lv_obj_t *ico = tile ? lv_obj_get_child(tile, 0) : NULL;
    lv_obj_t *chev = find_tag(row, &s_tag_chev);
    lv_obj_t *act = find_tag(row, &s_tag_act);
    if (enabled) {
        const bool danger = lv_obj_has_flag(row, LV_OBJ_FLAG_USER_1);
        lv_obj_add_flag(row, LV_OBJ_FLAG_CLICKABLE);
        if (chev && !lv_obj_has_flag(row, LV_OBJ_FLAG_USER_2))
            lv_obj_clear_flag(chev, LV_OBJ_FLAG_HIDDEN);
        if (ico) {
            lv_obj_set_style_text_color(ico, danger ? DG_COL_ERR() : DG_COLOR_PRIM(), 0);
            lv_obj_set_style_bg_color(tile, danger ? DG_COL_ERR_BG() : DG_COL_ICON_BG(), 0);
        }
        return;
    }
    lv_obj_clear_flag(row, LV_OBJ_FLAG_CLICKABLE);
    if (chev)
        lv_obj_add_flag(chev, LV_OBJ_FLAG_HIDDEN);
    if (act)
        lv_obj_add_flag(act, LV_OBJ_FLAG_HIDDEN);
    if (ico) {
        lv_obj_set_style_text_color(ico, DG_COL_CHEV(), 0);
        lv_obj_set_style_bg_color(tile, DG_COL_SURFACE(), 0);
    }
}

lv_obj_t *dg_row_card_create(lv_obj_t *parent, lv_coord_t y, lv_coord_t h)
{
    lv_obj_t *card = lv_obj_create(parent);
    lv_obj_remove_style_all(card);
    lv_obj_clear_flag(card, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_clear_flag(card, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(card, DG_SCREEN_W - 2 * DG_PAD, h);
    lv_obj_align(card, LV_ALIGN_TOP_MID, 0, y);
    lv_obj_set_style_bg_color(card, DG_COL_BG(), 0);
    lv_obj_set_style_bg_opa(card, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(card, 1, 0);
    lv_obj_set_style_border_color(card, DG_COL_BORDER(), 0);
    lv_obj_set_style_radius(card, DG_RADIUS_CARD, 0);
    lv_obj_set_style_pad_all(card, 0, 0);
    return card;
}

void dg_row_add_cb(lv_obj_t *row, lv_event_cb_t cb, void *user_data)
{
    if (row && cb)
        lv_obj_add_event_cb(row, cb, LV_EVENT_CLICKED, user_data);
}

void dg_row_set_last(lv_obj_t *row)
{
    if (row) {
        lv_obj_set_style_border_width(row, 0, 0);
        /* 与旧版一致:最后一行去底边后内容区再涨 1px(pad 归零),
         * 否则行内文字/图标比基线高 1px(D1 像素门禁实测) */
        lv_obj_set_style_pad_bottom(row, 0, 0);
    }
}