/*
 * page_capture.c — 人脸拍摄录入页(2026-09-21 拍摄录入交接 §3.2)
 *
 * 用户在编辑页点「人脸·录入」进本页:实时预览 + 质量实时提示 +
 * [拍摄][取消]。只有质量合格(清晰/够大/检测分够)才允许拍;
 * 拍下后回看照片(草稿,保存才落库),可 [重拍] 或 [完成] 返回编辑页。
 *
 * 分层(pages 层,纯视图 + 页内小状态机):
 *   预览    dg_preview 控件(plane 直通/软渲染双模,20ms 泵,与主页同款)
 *   质量    UI_EVT_QUALITY(verdict → 具体文案/颜色,控制拍摄使能)
 *   拍摄    EV_ENROLL_REQUEST(DG_ENROLL_FACE)→ 等 EV_ENROLL_RESULT(5s 超时)
 *   回看    enroll 服务人脸**草稿**(2026-09-27 起采集不落库,保存才落)
 *           → dg_avatar_decode 内存解码;「保存后生效」文案明示草稿语义
 * 保持    本页存活期间 bridge_busy(true),destroy 释放:对准取景框/等质量/
 *           回看复核都是「人在场但没摸屏」的操作,菜单超时不该在这期间数
 *           (2026-10-12 用户反馈:选好角度前就被踢回主页)
 * 质量判定枚举来自 services/vision/face_quality.h(只读契约:纯枚举,
 * 与事件的 verdict 字段同源,不引入业务调用)。
 */
#include "dg_log.h"
#include "capture_service.h"
#include "err.h"
#include "enroll_service.h"
#include "events.h"
#include "face_quality.h"
#include "bridge/bridge.h"
#include "i18n.h"
#include "navigator/navigator.h"
#include "theme.h"
#include "widgets/dg_avatar.h"
#include "widgets/dg_btn.h"
#include "widgets/dg_popup.h"
#include "widgets/dg_preview.h"

#include "modules/display/display.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static char s_uid[DG_UID_LEN];

static lv_obj_t *s_preview = NULL;      /* dg_preview:plane 直通或软渲染 */
static lv_obj_t *s_facebox = NULL;
static lv_obj_t *s_hint = NULL;
static lv_obj_t *s_photo = NULL;          /* 回看照片(白底描边容器内) */
static lv_obj_t *s_btn_shot, *s_btn_cancel, *s_btn_retake, *s_btn_done;
static lv_timer_t *s_pump_timer = NULL;
static lv_timer_t *s_wait_timer = NULL;

/* 页内状态:LIVE(取景)→ WAIT(已拍等回执)→ REVIEW(回看)/ 退回 LIVE */
static bool s_review;
static bool s_shot_enabled;               /* 质量合格才可拍 */

static void set_state_live(void);

/* ---- 预览(与主页同款 dg_preview,20ms 泵) ---- */

static void canvas_timer_cb(lv_timer_t *t)
{
    (void)t;
    dg_preview_pump(s_preview);
}

/* ---- 质量提示 ---- */

static void hint_set(const char *text, lv_color_t col)
{
    lv_label_set_text(s_hint, text);
    lv_obj_set_style_text_color(s_hint, col, 0);
}

static void quality_apply(int verdict)
{
    s_shot_enabled = (verdict == FQ_OK);
    if (verdict == FQ_OK)
        hint_set(_("可以拍摄"), DG_COL_OK());
    else if (verdict == FQ_ERR_SMALL)
        hint_set(_("请靠近一些"), DG_COL_WARN());
    else if (verdict == FQ_ERR_BLURRY)
        hint_set(_("画面模糊,请保持不动"), DG_COL_WARN());
    else if (verdict == FQ_ERR_MULTI)
        hint_set(_("请保持拍摄单一人脸"), DG_COL_WARN());
    else                                 /* LOW_SCORE:侧脸/遮挡/未对准多半也是这个 */
        hint_set(_("请正对摄像头"), DG_COL_WARN());

    if (s_btn_shot) {
        if (s_shot_enabled)
            lv_obj_clear_state(s_btn_shot, LV_STATE_DISABLED);
        else
            lv_obj_add_state(s_btn_shot, LV_STATE_DISABLED);
    }
}

/* ---- 录入回执 5s 超时(链路任何一环无响应时明确告知,不无声) ---- */

static void wait_timeout_cb(lv_timer_t *t)
{
    (void)t;
    s_wait_timer = NULL;
    dg_popup_fail(_("录入超时,请正对摄像头重试"), 3000, NULL, NULL);
    set_state_live();
}

static void wait_start(void)
{
    if (s_wait_timer)
        lv_timer_delete(s_wait_timer);
    s_wait_timer = lv_timer_create(wait_timeout_cb, 5000, NULL);
    lv_timer_set_repeat_count(s_wait_timer, 1);
}

static void wait_cancel(void)
{
    if (s_wait_timer) {
        lv_timer_delete(s_wait_timer);
        s_wait_timer = NULL;
    }
}

/* ---- 状态切换 ---- */

static void set_state_live(void)
{
    s_review = false;
    if (s_photo)
        lv_obj_add_flag(s_photo, LV_OBJ_FLAG_HIDDEN);
    if (s_facebox)
        lv_obj_clear_flag(s_facebox, LV_OBJ_FLAG_HIDDEN);
    if (s_btn_shot && s_btn_cancel) {
        lv_obj_clear_flag(s_btn_shot, LV_OBJ_FLAG_HIDDEN);
        lv_obj_clear_flag(s_btn_cancel, LV_OBJ_FLAG_HIDDEN);
    }
    if (s_btn_retake && s_btn_done) {
        lv_obj_add_flag(s_btn_retake, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(s_btn_done, LV_OBJ_FLAG_HIDDEN);
    }
    /* 回到取景:质量状态未知,按「无合格脸」处理,等下一个质量事件解锁 */
    s_shot_enabled = false;
    if (s_btn_shot)
        lv_obj_add_state(s_btn_shot, LV_STATE_DISABLED);
    hint_set(_("请正对摄像头"), DG_COL_WARN());
}

static void set_state_review(void)
{
    s_review = true;
    if (s_facebox)
        lv_obj_add_flag(s_facebox, LV_OBJ_FLAG_HIDDEN);
    if (s_btn_shot && s_btn_cancel) {
        lv_obj_add_flag(s_btn_shot, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(s_btn_cancel, LV_OBJ_FLAG_HIDDEN);
    }
    if (s_btn_retake && s_btn_done) {
        lv_obj_clear_flag(s_btn_retake, LV_OBJ_FLAG_HIDDEN);
        lv_obj_clear_flag(s_btn_done, LV_OBJ_FLAG_HIDDEN);
    }
    hint_set(_("已拍摄，保存后生效"), DG_COL_OK());

    /* 回看 = enroll 服务草稿(未落库),内存解码;取不到说明草稿异常,
     * 回看窗隐藏(不阻塞流程,编辑页会再以 DB 现值兜底显示) */
    const uint8_t *jpeg = NULL;
    size_t jlen = 0;
    const lv_image_dsc_t *dsc = NULL;
    if (enroll_service_draft_avatar(s_uid, &jpeg, &jlen))
        dsc = dg_avatar_decode(jpeg, jlen, DG_AVATAR_FULL);
    if (dsc && s_photo) {
        lv_image_set_src(s_photo, dsc);
        lv_obj_clear_flag(s_photo, LV_OBJ_FLAG_HIDDEN);
    } else if (s_photo) {
        lv_obj_add_flag(s_photo, LV_OBJ_FLAG_HIDDEN);
    }
}

/* ---- 按钮 ---- */

static void on_shot(lv_event_t *e)
{
    (void)e;
    if (!s_shot_enabled || s_review)
        return;
    bridge_enroll_request(s_uid, DG_ENROLL_FACE);   /* C4:出站统一经桥 */
    wait_start();
    lv_obj_add_state(s_btn_shot, LV_STATE_DISABLED);
}

static void on_cancel(lv_event_t *e)
{
    (void)e;
    wait_cancel();
    navigator_back();
}

static void on_retake(lv_event_t *e)
{
    (void)e;
    set_state_live();
}

static void on_done(lv_event_t *e)
{
    (void)e;
    wait_cancel();
    navigator_back();                    /* 编辑页重建即刷新(人脸=已录入+头像) */
}

/* ---- 事件(LVGL 线程,经 bridge 入队) ---- */

static void capture_cam_apply(bool ready);

static void on_evt(const ui_evt_t *evt)
{
    switch (evt->kind) {
    case UI_EVT_FACE_BOX:
        break;                                  /* 取景框固定居中,不跟随检测框 */
    case UI_EVT_FACE_LOST:
        if (!s_review) {
            if (s_facebox)
                lv_obj_add_flag(s_facebox, LV_OBJ_FLAG_HIDDEN);
            quality_apply(FQ_ERR_LOW_SCORE);   /* 无脸 = 提示正对镜头,禁拍 */
        }
        break;
    case UI_EVT_QUALITY:
        if (!s_review) {
            /* 质量事件只在后端检测到脸时发布:收到即把取景框带回来——
             * LOST 时它被隐藏,而此前没有任何路径恢复,人脸回来后框
             * 再也不出现(2026-09-27 用户反馈) */
            if (s_facebox)
                lv_obj_clear_flag(s_facebox, LV_OBJ_FLAG_HIDDEN);
            quality_apply(evt->quality.verdict);
        }
        break;
    case UI_EVT_ENROLL_RESULT:
        if (evt->enroll.kind != DG_ENROLL_FACE ||
            strcmp(evt->enroll.user_id, s_uid) != 0)
            break;
        wait_cancel();
        if (evt->enroll.err == DG_OK) {
            /* OK = 草稿就绪(未落库);回看经 set_state_review 读草稿 */
            set_state_review();
        } else {
            dg_popup_fail(_("录入失败,请重拍"), 2000, NULL, NULL);
            set_state_live();
        }
        break;
    case UI_EVT_CAPTURE:
        /* 断流:预览盖半透明白幕 + 提示(质量事件不会再有,拍摄等
         * 超时失败路径兜底);恢复即撤幕 */
        capture_cam_apply(evt->cam_ready);
        break;
    default:
        break;
    }
}

/* ---- 相机可用态(2026-09-30 断流检测) ---- */

static void capture_cam_apply(bool ready)
{
    dg_preview_set_available(s_preview, ready);
    if (!s_hint)
        return;
    if (!ready) {
        /* 质量提示 同一 chip 复用:断流时质量事件不会再有,直接顶掉 */
        lv_label_set_text(s_hint, _("摄像头未就绪"));
        lv_obj_set_style_text_color(s_hint, DG_COL_WARN(), 0);
        lv_obj_clear_flag(s_hint, LV_OBJ_FLAG_HIDDEN);
    } else if (strcmp(lv_label_get_text(s_hint), _("摄像头未就绪")) == 0) {
        lv_obj_add_flag(s_hint, LV_OBJ_FLAG_HIDDEN);
    }
}

void page_capture_evt(const ui_evt_t *evt)
{
    on_evt(evt);
}

/* ---- 生命周期 ---- */

void page_capture_open(const char *uid)
{
    snprintf(s_uid, sizeof(s_uid), "%s", uid ? uid : "");
}

void page_capture_create(lv_obj_t *parent)
{
    DG_LOGI("[CAPTURE]", "page create");

    /* 透明根 + 清 fb:与主页同理(plane 模式下未画区域透出下层视频) */
    lv_obj_set_style_bg_opa(parent, LV_OPA_TRANSP, 0);

    s_preview = dg_preview_create(parent, "CAPTURE");

    /* 取景框(proto 取景框常量,与 vision 截取同源):只画四个角(括号式),
     * 不画整框——构图引导而不遮挡;括号内即头像内容,所见即所得 */
    s_facebox = lv_obj_create(parent);
    lv_obj_remove_style_all(s_facebox);
    lv_obj_set_size(s_facebox, DG_CAPTURE_VIEW_SZ, DG_CAPTURE_VIEW_SZ);
    lv_obj_align(s_facebox, LV_ALIGN_CENTER, 0, 0);
    lv_obj_clear_flag(s_facebox, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_flag(s_facebox, LV_OBJ_FLAG_HIDDEN);
    {
        const int32_t sz = DG_CAPTURE_VIEW_SZ;
        const int32_t arm = 44, th = 4;          /* 角臂长/线厚 */
        const struct { int32_t x, y, w, h; } bars[8] = {
            /* 左上 */ { 0, 0, arm, th }, { 0, 0, th, arm },
            /* 右上 */ { sz - arm, 0, arm, th }, { sz - th, 0, th, arm },
            /* 左下 */ { 0, sz - th, arm, th }, { 0, sz - arm, th, arm },
            /* 右下 */ { sz - arm, sz - th, arm, th }, { sz - th, sz - arm, th, arm },
        };
        for (int i = 0; i < 8; i++) {
            lv_obj_t *bar = lv_obj_create(s_facebox);
            lv_obj_remove_style_all(bar);
            lv_obj_set_size(bar, bars[i].w, bars[i].h);
            lv_obj_set_pos(bar, bars[i].x, bars[i].y);
            lv_obj_set_style_bg_color(bar, DG_COL_OK(), 0);
            lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, 0);
        }
    }

    /* 标题:主页时钟同款黑底 chip 白字,顶部居中 */
    lv_obj_t *title = lv_label_create(parent);
    lv_label_set_text(title, _("人脸录入"));
    lv_obj_set_style_text_font(title, DG_FONT_TITLE, 0);
    lv_obj_set_style_text_color(title, DG_COL_BG(), 0);
    lv_obj_set_style_bg_color(title, DG_COL_SCRIM(), 0);
    lv_obj_set_style_bg_opa(title, DG_OPA_SCRIM, 0);
    lv_obj_set_style_radius(title, DG_RADIUS, 0);
    lv_obj_set_style_pad_hor(title, 20, 0);
    lv_obj_set_style_pad_ver(title, 8, 0);
    lv_obj_set_size(title, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 20);
    lv_obj_clear_flag(title, LV_OBJ_FLAG_CLICKABLE);

    s_hint = lv_label_create(parent);
    lv_obj_set_style_text_font(s_hint, DG_FONT_SUB, 0);
    /* 质量提示同样衬在预览画面上:黑底 chip(颜色按判定切换) */
    lv_obj_set_style_bg_color(s_hint, DG_COL_SCRIM(), 0);
    lv_obj_set_style_bg_opa(s_hint, DG_OPA_SCRIM, 0);
    lv_obj_set_style_radius(s_hint, DG_RADIUS, 0);
    lv_obj_set_style_pad_hor(s_hint, 14, 0);
    lv_obj_set_style_pad_ver(s_hint, 6, 0);
    /* 标题改成带底色的 chip 后(高约 60,20 起),提示下移 16px 避免压住标题 */
    lv_obj_align(s_hint, LV_ALIGN_TOP_MID, 0, 96);

    /* 回看照片:白底描边小窗,盖在预览之上(160×160 原尺寸) */
    s_photo = lv_image_create(parent);
    /* 固定窗 + CONTAIN:内容等比铺满格心(源恒为方形 160×160 时 1:1,
     * 未来尺寸变化也不会出黑边/变形) */
    lv_obj_set_size(s_photo, 160, 160);
    lv_image_set_inner_align(s_photo, LV_IMAGE_ALIGN_CONTAIN);
    lv_obj_set_style_border_width(s_photo, 4, 0);
    lv_obj_set_style_border_color(s_photo, DG_COL_OK(), 0);
    lv_obj_set_style_radius(s_photo, 16, 0);
    lv_obj_align(s_photo, LV_ALIGN_CENTER, 0, -80);
    lv_obj_add_flag(s_photo, LV_OBJ_FLAG_HIDDEN);

    /* 底部按钮:314×96、圆角 18、底边距 44;主操作主蓝,次操作 ghost */
    s_btn_shot = dg_btn_create_lucide(parent, DG_ICON_CAMERA, _("拍摄"));
    lv_obj_set_size(s_btn_shot, 314, DG_BTN_H);
    lv_obj_set_style_radius(s_btn_shot, DG_BTN_RADIUS, 0);
    lv_obj_align(s_btn_shot, LV_ALIGN_BOTTOM_LEFT, DG_PAD, -44);
    lv_obj_add_event_cb(s_btn_shot, on_shot, LV_EVENT_CLICKED, NULL);

    s_btn_cancel = dg_btn_create_ghost(parent, NULL, _("取消"));
    lv_obj_set_size(s_btn_cancel, 314, DG_BTN_H);
    lv_obj_set_style_radius(s_btn_cancel, DG_BTN_RADIUS, 0);
    lv_obj_align(s_btn_cancel, LV_ALIGN_BOTTOM_RIGHT, -DG_PAD, -44);
    lv_obj_add_event_cb(s_btn_cancel, on_cancel, LV_EVENT_CLICKED, NULL);

    s_btn_retake = dg_btn_create_ghost(parent, DG_ICON_REFRESH, _("重拍"));
    lv_obj_set_size(s_btn_retake, 314, DG_BTN_H);
    lv_obj_set_style_radius(s_btn_retake, DG_BTN_RADIUS, 0);
    lv_obj_align(s_btn_retake, LV_ALIGN_BOTTOM_LEFT, DG_PAD, -44);
    lv_obj_add_event_cb(s_btn_retake, on_retake, LV_EVENT_CLICKED, NULL);

    s_btn_done = dg_btn_create_lucide(parent, DG_ICON_CHECK, _("完成"));
    lv_obj_set_size(s_btn_done, 314, DG_BTN_H);
    lv_obj_set_style_radius(s_btn_done, DG_BTN_RADIUS, 0);
    lv_obj_align(s_btn_done, LV_ALIGN_BOTTOM_RIGHT, -DG_PAD, -44);
    lv_obj_add_event_cb(s_btn_done, on_done, LV_EVENT_CLICKED, NULL);

    s_pump_timer = lv_timer_create(canvas_timer_cb, 20, NULL); /* 50Hz 泵,同主页 */
    set_state_live();
    /* 断流态跨页面存续:进页即找回(否则带冻结帧拍摄) */
    capture_cam_apply(capture_camera_ready());
    /* 本页整段生命周期都算「前台耗时操作」:对准取景框、等质量合格、回看
     * 复核都没在摸屏,而菜单超时只有 15s——不保持会在选好角度前把人踢回
     * 主页(2026-10-12 用户反馈)。退出通道是页内的 取消/完成 按钮 */
    bridge_busy(true);
}

void page_capture_destroy(void)
{
    DG_LOGI("[CAPTURE]", "page destroy");
    bridge_busy(false);              /* 释放保持(与 create 成对,唯一出口) */
    if (s_pump_timer) {
        lv_timer_delete(s_pump_timer);
        s_pump_timer = NULL;
    }
    wait_cancel();
    dg_preview_destroy(s_preview);
    s_preview = NULL;
    s_facebox = NULL;
    s_hint = NULL;
    s_photo = NULL;
    s_btn_shot = s_btn_cancel = s_btn_retake = s_btn_done = NULL;
}
