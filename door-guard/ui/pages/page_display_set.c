/*
 * page_display_set.c — 屏幕显示设置页(M1/M2 功耗管理,2026-10-04)
 *
 * 背光亮度滑条(10~100):拖动 LVGL 线程直写 display 原语即时预览(毫秒级
 * sysfs,零总线流量);松手 cfg_set(「brightness」) 持久化 + bridge_brightness
 * 事件回执执行(同值幂等,web 上位机将来走同一条生效通道)。
 * 范围与 cfg META 一致(10~100):0 会让用户全黑摸不回,下限 10 防呆。
 *
 * 2026-12-12 第三批重排:一张 dg_slider 卡片(SUN + 屏幕亮度 + 两行说明),
 * 值带百分号;拖动/松手仍走本页回调,即时预览与落盘语义不变。
 */
#include "page_display_set.h"
#include "cfg.h"
#include "modules/display/display.h"
#include "dg_log.h"
#include "i18n.h"
#include "navigator/navigator.h"
#include "bridge/bridge.h"
#include "theme.h"
#include "widgets/dg_btn.h"
#include "widgets/dg_popup.h"
#include "widgets/dg_row.h"
#include "widgets/dg_slider.h"

#include <stdio.h>

static lv_obj_t *s_card = NULL;
static char s_hint[192];              /* 两行说明的拼接缓冲(语言表键不变) */

static void on_back(lv_event_t *e)
{
    (void)e;
    navigator_back();
}

/* 值文案带百分号:控件默认只写十进制,本页覆盖成 80% 这种形式 */
static void value_percent(int v)
{
    if (!s_card)
        return;
    char t[8];
    snprintf(t, sizeof(t), "%d%%", v);
    dg_row_set_value(lv_obj_get_child(s_card, 0), t);
}

static void slider_change(void *ud, int v)
{
    (void)ud;
    /* 拖动即时预览(直写 sysfs,毫秒级);未落盘 */
    (void)display_backlight_set(v);
    value_percent(v);
}

static void slider_release(void *ud, int v)
{
    (void)ud;
    if (cfg_set_int("brightness", v) == DG_OK) {
        bridge_brightness(v);       /* 生效统一走事件通道(幂等) */
        dg_popup_success(_("已保存"), 600, NULL, NULL);
    } else {
        dg_popup_fail(_("保存失败"), 1000, NULL, NULL);
    }
    value_percent(v);
}

void page_display_set_create(lv_obj_t *parent)
{
    DG_LOGI("[DISPLAY_SET]", "page create");
    lv_obj_set_style_bg_color(parent, DG_COL_BG(), 0);
    lv_obj_set_style_bg_opa(parent, LV_OPA_COVER, 0);

    lv_obj_t *title = lv_label_create(parent);
    lv_label_set_text(title, _("屏幕显示"));
    lv_obj_set_style_text_font(title, DG_FONT_TITLE, 0);
    lv_obj_set_style_text_color(title, DG_COL_TEXT(), 0);
    lv_obj_set_style_text_align(title, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_width(title, 380);
    lv_obj_set_height(title, 44);
    lv_label_set_long_mode(title, LV_LABEL_LONG_DOT);
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 24);

    lv_obj_t *back = dg_btn_create_light_lucide(parent, DG_ICON_ARROW_LEFT, _("返回"));
    lv_obj_set_size(back, 150, 64);
    lv_obj_align(back, LV_ALIGN_TOP_LEFT, DG_PAD, 16);
    lv_obj_add_event_cb(back, on_back, LV_EVENT_CLICKED, NULL);

    /* 说明固定两行:两个既有语言键用换行拼接,不新增键 */
    snprintf(s_hint, sizeof(s_hint), "%s\n%s",
             _("拖动即时生效,松手保存"),
             _("待机时自动降至 30%,10 秒无操作全黑"));

    const dg_slider_card_cfg_t cfg = {
        .icon = DG_ICON_SUN,
        .label = _("屏幕亮度"),
        .hint = s_hint,
        .min = 10,
        .max = 100,
        .value = cfg_get()->brightness,
        .on_change = slider_change,
        .on_release = slider_release,
        .ud = NULL,
    };
    s_card = dg_slider_card_create(parent, &cfg, 96);
    value_percent(cfg_get()->brightness);
}

void page_display_set_destroy(void)
{
    s_card = NULL;
    s_hint[0] = '\0';
    DG_LOGI("[DISPLAY_SET]", "page destroy");
}
