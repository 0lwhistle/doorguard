/*
 * page_users.c — 用户管理列表(spec-ui §3.3)
 *
 * 2026-12-12 设计稿 v2:6 条/页、行高 96、头像 40、姓名 30 + LONG_DOT、
 * 副标题只显示 ID、角色 tag + 编辑 + 箭头;底部翻页保留,添加移到右上。
 * 本页行是专用行(不复用 dg_list_add_row:logs 也在用 dg_list)。
 */
#include "dg_log.h"
#include "enroll_service.h"
#include "err.h"
#include "i18n.h"
#include "navigator/navigator.h"
#include "theme.h"
#include "presenters/presenter_user_edit.h"
#include "widgets/dg_avatar.h"
#include "widgets/dg_btn.h"
#include "widgets/dg_popup.h"
#include "valid_ui.h"

#include <stdio.h>
#include <string.h>

#define USERS_PAGE_SIZE 6

static lv_obj_t *s_list = NULL;
static lv_obj_t *s_title = NULL;
static uint32_t s_page = 0;                           /* 当前页(0 起) */
static uint32_t s_total = 0;                          /* 用户总数(翻页界判断) */
static char s_row_uids[USERS_PAGE_SIZE][DG_UID_LEN];  /* 行→uid(页容量定长池) */
static enroll_user_row_t s_rows[USERS_PAGE_SIZE];     /* 本页行数据(服务回填) */

static void refresh_list(void);
static void on_row_click(lv_event_t *e);

/* 行内文字/图标不可点击:整行是唯一命中目标 */
static lv_obj_t *plain_child(lv_obj_t *parent)
{
    lv_obj_t *o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_clear_flag(o, LV_OBJ_FLAG_CLICKABLE);
    return o;
}

static lv_obj_t *label_child(lv_obj_t *parent)
{
    lv_obj_t *l = lv_label_create(parent);
    lv_obj_clear_flag(l, LV_OBJ_FLAG_CLICKABLE);
    return l;
}

static void role_tag(lv_obj_t *row, int role)
{
    lv_obj_t *tag = label_child(row);
    lv_label_set_text(tag, ui_role_name(role));
    lv_obj_set_style_text_font(tag, DG_FONT_SUB, 0);
    lv_obj_set_style_pad_hor(tag, 9, 0);
    lv_obj_set_style_pad_ver(tag, 3, 0);
    lv_obj_set_style_radius(tag, 8, 0);
    lv_obj_set_style_bg_opa(tag, LV_OPA_COVER, 0);
    if (role == 2) {
        lv_obj_set_style_bg_color(tag, lv_color_hex(0xFEF3F2), 0);
        lv_obj_set_style_text_color(tag, DG_COL_ERR(), 0);
    } else if (role == 1) {
        lv_obj_set_style_bg_color(tag, DG_COL_BG_LIGHT(), 0);
        lv_obj_set_style_text_color(tag, lv_color_hex(0x1E40AF), 0);
    } else {
        lv_obj_set_style_bg_color(tag, DG_COL_SURFACE(), 0);
        lv_obj_set_style_text_color(tag, DG_COL_TEXT_SUB(), 0);
    }
}

static lv_obj_t *user_row_create(uint32_t i)
{
    lv_obj_t *row = lv_obj_create(s_list);
    lv_obj_remove_style_all(row);
    lv_obj_set_size(row, LV_PCT(100), DG_ROW_H);
    lv_obj_align(row, LV_ALIGN_TOP_MID, 0, (int32_t)i * DG_ROW_H);
    lv_obj_set_style_bg_opa(row, LV_OPA_TRANSP, 0);   /* 卡片白底,行透明 */
    lv_obj_set_style_pad_hor(row, 20, 0);
    lv_obj_set_style_pad_column(row, 16, 0);
    lv_obj_set_style_border_width(row, 1, 0);
    lv_obj_set_style_border_color(row, DG_COL_BORDER(), 0);
    lv_obj_set_style_border_side(row, LV_BORDER_SIDE_BOTTOM, 0);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);

    const lv_image_dsc_t *icon = dg_avatar_get(s_rows[i].user_id, DG_AVATAR_THUMB);
    if (!icon)
        icon = dg_avatar_default(DG_AVATAR_THUMB);
    lv_obj_t *img = lv_image_create(row);
    lv_obj_clear_flag(img, LV_OBJ_FLAG_CLICKABLE);
    lv_image_set_src(img, icon);
    lv_obj_set_size(img, 40, 40);

    lv_obj_t *txt = plain_child(row);
    lv_obj_set_flex_flow(txt, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(txt, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START,
                          LV_FLEX_ALIGN_START);
    lv_obj_set_flex_grow(txt, 1);

    lv_obj_t *name = label_child(txt);
    lv_label_set_text(name, s_rows[i].user_name);
    lv_obj_set_style_text_font(name, DG_FONT_CN, 0);
    lv_obj_set_style_text_color(name, DG_COL_TEXT(), 0);
    lv_obj_set_width(name, 360);
    lv_obj_set_height(name, 36);   /* 固定单行高度,DOTS 才会在宽度溢出时截断 */
    lv_label_set_long_mode(name, LV_LABEL_LONG_DOT);

    lv_obj_t *uid = label_child(txt);
    lv_label_set_text_fmt(uid, "ID %s", s_rows[i].user_id);
    lv_obj_set_style_text_font(uid, DG_FONT_SUB, 0);
    lv_obj_set_style_text_color(uid, DG_COL_TEXT_SUB(), 0);
    lv_obj_set_style_pad_top(uid, 2, 0);

    role_tag(row, s_rows[i].role);

    lv_obj_t *edit = label_child(row);
    lv_label_set_text(edit, _("编辑"));
    lv_obj_set_style_text_font(edit, DG_FONT_SUB, 0);
    lv_obj_set_style_text_color(edit, DG_COL_TEXT_SUB(), 0);

    lv_obj_t *chev = label_child(row);
    lv_label_set_text(chev, DG_ICON_CHEVRON_RIGHT);
    lv_obj_set_style_text_font(chev, DG_FONT_ICON, 0);
    lv_obj_set_style_text_color(chev, DG_COL_CHEV(), 0);

    lv_obj_add_event_cb(row, on_row_click, LV_EVENT_CLICKED, NULL);
    return row;
}

static void refresh_list(void)
{
    if (!s_list)
        return;
    lv_obj_clean(s_list);

    /* 列表数据一次取齐(user_id 字典序本页 + 总数);行数据不再逐个
     * db_user_get——此前 UI 三连调 count/list_ids/get 的读路径已收口
     * 进 enroll 服务(A1,登记见 docs/architecture-v2-proposal §1) */
    uint32_t n = 0;
    if (enroll_service_user_page(s_page * USERS_PAGE_SIZE, s_rows,
                                 USERS_PAGE_SIZE, &n, &s_total) != DG_OK)
        return;
    for (uint32_t i = 0; i < n; i++) {
        /* 整块拷贝(dst/src 同为 char[DG_UID_LEN]) */
        memcpy(s_row_uids[i], s_rows[i].user_id, DG_UID_LEN);
        lv_obj_t *row = user_row_create(i);
        lv_obj_set_user_data(row, s_row_uids[i]);
        if (i + 1 == n)
            lv_obj_set_style_border_width(row, 0, 0);
    }
    if (s_title) {
        char t[40];
        snprintf(t, sizeof(t), "%s (%u)", _("用户管理"), s_total);
        lv_label_set_text(s_title, t);
    }
    DG_LOGI("[USERS]", "list page=%u rows=%u/%u", s_page, n, s_total);
}

static void on_row_click(lv_event_t *e)
{
    /* 注意:lv_event_get_user_data 返回的是“回调注册时的 user_data”(此处为
     * NULL),不是 lv_obj_set_user_data 设置的行数据——旧版用户管理因此拿到
     * “(null)”,点行进的编辑页全部显示“无”、保存必败(2026-09-21 用户反馈)。 */
    page_user_edit_open((const char *)lv_obj_get_user_data(lv_event_get_target(e)));
    navigator_push("user_edit");
}

/* 添加:先输入 ID,进同一编辑模板(ID 不存在 → 编辑页自动进入添加模式) */
static void add_id_done(void *ud, const char *id)
{
    (void)ud;
    page_user_edit_open(id);
    navigator_push("user_edit");
}

static void on_add(lv_event_t *e)
{
    (void)e;
    const dg_popup_input_cfg_t cfg = {
        .title = _("请输入用户ID"),
        .start_alpha = false,
        .max_len = DG_UID_LEN - 1,
        .validate = dg_ui_valid_uid,
        .on_confirm = add_id_done,
    };
    dg_popup_input(&cfg);
}

static void on_back_page(lv_event_t *e)
{
    (void)e;
    navigator_back();
}

/* 翻页(B7-1):USERS_PAGE_SIZE=6 而 DG_USER_MAX=2000,不分页只显示前 6 条 */
static void on_prev_page(lv_event_t *e)
{
    (void)e;
    if (s_page == 0)
        return;
    s_page--;
    refresh_list();
}

static void on_next_page(lv_event_t *e)
{
    (void)e;
    if ((s_page + 1) * USERS_PAGE_SIZE >= s_total)
        return;
    s_page++;
    refresh_list();
}

void page_users_create(lv_obj_t *parent)
{
    DG_LOGI("[USERS]", "page create");
    lv_obj_set_style_bg_color(parent, DG_COL_BG(), 0);
    lv_obj_set_style_bg_opa(parent, LV_OPA_COVER, 0);

    s_title = lv_label_create(parent);
    lv_obj_set_style_text_font(s_title, DG_FONT_TITLE, 0);
    lv_obj_set_style_text_color(s_title, DG_COL_TEXT(), 0);
    lv_obj_align(s_title, LV_ALIGN_TOP_MID, 0, 20);

    /* 左上返回 */
    lv_obj_t *back = dg_btn_create_light_lucide(parent, DG_ICON_ARROW_LEFT, _("返回"));
    lv_obj_set_size(back, 150, 64);
    lv_obj_align(back, LV_ALIGN_TOP_LEFT, DG_PAD, 16);
    lv_obj_add_event_cb(back, on_back_page, LV_EVENT_CLICKED, NULL);

    /* 右上添加(72×72 图标按钮,无文字) */
    lv_obj_t *add = dg_btn_create_lucide(parent, DG_ICON_PLUS, "");
    lv_obj_set_size(add, 72, 72);
    lv_obj_set_style_radius(add, 18, 0);
    lv_obj_align(add, LV_ALIGN_TOP_RIGHT, -DG_PAD, 16);
    lv_obj_add_event_cb(add, on_add, LV_EVENT_CLICKED, NULL);

    /* 列表容器:688×660,96 起步;6×96 落在内 */
    s_list = lv_obj_create(parent);
    lv_obj_remove_style_all(s_list);
    lv_obj_set_size(s_list, DG_SCREEN_W - 2 * DG_PAD, 660);
    lv_obj_align(s_list, LV_ALIGN_TOP_MID, 0, 96);
    lv_obj_set_style_bg_color(s_list, DG_COL_BG(), 0);
    lv_obj_set_style_bg_opa(s_list, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(s_list, 1, 0);
    lv_obj_set_style_border_color(s_list, DG_COL_BORDER(), 0);
    lv_obj_set_style_radius(s_list, 24, 0);
    lv_obj_set_style_pad_all(s_list, 0, 0);

    /* 底部翻页(上一页/下一页,64 高) */
    lv_obj_t *prev = dg_btn_create_light_lucide(parent, DG_ICON_ARROW_LEFT, _("上一页"));
    lv_obj_set_size(prev, 150, 64);
    lv_obj_align(prev, LV_ALIGN_BOTTOM_MID, -85, -DG_PAD);
    lv_obj_add_event_cb(prev, on_prev_page, LV_EVENT_CLICKED, NULL);

    lv_obj_t *next = dg_btn_create_light_lucide(parent, DG_ICON_CHEVRON_RIGHT, _("下一页"));
    lv_obj_set_size(next, 150, 64);
    lv_obj_align(next, LV_ALIGN_BOTTOM_MID, 85, -DG_PAD);
    lv_obj_add_event_cb(next, on_next_page, LV_EVENT_CLICKED, NULL);

    refresh_list();
}

void page_users_destroy(void)
{
    s_list = NULL;
    s_title = NULL;
    s_page = 0;
    s_total = 0;
}