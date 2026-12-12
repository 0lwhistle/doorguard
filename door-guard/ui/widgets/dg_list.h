/*
 * dg_list.h — 列表(记录查询/用户列表用)
 */
#ifndef DG_LIST_H
#define DG_LIST_H

#include "lvgl.h"
#include "dg_chip.h"

#ifdef __cplusplus
extern "C" {
#endif

/** 创建列表容器(白底 1px 描边圆角 24,pad 0,内部滚动) */
lv_obj_t *dg_list_create(lv_obj_t *parent);

/** 添加一行(图标 + 文本 + 点击回调;cb 可 NULL)。
 *  icon 接受 LV_SYMBOL 字符串或 lv_image_dsc_t*(头像缩略图等内存位图),
 *  NULL = 不显示图标 */
lv_obj_t *dg_list_add_row(lv_obj_t *list, const void *icon, const char *text,
                          void (*on_click)(lv_event_t *e));

typedef struct {
    const char *main;        /**< 首行左侧,30,黑,宽 250,超长打点 */
    const char *tag;         /**< 首行右侧 chip,可为 NULL */
    dg_chip_style_t tag_style;
    const char *sub;         /**< 次行左侧,26,SUB 色,吃剩余宽度,打点,可为 NULL */
    const char *meta;        /**< 次行右侧,26,SUB 色,可为 NULL */
} dg_list_row2_t;

/** 两行信息行(高 96,直接作为列表子对象,内部不可点) */
lv_obj_t *dg_list_add_row2(lv_obj_t *list, const dg_list_row2_t *r);

/** 清空列表(刷新查询结果前调用) */
void dg_list_clear(lv_obj_t *list);

#ifdef __cplusplus
}
#endif

#endif /* DG_LIST_H */