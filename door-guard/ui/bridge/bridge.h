/*
 * bridge.h — UI 桥接层:六层里唯一允许触碰后端的入口(学自 ESP32 ovs)
 *
 * 分层契约:
 *   pages/     纯视图,只建控件 + setter,不 include 任何后端头
 *   presenter/ 业务胶水:经 bridge 发动作/拉快照,经 navigator 切页
 *   bridge/    本层:封装 event_bus 动作发布、后端快照读取、_() 取文案
 *
 * 页面/presenter 只 include 本头;后端头(events/storage/cfg)只有
 * bridge.c 出现——后端变化只改 bridge,不动 UI。
 */
#ifndef DG_BRIDGE_H
#define DG_BRIDGE_H

#include <stdbool.h>

#include "i18n.h"          /* _(label) 取文案(未命中回退原文) */
#include "ui_events.h"
#include "events.h"        /* ev_ui_btn_t / ev_goto_page_t 等契约结构 */

#ifdef __cplusplus
extern "C" {
#endif

/* ---- 初始化:订阅后端事件 → ui_events 队列(一次即可) ---- */
void bridge_init(void);

/* ---- 动作(→ event_bus,服务层统一决策) ----
 * C4 收口(2026-09-28):页面零 EVENT_BUS_PUBLISH,出站一律经本层 */
void bridge_btn(const ev_ui_btn_t *btn);      /* 页面按钮请求(返回/验证…) */
void bridge_touch(void);                      /* 待机页触摸唤醒请求 */

/** 前台耗时操作开始/结束(true = 开始):期间 FSM 暂停无操作倒计时,以免
 *  用户正在录入/拍摄时被菜单超时踢回主页。必须成对,页面 destroy 补释放 */
void bridge_busy(bool busy);

/* 验证流程回执(弹窗回调 → 服务层;uid 仅密码方式需要) */
void bridge_uid_submit(const char *uid);      /* ID 输入框确认 */
void bridge_pwd_submit(const char *uid, const char *pwd); /* 密码框确认 */
void bridge_method_pick(int32_t method);      /* 方式选择 */
void bridge_cancel(void);                     /* 弹窗取消 → 放弃当前验证流程 */

/* 设备管理页:手动 NTP 校时 / 设备重启(延迟 ms,让提示先落地) */
void bridge_ntp_sync(void);
void bridge_reboot(int32_t delay_ms);

/** 屏幕背光亮度(0~100):EV_UI_BRIGHTNESS → bridge 即写 display 原语。
 *  只管生效;持久化由调用方先/后 cfg_set("brightness") */
void bridge_brightness(int32_t pct);

/** 网络配置应用(网卡族 + 静态/DHCP + IP/掩码/网关;结果经 UI_EVT_NET_CFG 回流) */
void bridge_net_cfg_set(const char *net_if, bool is_static, const char *ip,
                        const char *mask, const char *gw);

/** 录入请求(拍摄页「拍摄」=DG_ENROLL_FACE;编辑页「删除用户」=
 *  DG_ENROLL_DELETE;seq 由桥生成,回执经 UI_EVT_ENROLL_RESULT 回流)。
 *  @return 本次请求 seq */
uint32_t bridge_enroll_request(const char *uid, int32_t kind);
/** 带 kind 专用参数的录入请求(指纹删单枚:arg = page_id;其余 kind 填 0)。
 *  @return 本次请求 seq(进度/结果事件原样带回,UI 据此丢弃陈旧回执) */
uint32_t bridge_enroll_request_arg(const char *uid, int32_t kind, int32_t arg);

/** 设备数据维护(设备管理 → 关于设备 → 设备数据;2026-10-11)。四个破坏性
 *  op(op 见 dg_data_op_t),调用方**必须先二次确认**;回执经
 *  UI_EVT_DATA_OP_RESULT 回流(按 op 配对)。 */
void bridge_data_op(int32_t op);

/** 指纹两侧数量检查的待告知(fp_sync)——开机检查可能早于 UI 就绪,而
 *  event_bus 不回放,所以这条通知走「拉」:UI 泵里轮询,取走即清。
 *  @return true = *out 有效(fp_sync_notice_t 之一) */
bool bridge_fp_notice_take(int32_t *out);

/* Web 管理页:状态查询 + 账号/口令修改。
 * 凭据只由 net 模块读写(UI 不碰存储),动作走事件、结果经
 * UI_EVT_WEB_STATE / UI_EVT_WEB_SET_RESULT 回来。 */
void bridge_web_state_req(void);              /* 请 net 回报一次状态快照 */
void bridge_web_set(const char *user, const char *pwd); /* user 空串 = 只改口令 */

/* ---- 数据快照(presenter 拉取式刷新用) ---- */
/* cfg 快照经 cfg_get();用户/日志列表经 storage——随页迁移逐步收口到本层 */

#ifdef __cplusplus
}
#endif

#endif /* DG_BRIDGE_H */
