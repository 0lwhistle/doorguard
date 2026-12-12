/*
 * page_access_set.c — 门禁设置(spec-ui §3.3):开门时长/密码连错锁定/锁定秒数
 * 全部落 device_config(经 cfg_set),非法值由 cfg 层拒绝并提示。
 * 2026-12-12 第三批重排:单张白卡 3 行,右侧值 + 箭头,1s 跟随刷新。
 */
#include "cfg.h"
#include "dg_log.h"
#include "i18n.h"
#include "navigator/navigator.h"
#include "theme.h"
#include "widgets/dg_btn.h"
#include "widgets/dg_popup.h"
#include "widgets/dg_row.h"

#include <stdio.h>

static void on_back(lv_event_t *e)
{
    (void)e;
    navigator_back();
}

static void refresh_values(void);

/* 各项的候选值(choice 语义比自由输入更防呆)。
 * 待机超时已迁往设备管理页(2026-09-21,与菜单超时同属设备级设置) */
static const int door_opts[] = { 1000, 2000, 3000, 5000, 10000 };
static const int lockn_opts[] = { 3, 5, 8, 10 };
static const int locks_opts[] = { 30, 60, 120, 300 };

#define MAKE_PICKER(name, KEY, OPTS, LABEL)                              \
    static void name##_pick(void *ud, int idx)                           \
    {                                                                    \
        (void)ud;                                                        \
        int v = OPTS[idx];                                               \
        if (cfg_set_int(KEY, v) == DG_OK)                                \
            dg_popup_success(_("已保存"), 600, NULL, NULL);            \
        else                                                             \
            dg_popup_fail(_("保存失败"), 1000, NULL, NULL);              \
    }                                                                    \
    static void name##_click(lv_event_t *e)                              \
    {                                                                    \
        (void)e;                                                         \
        enum { N = (int)(sizeof(OPTS) / sizeof(OPTS[0])) };              \
        static char buf[N][16];          /* C6-1:按表长(原硬编码 4,     \
                                          * door_opts 5 项的第 5 项永远选不到) */ \
        const char *opts[N];                                             \
        for (int i = 0; i < N; i++) {                                    \
            snprintf(buf[i], sizeof(buf[i]), "%d", OPTS[i]);             \
            opts[i] = buf[i];                                            \
        }                                                                \
        dg_popup_choice(LABEL, opts, N, name##_pick, NULL, NULL);        \
    }

MAKE_PICKER(door, "door_open_ms", door_opts, _("开门时长"))
MAKE_PICKER(lockn, "pwd_fail_lock_n", lockn_opts, _("密码连错锁定"))
MAKE_PICKER(locks, "pwd_fail_lock_s", locks_opts, _("锁定秒数"))

static lv_obj_t *s_rows[3];
static lv_timer_t *s_timer;

/* 值只显示数字/单位,标签在行内(改造前是「标签: 值」拼在一个按钮上) */
static void refresh_values(void)
{
    const dg_cfg_t *c = cfg_get();
    char t[32];
    if (!s_rows[0])
        return;
    snprintf(t, sizeof(t), "%dms", c->door_open_ms);
    dg_row_set_value(s_rows[0], t);
    snprintf(t, sizeof(t), _("%d 次"), c->pwd_fail_lock_n);
    dg_row_set_value(s_rows[1], t);
    snprintf(t, sizeof(t), "%ds", c->pwd_fail_lock_s);
    dg_row_set_value(s_rows[2], t);
}

/* 1s 跟随刷新:配置可被 web 端/他处修改,当前值实时对齐不误导 */
static void refresh_timer_cb(lv_timer_t *t)
{
    (void)t;
    refresh_values();
}

void page_access_set_create(lv_obj_t *parent)
{
    DG_LOGI("[ACCESS_SET]", "page create");
    lv_obj_set_style_bg_color(parent, DG_COL_BG(), 0);
    lv_obj_set_style_bg_opa(parent, LV_OPA_COVER, 0);

    lv_obj_t *title = lv_label_create(parent);
    lv_label_set_text(title, _("门禁设置"));
    lv_obj_set_style_text_font(title, DG_FONT_TITLE, 0);
    lv_obj_set_style_text_color(title, DG_COL_TEXT(), 0);
    lv_obj_set_style_text_align(title, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_width(title, 380);
    lv_obj_set_height(title, 44);
    lv_label_set_long_mode(title, LV_LABEL_LONG_DOT);
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 24);

    /* 统一导航:返回固定左上角(本页 choice 即点即存,无保存概念) */
    lv_obj_t *back = dg_btn_create_light_lucide(parent, DG_ICON_ARROW_LEFT, _("返回"));
    lv_obj_set_size(back, 150, 64);
    lv_obj_align(back, LV_ALIGN_TOP_LEFT, DG_PAD, 16);
    lv_obj_add_event_cb(back, on_back, LV_EVENT_CLICKED, NULL);

    /* 卡片 y=96 高 288,3 行 ×96,行中心 144/240/336 */
    lv_obj_t *card = dg_row_card_create(parent, 96, 288);

    const struct {
        const char *icon;
        void (*click)(lv_event_t *);
    } ROWS[] = {
        { DG_ICON_DOOR_OPEN, door_click  },
        { DG_ICON_LOCK,      lockn_click },
        { DG_ICON_TIMER,     locks_click },
    };
    const char *const LBT[] = {
        _("开门时长"), _("密码连错锁定"), _("锁定秒数"),
    };

    /* 循环上限必须与 ROWS 项数一致:此前写成 4,第 4 次迭代越界读栈上垃圾
     * 指针直接段错误——点进本页即黑屏(2026-09-22 用户反馈) */
    for (int i = 0; i < 3; i++) {
        const dg_row_cfg_t cfg = {
            .icon = ROWS[i].icon,
            .label = LBT[i],
        };
        lv_obj_t *row = dg_row_create(card, &cfg, (int32_t)i * DG_ROW_H);
        dg_row_add_cb(row, ROWS[i].click, NULL);
        s_rows[i] = row;
    }
    dg_row_set_last(s_rows[2]);
    refresh_values();

    s_timer = lv_timer_create(refresh_timer_cb, 1000, NULL);
}

void page_access_set_destroy(void)
{
    if (s_timer) {
        lv_timer_delete(s_timer);
        s_timer = NULL;
    }
    s_rows[0] = s_rows[1] = s_rows[2] = NULL;
    DG_LOGI("[ACCESS_SET]", "page destroy");
}
