/*
 * page_logs.c — 记录查询(spec-ui §3.3):时间段(+可选用户)查 access_logs,
 * 列表分页:时间/ID/姓名/方式/结果
 * 2026-12-12 第三批重排:标题带总数、副标题显示时间段与页码,两行信息行,
 * 每页 11 条(行高 96,列表高 1056)。
 */
#include "dg_log.h"
#include "enroll_service.h"
#include "i18n.h"
#include "navigator/navigator.h"
#include "theme.h"
#include "types.h"
#include "widgets/dg_btn.h"
#include "widgets/dg_list.h"
#include "widgets/dg_popup.h"

#include <stdio.h>
#include <string.h>
#include <time.h>

/* 一页条数按铺满屏算:列表高 1056,行高 96,11 行恰好一屏不滚动(D3) */
#define LOGS_PAGE_SIZE 11

typedef enum {
    RANGE_1H = 0,
    RANGE_TODAY,
    RANGE_3D,
    RANGE_ALL,
} range_sel_t;

static lv_obj_t *s_list = NULL;
static lv_obj_t *s_title = NULL;
static lv_obj_t *s_sub = NULL;           /* 时间段 + 页码/总页数 */
static log_query_t s_q;                  /* 当前查询(含分页) */
static int s_total_pages = 1;
static range_sel_t s_range = RANGE_ALL;  /* 初始不限时间段 */

static const char *method_name(int32_t m)
{
    switch (m) {
    case DG_METHOD_FACE_1N: return _("人脸");
    case DG_METHOD_FACE_11: return _("1:1人脸");
    case DG_METHOD_FINGER:  return _("指纹");
    case DG_METHOD_PWD:     return _("密码");
    default:                return _("IC卡");
    }
}

static const char *result_name(int32_t r, int32_t reason)
{
    if (r == DG_RESULT_PASS)
        return _("通过");
    if (reason == DG_REASON_BLACKLIST)
        return _("黑名单");
    if (reason == DG_REASON_STRANGER)
        return _("陌生人");
    return _("拒绝");
}

static const char *range_name(range_sel_t r)
{
    switch (r) {
    case RANGE_1H:    return _("最近1小时");
    case RANGE_TODAY: return _("今天");
    case RANGE_3D:    return _("最近3天");
    default:          return _("全部");
    }
}

static void refresh_sub(void)
{
    if (!s_sub)
        return;
    int page = (int)s_q.page;
    if (page < 1)
        page = 1;
    if (page > s_total_pages)
        page = s_total_pages;
    char t[64];
    snprintf(t, sizeof(t), "%s %d/%d", range_name(s_range), page,
             s_total_pages);
    lv_label_set_text(s_sub, t);
}

static void set_title(uint32_t total)
{
    if (!s_title)
        return;
    char t[48];
    snprintf(t, sizeof(t), "%s (%u)", _("记录查询"), (unsigned)total);
    lv_label_set_text(s_title, t);
}

/* 列表内居中提示(无记录时) */
static void add_empty_hint(void)
{
    lv_obj_t *lbl = lv_label_create(s_list);
    lv_label_set_text(lbl, _("暂无记录"));
    lv_obj_set_style_text_font(lbl, DG_FONT_SUB, 0);
    lv_obj_set_style_text_color(lbl, DG_COL_TEXT_SUB(), 0);
    lv_obj_add_flag(lbl, LV_OBJ_FLAG_IGNORE_LAYOUT);
    lv_obj_align(lbl, LV_ALIGN_CENTER, 0, 0);
}

static void refresh_logs(void)
{
    if (!s_list)
        return;
    dg_list_clear(s_list);

    access_log_t rows[LOGS_PAGE_SIZE];
    log_page_t page = { .logs = rows, .max = LOGS_PAGE_SIZE };
    if (enroll_service_log_query(&s_q, &page) != DG_OK) {
        if (s_title)
            lv_label_set_text(s_title, _("记录查询"));
        s_total_pages = 1;
        add_empty_hint();
        refresh_sub();
        return;
    }
    s_total_pages = (int)((page.total + (uint32_t)LOGS_PAGE_SIZE - 1) / (uint32_t)LOGS_PAGE_SIZE);
    if (s_total_pages < 1)
        s_total_pages = 1;

    for (uint32_t i = 0; i < page.count; i++) {
        char tsbuf[20];
        time_t ts = (time_t)rows[i].ts;
        struct tm tmv;
        localtime_r(&ts, &tmv);
        strftime(tsbuf, sizeof(tsbuf), "%m-%d %H:%M:%S", &tmv);

        char sub[128];
        if (rows[i].has_user)
            snprintf(sub, sizeof(sub), "ID %s %s", rows[i].user_id,
                     rows[i].user_name);
        else
            snprintf(sub, sizeof(sub), "%s", _("陌生人"));

        const dg_list_row2_t r = {
            .main = tsbuf,
            .tag = result_name(rows[i].result, rows[i].reason),
            .tag_style = (rows[i].result == DG_RESULT_PASS) ? DG_CHIP_OK
                                                            : DG_CHIP_ERR,
            .sub = sub,
            .meta = method_name(rows[i].method),
        };
        dg_list_add_row2(s_list, &r);
    }

    if (page.count == 0)
        add_empty_hint();

    set_title(page.total);
    refresh_sub();
}

/* ---- 预置时间段(spec 要求按时间段查询;操作员选粒度) ---- */

static void range_pick(void *ud, int idx)
{
    (void)ud;
    time_t now = time(NULL);
    s_q.ts_from = 0;
    s_q.ts_to = 0;
    switch (idx) {
    case RANGE_1H:    s_q.ts_from = (int64_t)now - 3600; break;
    case RANGE_TODAY: {
        struct tm tmv;
        localtime_r(&now, &tmv);
        tmv.tm_hour = 0; tmv.tm_min = 0; tmv.tm_sec = 0;
        s_q.ts_from = (int64_t)mktime(&tmv);
        break;
    }
    case RANGE_3D:    s_q.ts_from = (int64_t)now - 3 * 86400; break;
    default:          break;                   /* 全部 */
    }
    s_range = (range_sel_t)idx;
    s_q.page = 1;
    refresh_logs();
}

static void on_range(lv_event_t *e)
{
    (void)e;
    const char *const items[] = { _("最近1小时"), _("今天"), _("最近3天"), _("全部") };
    dg_popup_choice(_("时间"), items, 4, range_pick, NULL, NULL);
}

static void on_prev(lv_event_t *e)
{
    (void)e;
    if (s_q.page > 1) {
        s_q.page--;
        refresh_logs();
    }
}

static void on_next(lv_event_t *e)
{
    (void)e;
    if ((int)s_q.page < s_total_pages) {
        s_q.page++;
        refresh_logs();
    }
}

static void on_back(lv_event_t *e)
{
    (void)e;
    navigator_back();
}

void page_logs_create(lv_obj_t *parent)
{
    DG_LOGI("[LOGS]", "page create");
    memset(&s_q, 0, sizeof(s_q));
    s_q.page = 1;
    s_q.page_size = LOGS_PAGE_SIZE;
    s_q.descending = true;                  /* 默认倒序(最新在上) */
    s_range = RANGE_ALL;

    lv_obj_set_style_bg_color(parent, DG_COL_BG(), 0);
    lv_obj_set_style_bg_opa(parent, LV_OPA_COVER, 0);

    /* 标题:40 号、宽上限 380、单行打点(返回键占到 x=166) */
    s_title = lv_label_create(parent);
    lv_label_set_text(s_title, _("记录查询"));
    lv_obj_set_style_text_font(s_title, DG_FONT_TITLE, 0);
    lv_obj_set_style_text_color(s_title, DG_COL_TEXT(), 0);
    lv_obj_set_style_text_align(s_title, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_width(s_title, 380);
    lv_obj_set_height(s_title, 44);
    lv_label_set_long_mode(s_title, LV_LABEL_LONG_DOT);
    lv_obj_align(s_title, LV_ALIGN_TOP_MID, 0, 24);

    /* 副标题:时间段 + 页码/总页数 */
    s_sub = lv_label_create(parent);
    lv_label_set_text(s_sub, "");
    lv_obj_set_style_text_font(s_sub, DG_FONT_SUB, 0);
    lv_obj_set_style_text_color(s_sub, DG_COL_TEXT_SUB(), 0);
    lv_obj_set_style_text_align(s_sub, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_width(s_sub, DG_SCREEN_W - 2 * DG_PAD);
    lv_obj_set_height(s_sub, lv_font_get_line_height(DG_FONT_SUB));
    lv_obj_align(s_sub, LV_ALIGN_TOP_MID, 0, 80);

    /* 列表:y=122、高 1058(= 11×96 + 上下各 1px 描边),11 行恰好一屏不滚动;
     * 写成 1056 会让内容区少 2px,末行被裁且右侧冒出常显滚动条 */
    s_list = dg_list_create(parent);
    lv_obj_set_size(s_list, DG_SCREEN_W - 2 * DG_PAD, 1058);
    lv_obj_align(s_list, LV_ALIGN_TOP_MID, 0, 122);

    /* 底部动作:时间 (101,1232)、上一页 (463,1232)、下一页 (629,1232) */
    lv_obj_t *range = dg_btn_create_light_lucide(parent, DG_ICON_CLOCK, _("时间"));
    lv_obj_set_size(range, 170, 64);
    lv_obj_align(range, LV_ALIGN_TOP_LEFT, DG_PAD, 1200);
    lv_obj_add_event_cb(range, on_range, LV_EVENT_CLICKED, NULL);

    lv_obj_t *prev = dg_btn_create_light_lucide(parent, DG_ICON_CHEVRON_LEFT,
                                                _("上一页"));
    lv_obj_set_size(prev, 150, 64);
    lv_obj_align(prev, LV_ALIGN_TOP_LEFT, 388, 1200);
    lv_obj_add_event_cb(prev, on_prev, LV_EVENT_CLICKED, NULL);

    lv_obj_t *next = dg_btn_create_light_lucide(parent, DG_ICON_CHEVRON_RIGHT,
                                                _("下一页"));
    lv_obj_set_size(next, 150, 64);
    lv_obj_align(next, LV_ALIGN_TOP_LEFT, 554, 1200);
    lv_obj_add_event_cb(next, on_next, LV_EVENT_CLICKED, NULL);

    /* 返回键与其他页面统一:固定左上角(spec-ui 通用导航) */
    lv_obj_t *back = dg_btn_create_light_lucide(parent, DG_ICON_ARROW_LEFT,
                                                _("返回"));
    lv_obj_set_size(back, 150, 64);
    lv_obj_align(back, LV_ALIGN_TOP_LEFT, DG_PAD, 16);
    lv_obj_add_event_cb(back, on_back, LV_EVENT_CLICKED, NULL);

    refresh_logs();
}

void page_logs_destroy(void)
{
    s_list = NULL;
    s_title = NULL;
    s_sub = NULL;
    DG_LOGI("[LOGS]", "page destroy");
}
