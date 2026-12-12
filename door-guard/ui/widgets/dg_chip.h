/*
 * dg_chip.h — 小标签(角色/状态),26 号字、圆角 8、不可点
 */
#ifndef DG_WIDGETS_CHIP_H
#define DG_WIDGETS_CHIP_H

#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    DG_CHIP_NEUTRAL,   /**< SURFACE 底 / TEXT_SUB 字 */
    DG_CHIP_PRIMARY,   /**< BG_LIGHT 底 / 主蓝字 */
    DG_CHIP_OK,        /**< OK_BG 底 / 绿字 */
    DG_CHIP_ERR,       /**< ERR_BG 底 / 红字 */
    DG_CHIP_OFF,       /**< SURFACE 底 / CHEV 字 */
} dg_chip_style_t;

lv_obj_t *dg_chip_create(lv_obj_t *parent, const char *text, dg_chip_style_t style);

/** 改文字(相同文本不重设) */
void dg_chip_set_text(lv_obj_t *chip, const char *text);

void dg_chip_set_style(lv_obj_t *chip, dg_chip_style_t style);

#ifdef __cplusplus
}
#endif

#endif /* DG_WIDGETS_CHIP_H */