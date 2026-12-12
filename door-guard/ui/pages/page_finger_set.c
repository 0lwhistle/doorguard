/*
 * page_finger_set.c — 指纹管理页(2026-10-03 用户反馈重做录入 UI)
 *
 * 编辑页「指纹」行进入。三个槽位(指纹一/二/三)= 该用户已录指纹的
 * 位置序(第 N 枚;模组 PageID 全局分配,槽位只是本用户内的呈现序)。
 * 已录槽位给「删除」;空槽位都给「录入」——模组侧只能追加,从任意空槽
 * 发起的新指纹一律落在最靠前的空槽(呈现序),录入不必按槽位顺序
 * (2026-10-04 用户口径:三枚各自独立,不要求先录一才能录二三)。
 *
 * 录入引导窗为本页专用浮层(非 dg_popup):指纹图标 + 大字提示 +
 * 「等按压」阶段 5s 无按压自动退出(超时发 CANCEL,provider 在检查点
 * 回滚未落库模板),过程文案映射 EV_ENROLL_PROGRESS 的 step;LIFT/PROCESS
 * 两个「不等输入」阶段停表(处理尾巴慢 ≠ 没按压,计时不停会在真终态前
 * 误弹「已退出录入」= 成功却先见失败窗,2026-10-04)——LIFT 的兜底在
 * provider 侧(成像确认真释放 + fp_lift_timeout_ms 超时回执,2026-10-15);
 * 终态 EV_ENROLL_RESULT 关窗。页面销毁(返回/被盖)一律撤消进行中的录入流,
 * 防流程悬挂。
 *
 * 浮层在显示期间经 bridge_busy(true/false) 申请/释放「前台耗时操作保持」:
 * 用户按传感器的那几十秒没在摸屏,不保持就会被菜单超时当成「无人操作」
 * 踢回主页(2026-10-12 用户反馈的真因)。
 *
 * 分层:纯视图 + 页内小状态机;动作经 bridge,数据经 enroll_service 快照。
 *
 * 2026-12-12 第三批重排:副标题 + 一张三行卡片(dg_row,值 + 动作文字 +
 * 箭头),录入引导窗改白卡片(112 图标块 + 40 档阶段提示 + 26 小字 + 取消),
 * 去掉原先用 5 个 arc 拼的指纹图标。状态机、5s 计时、bridge_busy 不变。
 */
#include "page_finger_set.h"
#include "bridge/bridge.h"
#include "dg_log.h"
#include "enroll_service.h"
#include "err.h"
#include "events.h"
/* 相对路径而非裸名:dg_ui 未链接 fp 目标,include path 无 fingerprint 目录
 * (裸名只有 main 可执行目标用;这里只要 ready 声明,不值得为此动依赖图) */
#include "services/verify/fingerprint/fp_provider.h"
#include "i18n.h"
#include "navigator/navigator.h"
#include "theme.h"
#include "valid_ui.h"
#include "widgets/dg_btn.h"
#include "widgets/dg_popup.h"
#include "widgets/dg_row.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define SLOT_N        DG_FINGER_PAGES_MAX
#define PRESS_TIMEOUT 5000                /* 每阶段无按压 5s 退出(用户口径) */

static char s_uid[DG_UID_LEN];

static lv_obj_t *s_row[SLOT_N];           /* 槽位行(整行可点:录入/删除) */
static int32_t   s_pages[SLOT_N];         /* 已录槽位的 PageID(删除用) */
static uint32_t  s_cnt;                   /* 已录枚数 */

/* 录入引导窗(页内浮层) */
static lv_obj_t *s_overlay;               /* 全页衬底:显示 = 录入进行中 */
static lv_obj_t *s_ov_title;              /* 大字阶段提示 */
static lv_obj_t *s_ov_hint;               /* 小字:超时说明/重按原因 */
static lv_timer_t *s_press_tmr;
static bool      s_enrolling;
static uint32_t  s_seq;                   /* 本次录入请求 seq(回执配对) */

static void refresh_slots(void);
static void enroll_finish(void);

/* 槽位行(标题静态,值/按钮随库刷新) */
static const char *slot_title(int i)
{
    switch (i) {
    case 0: return _("指纹一");
    case 1: return _("指纹二");
    default: return _("指纹三");
    }
}

/* ---- 引导窗 ---- */

/* 图标块:112×112 浅蓝底、圆角 28,内放 56 档指纹图标(去掉旧版 5 个 arc) */
static lv_obj_t *icon_block_create(lv_obj_t *parent)
{
    lv_obj_t *box = lv_obj_create(parent);
    lv_obj_remove_style_all(box);
    lv_obj_clear_flag(box, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_clear_flag(box, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(box, 112, 112);
    lv_obj_set_style_bg_color(box, DG_COL_ICON_BG(), 0);
    lv_obj_set_style_bg_opa(box, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(box, 28, 0);
    lv_obj_set_flex_flow(box, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(box, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);

    lv_obj_t *ico = lv_label_create(box);
    lv_obj_clear_flag(ico, LV_OBJ_FLAG_CLICKABLE);
    lv_label_set_text(ico, DG_ICON_FINGERPRINT);
    lv_obj_set_style_text_font(ico, DG_FONT_ICON_LG, 0);
    lv_obj_set_style_text_color(ico, DG_COLOR_PRIM(), 0);
    return box;
}

static void press_timer_cb(lv_timer_t *t)
{
    (void)t;
    s_press_tmr = NULL;
    if (!s_enrolling)
        return;
    /* 5s 无按压退出:撤消流程(未 Store 模板由 provider 检查点回滚) */
    bridge_enroll_request(s_uid, DG_ENROLL_FINGER_CANCEL);
    enroll_finish();
    /* 未按下的中性提示走醒目样式短提示(编辑页既有惯例),非「验证失败」语义 */
    dg_popup_fail(_("未检测到指纹，已退出录入"), 1800, NULL, NULL);
}

static void press_timer_arm(void)
{
    if (s_press_tmr)
        lv_timer_delete(s_press_tmr);
    s_press_tmr = lv_timer_create(press_timer_cb, PRESS_TIMEOUT, NULL);
    lv_timer_set_repeat_count(s_press_tmr, 1);
}

static void press_timer_stop(void)
{
    if (s_press_tmr) {
        lv_timer_delete(s_press_tmr);
        s_press_tmr = NULL;
    }
}

/* 阶段提示(step → 文案)。「等按压」阶段重开 5s 计时(新阶段重新计按压);
 * LIFT/PROCESS 是「不等输入」阶段(provider 在处理/等释放),停表——
 * 计时器只在真的该等按压时才计,否则处理尾巴一慢就先弹退出误报 */
static void overlay_stage(int32_t step)
{
    const char *title = _("请按指纹");
    const char *hint = _("5秒内无按压将自动退出");

    switch (step) {
    case DG_ENROLL_FP_STEP_PRESS1:
        break;
    case DG_ENROLL_FP_STEP_PRESS2:
        title = _("请再按一次指纹");
        break;
    case DG_ENROLL_FP_STEP_RETRY2:
        title = _("请再按一次指纹");
        hint = _("两次按压指纹不一致，请用同一手指");
        break;
    case DG_ENROLL_FP_STEP_QUALITY:
        title = _("请再按一次指纹");
        hint = _("未读到指纹，请调整手指贴合传感器");
        break;
    case DG_ENROLL_FP_STEP_LIFT:
        title = _("请抬起手指");
        hint = _("松开手指后再进行第二次按压");
        press_timer_stop();
        lv_label_set_text(s_ov_title, title);
        lv_label_set_text(s_ov_hint, hint);
        return;
    case DG_ENROLL_FP_STEP_PROCESS:
        title = _("正在录入，请稍候");
        hint = "";
        press_timer_stop();
        lv_label_set_text(s_ov_title, title);
        lv_label_set_text(s_ov_hint, hint);
        return;
    default:
        break;
    }
    lv_label_set_text(s_ov_title, title);
    lv_label_set_text(s_ov_hint, hint);
    press_timer_arm();
}

static void enroll_begin(void)
{
    if (s_enrolling)
        return;
    /* 模组不在位(串口没接/握手未过/掉线降级)入口即拒:否则引导窗弹
     * 「请按压」后永远等不到任何回执。文案对齐主页/验证侧(reason=9) */
    if (!fp_provider_ready()) {
        dg_popup_fail(_("指纹模块未就绪"), 1500, NULL, NULL);
        return;
    }
    s_seq = bridge_enroll_request(s_uid, DG_ENROLL_FINGER);
    s_enrolling = true;
    /* 录入期间暂停无操作倒计时:用户正按着传感器,没在摸屏,菜单超时
     * 若照数会在第二枚录到一半把人踢回主页(2026-10-12 板上取证) */
    bridge_busy(true);
    overlay_stage(DG_ENROLL_FP_STEP_PRESS1);   /* 文案先上屏,进度随后对齐 */
    lv_obj_clear_flag(s_overlay, LV_OBJ_FLAG_HIDDEN);
}

/* 终态/超时/取消共用的收尾:停表 + 收窗 + 放开倒计时保持 + 刷槽位 */
static void enroll_finish(void)
{
    press_timer_stop();
    s_enrolling = false;
    bridge_busy(false);
    lv_obj_add_flag(s_overlay, LV_OBJ_FLAG_HIDDEN);
    refresh_slots();
}

static void on_overlay_cancel(lv_event_t *e)
{
    (void)e;
    if (!s_enrolling)
        return;
    bridge_enroll_request(s_uid, DG_ENROLL_FINGER_CANCEL);
    enroll_finish();
}

/* ---- 槽位 ---- */

static void refresh_slots(void)
{
    if (enroll_service_finger_pages(s_uid, s_pages, SLOT_N, &s_cnt) != DG_OK)
        s_cnt = 0;

    for (int i = 0; i < SLOT_N; i++) {
        if (!s_row[i])
            continue;
        if ((uint32_t)i < s_cnt) {
            dg_row_set_value(s_row[i], _("已录入"));
            dg_row_set_action(s_row[i], _("删除"), true);
        } else {
            /* 空槽都可录:不强制顺序;新指纹落在最靠前空槽(呈现序,模组
             * 只能追加),录入完成后本页刷新即见真位次(2026-10-04) */
            dg_row_set_value(s_row[i], _("未录入"));
            dg_row_set_action(s_row[i], _("录入"), false);
        }
    }
}

static void apply_del(void *ud, int idx)
{
    (void)idx;                            /* 单选项红色确认弹窗:仅「删除」 */
    int slot = (int)(intptr_t)ud;
    if (slot < 0 || slot >= SLOT_N || (uint32_t)slot >= s_cnt)
        return;
    bridge_enroll_request_arg(s_uid, DG_ENROLL_FINGER_DEL, s_pages[slot]);
}

static void on_slot_btn(lv_event_t *e)
{
    lv_obj_t *row = lv_event_get_target(e);
    int slot = -1;
    for (int i = 0; i < SLOT_N; i++)
        if (s_row[i] == row)
            slot = i;
    if (slot < 0 || s_enrolling)
        return;

    if ((uint32_t)slot < s_cnt) {
        /* 单选项红色确认弹窗(破坏性;模式同编辑页删用户) */
        const char *const del_opts[] = { _("删除") };
        dg_popup_choice_ex(_("确认删除该指纹"), del_opts, 1, 1u << 0,
                           apply_del, NULL, (void *)(intptr_t)slot);
        return;
    }
    enroll_begin();                       /* 任意空槽:追加录入(落最前空槽) */
}

/* ---- 事件(LVGL 线程;bridge 入队 → navigator 派发到当前页) ---- */

void page_finger_set_evt(const ui_evt_t *evt)
{
    if (evt->kind == UI_EVT_ENROLL_PROGRESS) {
        const ev_enroll_progress_t *p = &evt->progress;
        if (!s_enrolling || p->kind != DG_ENROLL_FINGER ||
            strcmp(p->user_id, s_uid) != 0 || p->seq != s_seq)
            return;
        overlay_stage(p->step);
        return;
    }
    if (evt->kind != UI_EVT_ENROLL_RESULT)
        return;
    const ev_enroll_result_t *r = &evt->enroll;
    if (r->kind != DG_ENROLL_FINGER && r->kind != DG_ENROLL_FINGER_DEL)
        return;
    if (strcmp(r->user_id, s_uid) != 0)
        return;

    if (r->kind == DG_ENROLL_FINGER_DEL) {
        dg_popup_success(_("已删除"), 800, NULL, NULL);
        refresh_slots();
        return;
    }

    if (!s_enrolling) {
        /* 无在途录入:只认「同 seq 的迟到成功」——录入确实落了库必须告知
         * 并刷新槽位;迟到失败(旧 seq 残回执/取消后报错)一律不弹,否则
         * 就是「明明成功却先见失败窗」的另一半来源(2026-10-04) */
        if (r->seq == s_seq && r->err == DG_OK) {
            dg_popup_success(_("指纹已录入"), 1200, NULL, NULL);
            refresh_slots();
        }
        return;
    }
    if (r->seq != s_seq)
        return;

    enroll_finish();
    if (r->err == DG_OK)
        dg_popup_success(_("指纹已录入"), 1200, NULL, NULL);
    else if (r->err == DG_ERR_DUP_FINGER)
        dg_popup_fail(_("该指纹已录入过，请更换手指"), 2000, NULL, NULL);
    else if (r->err == DG_ERR_TIMEOUT)
        /* 抬手超时(provider 收口,2026-10-15):与页内 5s 无按压退出的中性
         * 提示同口径,不按「验证失败」语义弹 */
        dg_popup_fail(_("未检测到手指抬起，已退出录入"), 2000, NULL, NULL);
    else
        dg_popup_fail(dg_ui_enroll_err_text(r->err), 2000, NULL, NULL);
}

/* ---- 页面装配 ---- */

/* 一张三行卡片:卡片 y=132 高 288,行中心 180/276/372;整行可点 */
static void slot_card_create(lv_obj_t *parent)
{
    lv_obj_t *card = dg_row_card_create(parent, 132, 288);
    for (int i = 0; i < SLOT_N; i++) {
        const dg_row_cfg_t cfg = {
            .icon = DG_ICON_FINGERPRINT,
            .label = slot_title(i),
            .danger = false,
            .no_chevron = false,
        };
        lv_obj_t *row = dg_row_create(card, &cfg, i * DG_ROW_H);
        dg_row_add_cb(row, on_slot_btn, NULL);
        s_row[i] = row;
    }
    dg_row_set_last(s_row[SLOT_N - 1]);
}

static void on_back(lv_event_t *e)
{
    (void)e;
    if (s_enrolling) {
        bridge_enroll_request(s_uid, DG_ENROLL_FINGER_CANCEL);
        enroll_finish();
    }
    navigator_back();
}

void page_finger_set_open(const char *uid)
{
    snprintf(s_uid, sizeof(s_uid), "%s", uid ? uid : "");
}

void page_finger_set_create(lv_obj_t *parent)
{
    DG_LOGI("[FINGER_SET]", "page create");
    lv_obj_set_style_bg_color(parent, DG_COL_BG(), 0);
    lv_obj_set_style_bg_opa(parent, LV_OPA_COVER, 0);

    lv_obj_t *title = lv_label_create(parent);
    lv_label_set_text(title, _("指纹管理"));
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

    lv_obj_t *tip = lv_label_create(parent);
    lv_label_set_text(tip, _("每人最多可录 3 枚指纹"));
    lv_obj_set_style_text_font(tip, DG_FONT_SUB, 0);
    lv_obj_set_style_text_color(tip, DG_COL_TEXT_SUB(), 0);
    lv_obj_set_style_text_align(tip, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_width(tip, DG_SCREEN_W - 2 * DG_PAD);
    lv_label_set_long_mode(tip, LV_LABEL_LONG_WRAP);
    lv_obj_align(tip, LV_ALIGN_TOP_MID, 0, 80);

    slot_card_create(parent);
    refresh_slots();

    /* 录入引导窗:全页遮罩(40% 黑)+ 560 宽白卡
     * (图标块 / 阶段提示 / 小字 / 取消),内容纵向排,初始隐藏 */
    s_overlay = lv_obj_create(parent);
    lv_obj_remove_style_all(s_overlay);
    lv_obj_set_size(s_overlay, DG_SCREEN_W, DG_SCREEN_H);
    lv_obj_set_style_bg_color(s_overlay, DG_COL_SCRIM(), 0);
    lv_obj_set_style_bg_opa(s_overlay, DG_OPA_SCRIM, 0);
    lv_obj_add_flag(s_overlay, LV_OBJ_FLAG_HIDDEN);

    lv_obj_t *card = lv_obj_create(s_overlay);
    lv_obj_remove_style_all(card);
    lv_obj_clear_flag(card, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_clear_flag(card, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(card, 560, 640);
    lv_obj_align(card, LV_ALIGN_CENTER, 0, 0);
    lv_obj_set_style_bg_color(card, DG_COL_BG(), 0);
    lv_obj_set_style_bg_opa(card, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(card, DG_RADIUS_CARD, 0);
    lv_obj_set_style_border_width(card, 1, 0);
    lv_obj_set_style_border_color(card, DG_COL_BORDER(), 0);
    lv_obj_set_style_pad_top(card, 64, 0);
    lv_obj_set_style_pad_bottom(card, 40, 0);
    lv_obj_set_style_pad_row(card, 24, 0);
    lv_obj_set_flex_flow(card, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(card, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);

    icon_block_create(card);

    s_ov_title = lv_label_create(card);
    lv_obj_set_style_text_font(s_ov_title, DG_FONT_TITLE, 0);
    lv_obj_set_style_text_color(s_ov_title, DG_COL_TEXT(), 0);
    lv_obj_set_style_text_align(s_ov_title, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_width(s_ov_title, 480);
    lv_label_set_long_mode(s_ov_title, LV_LABEL_LONG_WRAP);

    s_ov_hint = lv_label_create(card);
    lv_obj_set_style_text_font(s_ov_hint, DG_FONT_SUB, 0);
    lv_obj_set_style_text_color(s_ov_hint, DG_COL_TEXT_SUB(), 0);
    lv_obj_set_style_text_align(s_ov_hint, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_width(s_ov_hint, 480);
    lv_label_set_long_mode(s_ov_hint, LV_LABEL_LONG_WRAP);

    /* 弹性占位把取消键推到底部;阶段提示换行时上面的内容仍靠顶排 */
    lv_obj_t *sp = lv_obj_create(card);
    lv_obj_remove_style_all(sp);
    lv_obj_clear_flag(sp, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_clear_flag(sp, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(sp, 1, 1);
    lv_obj_set_flex_grow(sp, 1);

    lv_obj_t *btn_cancel = dg_btn_create_light_lucide(card, DG_ICON_X, _("取消"));
    lv_obj_set_size(btn_cancel, 220, 80);
    lv_obj_set_style_radius(btn_cancel, DG_BTN_RADIUS, 0);
    lv_obj_add_event_cb(btn_cancel, on_overlay_cancel, LV_EVENT_CLICKED, NULL);
}

void page_finger_set_destroy(void)
{
    DG_LOGI("[FINGER_SET]", "page destroy");
    /* 页面销毁即撤消录入流(未落库模板由 provider 回滚),防流程悬挂;
     * 保持态在这里也要放——destroy 是唯一不经过 enroll_finish 的退出路径,
     * 漏放会让倒计时永久停表(上层菜单超时从此不再回主页) */
    if (s_enrolling) {
        bridge_enroll_request(s_uid, DG_ENROLL_FINGER_CANCEL);
        bridge_busy(false);
    }
    press_timer_stop();
    s_enrolling = false;
    s_overlay = NULL;
    s_ov_title = NULL;
    s_ov_hint = NULL;
    for (int i = 0; i < SLOT_N; i++)
        s_row[i] = NULL;
    s_cnt = 0;
}
