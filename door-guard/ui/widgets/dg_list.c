/*
 * dg_list.c — 列表实现(2026-12-12:白卡容器 + 两行信息行)
 */
#include "dg_list.h"
#include "dg_chip.h"
#include "../theme.h"

#include <string.h>

lv_obj_t *dg_list_create(lv_obj_t *parent)
{
    lv_obj_t *list = lv_list_create(parent);
    lv_obj_set_size(list, LV_PCT(100), LV_PCT(100));
    lv_obj_set_style_bg_color(list, DG_COL_BG(), 0);
    lv_obj_set_style_bg_opa(list, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(list, 1, 0);
    lv_obj_set_style_border_color(list, DG_COL_BORDER(), 0);
    lv_obj_set_style_radius(list, DG_RADIUS_CARD, 0);
    lv_obj_set_style_pad_all(list, 0, 0);
    lv_obj_set_style_pad_row(list, 0, 0);
    return list;
}

lv_obj_t *dg_list_add_row(lv_obj_t *list, const void *icon, const char *text,
                          void (*on_click)(lv_event_t *e))
{
    lv_obj_t *row = lv_list_add_button(list, icon, text);
    lv_obj_set_style_text_font(row, DG_FONT_CN, 0);
    lv_obj_set_style_bg_color(row, DG_COL_BG_LIGHT(), 0);
    lv_obj_set_style_radius(row, DG_RADIUS, 0);
    lv_obj_set_style_pad_all(row, 12, 0);
    if (on_click)
        lv_obj_add_event_cb(row, on_click, LV_EVENT_CLICKED, NULL);
    return row;
}

/* 两行信息行:首行 主文本 + 状态 chip,次行 副文本 + 右侧元信息 */
lv_obj_t *dg_list_add_row2(lv_obj_t *list, const dg_list_row2_t *r)
{
    if (!list || !r)
        return NULL;
    const lv_coord_t line_cn = lv_font_get_line_height(DG_FONT_CN);
    const lv_coord_t line_sub = lv_font_get_line_height(DG_FONT_SUB);

    lv_obj_t *row = lv_obj_create(list);
    lv_obj_remove_style_all(row);
    lv_obj_clear_flag(row, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_clear_flag(row, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(row, LV_PCT(100), DG_ROW_H);
    lv_obj_set_style_pad_hor(row, DG_ROW_PAD_HOR, 0);
    lv_obj_set_style_border_width(row, 1, 0);
    lv_obj_set_style_border_color(row, DG_COL_BORDER(), 0);
    lv_obj_set_style_border_side(row, LV_BORDER_SIDE_BOTTOM, 0);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START,
                          LV_FLEX_ALIGN_START);
    lv_obj_set_style_pad_row(row, 4, 0);

    lv_obj_t *line1 = lv_obj_create(row);
    lv_obj_remove_style_all(line1);
    lv_obj_clear_flag(line1, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_clear_flag(line1, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(line1, LV_PCT(100), line_cn);
    lv_obj_set_flex_flow(line1, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(line1, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(line1, 12, 0);

    lv_obj_t *main = lv_label_create(line1);
    lv_obj_clear_flag(main, LV_OBJ_FLAG_CLICKABLE);
    lv_label_set_text(main, r->main ? r->main : "");
    lv_obj_set_style_text_font(main, DG_FONT_CN, 0);
    lv_obj_set_style_text_color(main, DG_COL_TEXT(), 0);
    /* 250:记录行首列是「月-日 时:分:秒」(14 字符,30 档约 230px),
     * 204 会把秒截成省略号;右侧 chip 仍在 638 内(集成阶段实测) */
    lv_obj_set_size(main, 250, line_cn);
    lv_label_set_long_mode(main, LV_LABEL_LONG_DOT);

    if (r->tag)
        dg_chip_create(line1, r->tag, r->tag_style);

    lv_obj_t *line2 = lv_obj_create(row);
    lv_obj_remove_style_all(line2);
    lv_obj_clear_flag(line2, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_clear_flag(line2, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(line2, LV_PCT(100), line_sub);
    lv_obj_set_flex_flow(line2, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(line2, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(line2, 12, 0);

    lv_obj_t *sub = lv_label_create(line2);
    lv_obj_clear_flag(sub, LV_OBJ_FLAG_CLICKABLE);
    lv_label_set_text(sub, r->sub ? r->sub : "");
    lv_obj_set_style_text_font(sub, DG_FONT_SUB, 0);
    lv_obj_set_style_text_color(sub, DG_COL_TEXT_SUB(), 0);
    lv_obj_set_height(sub, line_sub);
    lv_obj_set_flex_grow(sub, 1);
    lv_label_set_long_mode(sub, LV_LABEL_LONG_DOT);

    if (r->meta) {
        lv_obj_t *meta = lv_label_create(line2);
        lv_obj_clear_flag(meta, LV_OBJ_FLAG_CLICKABLE);
        lv_label_set_text(meta, r->meta);
        lv_obj_set_style_text_font(meta, DG_FONT_SUB, 0);
        lv_obj_set_style_text_color(meta, DG_COL_TEXT_SUB(), 0);
        lv_obj_set_height(meta, line_sub);
    }
    return row;
}

void dg_list_clear(lv_obj_t *list)
{
    lv_obj_clean(list);
}