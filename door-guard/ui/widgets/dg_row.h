/*
 * dg_row.h — 设置行(图标 + 标签 + 可选副标签/值/动作文字 + 箭头)
 *
 * 为什么不复用 dg_btn:dg_btn_set_label 依赖“文本 label 是行容器最后一个
 * 子对象”的契约,而设置行要追加值/箭头;另建 row 组件避免动旧契约。
 */
#ifndef DG_WIDGETS_ROW_H
#define DG_WIDGETS_ROW_H

#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    const char *icon;   /**< DG_ICON_* */
    const char *label;  /**< 已过 _() 的文本 */
    bool danger;        /**< 重启等破坏性行:红字/红图标 */
    bool no_chevron;    /**< 不显示箭头(默认 false,行为不变) */
} dg_row_cfg_t;

/** 创建一行(宽 100%,高 DG_ROW_H,底部 1px 描边);@param y 相对父容器顶部偏移 */
lv_obj_t *dg_row_create(lv_obj_t *parent, const dg_row_cfg_t *cfg, int32_t y);

/** 设置右侧值(空串/NULL = 隐藏值);与当前文本相同不重设 */
void dg_row_set_value(lv_obj_t *row, const char *value);

/** 设置标签下第二行副标签(空串保留占位避免跳动;NULL = 隐藏) */
void dg_row_set_sub(lv_obj_t *row, const char *text);

/** 标签下方的附加槽(懒建,flex 行可换行,不可点),页面往里放 chip */
lv_obj_t *dg_row_sub_box(lv_obj_t *row);

/** 值与箭头之间的动作文字;NULL = 隐藏。danger = 红字 */
void dg_row_set_action(lv_obj_t *row, const char *text, bool danger);

/** 箭头显示开关 */
void dg_row_set_chevron(lv_obj_t *row, bool show);

/** false:清可点、去箭头和动作;文字仍黑,图标转 CHEV 色、图标块转 SURFACE */
void dg_row_set_enabled(lv_obj_t *row, bool enabled);

/** 白底 1px 描边圆角卡片容器(宽 688,无 clip_corner),行往里放 */
lv_obj_t *dg_row_card_create(lv_obj_t *parent, lv_coord_t y, lv_coord_t h);

/** 行点击回调(整行可点) */
void dg_row_add_cb(lv_obj_t *row, lv_event_cb_t cb, void *user_data);

/** 最后一行去掉底边(避免与 group 圆角边框叠一道线) */
void dg_row_set_last(lv_obj_t *row);

#ifdef __cplusplus
}
#endif

#endif /* DG_WIDGETS_ROW_H */