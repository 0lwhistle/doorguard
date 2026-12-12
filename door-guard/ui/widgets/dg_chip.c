/*
 * dg_chip.c — 小标签(角色/状态)控件(2026-12-12)
 *
 * 尺寸与已验收的角色 tag 一致:26 号字、横 pad 9、纵 pad 3、圆角 8。
 */
#include "dg_chip.h"
#include "../theme.h"

#include <string.h>

static void apply_style(lv_obj_t *chip, dg_chip_style_t style)
{
    lv_color_t bg, fg;
    switch (style) {
    case DG_CHIP_PRIMARY:
        bg = DG_COL_BG_LIGHT();
        fg = DG_COLOR_PRIM();
        break;
    case DG_CHIP_OK:
        bg = DG_COL_OK_BG();
        fg = DG_COL_OK();
        break;
    case DG_CHIP_ERR:
        bg = DG_COL_ERR_BG();
        fg = DG_COL_ERR();
        break;
    case DG_CHIP_OFF:
        bg = DG_COL_SURFACE();
        fg = DG_COL_CHEV();
        break;
    case DG_CHIP_NEUTRAL:
    default:
        bg = DG_COL_SURFACE();
        fg = DG_COL_TEXT_SUB();
        break;
    }
    lv_obj_set_style_bg_color(chip, bg, 0);
    lv_obj_set_style_bg_opa(chip, LV_OPA_COVER, 0);
    lv_obj_set_style_text_color(chip, fg, 0);
}

lv_obj_t *dg_chip_create(lv_obj_t *parent, const char *text, dg_chip_style_t style)
{
    lv_obj_t *chip = lv_label_create(parent);
    lv_obj_clear_flag(chip, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_clear_flag(chip, LV_OBJ_FLAG_SCROLLABLE);
    lv_label_set_text(chip, text ? text : "");
    lv_obj_set_style_text_font(chip, DG_FONT_SUB, 0);
    lv_obj_set_style_pad_hor(chip, 9, 0);
    lv_obj_set_style_pad_ver(chip, 3, 0);
    lv_obj_set_style_radius(chip, 8, 0);
    apply_style(chip, style);
    return chip;
}

void dg_chip_set_text(lv_obj_t *chip, const char *text)
{
    if (!chip)
        return;
    const char *cur = lv_label_get_text(chip);
    if (!cur || !text || strcmp(cur, text) != 0)
        lv_label_set_text(chip, text ? text : "");
}

void dg_chip_set_style(lv_obj_t *chip, dg_chip_style_t style)
{
    if (chip)
        apply_style(chip, style);
}