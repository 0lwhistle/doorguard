/*
 * dg_slider.h — 滑条卡片(行 + 说明 + 滑条),阈值/亮度设置用(2026-12-12)
 */
#ifndef DG_WIDGETS_SLIDER_H
#define DG_WIDGETS_SLIDER_H

#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    const char *icon;   /**< DG_ICON_* */
    const char *label;  /**< 已过 _() 的标题 */
    const char *hint;   /**< 已过 _() 的说明,可换行 */
    int min, max, value;
    void (*on_change)(void *ud, int v);    /**< 拖动中 */
    void (*on_release)(void *ud, int v);   /**< 松手 */
    void *ud;
} dg_slider_card_cfg_t;

/** 创建滑条卡片;卡片高度按说明行数自动算(1 行 201,2 行 234) */
lv_obj_t *dg_slider_card_create(lv_obj_t *parent, const dg_slider_card_cfg_t *cfg,
                                lv_coord_t y);

/** 设当前值(同时刷新行内值文本为十进制整数;需要百分号等后缀的页面
 *  可再对卡片第 0 个子对象(行)调用 dg_row_set_value) */
void dg_slider_card_set_value(lv_obj_t *card, int v);

#ifdef __cplusplus
}
#endif

#endif /* DG_WIDGETS_SLIDER_H */