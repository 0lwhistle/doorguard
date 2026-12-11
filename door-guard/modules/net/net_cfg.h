/*
 * net_cfg.h — 网络配置应用(静态 IP / DHCP;2026-09-27 web 上位机网络配置)
 *
 * 职责:把 device_config 里的 net_mode/net_ip/net_mask/net_gw 落到主接口上。
 * 读取(实际地址)在 net_info;本模块只管"应用期望配置"。
 *
 * 为什么走 shell 而不是 ioctl:静态/DHCP 两态都要与 dhcpcd 协调(先 -x 释放、
 * 回 DHCP 要 -n 重新纳入管理),ip/dhcpcd 命令是唯一同时覆盖这两件事的路径;
 * 应用入口只有 web(单线程触发)与开机装配,阻塞数百 ms 可接受。
 *
 * 线程契约:net_cfg_apply 阻塞(system,dhcpcd 交互),**不得**在 netcore loop
 * 或 UI 线程调用——web 侧放独立线程,开机装配在 main(应用起来前)同步调。
 */
#ifndef DG_NET_CFG_H
#define DG_NET_CFG_H

#include <stdbool.h>
#include <stddef.h>

#include "err.h"
#include "net_info.h"

#ifdef __cplusplus
extern "C" {
#endif

/** 一次配置请求(网卡族 + mode + 三地址;gw 空串 = 不下发默认路由) */
typedef struct {
    bool is_static;                       /**< false = DHCP */
    char net_if[8];                       /**< 目标网卡族:"auto"(缺省)/"eth"/"wifi" */
    char ip[16];
    char mask[16];
    char gw[16];
} net_cfg_req_t;

/** 点分掩码 → 前缀长度(1~32);格式错/非连续掩码 → DG_ERR_PARAM */
int net_cfg_mask_plen(const char *mask);

/** 请求合法性:DHCP 恒过;静态要求 ip/mask 合法且 mask 连续、gw 空或合法 */
int net_cfg_validate(const net_cfg_req_t *r);

/**
 * 配置目标接口选口规则(纯函数,宿主可测;pick_ifname 的判定核心):
 *  ① def_owner(默认路由属主,见 net_info_default_route_ifname)在候选中 → 选它;
 *  ② 否则首个 UP|RUNNING(载波在位)候选;
 *  ③ 否则首个候选(仅 UP 兜底)。
 * names/flags 同序等长;n=候选数;def_owner 可为 NULL/空串(无默认路由)。
 * 返回选中下标;无候选 → DG_ERR_NOT_FOUND。
 */
int net_cfg_rank_pick(const char (*names)[16], const unsigned *flags,
                      size_t n, const char *def_owner);

/**
 * 网卡族匹配(纯函数,宿主可测;pick_ifname 的族过滤核心):
 * family="auto"/NULL/空串 → 全候选通过;"eth" → eth*;"wifi" → 仅 wlan0
 * (wlan1 是 Seekwave 的 p2p 副口,永不做配置目标);其他族值 → 一律不匹配
 * (防御:未知值等效于过滤到空,apply 明确报错而不是静默回落)。
 */
bool net_cfg_if_matches(const char *name, const char *family);

/**
 * 网卡族互斥命令计划(纯函数,宿主可测;enforce_exclusive 的判定核心):
 *   auto/空 → 空计划;
 *   eth     → 断开并释放 wlan0(WiFi 侧让位);
 *   wifi    → 压下 eth0/eth1 并**重新关联已存网络**——eth 模式的
 *             `wpa_cli disconnect` 会让 supplicant 停在 DISCONNECTED,
 *             切回 WiFi 只 up 接口不会自动连回(2026-12-12 用户实报:
 *             有线→无线后已存 WiFi 不再自动连接)。
 * 计划写入 out(cap 足量);family 非法 → DG_ERR_PARAM,out 置空串。
 */
int net_cfg_exclusive_plan(const char *family, char *out, size_t cap);

/**
 * 重复地址占用判定(纯函数,宿主可测;静态应用的多口同网段防护核心):
 * 在 names/ips 同序候选中找"持有 ip 且接口名 != target_if"的占用者。
 * ips[i] 为各接口当前 IPv4 点分(空串条目跳过)。
 * 返回占用者下标;无占用(含占用者即目标口——幂等重放放行)→ DG_ERR_NOT_FOUND。
 */
int net_cfg_dup_scan(const char (*names)[16], const char (*ips)[16],
                     size_t n, const char *target_if, const char *ip);

/**
 * 应用配置到主接口(阻塞,数秒内返回)。成功后 out_result 带应用后的实际
 * 地址(可为 NULL)。接口不存在/命令失败 → 相应错误码;静态模式下目标 IP
 * 已被其他网口持有 → DG_ERR_STATE(多口同网段冲突防护,2026-12-11)。
 */
int net_cfg_apply(const net_cfg_req_t *r, net_info_addr_t *out_result);

/**
 * 开机装配:cfg net_mode=static 时按持久化配置应用一次;DHCP(默认)不动
 * ——开机配网仍由 rootfs 的 S41dhcpcd 负责,应用只在用户明确选静态时接管。
 */
int net_cfg_apply_saved(void);

#ifdef __cplusplus
}
#endif

#endif /* DG_NET_CFG_H */
