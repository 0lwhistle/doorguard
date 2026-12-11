/*
 * dg_popup.h — 统一弹窗(spec-ui §1:success/fail/input/choice)
 *
 * 纪律(spec-auth-business §5):任意时刻只有一个弹窗;新弹窗自动关闭旧的。
 * success/fail 自带自动关闭定时;回调在关闭时触发(UI 层消费)。
 */
#ifndef DG_POPUP_H
#define DG_POPUP_H

#include "lvgl.h"
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/** 成功弹窗(绿,timeout_ms 后自动关闭;cb 在关闭时调用,可为 NULL) */
void dg_popup_success(const char *text, uint32_t timeout_ms, void (*on_close)(void *), void *ud);

/** 失败弹窗(红,同上) */
void dg_popup_fail(const char *text, uint32_t timeout_ms, void (*on_close)(void *), void *ud);

/** 输入弹窗配置(spec-ui §6:键盘、限长、合法性校验) */
typedef struct {
    const char *title;              /**< 已 _() 的标题 */
    bool        mask_text;          /**< 密码:显示 * */
    bool        start_alpha;        /**< 键盘初始页:false=数字(ID/密码) true=字母(姓名) */
    uint16_t    max_len;            /**< 输入上限(0 = 不额外限制) */
    const char *initial;            /**< 预填文本(NULL/空 = 空输入;编辑现值用) */
    /** 显示格式化(可选,点号固定类输入用):每次键入/删除后、预填时对
     *  缓冲就地重排(如 dg_ipv4_autodot 自动插点号,用户只敲数字) */
    void (*format)(char *buf, size_t cap);
    /** 合法性校验:返回 NULL 通过;非 NULL 为**已翻译**的错误文案,
     *  弹窗内红字提示且不提交(用户可继续修改) */
    const char *(*validate)(const char *text);
    void (*on_confirm)(void *ud, const char *text);   /**< 校验通过才回调 */
    void (*on_cancel)(void *ud);
    void *ud;
} dg_popup_input_cfg_t;

/** 输入弹窗(标题 + textarea + 屏幕键盘;确认前跑 validate) */
void dg_popup_input(const dg_popup_input_cfg_t *cfg);

/** 选择弹窗(标题 + 横排选项;on_pick 携选项下标) */
void dg_popup_choice(const char *title, const char *const *options, int cnt,
                     void (*on_pick)(void *ud, int idx),
                     void (*on_cancel)(void *ud), void *ud);

/** 选择弹窗扩展:red_mask 置位的选项以红底(破坏性动作)呈现,
 *  bit n = 第 n 个选项红色;其余行为同 dg_popup_choice */
void dg_popup_choice_ex(const char *title, const char *const *options, int cnt,
                        uint32_t red_mask, void (*on_pick)(void *ud, int idx),
                        void (*on_cancel)(void *ud), void *ud);

/** 详情确认弹窗:标题 + 正文 + 确定(可选红色破坏性)。
 *  长说明/括号补充放正文换行,不要塞进按钮或标题(2026-12-12 用户要求)。 */
void dg_popup_detail(const char *title, const char *body, bool danger,
                     void (*on_ok)(void *ud), void *ud);

/** 多选弹窗配置(验证方式等「多开多关」场景,2026-10-04) */
typedef struct {
    const char *title;              /**< 已 _() 的标题 */
    const char *const *items;       /**< 选项文本(已 _();未启用项调用方自行附注) */
    const bool *enabled;            /**< 逐项可否勾选(false = 灰显不可点) */
    const bool *checked;            /**< 初始勾选态 */
    int cnt;                        /**< 项数(≤8) */
    void (*on_confirm)(void *ud, uint32_t mask);  /**< mask bit n = 第 n 项勾选 */
    void (*on_cancel)(void *ud);
    void *ud;
} dg_popup_multi_cfg_t;

/** 多选弹窗(纵排勾选项 + 确定/取消;未启用项灰显不可点) */
void dg_popup_multi(const dg_popup_multi_cfg_t *cfg);

/** 关闭当前弹窗(若在) */
void dg_popup_close(void);

/** 当前是否有弹窗(spec-auth-business:popup_active 标志) */
bool dg_popup_active(void);

#ifdef __cplusplus
}
#endif

#endif /* DG_POPUP_H */
