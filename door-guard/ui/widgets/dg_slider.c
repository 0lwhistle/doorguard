/*
 * dg_slider.c — 滑条卡片实现(2026-12-12)
 *
 * 说明与滑条是卡片的直接子对象,按固定坐标摆;说明高度在布局后实测,
 * 卡片高度随说明行数变化(1 行 201 / 2 行 234)。
 */
#include "dg_slider.h"
#include "dg_row.h"
#include "../theme.h"

#include <stdio.h>
#include <string.h>

typedef struct {
    dg_slider_card_cfg_t cfg;
    lv_obj_t *slider;
    lv_obj_t *row;
} slider_ctx_t;

static void card_deleted(lv_event_t *e)
{
    slider_ctx_t *ctx = (slider_ctx_t *)lv_event_get_user_data(e);
    lv_free(ctx);
}

static void value_text(lv_obj_t *card, int v)
{
    char buf[16];
    snprintf(buf, sizeof(buf), "%d", v);
    lv_obj_t *row = lv_obj_get_child(card, 0);
    dg_row_set_value(row, buf);
}

static void slider_event_cb(lv_event_t *e)
{
    lv_obj_t *slider = lv_event_get_target(e);
    slider_ctx_t *ctx = (slider_ctx_t *)lv_obj_get_user_data(slider);
    if (!ctx)
        return;
    int v = (int)lv_slider_get_value(slider);
    /* 滑条是卡片的直接子对象:取卡片再写行内值(此前多取了一层父对象,
     * 人脸页拖动后数字不跟随;显示页自己有覆盖所以未暴露) */
    value_text(lv_obj_get_parent(slider), v);
    lv_event_code_t code = lv_event_get_code(e);
    if (code == LV_EVENT_VALUE_CHANGED && ctx->cfg.on_change)
        ctx->cfg.on_change(ctx->cfg.ud, v);
    else if (code == LV_EVENT_RELEASED && ctx->cfg.on_release)
        ctx->cfg.on_release(ctx->cfg.ud, v);
}

lv_obj_t *dg_slider_card_create(lv_obj_t *parent, const dg_slider_card_cfg_t *cfg,
                                lv_coord_t y)
{
    if (!cfg)
        return NULL;

    /* 先按最小高度建卡,说明实测后再定最终高度 */
    lv_obj_t *card = dg_row_card_create(parent, y, 201);

    dg_row_cfg_t row_cfg = {
        .icon = cfg->icon,
        .label = cfg->label,
        .danger = false,
        .no_chevron = true,
    };
    lv_obj_t *row = dg_row_create(card, &row_cfg, 0);
    dg_row_set_last(row);
    value_text(card, cfg->value);

    lv_obj_t *hint = lv_label_create(card);
    lv_obj_clear_flag(hint, LV_OBJ_FLAG_CLICKABLE);
    lv_label_set_text(hint, cfg->hint ? cfg->hint : "");
    lv_obj_set_style_text_font(hint, DG_FONT_SUB, 0);
    lv_obj_set_style_text_color(hint, DG_COL_TEXT_SUB(), 0);
    const lv_coord_t hint_w =
        DG_SCREEN_W - 2 * DG_PAD - 2 - 2 * DG_ROW_PAD_HOR;
    lv_obj_set_width(hint, hint_w);
    lv_label_set_long_mode(hint, LV_LABEL_LONG_WRAP);
    lv_obj_align(hint, LV_ALIGN_TOP_LEFT, DG_ROW_PAD_HOR, DG_ROW_H - 16);

    /* 创建期 lv_obj_get_height 取到的是刷新前的单行高度(英文两行说明
     * 会把卡片压成 201、滑条盖住底边),改按折行后的文本尺寸算 */
    lv_point_t hsz;
    lv_text_get_size(&hsz, cfg->hint ? cfg->hint : "", DG_FONT_SUB, 0, 0,
                     hint_w, LV_TEXT_FLAG_NONE);
    lv_coord_t hint_h = hsz.y;
    lv_obj_set_height(hint, hint_h);
    lv_coord_t sld_y = DG_ROW_H - 16 + hint_h + 8;

    lv_obj_t *slider = lv_slider_create(card);
    lv_obj_set_size(slider, DG_SCREEN_W - 2 * DG_PAD - 2 - 2 * DG_ROW_PAD_HOR, 56);
    lv_obj_align(slider, LV_ALIGN_TOP_LEFT, DG_ROW_PAD_HOR, sld_y);
    lv_slider_set_range(slider, cfg->min, cfg->max);
    lv_slider_set_value(slider, cfg->value, LV_ANIM_OFF);

    /* 轨道:可见厚度 12(pad_ver 22),圆角;已填充段主蓝 */
    lv_obj_set_style_bg_color(slider, DG_COL_BORDER(), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(slider, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_radius(slider, LV_RADIUS_CIRCLE, LV_PART_MAIN);
    lv_obj_set_style_pad_ver(slider, 22, LV_PART_MAIN);
    lv_obj_set_style_bg_color(slider, DG_COLOR_PRIM(), LV_PART_INDICATOR);
    lv_obj_set_style_bg_opa(slider, LV_OPA_COVER, LV_PART_INDICATOR);
    lv_obj_set_style_radius(slider, LV_RADIUS_CIRCLE, LV_PART_INDICATOR);
    /* 旋钮:绘制盒等于滑条高度,pad 负值才是向外扩;正数会画得比轨道大 */
    lv_obj_set_style_bg_color(slider, DG_COL_BG(), LV_PART_KNOB);
    lv_obj_set_style_bg_opa(slider, LV_OPA_COVER, LV_PART_KNOB);
    lv_obj_set_style_radius(slider, LV_RADIUS_CIRCLE, LV_PART_KNOB);
    lv_obj_set_style_border_width(slider, 2, LV_PART_KNOB);
    lv_obj_set_style_border_color(slider, DG_COLOR_PRIM(), LV_PART_KNOB);
    lv_obj_set_style_pad_all(slider, -12, LV_PART_KNOB);

    lv_obj_set_height(card, sld_y + 56 + 24);
    /* lv_obj_get_height 读的是布局后的坐标高度:调用方(人脸页等)紧接着
     * 用它算下一张卡的 y,这里必须把新高度落到 coords 上 */
    lv_obj_update_layout(card);

    slider_ctx_t *ctx = lv_malloc(sizeof(*ctx));
    if (ctx) {
        memcpy(&ctx->cfg, cfg, sizeof(*cfg));
        ctx->row = row;
        ctx->slider = slider;
        lv_obj_set_user_data(slider, ctx);
        lv_obj_add_event_cb(card, card_deleted, LV_EVENT_DELETE, ctx);
    }
    lv_obj_add_event_cb(slider, slider_event_cb, LV_EVENT_VALUE_CHANGED, NULL);
    lv_obj_add_event_cb(slider, slider_event_cb, LV_EVENT_RELEASED, NULL);
    return card;
}

void dg_slider_card_set_value(lv_obj_t *card, int v)
{
    if (!card)
        return;
    lv_obj_t *row = lv_obj_get_child(card, 0);
    lv_obj_t *slider = NULL;
    uint32_t n = lv_obj_get_child_count(card);
    for (uint32_t i = 0; i < n; i++) {
        lv_obj_t *c = lv_obj_get_child(card, i);
        if (lv_obj_check_type(c, &lv_slider_class)) {
            slider = c;
            break;
        }
    }
    if (slider)
        lv_slider_set_value(slider, v, LV_ANIM_OFF);
    value_text(card, v);
    (void)row;
}