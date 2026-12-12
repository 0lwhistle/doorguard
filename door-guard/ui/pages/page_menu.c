/*
 * page_menu.c — 菜单页(spec-ui §3.3):仅管理员可达,四入口宫格 + 返回
 *
 * 2026-12-12 设计稿 v2:卡片 308×300、白底 + 1px 描边 + 浅蓝图标容器,
 * 图标走 Lucide 56px 字体;返回固定左上。
 */
#include "dg_log.h"
#include "events.h"
#include "bridge/bridge.h"
#include "i18n.h"
#include "navigator/navigator.h"
#include "theme.h"
#include "widgets/dg_btn.h"

static void on_back(lv_event_t *e)
{
    (void)e;
    /* 返回请求发服务(access FSM 统一决策,会经 EV_UI_GOTO_PAGE 切页) */
    const ev_ui_btn_t b = { .btn = DG_BTN_BACK };
    bridge_btn(&b);                  /* C4:出站统一经桥 */
}

static void on_users(lv_event_t *e)
{
    (void)e;
    navigator_push("users");
}
static void on_device(lv_event_t *e)
{
    (void)e;
    navigator_push("device");
}
static void on_access_set(lv_event_t *e)
{
    (void)e;
    navigator_push("access_set");
}
static void on_logs(lv_event_t *e)
{
    (void)e;
    navigator_push("logs");
}

/* 菜单宫格卡片:白底 + 1px 描边 + 112px 浅蓝图标容器;按下整卡变主蓝,
 * 图标/文字同步转白(与 dg_btn 的按下对比度规范一致) */
static lv_obj_t *cell_create(lv_obj_t *parent, const char *icon, const char *label,
                             lv_event_cb_t open)
{
    lv_obj_t *cell = lv_button_create(parent);
    lv_obj_add_flag(cell, LV_OBJ_FLAG_STATE_TRICKLE);   /* 按下态下传给图标/文字 */
    lv_obj_set_size(cell, 308, 300);
    lv_obj_set_style_radius(cell, 24, 0);
    lv_obj_set_style_bg_color(cell, DG_COL_BG(), 0);
    lv_obj_set_style_bg_color(cell, DG_COLOR_PRIM(), LV_STATE_PRESSED);
    lv_obj_set_style_bg_opa(cell, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(cell, 1, 0);
    lv_obj_set_style_border_color(cell, DG_COL_BORDER(), 0);
    lv_obj_set_style_shadow_width(cell, 0, 0);

    lv_obj_t *col = lv_obj_create(cell);
    lv_obj_remove_style_all(col);
    /* v9 命中测试:默认 CLICKABLE 的内容容器会赢过卡片吞掉 CLICKED */
    lv_obj_clear_flag(col, LV_OBJ_FLAG_CLICKABLE);
    /* 按下态要穿到图标块/文字:TRICKLE 只传直接子对象,中间层都要带 */
    lv_obj_add_flag(col, LV_OBJ_FLAG_STATE_TRICKLE);
    lv_obj_set_size(col, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_center(col);
    lv_obj_set_flex_flow(col, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(col, 24, 0);
    lv_obj_set_flex_align(col, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);

    lv_obj_t *tile = lv_obj_create(col);
    lv_obj_remove_style_all(tile);
    lv_obj_clear_flag(tile, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_flag(tile, LV_OBJ_FLAG_STATE_TRICKLE);   /* 图标 label 再下一层 */
    lv_obj_set_size(tile, 112, 112);
    lv_obj_set_style_radius(tile, 28, 0);
    lv_obj_set_style_bg_color(tile, DG_COL_ICON_BG(), 0);
    lv_obj_set_style_bg_opa(tile, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(tile, DG_COLOR_PRIM(), LV_STATE_PRESSED);
    lv_obj_set_flex_flow(tile, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(tile, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);

    lv_obj_t *sym = lv_label_create(tile);
    lv_obj_clear_flag(sym, LV_OBJ_FLAG_CLICKABLE);
    lv_label_set_text(sym, icon);
    lv_obj_set_style_text_font(sym, DG_FONT_ICON_LG, 0);
    lv_obj_set_style_text_color(sym, DG_COLOR_PRIM(), 0);
    lv_obj_set_style_text_color(sym, DG_COL_BG(), LV_STATE_PRESSED);

    lv_obj_t *txt = lv_label_create(col);
    lv_obj_clear_flag(txt, LV_OBJ_FLAG_CLICKABLE);
    lv_label_set_text(txt, label);
    lv_obj_set_style_text_font(txt, DG_FONT_CN, 0);
    lv_obj_set_style_text_color(txt, DG_COL_TEXT(), 0);
    lv_obj_set_style_text_color(txt, DG_COL_BG(), LV_STATE_PRESSED);
    lv_obj_set_width(txt, 260);
    lv_label_set_long_mode(txt, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_align(txt, LV_TEXT_ALIGN_CENTER, 0);

    lv_obj_add_event_cb(cell, open, LV_EVENT_CLICKED, NULL);
    return cell;
}

void page_menu_create(lv_obj_t *parent)
{
    DG_LOGI("[MENU]", "page create");
    lv_obj_set_style_bg_color(parent, DG_COL_BG(), 0);
    lv_obj_set_style_bg_opa(parent, LV_OPA_COVER, 0);

    lv_obj_t *title = lv_label_create(parent);
    lv_label_set_text(title, _("菜单"));
    lv_obj_set_style_text_font(title, DG_FONT_TITLE, 0);
    lv_obj_set_style_text_color(title, DG_COL_TEXT(), 0);
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 32);

    /* 2×2 宫格:640×624,176 起步(设计稿 v2) */
    struct {
        const char *icon;
        const char *label;
        void (*open)(lv_event_t *);
    } cells[] = {
        { DG_ICON_USERS,   _("用户管理"), on_users },
        { DG_ICON_SLIDERS, _("设备管理"), on_device },
        { DG_ICON_SHIELD,  _("门禁设置"), on_access_set },
        { DG_ICON_LIST,    _("记录查询"), on_logs },
    };

    lv_obj_t *grid = lv_obj_create(parent);
    lv_obj_remove_style_all(grid);
    lv_obj_clear_flag(grid, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(grid, 640, 624);
    lv_obj_align(grid, LV_ALIGN_TOP_MID, 0, 176);
    lv_obj_set_flex_flow(grid, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_set_style_pad_column(grid, 24, 0);
    lv_obj_set_style_pad_row(grid, 24, 0);

    for (int i = 0; i < 4; i++)
        cell_create(grid, cells[i].icon, cells[i].label, cells[i].open);

    /* 返回键与其他页面统一:固定左上角(spec-ui 通用导航) */
    lv_obj_t *back = dg_btn_create_light_lucide(parent, DG_ICON_ARROW_LEFT, _("返回"));
    lv_obj_set_size(back, 150, 64);
    lv_obj_align(back, LV_ALIGN_TOP_LEFT, DG_PAD, 16);
    lv_obj_add_event_cb(back, on_back, LV_EVENT_CLICKED, NULL);
}

void page_menu_destroy(void)
{
    DG_LOGI("[MENU]", "page destroy");
}