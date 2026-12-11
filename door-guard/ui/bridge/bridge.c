/*
 * bridge.c — 桥接层实现
 *
 * 职责一(事件入站):订阅 event_bus 后端事件,搬运进 ui_events 队列。
 *   纪律:总线回调运行在总线线程,**禁止直接调 LVGL**(实测堆损坏)——
 *   只入队,由 ui.c 的全局泵在 LVGL 线程取出分发。
 * 职责二(动作出站):页面请求 → event_bus,服务层统一决策后经
 *   EV_UI_GOTO_PAGE / EV_UI_HINT 回流。
 */
#include "bridge.h"
#include "event_bus.h"
#include "fp_sync.h"
#include "modules/display/display.h"
#include "dg_log.h"

#include <stdio.h>
#include <string.h>

static int on_face_box(const event_t *e, void *ud)
{
    (void)ud;
    ui_evt_t evt;
    memset(&evt, 0, sizeof(evt));
    evt.kind = UI_EVT_FACE_BOX;
    evt.box = *(const ev_face_box_t *)e->data;
    ui_evt_push(&evt);
    return 0;
}

static int on_face_lost(const event_t *e, void *ud)
{
    (void)e;
    (void)ud;
    ui_evt_t evt;
    memset(&evt, 0, sizeof(evt));
    evt.kind = UI_EVT_FACE_LOST;
    ui_evt_push(&evt);
    return 0;
}

static int on_auth_result(const event_t *e, void *ud)
{
    (void)ud;
    ui_evt_t evt;
    memset(&evt, 0, sizeof(evt));
    evt.kind = UI_EVT_AUTH_RESULT;
    evt.result = *(const ev_auth_result_t *)e->data;
    ui_evt_push(&evt);
    return 0;
}

static int on_hint(const event_t *e, void *ud)
{
    (void)ud;
    ui_evt_t evt;
    memset(&evt, 0, sizeof(evt));
    evt.kind = UI_EVT_HINT;
    evt.hint = *(const ev_hint_t *)e->data;
    ui_evt_push(&evt);
    return 0;
}

static int on_goto_page(const event_t *e, void *ud)
{
    (void)ud;
    ui_evt_t evt;
    memset(&evt, 0, sizeof(evt));
    evt.kind = UI_EVT_GOTO_PAGE;
    evt.page = *(const ev_goto_page_t *)e->data;
    ui_evt_push(&evt);
    return 0;
}

/* ---- 服务层请求 UI 弹窗/改框(验证流程;UI 只渲染不决策) ---- */

static int on_ask_uid(const event_t *e, void *ud)
{
    (void)e;
    (void)ud;
    ui_evt_t evt;
    memset(&evt, 0, sizeof(evt));
    evt.kind = UI_EVT_ASK_UID;
    ui_evt_push(&evt);
    return 0;
}

static int on_input_pwd(const event_t *e, void *ud)
{
    (void)ud;
    ui_evt_t evt;
    memset(&evt, 0, sizeof(evt));
    evt.kind = UI_EVT_INPUT_PWD;
    evt.input_req = *(const ev_ui_input_req_t *)e->data;
    ui_evt_push(&evt);
    return 0;
}

static int on_pick_method(const event_t *e, void *ud)
{
    (void)ud;
    ui_evt_t evt;
    memset(&evt, 0, sizeof(evt));
    evt.kind = UI_EVT_PICK_METHOD;
    evt.methods = *(const ev_ui_methods_t *)e->data;
    ui_evt_push(&evt);
    return 0;
}

static int on_result(const event_t *e, void *ud)
{
    (void)ud;
    ui_evt_t evt;
    memset(&evt, 0, sizeof(evt));
    evt.kind = UI_EVT_RESULT;
    evt.result_popup = *(const ev_ui_result_t *)e->data;
    ui_evt_push(&evt);
    return 0;
}

static int on_facebox(const event_t *e, void *ud)
{
    (void)ud;
    ui_evt_t evt;
    memset(&evt, 0, sizeof(evt));
    evt.kind = UI_EVT_FACEBOX;
    evt.facebox = *(const ev_ui_facebox_t *)e->data;
    ui_evt_push(&evt);
    return 0;
}

static int on_ntp_result(const event_t *e, void *ud)
{
    (void)ud;
    ui_evt_t evt;
    memset(&evt, 0, sizeof(evt));
    evt.kind = UI_EVT_NTP_RESULT;
    evt.ntp = *(const ev_ntp_result_t *)e->data;
    ui_evt_push(&evt);
    return 0;
}

static int on_hint_clear(const event_t *e, void *ud)
{
    (void)e;
    (void)ud;
    ui_evt_t evt;
    memset(&evt, 0, sizeof(evt));
    evt.kind = UI_EVT_HINT_CLEAR;
    ui_evt_push(&evt);
    return 0;
}

/* ---- web 上位机账号(设备管理 → Web 管理) ---- */

static int on_web_state(const event_t *e, void *ud)
{
    (void)ud;
    ui_evt_t evt;
    memset(&evt, 0, sizeof(evt));
    evt.kind = UI_EVT_WEB_STATE;
    evt.web_state = *(const ev_web_state_t *)e->data;
    ui_evt_push(&evt);
    return 0;
}

static int on_web_set_result(const event_t *e, void *ud)
{
    (void)ud;
    ui_evt_t evt;
    memset(&evt, 0, sizeof(evt));
    evt.kind = UI_EVT_WEB_SET_RESULT;
    evt.web_set_result = *(const ev_web_set_result_t *)e->data;
    ui_evt_push(&evt);
    return 0;
}

/* 人脸质量判定 → 拍摄页实时提示(可拍/太糊/太小;主页等页面忽略) */
static int on_vision_quality(const event_t *e, void *ud)
{
    (void)ud;
    ui_evt_t evt;
    memset(&evt, 0, sizeof(evt));
    evt.kind = UI_EVT_QUALITY;
    evt.quality = *(const ev_vision_quality_t *)e->data;
    ui_evt_push(&evt);
    return 0;
}

/* 录入结果(人脸录入/清除/删除)→ 用户编辑页刷新与弹窗 */
static int on_enroll_result(const event_t *e, void *ud)
{
    (void)ud;
    ui_evt_t evt;
    memset(&evt, 0, sizeof(evt));
    evt.kind = UI_EVT_ENROLL_RESULT;
    evt.enroll = *(const ev_enroll_result_t *)e->data;
    ui_evt_push(&evt);
    return 0;
}

/* 录入中间进度(指纹两次按压)→ 用户编辑页提示 */
static int on_enroll_progress(const event_t *e, void *ud)
{
    (void)ud;
    ui_evt_t evt;
    memset(&evt, 0, sizeof(evt));
    evt.kind = UI_EVT_ENROLL_PROGRESS;
    evt.progress = *(const ev_enroll_progress_t *)e->data;
    ui_evt_push(&evt);
    return 0;
}

/* 网络配置应用结果 → 网络配置页弹窗 */
static int on_net_cfg_result(const event_t *e, void *ud)
{
    (void)ud;
    ui_evt_t evt;
    memset(&evt, 0, sizeof(evt));
    evt.kind = UI_EVT_NET_CFG_RESULT;
    evt.net_cfg_result = *(const ev_net_cfg_result_t *)e->data;
    ui_evt_push(&evt);
    return 0;
}

static int on_wifi_scan_done(const event_t *e, void *ud)
{
    (void)ud;
    ui_evt_t evt;
    memset(&evt, 0, sizeof(evt));
    evt.kind = UI_EVT_WIFI_SCAN;
    evt.wifi_scan.ok = ((const ev_wifi_scan_done_t *)e->data)->ok;
    evt.wifi_scan.count = ((const ev_wifi_scan_done_t *)e->data)->count;
    ui_evt_push(&evt);
    return 0;
}

/* OTA 升级状态机一拍 → 关于设备页(新版本/进度/暂存终态) */
static int on_ota_update(const event_t *e, void *ud)
{
    (void)ud;
    ui_evt_t evt;
    memset(&evt, 0, sizeof(evt));
    evt.kind = UI_EVT_OTA_STATUS;
    evt.ota = *(const ev_ota_update_t *)e->data;
    ui_evt_push(&evt);
    return 0;
}

/* broker 连接状态 → 关于设备页(检查更新按钮可用性) */
static int on_mqtt_state(const event_t *e, void *ud)
{
    (void)ud;
    ui_evt_t evt;
    memset(&evt, 0, sizeof(evt));
    evt.kind = UI_EVT_MQTT_STATE;
    evt.mqtt_state = *(const ev_mqtt_state_t *)e->data;
    ui_evt_push(&evt);
    return 0;
}

/* 相机断流(capture)→ 主页/拍摄页:提示「摄像头未就绪」+ 预览清半透明白 */
static int on_capture_state(const event_t *e, void *ud)
{
    (void)ud;
    ui_evt_t evt;
    memset(&evt, 0, sizeof(evt));
    evt.kind = UI_EVT_CAPTURE;
    evt.cam_ready = ((const ev_capture_state_t *)e->data)->ready;
    ui_evt_push(&evt);
    return 0;
}

/* 看门狗处置结果 → 主页故障提示(识别/门锁/存储;其余服务主页不提示) */
static int on_service_state(const event_t *e, void *ud)
{
    (void)ud;
    ui_evt_t evt;
    memset(&evt, 0, sizeof(evt));
    evt.kind = UI_EVT_SERVICE_STATE;
    evt.svc = *(const ev_sys_service_state_t *)e->data;
    ui_evt_push(&evt);
    return 0;
}

/* 亮度:唯一不进 ui_events 队列的入站订阅——执行对象是背光 sysfs(非
 * LVGL,总线线程安全,纪律只禁 LVGL),且要求即时生效;入队会平白多一拍。
 * 持久化与生效解耦:发布方(滑条页/web)自行 cfg_set,这里只管写硬件 */
static int on_brightness(const event_t *e, void *ud)
{
    (void)ud;
    (void)display_backlight_set(((const ev_brightness_t *)e->data)->pct);
    return 0;
}

/* 前置:设备数据回执的 handler 与出站函数同段(排在 bridge_init 之后) */
static int on_data_op_result(const event_t *e, void *ud);

void bridge_init(void)
{
    event_bus_subscribe(EV_VISION_FACE_BOX, on_face_box, NULL);
    event_bus_subscribe(EV_VISION_FACE_LOST, on_face_lost, NULL);
    event_bus_subscribe(EV_AUTH_RESULT, on_auth_result, NULL);
    event_bus_subscribe(EV_UI_HINT, on_hint, NULL);
    event_bus_subscribe(EV_UI_GOTO_PAGE, on_goto_page, NULL);
    event_bus_subscribe(EV_UI_BRIGHTNESS, on_brightness, NULL);
    event_bus_subscribe(EV_UI_ASK_UID, on_ask_uid, NULL);
    event_bus_subscribe(EV_UI_INPUT_PWD, on_input_pwd, NULL);
    event_bus_subscribe(EV_UI_PICK_METHOD, on_pick_method, NULL);
    event_bus_subscribe(EV_UI_RESULT, on_result, NULL);
    event_bus_subscribe(EV_UI_HINT_CLEAR, on_hint_clear, NULL);
    event_bus_subscribe(EV_UI_FACEBOX, on_facebox, NULL);
    event_bus_subscribe(EV_NET_NTP_RESULT, on_ntp_result, NULL);
    event_bus_subscribe(EV_NET_WEB_STATE, on_web_state, NULL);
    event_bus_subscribe(EV_NET_WEB_SET_RESULT, on_web_set_result, NULL);
    event_bus_subscribe(EV_ENROLL_RESULT, on_enroll_result, NULL);
    event_bus_subscribe(EV_ENROLL_PROGRESS, on_enroll_progress, NULL);
    event_bus_subscribe(EV_VISION_QUALITY, on_vision_quality, NULL);
    event_bus_subscribe(EV_NET_CFG_RESULT, on_net_cfg_result, NULL);
    event_bus_subscribe(EV_WIFI_SCAN_DONE, on_wifi_scan_done, NULL);
    event_bus_subscribe(EV_CAPTURE_STATE, on_capture_state, NULL);
    event_bus_subscribe(EV_SYS_SERVICE_STATE, on_service_state, NULL);
    event_bus_subscribe(EV_NET_OTA_UPDATE, on_ota_update, NULL);
    event_bus_subscribe(EV_MQTT_STATE, on_mqtt_state, NULL);
    event_bus_subscribe(EV_SYS_DATA_OP_RESULT, on_data_op_result, NULL);
    DG_LOGI("[BRIDGE]", "事件桥就绪(23 订阅)");
}

void bridge_btn(const ev_ui_btn_t *btn)
{
    if (btn)
        EVENT_BUS_PUBLISH(EV_UI_BTN, btn);
}

void bridge_touch(void)
{
    EVENT_BUS_PUBLISH_EMPTY(EV_UI_TOUCH);
}

void bridge_busy(bool busy)
{
    ev_ui_busy_t ev = { .busy = busy };
    EVENT_BUS_PUBLISH(EV_UI_BUSY, &ev);
}

void bridge_uid_submit(const char *uid)
{
    ev_text_input_t in;
    memset(&in, 0, sizeof(in));
    in.kind = DG_INPUT_UID;
    snprintf(in.text, sizeof(in.text), "%s", uid ? uid : "");
    EVENT_BUS_PUBLISH(EV_UI_TEXT_INPUT, &in);
}

void bridge_pwd_submit(const char *uid, const char *pwd)
{
    ev_text_input_t in;
    memset(&in, 0, sizeof(in));
    in.kind = DG_INPUT_PWD;
    snprintf(in.uid, sizeof(in.uid), "%s", uid ? uid : "");
    snprintf(in.text, sizeof(in.text), "%s", pwd ? pwd : "");
    EVENT_BUS_PUBLISH(EV_UI_TEXT_INPUT, &in);
}

void bridge_method_pick(int32_t method)
{
    ev_method_pick_t mp = { .method = method };
    EVENT_BUS_PUBLISH(EV_UI_METHOD_PICK, &mp);
}

void bridge_cancel(void)
{
    ev_ui_btn_t b = { .btn = DG_BTN_BACK };
    EVENT_BUS_PUBLISH(EV_UI_BTN, &b);
}

/* ---- web 上位机账号:动作经 net 模块,UI 不碰凭据存储 ---- */

void bridge_web_state_req(void)
{
    EVENT_BUS_PUBLISH_EMPTY(EV_NET_WEB_STATE_REQ);
}

void bridge_web_set(const char *user, const char *pwd)
{
    ev_web_set_t req;
    memset(&req, 0, sizeof(req));
    snprintf(req.user, sizeof(req.user), "%s", user ? user : "");
    snprintf(req.pwd, sizeof(req.pwd), "%s", pwd ? pwd : "");
    EVENT_BUS_PUBLISH(EV_NET_WEB_SET, &req);
}

/* ---- 设备/网络/录入动作(C4 收口:页面零 EVENT_BUS_PUBLISH) ---- */

void bridge_ntp_sync(void)
{
    ev_ntp_trigger_t ev = { .manual = true };
    EVENT_BUS_PUBLISH(EV_NET_NTP_TRIGGER, &ev);
}

void bridge_reboot(int32_t delay_ms)
{
    const ev_sys_reboot_t ev = { .delay_ms = delay_ms };
    EVENT_BUS_PUBLISH(EV_SYS_REBOOT, &ev);
}

void bridge_brightness(int32_t pct)
{
    const ev_brightness_t ev = { .pct = pct };
    EVENT_BUS_PUBLISH(EV_UI_BRIGHTNESS, &ev);
}

void bridge_net_cfg_set(const char *net_if, bool is_static, const char *ip,
                        const char *mask, const char *gw)
{
    ev_net_cfg_set_t ev;
    memset(&ev, 0, sizeof(ev));
    snprintf(ev.net_if, sizeof(ev.net_if), "%s", net_if ? net_if : "auto");
    ev.is_static = is_static;
    snprintf(ev.ip, sizeof(ev.ip), "%s", ip ? ip : "");
    snprintf(ev.mask, sizeof(ev.mask), "%s", mask ? mask : "");
    snprintf(ev.gw, sizeof(ev.gw), "%s", gw ? gw : "");
    EVENT_BUS_PUBLISH(EV_NET_CFG_SET, &ev);
}

/* ---- 设备数据维护(2026-10-11) ---- */

static int on_data_op_result(const event_t *e, void *ud)
{
    (void)ud;
    ui_evt_t evt;
    memset(&evt, 0, sizeof(evt));
    evt.kind = UI_EVT_DATA_OP_RESULT;
    evt.data_op = *(const ev_sys_data_op_t *)e->data;
    ui_evt_push(&evt);
    return 0;
}

void bridge_data_op(int32_t op)
{
    ev_sys_data_op_t req = { .op = op, .err = 0 };
    EVENT_BUS_PUBLISH(EV_SYS_DATA_OP, &req);
}

bool bridge_fp_notice_take(int32_t *out)
{
    return fp_sync_take_notice(out);
}

uint32_t bridge_enroll_request(const char *uid, int32_t kind)
{
    return bridge_enroll_request_arg(uid, kind, 0);
}

/* seq 进程内自增(同秒内连发也不撞;时间戳口径会让取消+重发拿到同 seq) */
static uint32_t s_enroll_seq;

uint32_t bridge_enroll_request_arg(const char *uid, int32_t kind, int32_t arg)
{
    ev_enroll_request_t ev;
    memset(&ev, 0, sizeof(ev));
    snprintf(ev.user_id, sizeof(ev.user_id), "%s", uid ? uid : "");
    ev.kind = kind;
    ev.arg = arg;
    ev.seq = ++s_enroll_seq;
    EVENT_BUS_PUBLISH(EV_ENROLL_REQUEST, &ev);
    return ev.seq;
}
