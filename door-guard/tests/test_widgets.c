/*
 * test_widgets.c — widget 冒烟测试(Phase 5,无头 LVGL)
 *
 * 用 RAM 显示驱动(不计帧)跑真实 widget 代码:每个 widget 创建 + 交互
 * (事件派发)+ 弹窗生命周期,断言对象树与回调,交互过程有日志输出。
 */
#include "dg_test.h"
#include "types.h"
#include "i18n.h"
#include "valid_ui.h"
#include "lvgl.h"
#include "widgets/dg_btn.h"
#include "widgets/dg_chip.h"
#include "widgets/dg_kbd.h"
#include "widgets/dg_list.h"
#include "widgets/dg_popup.h"
#include "widgets/dg_row.h"
#include "widgets/dg_slider.h"
#include "theme.h"

#include <time.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#define W 720
#define H 1280

static lv_color_t lvbuf[H * 100];
static int s_flush_cnt = 0;

static void flush_cb(lv_display_t *disp, const lv_area_t *area, uint8_t *px_map)
{
    s_flush_cnt++;
    lv_display_flush_ready(disp);
    (void)area;
    (void)px_map;
}

/* v9:RAM 显示驱动(lv_display_create + PARTIAL 单缓冲,不计帧) */
static void display_init_headless(void)
{
    static lv_display_t *disp;
    disp = lv_display_create(W, H);
    lv_display_set_flush_cb(disp, flush_cb);
    lv_display_set_buffers(disp, lvbuf, NULL, sizeof(lvbuf),
                           LV_DISPLAY_RENDER_MODE_PARTIAL);
}

/* 弹窗自动关闭按 tick 走;v9 无 LV_TICK_CUSTOM,注入真实时基 */
static uint32_t test_tick_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint32_t)((uint64_t)ts.tv_sec * 1000u + (uint64_t)ts.tv_nsec / 1000000u);
}

static void pump(int ms)
{
    for (int t = 0; t < ms; t += 5) {
        lv_timer_handler();
        usleep(5000);       /* 真实流逝时间:自动关闭定时器按 tick 触发 */
    }
}

/* ---- 按钮点击回调计数 ---- */
static int s_btn_clicks = 0;
static void on_btn(lv_event_t *e)
{
    (void)e;
    s_btn_clicks++;
}

/* ---- 键盘回调计数 ---- */
static int s_key_hits = 0, s_bs_hits = 0, s_ok_hits = 0;
/* 递归按"子对象数"找容器(弹窗卡片结构会随实现演进,按数量找比按下标稳) */
static lv_obj_t *find_by_child_cnt(lv_obj_t *o, uint32_t cnt)
{
    if (!o)
        return NULL;
    if (lv_obj_get_child_cnt(o) == cnt)
        return o;
    uint32_t n = lv_obj_get_child_cnt(o);
    for (uint32_t i = 0; i < n; i++) {
        lv_obj_t *r = find_by_child_cnt(lv_obj_get_child(o, i), cnt);
        if (r)
            return r;
    }
    return NULL;
}

/* 恒拒绝的校验器:验证"校验不过就不提交" */
static const char *always_reject(const char *text)
{
    (void)text;
    return "格式不对";
}

static char s_last_key[4];
static void k_on_key(void *ud, const char *sym)
{
    (void)ud;
    s_key_hits++;
    snprintf(s_last_key, sizeof(s_last_key), "%s", sym ? sym : "");
}
static void k_on_bs(void *ud)
{
    (void)ud;
    s_bs_hits++;
}
static void k_on_ok(void *ud)
{
    (void)ud;
    s_ok_hits++;
}

/* ---- 弹窗回调 ---- */
static int s_closed = 0, s_confirmed = 0, s_picked = -1;
static char s_conf_text[32];
static void on_closed(void *ud)
{
    (void)ud;
    s_closed++;
}
static void on_confirm(void *ud, const char *text)
{
    (void)ud;
    s_confirmed++;
    snprintf(s_conf_text, sizeof(s_conf_text), "%s", text);
}

static void on_pick(void *ud, int idx)
{
    (void)ud;
    s_picked = idx;
}

/* ---- dg_row / dg_slider / 多选弹窗回调计数 ---- */
static int s_row_clicks = 0;
static void on_row(lv_event_t *e)
{
    (void)e;
    s_row_clicks++;
}
static int s_sl_val = -1, s_sl_rel = -1;
static void on_sl_change(void *ud, int v)
{
    (void)ud;
    s_sl_val = v;
}
static void on_sl_release(void *ud, int v)
{
    (void)ud;
    s_sl_rel = v;
}
static uint32_t s_multi_mask = 0xFFFFFFFFu;
static int s_multi_confirms = 0;
static void on_multi_confirm(void *ud, uint32_t mask)
{
    (void)ud;
    s_multi_confirms++;
    s_multi_mask = mask;
}

static void click_deep(lv_obj_t *obj)
{
    uint32_t n = lv_obj_get_child_cnt(obj);
    for (uint32_t i = 0; i < n; i++)
        click_deep(lv_obj_get_child(obj, i));
    lv_obj_send_event(obj, LV_EVENT_CLICKED, NULL);
}

int main(void)
{
    lv_init();
    lv_tick_set_cb(test_tick_ms);
    display_init_headless();
    i18n_init(DG_SOURCE_DIR "/ui/lang");

    /* ---- 按钮:创建 + 点击 ---- */
    lv_obj_t *scr = lv_screen_active();
    lv_obj_t *btn = dg_btn_create(scr, LV_SYMBOL_OK, _("验证成功"));
    DG_CHECK(btn != NULL);
    DG_CHECK(lv_obj_get_child_cnt(btn) >= 1);   /* 图标+文本行存在 */
    lv_obj_add_event_cb(btn, on_btn, LV_EVENT_CLICKED, NULL);
    lv_obj_t *btn_light = dg_btn_create_light(scr, LV_SYMBOL_SETTINGS, _("设备管理"));
    DG_CHECK(btn_light != NULL);
    lv_obj_add_event_cb(btn_light, on_btn, LV_EVENT_CLICKED, NULL);
    click_deep(scr);
    DG_CHECK(s_btn_clicks == 2);
    printf("[W] dg_btn: create + click OK\n");

    /* ---- 列表:创建 + 行 ---- */
    lv_obj_t *list = dg_list_create(scr);
    DG_CHECK(list != NULL);
    dg_list_add_row(list, LV_SYMBOL_LIST, _("记录查询"), NULL);
    dg_list_add_row(list, LV_SYMBOL_WIFI, _("网络配置"), NULL);
    DG_CHECK(lv_obj_get_child_cnt(list) == 2);
    dg_list_clear(list);
    DG_CHECK(lv_obj_get_child_cnt(list) == 0);
    printf("[W] dg_list: create/add/clear OK\n");

    /* ---- dg_row:子对象顺序 / 点击穿透机制 / 值 / 副标签 / 动作 / 箭头 ---- */
    {
        lv_obj_t *card = dg_row_card_create(scr, 0, DG_ROW_H);
        DG_CHECK(card != NULL);
        lv_obj_update_layout(scr);          /* 坐标在布局后才可读 */
        DG_CHECK(lv_obj_get_width(card) == DG_SCREEN_W - 2 * DG_PAD);
        dg_row_cfg_t rc = { .icon = DG_ICON_INFO, .label = _("语言") };
        lv_obj_t *row = dg_row_create(card, &rc, 0);
        DG_CHECK(row != NULL);
        dg_row_add_cb(row, on_row, NULL);
        /* 行:图标块 0 / 文字列 1 / 值 2 / 箭头 3 */
        DG_CHECK(lv_obj_get_child_cnt(row) == 4);
        DG_CHECK(lv_obj_get_child_cnt(lv_obj_get_child(row, 1)) == 1);
        lv_obj_t *lbl = lv_obj_get_child(lv_obj_get_child(row, 1), 0);
        /* 点击穿透:子 label 不可点、行可点,标签文字中心的命中落在行上 */
        DG_CHECK(!lv_obj_has_flag(lbl, LV_OBJ_FLAG_CLICKABLE));
        DG_CHECK(lv_obj_has_flag(row, LV_OBJ_FLAG_CLICKABLE));
        lv_obj_update_layout(scr);
        lv_area_t la;
        lv_obj_get_coords(lbl, &la);
        lv_point_t p = { (la.x1 + la.x2) / 2, (la.y1 + la.y2) / 2 };
        DG_CHECK(lv_obj_hit_test(row, &p));
        s_row_clicks = 0;
        lv_obj_send_event(row, LV_EVENT_CLICKED, NULL);
        DG_CHECK(s_row_clicks == 1);

        /* 值:设了显示,空串隐藏 */
        dg_row_set_value(row, "30s");
        DG_CHECK(strcmp(lv_label_get_text(lv_obj_get_child(row, 2)), "30s") == 0);
        DG_CHECK(!lv_obj_has_flag(lv_obj_get_child(row, 2), LV_OBJ_FLAG_HIDDEN));
        dg_row_set_value(row, "");
        DG_CHECK(lv_obj_has_flag(lv_obj_get_child(row, 2), LV_OBJ_FLAG_HIDDEN));

        /* 副标签:32 字节 SSID 不越出行;NULL 隐藏 */
        dg_row_set_sub(row, "0123456789012345678901234567890");
        lv_obj_t *sub = lv_obj_get_child(lv_obj_get_child(row, 1), 1);
        DG_CHECK(sub != NULL);
        DG_CHECK(!lv_obj_has_flag(sub, LV_OBJ_FLAG_HIDDEN));
        lv_obj_update_layout(scr);
        lv_area_t ra, sa;
        lv_obj_get_coords(row, &ra);
        lv_obj_get_coords(sub, &sa);
        DG_CHECK(sa.x2 <= ra.x2 && sa.x1 >= ra.x1);
        dg_row_set_sub(row, NULL);
        DG_CHECK(lv_obj_has_flag(sub, LV_OBJ_FLAG_HIDDEN));

        /* 动作文字:插到箭头前(原顺序 图标/文字列/值/箭头) */
        dg_row_set_action(row, _("修改"), false);
        DG_CHECK(lv_obj_get_child_cnt(row) == 5);
        DG_CHECK(strcmp(lv_label_get_text(lv_obj_get_child(row, 3)), _("修改")) == 0);
        DG_CHECK(strcmp(lv_label_get_text(lv_obj_get_child(row, 4)),
                        DG_ICON_CHEVRON_RIGHT) == 0);
        dg_row_set_action(row, NULL, false);
        DG_CHECK(lv_obj_get_child_cnt(row) == 5);   /* 懒建对象保留,隐藏 */

        /* 箭头开关 / 禁用态(动作 label 仍占第 3 位,箭头在第 4 位) */
        dg_row_set_chevron(row, false);
        DG_CHECK(lv_obj_has_flag(lv_obj_get_child(row, 4), LV_OBJ_FLAG_HIDDEN));
        dg_row_set_chevron(row, true);
        DG_CHECK(!lv_obj_has_flag(lv_obj_get_child(row, 4), LV_OBJ_FLAG_HIDDEN));
        dg_row_set_enabled(row, false);
        DG_CHECK(!lv_obj_has_flag(row, LV_OBJ_FLAG_CLICKABLE));
        DG_CHECK(lv_obj_has_flag(lv_obj_get_child(row, 4), LV_OBJ_FLAG_HIDDEN));
        DG_CHECK(lv_obj_has_flag(lv_obj_get_child(row, 3), LV_OBJ_FLAG_HIDDEN));
        dg_row_set_enabled(row, true);
        DG_CHECK(lv_obj_has_flag(row, LV_OBJ_FLAG_CLICKABLE));
        printf("[W] dg_row: 结构/穿透/值/副标签/动作/禁用 OK\n");

        /* no_chevron:创建即隐藏箭头 */
        dg_row_cfg_t rc2 = { .icon = DG_ICON_INFO, .label = _("语言"),
                             .no_chevron = true };
        lv_obj_t *row2 = dg_row_create(card, &rc2, DG_ROW_H);
        DG_CHECK(lv_obj_has_flag(lv_obj_get_child(row2, 3), LV_OBJ_FLAG_HIDDEN));
        /* 重新启用也不把箭头放回来(no_chevron 语义保持) */
        dg_row_set_enabled(row2, false);
        dg_row_set_enabled(row2, true);
        DG_CHECK(lv_obj_has_flag(lv_obj_get_child(row2, 3), LV_OBJ_FLAG_HIDDEN));
        printf("[W] dg_row: no_chevron OK\n");
    }

    /* ---- dg_chip:创建 / 改文字 / 改样式后对象仍在 ---- */
    {
        lv_obj_t *chip = dg_chip_create(scr, _("管理员"), DG_CHIP_PRIMARY);
        DG_CHECK(chip != NULL);
        DG_CHECK(strcmp(lv_label_get_text(chip), _("管理员")) == 0);
        dg_chip_set_text(chip, _("非管理员"));
        DG_CHECK(strcmp(lv_label_get_text(chip), _("非管理员")) == 0);
        dg_chip_set_style(chip, DG_CHIP_ERR);
        DG_CHECK(lv_color_eq(lv_obj_get_style_bg_color(chip, 0), DG_COL_ERR_BG()));
        DG_CHECK(lv_color_eq(lv_obj_get_style_text_color(chip, 0), DG_COL_ERR()));
        DG_CHECK(!lv_obj_has_flag(chip, LV_OBJ_FLAG_CLICKABLE));
        printf("[W] dg_chip: create/set_text/set_style OK\n");
    }

    /* ---- dg_slider:拖到最小/最大,回调收到对应值 ---- */
    {
        dg_slider_card_cfg_t sc = {
            .icon = DG_ICON_SMILE, .label = _("活体检测阈值"),
            .hint = _("请正对摄像头"), .min = 0, .max = 100, .value = 50,
            .on_change = on_sl_change, .on_release = on_sl_release,
        };
        lv_obj_t *card = dg_slider_card_create(scr, &sc, 0);
        DG_CHECK(card != NULL);
        lv_obj_t *sld = NULL;
        for (uint32_t i = 0; i < lv_obj_get_child_cnt(card); i++) {
            lv_obj_t *c = lv_obj_get_child(card, i);
            if (lv_obj_check_type(c, &lv_slider_class))
                sld = c;
        }
        DG_CHECK(sld != NULL);
        DG_CHECK(lv_obj_get_height(card) == 201);        /* 说明 1 行 */
        lv_slider_set_value(sld, 0, LV_ANIM_OFF);
        lv_obj_send_event(sld, LV_EVENT_VALUE_CHANGED, NULL);
        DG_CHECK(s_sl_val == 0);
        /* 行内值文本必须跟随拖动/松手(回调里取错父对象时这里会停在 50) */
        DG_CHECK(strcmp(lv_label_get_text(lv_obj_get_child(lv_obj_get_child(card, 0), 2)),
                        "0") == 0);
        lv_slider_set_value(sld, 100, LV_ANIM_OFF);
        lv_obj_send_event(sld, LV_EVENT_RELEASED, NULL);
        DG_CHECK(s_sl_rel == 100);
        DG_CHECK(strcmp(lv_label_get_text(lv_obj_get_child(lv_obj_get_child(card, 0), 2)),
                        "100") == 0);
        dg_slider_card_set_value(card, 42);
        DG_CHECK(strcmp(lv_label_get_text(lv_obj_get_child(lv_obj_get_child(card, 0), 2)),
                        "42") == 0);
        printf("[W] dg_slider: 最小/最大回调 + 值文本 OK\n");
    }

    /* ---- dg_list_add_row2:3 条计数 + 8 条 31 字节 ID 不越出列表 ---- */
    {
        static char ids[8][32];
        lv_obj_t *l2 = dg_list_create(scr);
        for (int i = 0; i < 3; i++) {
            dg_list_row2_t r = { .main = "12-12 10:00:00", .tag = _("通过"),
                                 .tag_style = DG_CHIP_OK, .sub = "ID 10001 张伟",
                                 .meta = _("密码") };
            dg_list_add_row2(l2, &r);
        }
        DG_CHECK(lv_obj_get_child_cnt(l2) == 3);
        dg_list_clear(l2);
        DG_CHECK(lv_obj_get_child_cnt(l2) == 0);
        for (int i = 0; i < 8; i++) {
            snprintf(ids[i], sizeof(ids[i]), "%031d", i);   /* 31 字节 ID */
            dg_list_row2_t r = { .main = ids[i], .sub = ids[i], .meta = _("指纹") };
            dg_list_add_row2(l2, &r);
        }
        DG_CHECK(lv_obj_get_child_cnt(l2) == 8);
        lv_obj_update_layout(scr);
        lv_area_t larea;
        lv_obj_get_coords(l2, &larea);
        for (uint32_t i = 0; i < 8; i++) {
            lv_obj_t *row = lv_obj_get_child(l2, i);
            lv_obj_t *line2 = lv_obj_get_child(row, 1);
            lv_area_t ra, ma, sa;
            lv_obj_get_coords(row, &ra);
            lv_obj_get_coords(lv_obj_get_child(row, 0), &ma);
            lv_obj_get_coords(lv_obj_get_child(line2, 0), &sa);
            DG_CHECK(ra.x2 <= larea.x2 && ra.x1 >= larea.x1);
            DG_CHECK(ma.x2 <= ra.x2 && sa.x2 <= ra.x2);
        }
        dg_list_clear(l2);
        printf("[W] dg_list_add_row2: 计数 + 长文本不越界 OK\n");
    }

    /* ---- 键盘:数字页 / 字母页 / 切页 / ⇧ 大小写 ---- */
    dg_kbd_ops_t ops = { .on_key = k_on_key, .on_backspace = k_on_bs,
                         .on_ok = k_on_ok, .user_data = NULL };
    lv_obj_t *kbd = dg_kbd_create(scr, false, &ops);
    DG_CHECK(kbd != NULL);
    DG_CHECK(!dg_kbd_is_alpha(kbd));               /* 默认数字页 */
    /* 数字页:1-9 + ⌫ + 0 + OK 共 12 键(页脚在根的另一子对象上) */
    lv_obj_t *num_page = lv_obj_get_child(kbd, 0);
    DG_CHECK(lv_obj_get_child_cnt(num_page) == 12);
    click_deep(num_page);
    DG_CHECK(s_key_hits == 10 && s_bs_hits == 1 && s_ok_hits == 1);

    /* 切到字母页:QWERTY 26 字母 + ⇧ + ⌫ + 空格 + OK */
    dg_kbd_toggle_layout(kbd);
    DG_CHECK(dg_kbd_is_alpha(kbd));
    lv_obj_t *alpha_page = lv_obj_get_child(kbd, 1);
    lv_obj_t *row1 = lv_obj_get_child(alpha_page, 0);
    DG_CHECK(lv_obj_get_child_cnt(row1) == 10);    /* q..p */

    /* ⇧ 后点第一个字母应上报大写(键值是 q) */
    s_last_key[0] = '\0';
    lv_obj_t *shift = lv_obj_get_child(lv_obj_get_child(alpha_page, 2), 0);
    lv_obj_send_event(shift, LV_EVENT_CLICKED, NULL);
    lv_obj_send_event(lv_obj_get_child(row1, 0), LV_EVENT_CLICKED, NULL);
    DG_CHECK(s_last_key[0] == 'Q');
    printf("[W] dg_kbd: 数字页 12 键 + 字母页 QWERTY + ⇧ 大小写 OK\n");

    /* ---- 弹窗:成功/失败自动关闭 + 单实例 ---- */
    DG_CHECK(!dg_popup_active());
    dg_popup_success(_("验证成功"), 50, on_closed, NULL);
    DG_CHECK(dg_popup_active());
    pump(200);
    DG_CHECK(!dg_popup_active());               /* 超时自动关 */
    DG_CHECK(s_closed == 1);                    /* 关闭回调触发 */

    dg_popup_fail(_("验证失败"), 50, NULL, NULL);
    dg_popup_success(_("覆盖旧弹窗"), 50, NULL, NULL);  /* 新顶旧 */
    pump(200);
    DG_CHECK(!dg_popup_active());
    printf("[W] dg_popup success/fail: auto close + single instance OK\n");

    /* ---- 详情弹窗:标题+正文+确定/取消(2026-12-12 长文案独立小窗) ---- */
    {
        /* 独立作用域:避免与上面的 dg_kbd_ops_t ops、下面输入弹窗的
         * mask/card 同名(同函数同作用域重复定义编译不过) */
        s_closed = 0;
        dg_popup_detail(_("确认清除所有数据"), _("通行记录与Web账号保留"),
                        true, on_closed, NULL);
        DG_CHECK(dg_popup_active());
        /* 真点「取消」:mask→card→ops→[确定,取消];取消必须关闭且不回调 on_ok */
        lv_obj_t *dmask = lv_obj_get_child(
            lv_layer_top(), lv_obj_get_child_cnt(lv_layer_top()) - 1);
        lv_obj_t *dcard = lv_obj_get_child(dmask, 0);
        lv_obj_t *dops = lv_obj_get_child(dcard,
                                         lv_obj_get_child_cnt(dcard) - 1);
        DG_CHECK(lv_obj_get_child_cnt(dops) == 2);
        lv_obj_send_event(lv_obj_get_child(dops, 1), LV_EVENT_CLICKED, NULL);
        DG_CHECK(!dg_popup_active());
        DG_CHECK(s_closed == 0);

        dg_popup_detail(_("确认清除所有数据"), _("通行记录与Web账号保留"),
                        true, on_closed, NULL);
        dmask = lv_obj_get_child(lv_layer_top(),
                                 lv_obj_get_child_cnt(lv_layer_top()) - 1);
        dcard = lv_obj_get_child(dmask, 0);
        dops = lv_obj_get_child(dcard, lv_obj_get_child_cnt(dcard) - 1);
        lv_obj_send_event(lv_obj_get_child(dops, 0), LV_EVENT_CLICKED, NULL);
        DG_CHECK(!dg_popup_active());
        DG_CHECK(s_closed == 1);
        printf("[W] dg_popup_detail: 取消不回调 / 确定回调 OK\n");
    }

    /* ---- 输入弹窗:键盘输入 → 确认回调携文本 ---- */
    const dg_popup_input_cfg_t cfg = {
        .title = _("请输入密码"),
        .mask_text = true,
        .max_len = DG_PWD_MAX_LEN - 1,
        .on_confirm = on_confirm,
    };
    dg_popup_input(&cfg);
    DG_CHECK(dg_popup_active());
    /* 层级:top layer → 遮罩 → 卡片;卡片子对象:标题/textarea/错误行/键盘/取消 */
    lv_obj_t *mask = lv_obj_get_child(lv_layer_top(), 0);
    lv_obj_t *card = lv_obj_get_child(mask, 0);
    DG_CHECK(card != NULL);
    /* 数字页 = 含 12 个键(1-9/⌫/0/OK)的容器,在卡片子树里按数量找 */
    lv_obj_t *np = find_by_child_cnt(card, 12);
    DG_CHECK(np != NULL);
    /* 键序:1 2 3 4 5 6 7 8 9 ⌫ 0 OK → 点 1,2,3 + OK(按钮自带回调) */
    static const uint32_t seq[] = { 0, 1, 2, 11 };
    for (size_t i = 0; i < sizeof(seq) / sizeof(seq[0]); i++)
        lv_obj_send_event(lv_obj_get_child(np, seq[i]), LV_EVENT_CLICKED, NULL);
    DG_CHECK(s_confirmed == 1);
    DG_CHECK(strcmp(s_conf_text, "123") == 0);
    DG_CHECK(!dg_popup_active());
    printf("[W] dg_popup input: type 123 + confirm OK\n");

    /* ---- 输入合法性:校验不通过 → 不提交、弹窗不关(可就地改) ---- */
    const dg_popup_input_cfg_t bad = {
        .title = _("请输入密码"),
        .max_len = DG_PWD_MAX_LEN - 1,
        .validate = always_reject,
        .on_confirm = on_confirm,
    };
    s_confirmed = 0;
    dg_popup_input(&bad);
    lv_obj_t *mask3 = lv_obj_get_child(lv_layer_top(), 0);
    lv_obj_t *card3 = lv_obj_get_child(mask3, 0);
    lv_obj_t *np3 = find_by_child_cnt(card3, 12);
    DG_CHECK(np3 != NULL);
    for (size_t i = 0; i < sizeof(seq) / sizeof(seq[0]); i++)
        lv_obj_send_event(lv_obj_get_child(np3, seq[i]), LV_EVENT_CLICKED, NULL);
    DG_CHECK(s_confirmed == 0);                 /* 被拦下,没提交 */
    DG_CHECK(dg_popup_active());                /* 弹窗还在,用户可继续改 */
    lv_obj_send_event(lv_obj_get_child(card3, lv_obj_get_child_cnt(card3) - 1),
                  LV_EVENT_CLICKED, NULL);      /* 取消(最后一个子对象) */
    DG_CHECK(!dg_popup_active());
    printf("[W] dg_popup input: 校验失败不提交 + 弹窗保留 OK\n");

    /* ---- 输入光标:预填尾插 / 点击定位 / ◀▶ 移动后中插(光标读回) ---- */
    {
        const dg_popup_input_cfg_t cur = {
            .title = _("请输入密码"),
            .max_len = 63,
            .initial = "abcd",
            .on_confirm = on_confirm,
        };
        s_confirmed = 0;
        dg_popup_input(&cur);
        lv_obj_t *mask4 = lv_obj_get_child(lv_layer_top(), 0);
        lv_obj_t *card4 = lv_obj_get_child(mask4, 0);
        lv_obj_t *ta4 = lv_obj_get_child(card4, 1);   /* 标题=0,textarea=1 */
        lv_obj_t *np4 = find_by_child_cnt(card4, 12); /* 数字页 12 键 */
        lv_obj_t *ft4 = lv_obj_get_child(lv_obj_get_parent(np4), 2);
        /* 预填光标在末尾:点 7 → "abcd7" */
        lv_obj_send_event(lv_obj_get_child(np4, 6), LV_EVENT_CLICKED, NULL);
        /* 模拟点击定位(真机=点输入框由 LVGL PRESSED 摆光标):移到字符 1 */
        lv_textarea_set_cursor_pos(ta4, 1);
        lv_obj_send_event(lv_obj_get_child(np4, 8), LV_EVENT_CLICKED, NULL);
        DG_CHECK(lv_textarea_get_cursor_pos(ta4) == 2);   /* a9bcd7,光标在 9 后 */
        /* ◀ 移一格:本地 pos 已过期(2),下次键入从 textarea 读回 1 → 中插 */
        lv_obj_send_event(lv_obj_get_child(ft4, 0), LV_EVENT_CLICKED, NULL);
        DG_CHECK(lv_textarea_get_cursor_pos(ta4) == 1);
        lv_obj_send_event(lv_obj_get_child(np4, 5), LV_EVENT_CLICKED, NULL);
        DG_CHECK(lv_textarea_get_cursor_pos(ta4) == 2);   /* a69bcd7 */
        /* ▶ 移一格再 ⌫:删光标前一个字符(9) → a6bcd7 */
        lv_obj_send_event(lv_obj_get_child(ft4, 2), LV_EVENT_CLICKED, NULL);
        lv_obj_send_event(lv_obj_get_child(np4, 9), LV_EVENT_CLICKED, NULL);
        lv_obj_send_event(lv_obj_get_child(np4, 11), LV_EVENT_CLICKED, NULL);
        DG_CHECK(s_confirmed == 1);
        DG_CHECK(strcmp(s_conf_text, "a6bcd7") == 0);
        DG_CHECK(!dg_popup_active());
        printf("[W] dg_popup input: 光标预填尾插/点击定位/◀▶中插 OK\n");
    }

    /* ---- UTF-8 整字删除:中文预填 ⌫ 删整个字符(旧实现按字节删出乱码);
     * 再在中文后中插 ASCII(字符索引→字节偏移必须落在字符边界) ---- */
    {
        const dg_popup_input_cfg_t cn = {
            .title = _("请输入密码"),
            .max_len = 63,
            .initial = "中文",
            .on_confirm = on_confirm,
        };
        s_confirmed = 0;
        dg_popup_input(&cn);
        lv_obj_t *mask5 = lv_obj_get_child(lv_layer_top(), 0);
        lv_obj_t *card5 = lv_obj_get_child(mask5, 0);
        lv_obj_t *np5 = find_by_child_cnt(card5, 12);
        lv_obj_send_event(lv_obj_get_child(np5, 9), LV_EVENT_CLICKED, NULL);
        lv_obj_send_event(lv_obj_get_child(np5, 11), LV_EVENT_CLICKED, NULL);
        DG_CHECK(s_confirmed == 1);
        DG_CHECK(strcmp(s_conf_text, "中") == 0);
        DG_CHECK(!dg_popup_active());
        /* 第二轮:预填"中文",光标移到字符 1,插 9 → "中9文" */
        s_confirmed = 0;
        dg_popup_input(&cn);
        lv_obj_t *mask6 = lv_obj_get_child(lv_layer_top(), 0);
        lv_obj_t *card6 = lv_obj_get_child(mask6, 0);
        lv_obj_t *ta6 = lv_obj_get_child(card6, 1);
        lv_obj_t *np6 = find_by_child_cnt(card6, 12);
        lv_textarea_set_cursor_pos(ta6, 1);
        lv_obj_send_event(lv_obj_get_child(np6, 8), LV_EVENT_CLICKED, NULL);
        lv_obj_send_event(lv_obj_get_child(np6, 11), LV_EVENT_CLICKED, NULL);
        DG_CHECK(s_confirmed == 1);
        DG_CHECK(strcmp(s_conf_text, "中9文") == 0);
        DG_CHECK(!dg_popup_active());
        printf("[W] dg_popup input: UTF-8 整字删除/字符边界中插 OK\n");
    }

    /* ---- 选择弹窗:选项回调携下标 ---- */
    static const char *const opts[] = { "zh-CN", "en-US" };
    dg_popup_choice(_("语言"), opts, 2, on_pick, NULL, NULL);
    lv_obj_t *mask2 = lv_obj_get_child(lv_layer_top(), 0);
    lv_obj_t *card2 = lv_obj_get_child(mask2, 0);
    DG_CHECK(lv_obj_get_child_cnt(card2) >= 3);  /* 标题 + 2 选项 */
    lv_obj_send_event(lv_obj_get_child(card2, 2), LV_EVENT_CLICKED, NULL);
    DG_CHECK(s_picked == 1);
    printf("[W] dg_popup choice: pick idx OK\n");

    /* ---- 凭据行按钮文案决策(valid_ui 纯函数) ----
     * 锁死 2026-10-11 用户反馈的口径:按钮说的是"点下去做什么",未录入
     * 就该是「录入」,已录入才是「修改」(此前人脸恒「修改」、指纹恒
     * 「管理」,与行内值「无」自相矛盾)。比对同一 `_()` 取值,故不依赖
     * i18n 是否已载表——锁的是分支决策,不是译文 */
    DG_CHECK(strcmp(dg_ui_face_btn_text(false), _("录入")) == 0);
    DG_CHECK(strcmp(dg_ui_face_btn_text(true),  _("修改")) == 0);
    DG_CHECK(strcmp(dg_ui_finger_btn_text(0),   _("录入")) == 0);
    DG_CHECK(strcmp(dg_ui_finger_btn_text(1),   _("修改")) == 0);
    DG_CHECK(strcmp(dg_ui_finger_btn_text(3),   _("修改")) == 0);
    DG_CHECK(strcmp(dg_ui_ic_btn_text(false),   _("录入")) == 0);
    DG_CHECK(strcmp(dg_ui_ic_btn_text(true),    _("修改")) == 0);
    printf("[W] valid_ui 按钮文案:未录=录入 / 已录=修改 OK\n");

    /* ---- 多选弹窗:点一下切换勾选,确定拿到的 mask 正确;未启用项点了不变 ---- */
    {
        const char *const items[] = { _("人脸"), _("指纹"), _("密码") };
        static const bool en[] = { true, true, false };
        static const bool ck[] = { true, false, false };
        s_multi_confirms = 0;
        s_multi_mask = 0xFFFFFFFFu;
        const dg_popup_multi_cfg_t mc = {
            .title = _("验证方式"), .items = items, .enabled = en,
            .checked = ck, .cnt = 3, .on_confirm = on_multi_confirm,
        };
        dg_popup_multi(&mc);
        DG_CHECK(dg_popup_active());
        lv_obj_t *mask = lv_obj_get_child(lv_layer_top(), 0);
        lv_obj_t *card = lv_obj_get_child(mask, 0);
        DG_CHECK(lv_obj_get_child_cnt(card) == 5);   /* 标题 + 3 行 + 按钮行 */
        lv_obj_t *r0 = lv_obj_get_child(card, 1);
        lv_obj_t *r1 = lv_obj_get_child(card, 2);
        lv_obj_t *r2 = lv_obj_get_child(card, 3);
        lv_obj_send_event(r0, LV_EVENT_CLICKED, NULL);   /* 人脸:勾 → 取消 */
        lv_obj_send_event(r2, LV_EVENT_CLICKED, NULL);   /* 密码:禁用,不变 */
        lv_obj_send_event(r1, LV_EVENT_CLICKED, NULL);   /* 指纹:未勾 → 勾上 */
        lv_obj_t *ops = lv_obj_get_child(card, 4);
        lv_obj_send_event(lv_obj_get_child(ops, 0), LV_EVENT_CLICKED, NULL);
        DG_CHECK(s_multi_confirms == 1);
        DG_CHECK(s_multi_mask == 2u);                    /* 只剩第 1 位(指纹) */
        DG_CHECK(!dg_popup_active());
        printf("[W] dg_popup multi: toggle/mask/未启用项 OK\n");
    }

    /* ---- 刷新泵:渲染流程真跑过(flush 有次数) ---- */
    pump(100);
    DG_CHECK(s_flush_cnt > 0);
    printf("[W] display pump: %d flushes\n", s_flush_cnt);

    DG_TEST_EXIT();
}
