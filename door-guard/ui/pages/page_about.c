/*
 * page_about.c — 关于设备页(设备管理 → 关于设备;2026-10-05 MQTT OTA)
 *
 * 展示:设备名称 / 固件版本 / 构建日期;升级区:最新版本 + 发布日期 +
 * 更新说明 + 状态行(下载进度/暂存就绪/失败原因)。
 * 交互:「检查更新」走 MQTT 查询(未连接置灰);「立即更新」在有新版且
 * 自动更新关时出现;「自动更新」开关落 cfg。
 * 数据流:进页先拉 ota_update_status 快照,后续 EV_NET_OTA_UPDATE /
 * EV_MQTT_STATE 经 UI 事件泵到 on_result 刷新;STAGED 后 S60 装槽重启
 * (应用会退出,页面无需再弹确认)。
 * 2026-12-12 第三批重排:两行式设置行 + 固定坐标(方案 §5.9)。
 */
#include "cfg.h"
#include "events.h"
#include "dg_log.h"
#include "i18n.h"
#include "navigator/navigator.h"
#include "ota/ota_update.h"
#include "theme.h"
#include "widgets/dg_btn.h"
#include "widgets/dg_popup.h"
#include "widgets/dg_row.h"

#include <stdio.h>

#ifndef DG_BUILD_DATE
#define DG_BUILD_DATE "-"
#endif

static lv_obj_t *s_row_ver;                  /* 固件版本行 */
static lv_obj_t *s_row_date;                 /* 构建日期行 */
static lv_obj_t *s_row_new_ver;              /* 最新版本行 */
static lv_obj_t *s_row_new_date;             /* 发布日期行 */
static lv_obj_t *s_lb_notes;                 /* 发布说明(无则隐藏) */
static lv_obj_t *s_lb_status;                /* 升级状态行 */
static lv_obj_t *s_btn_check;                /* 检查更新 */
static lv_obj_t *s_btn_apply;                /* 立即更新 */
static lv_obj_t *s_sw_auto;                  /* 自动更新开关 */
static bool s_mqtt_ok;
static bool s_staged_toast_shown;            /* STAGED 弹窗只发一次 */

static lv_style_t s_sw_main;                 /* 开关轨道(未选中) */
static lv_style_t s_sw_main_checked;         /* 开关轨道(选中) */
static lv_style_t s_sw_ind;                  /* 开关指示段(透明) */
static lv_style_t s_sw_knob;                 /* 开关旋钮 */
static bool s_sw_style_ready;

static void on_back(lv_event_t *e)
{
    (void)e;
    navigator_back();
}

/* 错误码短文案(查不到的落错误码数字,不猜语义) */
static void fmt_err(char *buf, size_t cap, int err)
{
    switch (err) {
    case DG_ERR_NETWORK:    snprintf(buf, cap, "%s", _("网络未连接"));    break;
    case DG_ERR_TIMEOUT:    snprintf(buf, cap, "%s", _("下载超时"));      break;
    case DG_ERR_NOT_FOUND:  snprintf(buf, cap, "%s", _("固件源不存在"));  break;
    case DG_ERR_BUSY:       snprintf(buf, cap, "%s", _("升级会话被占用")); break;
    case DG_ERR_IO:         snprintf(buf, cap, "%s", _("写入失败"));      break;
    default:                snprintf(buf, cap, "%s %d", _("错误码"), -err); break;
    }
}

/* 状态行 + 按钮可用性(全部状态源汇合后统一渲染) */
static void render_status(const ota_upd_status_t *st)
{
    char t[192];

    /* 升级信息区:有公告才显示版本三元组 */
    if (st->version[0]) {
        if (s_row_new_ver)
            dg_row_set_sub(s_row_new_ver, st->version);
        if (s_row_new_date)
            dg_row_set_sub(s_row_new_date, st->date[0] ? st->date : "-");
    }
    if (s_lb_notes) {
        if (st->version[0] && st->notes[0]) {
            lv_label_set_text(s_lb_notes, st->notes);
            lv_obj_clear_flag(s_lb_notes, LV_OBJ_FLAG_HIDDEN);
        } else {
            lv_obj_add_flag(s_lb_notes, LV_OBJ_FLAG_HIDDEN);
        }
    }

    switch (st->state) {
    case OTA_UPD_QUERYING:
        lv_obj_set_style_text_color(s_lb_status, DG_COL_TEXT(), 0);  /* 清失败红残留(C6-2) */
        lv_label_set_text(s_lb_status, _("查询中"));
        break;
    case OTA_UPD_AVAILABLE:
        snprintf(t, sizeof(t), "%s %s", _("发现新版本"), st->version);
        lv_obj_set_style_text_color(s_lb_status, DG_COL_OK(), 0);
        lv_label_set_text(s_lb_status, t);
        break;
    case OTA_UPD_DOWNLOADING:
        snprintf(t, sizeof(t), "%s %lu.%lu%%", _("下载中"),
                 (unsigned long)(st->permille / 10),
                 (unsigned long)(st->permille % 10));
        lv_obj_set_style_text_color(s_lb_status, DG_COL_TEXT(), 0);  /* 清失败红残留(C6-2) */
        lv_label_set_text(s_lb_status, t);
        break;
    case OTA_UPD_STAGED:
        lv_obj_set_style_text_color(s_lb_status, DG_COL_OK(), 0);
        lv_label_set_text(s_lb_status, _("升级包已就绪,设备将自动升级重启"));
        if (!s_staged_toast_shown) {
            s_staged_toast_shown = true;
            dg_popup_success(_("升级包校验通过,设备将自动升级重启"), 2500,
                             NULL, NULL);
        }
        break;
    case OTA_UPD_FAILED: {
        char why[64];
        fmt_err(why, sizeof(why), st->err);
        snprintf(t, sizeof(t), "%s: %s", _("更新失败"), why);
        lv_obj_set_style_text_color(s_lb_status, DG_COL_ERR(), 0);
        lv_label_set_text(s_lb_status, t);
        break;
    }
    default:
        lv_obj_set_style_text_color(s_lb_status, DG_COL_TEXT(), 0);
        lv_label_set_text(s_lb_status, _("当前已是最新版本"));
        break;
    }

    /* 立即更新:有新版且非自动流程(下载中/已暂存都不可再点) */
    bool apply_ok = (st->state == OTA_UPD_AVAILABLE);
    lv_obj_add_flag(s_btn_apply, LV_OBJ_FLAG_HIDDEN);
    if (apply_ok)
        lv_obj_clear_flag(s_btn_apply, LV_OBJ_FLAG_HIDDEN);

    /* 检查更新:MQTT 在线才可点 */
    if (s_mqtt_ok)
        lv_obj_remove_state(s_btn_check, LV_STATE_DISABLED);
    else
        lv_obj_add_state(s_btn_check, LV_STATE_DISABLED);
}

/* UI 事件泵回调(presenter 转发) */
void page_about_on_result(const ev_ota_update_t *ev)
{
    if (!s_lb_status)
        return;
    ota_upd_status_t st;
    st.state = (ota_upd_state_t)ev->state;
    st.err = ev->err;
    st.permille = ev->permille;
    snprintf(st.version, sizeof(st.version), "%s", ev->version);
    snprintf(st.date, sizeof(st.date), "%s", ev->date);
    snprintf(st.notes, sizeof(st.notes), "%s", ev->notes);
    render_status(&st);
}

void page_about_on_mqtt(bool connected)
{
    s_mqtt_ok = connected;
    if (!s_btn_check)
        return;
    if (connected)
        lv_obj_remove_state(s_btn_check, LV_STATE_DISABLED);
    else
        lv_obj_add_state(s_btn_check, LV_STATE_DISABLED);
}

/* ---- 交互 ---- */

static void on_check(lv_event_t *e)
{
    (void)e;
    int rc = ota_update_check();
    if (rc != DG_OK)
        dg_popup_fail(_("检查失败:网络未连接"), 1500, NULL, NULL);
}

static void on_apply(lv_event_t *e)
{
    (void)e;
    int rc = ota_update_apply();
    if (rc == DG_ERR_BUSY)
        dg_popup_fail(_("升级已在进行中"), 1500, NULL, NULL);
    else if (rc != DG_OK)
        dg_popup_fail(_("当前没有可安装的更新"), 1500, NULL, NULL);
}

/* 设备数据(设备管理 → 关于设备 → 设备数据;2026-10-11):四个破坏性
 * 数据操作入口,本页只负责跳转,二次确认与回执都在那一页闭环 */
static void on_device_data(lv_event_t *e)
{
    (void)e;
    navigator_push("device_data");
}

static void on_auto_switch(lv_event_t *e)
{
    lv_obj_t *sw = lv_event_get_target(e);
    int on = lv_obj_has_state(sw, LV_STATE_CHECKED) ? 1 : 0;
    if (cfg_set_int("ota_auto_update", on) != DG_OK) {
        if (on)
            lv_obj_remove_state(sw, LV_STATE_CHECKED);
        else
            lv_obj_add_state(sw, LV_STATE_CHECKED);   /* 落库失败回弹 */
        dg_popup_fail(_("保存失败"), 1000, NULL, NULL);
    }
}

/* 开关外观(方案 §4.10):轨道 MAIN + 指示段透明 + 白旋钮;旋钮绘制盒
 * 等于开关高度,pad 取负值才是向外扩,56 高轨道上可见直径 44 */
static void switch_style_init(void)
{
    if (s_sw_style_ready)
        return;

    lv_style_init(&s_sw_main);
    lv_style_set_bg_color(&s_sw_main, DG_COL_BORDER());
    lv_style_set_bg_opa(&s_sw_main, LV_OPA_COVER);
    lv_style_set_radius(&s_sw_main, LV_RADIUS_CIRCLE);
    lv_style_set_border_width(&s_sw_main, 0);

    lv_style_init(&s_sw_main_checked);
    lv_style_set_bg_color(&s_sw_main_checked, DG_COLOR_PRIM());
    lv_style_set_bg_opa(&s_sw_main_checked, LV_OPA_COVER);

    lv_style_init(&s_sw_ind);
    lv_style_set_bg_opa(&s_sw_ind, LV_OPA_TRANSP);
    lv_style_set_border_width(&s_sw_ind, 0);

    lv_style_init(&s_sw_knob);
    lv_style_set_bg_color(&s_sw_knob, DG_COL_BG());
    lv_style_set_bg_opa(&s_sw_knob, LV_OPA_COVER);
    lv_style_set_radius(&s_sw_knob, LV_RADIUS_CIRCLE);
    lv_style_set_pad_all(&s_sw_knob, -6);

    s_sw_style_ready = true;
}

/* 两行式信息行:标签 30 + 副行值 26,无箭头 */
static lv_obj_t *info_row(lv_obj_t *parent, const char *icon, const char *label,
                          int32_t y, const char *value)
{
    const dg_row_cfg_t cfg = {
        .icon = icon,
        .label = label,
        .danger = false,
        .no_chevron = true,
    };
    lv_obj_t *row = dg_row_create(parent, &cfg, y);
    dg_row_set_sub(row, value);
    return row;
}

void page_about_create(lv_obj_t *parent)
{
    DG_LOGI("[ABOUT]", "page create");
    lv_obj_set_style_bg_color(parent, DG_COL_BG(), 0);
    lv_obj_set_style_bg_opa(parent, LV_OPA_COVER, 0);
    s_mqtt_ok = false;
    s_staged_toast_shown = false;

    lv_obj_t *title = lv_label_create(parent);
    lv_label_set_text(title, _("关于设备"));
    lv_obj_set_style_text_font(title, DG_FONT_TITLE, 0);
    lv_obj_set_style_text_color(title, DG_COL_TEXT(), 0);
    lv_obj_set_width(title, 380);
    lv_obj_set_height(title, 44);
    lv_obj_set_style_text_align(title, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(title, LV_LABEL_LONG_DOT);
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 24);

    lv_obj_t *back = dg_btn_create_light_lucide(parent, DG_ICON_ARROW_LEFT,
                                                _("返回"));
    lv_obj_set_size(back, 150, 64);
    lv_obj_align(back, LV_ALIGN_TOP_LEFT, DG_PAD, 16);
    lv_obj_add_event_cb(back, on_back, LV_EVENT_CLICKED, NULL);

    /* ---- 设备信息卡(两行式,无箭头) ---- */
    const dg_cfg_t *c = cfg_get();
    lv_obj_t *card_a = dg_row_card_create(parent, 96, 288);
    info_row(card_a, DG_ICON_INFO, _("设备名称"), 0, c->device_name);
    s_row_ver = info_row(card_a, DG_ICON_SHIELD, _("固件版本"), DG_ROW_H,
                         DG_FW_VERSION);
    s_row_date = info_row(card_a, DG_ICON_CLOCK, _("构建日期"), 2 * DG_ROW_H,
                          DG_BUILD_DATE);
    dg_row_set_last(s_row_date);

    /* ---- 升级信息卡(两行式,无箭头) ---- */
    lv_obj_t *card_b = dg_row_card_create(parent, 408, 192);
    s_row_new_ver = info_row(card_b, DG_ICON_REFRESH, _("最新版本"), 0, "-");
    s_row_new_date = info_row(card_b, DG_ICON_CLOCK, _("发布日期"), DG_ROW_H,
                              "-");
    dg_row_set_last(s_row_new_date);

    /* ---- 发布说明(无说明时隐藏) ---- */
    s_lb_notes = lv_label_create(parent);
    lv_label_set_text(s_lb_notes, "");
    lv_obj_set_style_text_font(s_lb_notes, DG_FONT_SUB, 0);
    lv_obj_set_style_text_color(s_lb_notes, DG_COL_TEXT_SUB(), 0);
    lv_obj_set_width(s_lb_notes, 638);
    lv_obj_set_height(s_lb_notes, 96);
    lv_obj_set_pos(s_lb_notes, 24, 624);
    lv_label_set_long_mode(s_lb_notes, LV_LABEL_LONG_DOT);
    lv_obj_add_flag(s_lb_notes, LV_OBJ_FLAG_HIDDEN);

    /* ---- 状态行:最多 2 行(66) ---- */
    s_lb_status = lv_label_create(parent);
    lv_obj_set_style_text_font(s_lb_status, DG_FONT_SUB, 0);
    lv_obj_set_style_text_color(s_lb_status, DG_COL_TEXT(), 0);
    lv_obj_set_width(s_lb_status, DG_SCREEN_W - 2 * DG_PAD);
    lv_obj_set_height(s_lb_status, 66);
    lv_obj_set_style_text_align(s_lb_status, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(s_lb_status, LV_LABEL_LONG_WRAP);
    lv_obj_align(s_lb_status, LV_ALIGN_TOP_MID, 0, 728);

    /* ---- 自动更新:行 + 右侧开关(无箭头) ---- */
    lv_obj_t *card_c = dg_row_card_create(parent, 816, 96);
    const dg_row_cfg_t auto_cfg = {
        .icon = DG_ICON_UPLOAD,
        .label = _("自动更新"),
        .danger = false,
        .no_chevron = true,
    };
    lv_obj_t *auto_row = dg_row_create(card_c, &auto_cfg, 0);
    dg_row_set_last(auto_row);

    switch_style_init();
    s_sw_auto = lv_switch_create(card_c);
    lv_obj_set_size(s_sw_auto, 100, 56);
    lv_obj_align(s_sw_auto, LV_ALIGN_TOP_RIGHT, -DG_ROW_PAD_HOR,
                 (DG_ROW_H - 56) / 2);
    lv_obj_add_style(s_sw_auto, &s_sw_main, LV_PART_MAIN);
    lv_obj_add_style(s_sw_auto, &s_sw_main_checked,
                     LV_PART_MAIN | LV_STATE_CHECKED);
    lv_obj_add_style(s_sw_auto, &s_sw_ind, LV_PART_INDICATOR);
    lv_obj_add_style(s_sw_auto, &s_sw_knob, LV_PART_KNOB);
    if (cfg_get()->ota_auto_update)
        lv_obj_add_state(s_sw_auto, LV_STATE_CHECKED);
    lv_obj_add_event_cb(s_sw_auto, on_auto_switch, LV_EVENT_VALUE_CHANGED,
                        NULL);

    /* ---- 按钮(固定坐标) ---- */
    s_btn_check = dg_btn_create_lucide(parent, DG_ICON_REFRESH, _("检查更新"));
    lv_obj_set_size(s_btn_check, DG_SCREEN_W - 2 * DG_PAD, DG_BTN_H);
    lv_obj_align(s_btn_check, LV_ALIGN_TOP_MID, 0, 936);
    lv_obj_add_event_cb(s_btn_check, on_check, LV_EVENT_CLICKED, NULL);
    lv_obj_add_state(s_btn_check, LV_STATE_DISABLED);   /* 进页先禁用 */

    s_btn_apply = dg_btn_create_lucide(parent, DG_ICON_DOWNLOAD, _("立即更新"));
    lv_obj_set_size(s_btn_apply, DG_SCREEN_W - 2 * DG_PAD, DG_BTN_H);
    lv_obj_align(s_btn_apply, LV_ALIGN_TOP_MID, 0, 1048);
    lv_obj_add_event_cb(s_btn_apply, on_apply, LV_EVENT_CLICKED, NULL);
    lv_obj_add_flag(s_btn_apply, LV_OBJ_FLAG_HIDDEN);

    /* 设备数据:末位常驻(不随立即更新显隐),破坏性操作在那一页二次确认 */
    lv_obj_t *data_op = dg_btn_create_light_lucide(parent, DG_ICON_DATABASE,
                                                    _("设备数据"));
    lv_obj_set_size(data_op, DG_SCREEN_W - 2 * DG_PAD, DG_BTN_H);
    lv_obj_align(data_op, LV_ALIGN_TOP_MID, 0, 1160);
    lv_obj_add_event_cb(data_op, on_device_data, LV_EVENT_CLICKED, NULL);

    /* 初始渲染:状态快照(进页即见上次结果;MQTT 状态等事件) */
    ota_upd_status_t st;
    ota_update_status(&st);
    render_status(&st);
}

void page_about_destroy(void)
{
    s_row_ver = s_row_date = NULL;
    s_row_new_ver = s_row_new_date = s_lb_notes = s_lb_status = NULL;
    s_btn_check = s_btn_apply = s_sw_auto = NULL;
    DG_LOGI("[ABOUT]", "page destroy");
}
