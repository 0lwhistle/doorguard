/*
 * page_face_set.c — 人脸识别设置页(2026-09-27 用户需求:阈值上屏可调)
 *
 * 三个阈值滑条(检测/识别/活体),显示值 = 配置值 ×100(0.42 显示 42)。
 * 拖动实时刷新数值,松手 cfg_set_dbl 落盘(500ms 防抖原子写盘)——
 * 视觉 worker 每拍都读 cfg 快照,松手即生效,无需重启。
 * 范围沿用 cfg META 的钳制区间(检测 30~95,识别 30~100,活体 0~100),
 * 越界由 cfg_set 兜底回退,UI 不必重复判。
 *
 * 2026-12-12 第三批重排:三张 dg_slider 卡片(行 + 说明 + 滑条),y=96
 * 起间隔 24;卡片高度由说明行数决定(中文 201 / 英文两行 234),提示
 * 跟在最后一张卡下方 24px。拖动/落盘口径由控件回调承担,本页只管落盘。
 *
 * 分层:纯视图 + 页内小表驱动;无异步事件,不需要 presenter on_evt。
 */
#include "page_face_set.h"
#include "cfg.h"
#include "dg_log.h"
#include "err.h"
#include "i18n.h"
#include "navigator/navigator.h"
#include "theme.h"
#include "widgets/dg_btn.h"
#include "widgets/dg_popup.h"
#include "widgets/dg_slider.h"

#include <stdint.h>

/* 每张卡一个滑条:图标/范围/当前值读取。中文文案必须以翻译宏包裹的
 * 字符串字面量出现(i18n 键提取与裸中文检查都只认这个形式),静态表
 * 只放非中文元数据,取词走 row_text()。 */
typedef struct {
    const char *cfg_key;               /* cfg META 键名 */
    const char *icon;                  /* DG_ICON_* */
    int min, max;                      /* 滑条范围(=阈值×100) */
    double (*get)(const dg_cfg_t *c);  /* 当前值读取(cfg 字段映射) */
} face_row_t;

static double get_det(const dg_cfg_t *c) { return c->face_det_threshold; }
static double get_match(const dg_cfg_t *c) { return c->face_match_threshold; }
static double get_antispoof(const dg_cfg_t *c) { return c->antispoof_threshold; }

static const face_row_t ROWS[] = {
    { "det_threshold",       DG_ICON_SCAN_FACE,  30,  95, get_det },
    { "face_match_threshold", DG_ICON_USER_CHECK, 30, 100, get_match },
    { "antispoof_threshold", DG_ICON_SMILE,       0, 100, get_antispoof },
};
#define ROW_N (int)(sizeof(ROWS) / sizeof(ROWS[0]))

/* 行文案(渲染时查语言表;与 ROWS 下标一一对应) */
static void row_text(int idx, const char **title, const char **hint)
{
    switch (idx) {
    case 0:
        *title = _("人脸检测阈值");
        *hint = _("调高:更难出框,误检少;调低:远处侧脸更易检出");
        break;
    case 1:
        *title = _("人脸识别阈值");
        *hint = _("调高:防误认他人;调低:更易命中,需防认错");
        break;
    default:
        *title = _("活体检测阈值");
        *hint = _("真脸分数低于此值将要求二次验证;调高更严");
        break;
    }
}

static void on_back(lv_event_t *e)
{
    (void)e;
    navigator_back();
}

/* 松手才落盘:拖动过程只刷显示,cfg_set 的防抖落盘留给最终值 */
static void slider_release(void *ud, int v)
{
    const int idx = (int)(intptr_t)ud;
    if (idx < 0 || idx >= ROW_N)
        return;
    if (cfg_set_dbl(ROWS[idx].cfg_key, (double)v / 100.0) != DG_OK)
        dg_popup_fail(_("保存失败"), 1000, NULL, NULL);
}

void page_face_set_create(lv_obj_t *parent)
{
    DG_LOGI("[FACE_SET]", "page create");
    lv_obj_set_style_bg_color(parent, DG_COL_BG(), 0);
    lv_obj_set_style_bg_opa(parent, LV_OPA_COVER, 0);

    lv_obj_t *title = lv_label_create(parent);
    lv_label_set_text(title, _("人脸识别设置"));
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

    /* 三张滑条卡片从 y=96 起间隔 24;高度随说明行数自动变(201/234) */
    lv_coord_t y = 96;
    for (int i = 0; i < ROW_N; i++) {
        const char *txt, *hint;
        row_text(i, &txt, &hint);
        const dg_slider_card_cfg_t cfg = {
            .icon = ROWS[i].icon,
            .label = txt,
            .hint = hint,
            .min = ROWS[i].min,
            .max = ROWS[i].max,
            .value = (int)(ROWS[i].get(cfg_get()) * 100.0 + 0.5),
            .on_change = NULL,
            .on_release = slider_release,
            .ud = (void *)(intptr_t)i,
        };
        lv_obj_t *card = dg_slider_card_create(parent, &cfg, y);
        if (!card)
            break;
        y += lv_obj_get_height(card) + 24;
    }

    lv_obj_t *tip = lv_label_create(parent);
    lv_label_set_text(tip, _("松手即保存并生效"));
    lv_obj_set_style_text_font(tip, DG_FONT_SUB, 0);
    lv_obj_set_style_text_color(tip, DG_COL_TEXT_SUB(), 0);
    lv_obj_set_style_text_align(tip, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_width(tip, DG_SCREEN_W - 2 * DG_PAD);
    lv_label_set_long_mode(tip, LV_LABEL_LONG_WRAP);
    lv_obj_align(tip, LV_ALIGN_TOP_MID, 0, y);
}

void page_face_set_destroy(void)
{
    DG_LOGI("[FACE_SET]", "page destroy");
}
