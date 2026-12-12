/*
 * dg_kbd.c — 屏幕内键盘实现(数字页 + 字母页)
 *
 * 两页建好后靠 LV_OBJ_FLAG_HIDDEN 切换,**不做对象增删**——切页按钮的点击
 * 事件就在这棵子树里,回调里删自己的祖先会踩 LVGL「事件中途销毁对象」的坑
 * (同类崩溃在待机覆盖层上实测过),隐藏/显示没有这个风险。
 * 字母页大小写:26 个字母键的显示文字由 dg_btn_set_label 改写,**键值不变**
 * (键值是小写串,存在按键 user_data),⇧ 的语义在 emit_key 里落到提交字符上。
 */
#include "dg_kbd.h"
#include "dg_btn.h"
#include "../i18n.h"
#include "../theme.h"
#include "dg_log.h"

#include <stdlib.h>
#include <string.h>

/* 字母键键值登记上限(26 字母 + 余量;B7-2 回收登记表) */
#define KBD_SYMS_MAX 32

typedef struct {
    dg_kbd_ops_t ops;
    lv_obj_t *root;               /* 键盘根(toggle 事件经它找回 k) */
    lv_obj_t *num_page;
    lv_obj_t *alpha_page;
    lv_obj_t *toggle;             /* 页脚 ABC/123 */
    bool alpha;                   /* 当前是否字母页 */
    bool caps;                    /* 字母页大小写 */
    char *syms[KBD_SYMS_MAX];     /* 字母键堆上键值(DELETE 时统一回收) */
    int nsym;
} dg_kbd_t;

/* ---- 键 → 回调 ---- */

static void emit_key(lv_event_t *e)
{
    dg_kbd_t *k = lv_event_get_user_data(e);
    const char *sym = lv_obj_get_user_data(lv_event_get_target(e));
    if (!sym || !k->ops.on_key)
        return;
    if (k->alpha && k->caps && sym[0] >= 'a' && sym[0] <= 'z') {
        char up[2] = { (char)(sym[0] - 'a' + 'A'), '\0' };   /* ⇧ 生效 */
        k->ops.on_key(k->ops.user_data, up);
    } else {
        k->ops.on_key(k->ops.user_data, sym);
    }
}

static void emit_backspace(lv_event_t *e)
{
    dg_kbd_t *k = lv_event_get_user_data(e);
    if (k->ops.on_backspace)
        k->ops.on_backspace(k->ops.user_data);
}

static void emit_ok(lv_event_t *e)
{
    dg_kbd_t *k = lv_event_get_user_data(e);
    if (k->ops.on_ok)
        k->ops.on_ok(k->ops.user_data);
}

static void emit_cursor_left(lv_event_t *e)
{
    dg_kbd_t *k = lv_event_get_user_data(e);
    if (k->ops.on_cursor_left)
        k->ops.on_cursor_left(k->ops.user_data);
}

static void emit_cursor_right(lv_event_t *e)
{
    dg_kbd_t *k = lv_event_get_user_data(e);
    if (k->ops.on_cursor_right)
        k->ops.on_cursor_right(k->ops.user_data);
}

/* ⇧:改写 26 个字母键的显示文字(键值不动) */
static void refresh_case(dg_kbd_t *k)
{
    uint32_t n = lv_obj_get_child_cnt(k->alpha_page);
    for (uint32_t i = 0; i < n; i++) {
        lv_obj_t *row = lv_obj_get_child(k->alpha_page, i);
        uint32_t m = lv_obj_get_child_cnt(row);
        for (uint32_t j = 0; j < m; j++) {
            lv_obj_t *b = lv_obj_get_child(row, j);
            const char *sym = lv_obj_get_user_data(b);
            if (!sym || sym[1] != '\0' || sym[0] < 'a' || sym[0] > 'z')
                continue;                       /* 非字母键(⌫/空格/OK) */
            char up[2] = { (char)(sym[0] - 'a' + 'A'), '\0' };
            dg_btn_set_label(b, k->caps ? up : sym);
        }
    }
}

static void on_shift(lv_event_t *e)
{
    dg_kbd_t *k = lv_event_get_user_data(e);
    k->caps = !k->caps;
    refresh_case(k);
}

/* ---- 页切换(隐藏/显示,不删对象) ---- */

static void apply_layout(dg_kbd_t *k)
{
    if (k->alpha) {
        lv_obj_add_flag(k->num_page, LV_OBJ_FLAG_HIDDEN);
        lv_obj_clear_flag(k->alpha_page, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_clear_flag(k->num_page, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(k->alpha_page, LV_OBJ_FLAG_HIDDEN);
    }
    if (k->toggle)
        dg_btn_set_label(k->toggle, k->alpha ? "123" : "ABC");
}

void dg_kbd_toggle_layout(lv_obj_t *kbd)
{
    dg_kbd_t *k = kbd ? lv_obj_get_user_data(kbd) : NULL;
    if (!k)
        return;
    k->alpha = !k->alpha;
    k->caps = false;                 /* 换页复位大小写,避免「以为还在大写」 */
    refresh_case(k);
    apply_layout(k);
}

bool dg_kbd_is_alpha(lv_obj_t *kbd)
{
    dg_kbd_t *k = kbd ? lv_obj_get_user_data(kbd) : NULL;
    return k ? k->alpha : false;
}

static void on_toggle(lv_event_t *e)
{
    dg_kbd_t *k = lv_event_get_user_data(e);
    /* 修复史:旧实现传 num_page 的 user_data(从未设置,恒 NULL),
     * 切换按钮点了没反应——「字母页切不到数字」的根因 */
    dg_kbd_toggle_layout(k ? k->root : NULL);
}

/* ---- 键构造 ---- */

/* 白底描边键帽(第三批):数字/字母/空格/⇧/切页统一 outline */
static lv_obj_t *add_key(lv_obj_t *parent, dg_kbd_t *k, const char *label,
                         int32_t w_pct, int32_t h, lv_event_cb_t cb)
{
    lv_obj_t *b = dg_btn_create_outline_lucide(parent, NULL, label);
    lv_obj_set_width(b, LV_PCT(w_pct));
    lv_obj_set_height(b, h);
    lv_obj_set_user_data(b, (void *)label);
    lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, k);
    return b;
}

/* 图标键(不带宽度的文本):⌫ 只有 55px,带文字会压到邻键 */
static lv_obj_t *add_icon_key(lv_obj_t *parent, dg_kbd_t *k, const char *icon,
                              int32_t w_pct, int32_t h, lv_event_cb_t cb)
{
    lv_obj_t *b = dg_btn_create_outline_lucide(parent, icon, "");
    lv_obj_set_width(b, LV_PCT(w_pct));
    lv_obj_set_height(b, h);
    lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, k);
    return b;
}

/* 确认键:主蓝底 + Lucide 对勾 + 文本 */
static lv_obj_t *add_ok_key(lv_obj_t *parent, dg_kbd_t *k, int32_t w_pct, int32_t h)
{
    lv_obj_t *b = dg_btn_create_lucide(parent, DG_ICON_CHECK, _("确认"));
    lv_obj_set_width(b, LV_PCT(w_pct));
    lv_obj_set_height(b, h);
    lv_obj_add_event_cb(b, emit_ok, LV_EVENT_CLICKED, k);
    return b;
}

/* 字母键:键值 = 小写单字符(堆上;指针登记进 k->syms,键盘根对象
 * LV_EVENT_DELETE 时统一回收——此前每次开输入弹窗漏 ~150B,密码/姓名
 * 高频路径长待机无界累积,B7-2)。
 * 宽 9%:每行 10 键 + 9 个 6px 间距要压进 100%,10% 会把行尾键挤出屏幕 */
static lv_obj_t *add_letter_key(dg_kbd_t *k, lv_obj_t *parent, char lc)
{
    if (k->nsym >= KBD_SYMS_MAX)
        return NULL;
    char *sym = malloc(2);
    if (!sym)
        return NULL;
    sym[0] = lc;
    sym[1] = '\0';
    lv_obj_t *b = dg_btn_create_outline_lucide(parent, NULL, sym);
    if (!b) {
        free(sym);
        return NULL;
    }
    k->syms[k->nsym++] = sym;
    lv_obj_set_width(b, LV_PCT(9));
    lv_obj_set_height(b, 62);
    lv_obj_set_user_data(b, sym);
    lv_obj_add_event_cb(b, emit_key, LV_EVENT_CLICKED, k);
    return b;
}

static lv_obj_t *add_row(lv_obj_t *parent, int32_t h)
{
    lv_obj_t *row = lv_obj_create(parent);
    lv_obj_remove_style_all(row);
    lv_obj_set_width(row, LV_PCT(100));
    lv_obj_set_height(row, h);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_column(row, 6, 0);
    lv_obj_clear_flag(row, LV_OBJ_FLAG_SCROLLABLE);
    return row;
}

/* 键盘销毁:回收登记的键值串与实例(LV_EVENT_DELETE;children 已先销毁,
 * 这里只碰堆内存,不触任何对象) */
static void kbd_delete_cb(lv_event_t *e)
{
    dg_kbd_t *k = lv_event_get_user_data(e);
    if (!k)
        return;
    for (int i = 0; i < k->nsym; i++)
        free(k->syms[i]);
    free(k);
}

/* 光标移动键:箭头走 Lucide 图标槽(LVGL 内置 symbol 在 montserrat 内嵌,
 * dg_font_cn 字集=语言表+GB2312,没有 ◀▶ 这类几何符号字形) */
static lv_obj_t *add_cursor_key(lv_obj_t *parent, dg_kbd_t *k, const char *icon,
                                int32_t w_pct, int32_t h, lv_event_cb_t cb)
{
    lv_obj_t *b = dg_btn_create_outline_lucide(parent, icon, "");
    lv_obj_set_width(b, LV_PCT(w_pct));
    lv_obj_set_height(b, h);
    lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, k);
    return b;
}

lv_obj_t *dg_kbd_create(lv_obj_t *parent, bool start_alpha, const dg_kbd_ops_t *ops)
{
    dg_kbd_t *k = calloc(1, sizeof(*k));
    if (!k) {
        DG_LOGE("[KBD]", "alloc failed");
        return NULL;
    }
    k->ops = *ops;
    k->alpha = start_alpha;

    lv_obj_t *root = lv_obj_create(parent);
    lv_obj_remove_style_all(root);
    lv_obj_set_width(root, LV_PCT(100));
    lv_obj_set_height(root, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(root, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(root, 6, 0);
    lv_obj_clear_flag(root, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_user_data(root, k);
    k->root = root;
    /* 键值串与实例本身随根对象销毁统一回收(B7-2:输入弹窗每开一次
     * 泄漏一次的历史在这里收口;children 先删,DELETE 回调只碰堆内存) */
    lv_obj_add_event_cb(root, kbd_delete_cb, LV_EVENT_DELETE, k);

    const int32_t KEY_H = 62;

    /* ---- 数字页:3 列 × 4 行(1-9 / ⌫ 0 OK) ---- */
    k->num_page = lv_obj_create(root);
    lv_obj_remove_style_all(k->num_page);
    lv_obj_set_width(k->num_page, LV_PCT(100));
    lv_obj_set_height(k->num_page, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(k->num_page, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_set_style_pad_column(k->num_page, 6, 0);
    lv_obj_set_style_pad_row(k->num_page, 6, 0);
    lv_obj_clear_flag(k->num_page, LV_OBJ_FLAG_SCROLLABLE);

    static const char *const digits[] = { "1", "2", "3", "4", "5", "6",
                                          "7", "8", "9" };
    for (int i = 0; i < 9; i++)
        add_key(k->num_page, k, digits[i], 32, KEY_H, emit_key);
    add_icon_key(k->num_page, k, DG_ICON_DELETE, 32, KEY_H, emit_backspace);
    add_key(k->num_page, k, "0", 32, KEY_H, emit_key);
    add_ok_key(k->num_page, k, 32, KEY_H);

    /* ---- 字母页:q..p / a..l ⌫ / ⇧ z..m / 空格 OK ---- */
    k->alpha_page = lv_obj_create(root);
    lv_obj_remove_style_all(k->alpha_page);
    lv_obj_set_width(k->alpha_page, LV_PCT(100));
    lv_obj_set_height(k->alpha_page, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(k->alpha_page, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(k->alpha_page, 6, 0);
    lv_obj_clear_flag(k->alpha_page, LV_OBJ_FLAG_SCROLLABLE);

    static const char *const rows_abc[3] = { "qwertyuiop", "asdfghjkl", "zxcvbnm" };
    lv_obj_t *r1 = add_row(k->alpha_page, KEY_H);
    for (int i = 0; rows_abc[0][i]; i++)
        add_letter_key(k, r1, rows_abc[0][i]);

    lv_obj_t *r2 = add_row(k->alpha_page, KEY_H);
    for (int i = 0; rows_abc[1][i]; i++)
        add_letter_key(k, r2, rows_abc[1][i]);
    add_icon_key(r2, k, DG_ICON_DELETE, 9, KEY_H, emit_backspace);

    lv_obj_t *r3 = add_row(k->alpha_page, KEY_H);
    add_key(r3, k, "Aa", 15, KEY_H, on_shift);                   /* 大小写(纯 ASCII,必有字形) */
    for (int i = 0; rows_abc[2][i]; i++)
        add_letter_key(k, r3, rows_abc[2][i]);

    lv_obj_t *r4 = add_row(k->alpha_page, KEY_H);
    /* 空格键:键值是单个空格(串字面量保留),label 单独给文字——原实现 label 也是
     * 空格,屏上就是一个看不出用途的空白按钮 */
    lv_obj_t *space = add_key(r4, k, _("空格"), 58, KEY_H, emit_key);
    lv_obj_set_user_data(space, (void *)" ");
    add_ok_key(r4, k, 38, KEY_H);

    /* ---- 页脚:◀ / ABC-123 切页 / ▶ ---- */
    lv_obj_t *footer = add_row(root, 48);
    add_cursor_key(footer, k, DG_ICON_CHEVRON_LEFT, 20, 48, emit_cursor_left);
    k->toggle = add_key(footer, k, "ABC", 40, 48, on_toggle);
    add_cursor_key(footer, k, DG_ICON_CHEVRON_RIGHT, 20, 48, emit_cursor_right);

    apply_layout(k);
    return root;
}
