/*
 * net_cfg.c — 网络配置应用实现(静态 IP / DHCP)
 *
 * 与 dhcpcd 的协调(板上实测:dhcpcd 常驻,S41dhcpcd 开机拉起):
 *   - 静态:先 `dhcpcd -x <if>` 释放并把接口移出 dhcpcd 管理——否则 dhcpcd
 *     会按租约周期覆盖掉手动地址;失败容忍(dhcpcd 未跑时 -x 报 not running)。
 *   - 回 DHCP:清掉静态残留后 `dhcpcd -n <if>` 触发重新获取;主进程不在
 *     (异常态)才补一个后台实例。
 * 全部地址参数过 inet_pton 校验后才拼命令,无注入面。
 */
#include "net_cfg.h"

#include <arpa/inet.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netinet/in.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#include "cfg.h"
#include "dg_log.h"
#include "net_info.h"

static const char *TAG = "[NETCFG]";

/* 互斥:web 触发与开机装配并发时排队而非交叉下命令 */
static pthread_mutex_t s_apply_mu = PTHREAD_MUTEX_INITIALIZER;

/* 点分 → in_addr;仅 AF_INET 点分十进制(拒绝 "1.2.3" 等缩写,inet_aton 收
 * 十六进制/缩写,这里用 inet_pton 收紧) */
static bool parse_ipv4(const char *s, struct in_addr *out)
{
    if (!s || !s[0])
        return false;
    return inet_pton(AF_INET, s, out) == 1;
}

int net_cfg_mask_plen(const char *mask)
{
    struct in_addr a;
    if (!parse_ipv4(mask, &a))
        return DG_ERR_PARAM;
    uint32_t v = ntohl(a.s_addr);
    if (v == 0)
        return DG_ERR_PARAM;                 /* 0.0.0.0 不是合法掩码 */
    if (v == 0xFFFFFFFFu)
        return 32;                           /* 全 1:popcount 循环全跑,提前短路 */
    /* 连续性:高 1 低 0 ⟺ v + 最低置位位回绕到 0(掩码即 -2^k 的补码);
     * 反例 0xFF00FF00:加最低位 0x100 得 0xFF010000 ≠ 0 → 拒 */
    if ((uint32_t)(v + (v & (~v + 1u))) != 0)
        return DG_ERR_PARAM;
    int n = 0;
    while (v) {
        v <<= 1;
        n++;
    }
    return n;
}

int net_cfg_validate(const net_cfg_req_t *r)
{
    if (!r)
        return DG_ERR_PARAM;
    if (!r->is_static)
        return DG_OK;                        /* DHCP 不带地址参数 */

    struct in_addr a;
    if (!parse_ipv4(r->ip, &a))
        return DG_ERR_PARAM;
    uint32_t host = ntohl(a.s_addr);
    if (host == 0 || (host >> 24) == 127 || (host & 0xFFFF0000u) == 0xA9FE0000u)
        return DG_ERR_PARAM;                 /* 0.0.0.0 / 环回 / 链路本地无意义 */
    if (net_cfg_mask_plen(r->mask) < 1)
        return DG_ERR_PARAM;
    if (r->gw[0]) {                          /* 网关可选:空 = 不配默认路由 */
        if (!parse_ipv4(r->gw, &a) || a.s_addr == 0)
            return DG_ERR_PARAM;
    }
    return DG_OK;
}

int net_cfg_rank_pick(const char (*names)[16], const unsigned *flags,
                      size_t n, const char *def_owner)
{
    int first_up = -1, first_running = -1;
    for (size_t i = 0; i < n; i++) {
        if (def_owner && def_owner[0] && strcmp(names[i], def_owner) == 0)
            return (int)i;                    /* ① 默认路由属主(真实出口) */
        if (first_up < 0)
            first_up = (int)i;                /* ③ 兜底候选:首个 UP */
        if (first_running < 0 && (flags[i] & IFF_RUNNING))
            first_running = (int)i;           /* ② 载波在位候选 */
    }
    if (first_up < 0)
        return DG_ERR_NOT_FOUND;
    return first_running >= 0 ? first_running : first_up;
}

bool net_cfg_if_matches(const char *name, const char *family)
{
    if (!name || !name[0])
        return false;
    if (!family || !family[0] || strcmp(family, "auto") == 0)
        return true;
    if (strcmp(family, "eth") == 0)
        return strncmp(name, "eth", 3) == 0;
    if (strcmp(family, "wifi") == 0)
        return strcmp(name, "wlan0") == 0;   /* wlan1=p2p 副口,永不做配置目标 */
    return false;                            /* 未知族值:过滤到空,apply 明确报错 */
}

int net_cfg_dup_scan(const char (*names)[16], const char (*ips)[16],
                     size_t n, const char *target_if, const char *ip)
{
    if (!names || !ips || !target_if || !ip || !ip[0])
        return DG_ERR_PARAM;
    for (size_t i = 0; i < n; i++) {
        if (!ips[i][0])
            continue;
        if (strcmp(names[i], target_if) == 0)
            continue;                        /* 目标口自持=幂等重放,放行 */
        if (strcmp(ips[i], ip) == 0)
            return (int)i;
    }
    return DG_ERR_NOT_FOUND;
}

/* 多口互斥命令计划(纯函数,判定表在 test_net_info N8)。wifi 分支的
 * enable_network all + reconnect 是 2026-12-12 修复的重点:eth 分支会
 * `wpa_cli disconnect`,supplicant 此后停在 DISCONNECTED;只把 wlan0 up
 * 回来不会自己重连,用户看到「切回无线后已存 WiFi 不自动连接」。 */
int net_cfg_exclusive_plan(const char *family, char *out, size_t cap)
{
    if (!out || cap == 0)
        return DG_ERR_PARAM;
    out[0] = '\0';
    if (!family || !family[0] || strcmp(family, "auto") == 0)
        return DG_OK;                        /* auto 不干预 */
    const char *plan;
    if (strcmp(family, "eth") == 0) {
        plan = "/usr/sbin/wpa_cli -i wlan0 disconnect >/dev/null 2>&1; "
               "dhcpcd -x wlan0 >/dev/null 2>&1; "
               "ip addr flush dev wlan0 >/dev/null 2>&1; "
               "ip link set eth0 up >/dev/null 2>&1; "
               "ip link set eth1 up >/dev/null 2>&1";
    } else if (strcmp(family, "wifi") == 0) {
        plan = "ip link set eth0 down >/dev/null 2>&1; "
               "ip link set eth1 down >/dev/null 2>&1; "
               "ip link set wlan0 up >/dev/null 2>&1; "
               "/usr/sbin/wpa_cli -i wlan0 enable_network all >/dev/null 2>&1; "
               "/usr/sbin/wpa_cli -i wlan0 reconnect >/dev/null 2>&1";
    } else {
        return DG_ERR_PARAM;                 /* 未知族:不猜、不下命令 */
    }
    int n = snprintf(out, cap, "%s", plan);
    if (n < 0 || (size_t)n >= cap) {
        out[0] = '\0';
        return DG_ERR_PARAM;                 /* 截断即失败,绝不执行半条命令 */
    }
    return DG_OK;
}

/* 多口互斥(L3 级,2026-12-12 拍板):eth → 压下 wifi 侧(wpa_cli
 * disconnect + dhcpcd -x + flush,并把 eth 确保 UP);wifi → 压下 eth0/eth1
 * 并重新关联已存网络;auto → 不干预。应用时与开机装配时都执行;目标族
 * 不在位**不拒绝**(拍板:允许+强提示),由 UI/web 提示层负责警告。
 * 命令字面量全部常量,无注入面 */
static void enforce_exclusive(const char *family)
{
    char cmd[512];
    int rc = net_cfg_exclusive_plan(family, cmd, sizeof(cmd));
    if (rc != DG_OK) {
        DG_LOGW(TAG, "互斥计划生成失败(族=%s, rc=%d),跳过",
                family ? family : "", rc);
        return;
    }
    if (!cmd[0])
        return;                              /* auto/空:不干预 */
    system(cmd);
    if (strcmp(family, "eth") == 0)
        DG_LOGI(TAG, "互斥:有线模式,wifi 侧已断开");
    else if (strcmp(family, "wifi") == 0)
        DG_LOGI(TAG, "互斥:wifi 模式,有线口已 down,已请求重连已存网络");
}

/* 应用目标接口:网卡族过滤(net_cfg_if_matches,2026-12-12)→ rank_pick 三级
 * 规则——**不要求已拿到地址**(静态配置的首次应用/开机恢复恰恰发生在"接口
 * 还没地址"时;但要求真实出口或载波在位)。
 * v4 wifi 实测坑(2026-12-11):eth0/eth1 恒 UP(无载波)且 ifindex 排在
 * wlan0 之前,旧"首个 UP"规则会选中空口——静态配置打错网卡永不生效 */
#define PICK_MAX 16
static int pick_ifname(char *out, size_t cap)
{
    struct ifaddrs *ifa = NULL;
    if (getifaddrs(&ifa) != 0)
        return DG_ERR_IO;

    char names[PICK_MAX][16];
    unsigned flags[PICK_MAX];
    size_t n = 0;
    for (struct ifaddrs *p = ifa; p && n < PICK_MAX; p = p->ifa_next) {
        if (!p->ifa_name)
            continue;
        if ((p->ifa_flags & IFF_LOOPBACK) || !(p->ifa_flags & IFF_UP))
            continue;
        snprintf(names[n], sizeof(names[n]), "%s", p->ifa_name);
        flags[n] = p->ifa_flags;
        n++;
    }
    freeifaddrs(ifa);

    /* 网卡族过滤(2026-12-12):用户显式选 有线/WiFi 时只在族内选——配置打给
     * 谁 从源头定死,不再依赖隐式选口;族内无候选 → 明确报错,绝不静默回落
     * 到别的族(用户选 WiFi 而配到 eth0 是本特性要消灭的冲突) */
    const dg_cfg_t *cfg = cfg_get();
    const char *family = (cfg && cfg->net_if[0]) ? cfg->net_if : "auto";
    char fnames[PICK_MAX][16];
    unsigned fflags[PICK_MAX];
    size_t fn = 0;
    for (size_t i = 0; i < n; i++) {
        if (!net_cfg_if_matches(names[i], family))
            continue;
        /* memcpy 而非 snprintf:源已定长 16,gcc -O2 下 format-truncation
         * 启发式仍误报 255 字节;显式有界拷贝让告警无从谈起 */
        size_t sl = strnlen(names[i], sizeof(fnames[fn]) - 1);
        memcpy(fnames[fn], names[i], sl);
        fnames[fn][sl] = '\0';
        fflags[fn] = flags[i];
        fn++;
    }
    if (fn == 0) {
        DG_LOGW(TAG, "无可用接口(网卡选择=%s 无候选)", family);
        return DG_ERR_NOT_FOUND;
    }

    char owner[64] = "";
    (void)net_info_default_route_ifname(owner, sizeof(owner));
    int idx = net_cfg_rank_pick(fnames, fflags, fn, owner);
    if (idx < 0) {
        DG_LOGW(TAG, "无可用接口(网线未插?)");
        return DG_ERR_NOT_FOUND;
    }
    snprintf(out, cap, "%s", fnames[idx]);
    return DG_OK;
}

/* 应用主体(持锁调用)。成功返回 DG_OK 并经 out_result 回实际地址 */
static int apply_locked(const net_cfg_req_t *r, net_info_addr_t *out_result)
{
    /* 多口互斥先于一切地址动作(压下另一侧后,dup_scan 扫到的是互斥后的
     * 干净状态;auto 族不干预) */
    {
        const dg_cfg_t *c = cfg_get();
        enforce_exclusive(c && c->net_if[0] ? c->net_if : "auto");
    }

    char ifname[16];
    if (pick_ifname(ifname, sizeof(ifname)) != DG_OK) {
        DG_LOGW(TAG, "无可用接口(网线未插?),配置不生效");
        return DG_ERR_NOT_FOUND;
    }

    /* 多口同网段防护(2026-12-11):目标 IP 已被其他口持有 → 拒绝。
     * 场景:插线 eth0 拿 DHCP 成为主口后,用户经 UI 静态 .50 会被三级选口
     * 打给 eth0,而 wlan0 仍被 dhcpcd.conf 静态块钉在 .50 → 同 L2 双口同
     * IP,ARP 漂移连接抽风。拒绝后配置已持久化(network_request 先存后用),
     * 拔线/改址后由开机装配或再次手动应用接管 */
    if (r->is_static) {
        char dnames[PICK_MAX][16] = {{0}};
        char dips[PICK_MAX][16] = {{0}};
        size_t dn = 0;
        struct ifaddrs *dup_ifa = NULL;
        if (getifaddrs(&dup_ifa) == 0) {
            for (struct ifaddrs *p = dup_ifa; p && dn < PICK_MAX;
                 p = p->ifa_next) {
                if (!p->ifa_name || !p->ifa_addr ||
                    p->ifa_addr->sa_family != AF_INET)
                    continue;
                if (p->ifa_flags & IFF_LOOPBACK)
                    continue;
                char tip[16];                        /* IPv4 点分最长 15+NUL */
                if (inet_ntop(AF_INET,
                              &((struct sockaddr_in *)p->ifa_addr)->sin_addr,
                              tip, sizeof(tip)) == NULL)
                    continue;
                snprintf(dnames[dn], sizeof(dnames[dn]), "%s", p->ifa_name);
                snprintf(dips[dn], sizeof(dips[dn]), "%s", tip);
                dn++;
            }
            freeifaddrs(dup_ifa);
        }
        int dup_idx = net_cfg_dup_scan((const char (*)[16])dnames,
                                       (const char (*)[16])dips, dn,
                                       ifname, r->ip);
        if (dup_idx >= 0) {
            DG_LOGW(TAG, "拒绝应用:IP %s 已被 %s 占用(多口同网段冲突防护)",
                    r->ip, dnames[dup_idx]);
            return DG_ERR_STATE;
        }
    }

    char cmd[256];
    if (r->is_static) {
        int plen = net_cfg_mask_plen(r->mask);
        if (plen < 1)
            return DG_ERR_PARAM;
        /* dhcpcd -x 释放租约并移出管理(未跑时容忍失败);掩码以前缀写入 */
        snprintf(cmd, sizeof(cmd),
                 "dhcpcd -x %s >/dev/null 2>&1; "
                 "ip addr flush dev %s; "
                 "ip addr add %s/%d dev %s && ip link set %s up",
                 ifname, ifname, r->ip, plen, ifname, ifname);
        if (r->gw[0])
            snprintf(cmd + strlen(cmd), sizeof(cmd) - strlen(cmd),
                     " && ip route replace default via %s dev %s", r->gw, ifname);
    } else {
        snprintf(cmd, sizeof(cmd),
                 "dhcpcd -x %s >/dev/null 2>&1; "
                 "ip addr flush dev %s; ip link set %s up; "
                 "if pidof dhcpcd >/dev/null 2>&1; then dhcpcd -n %s; "
                 "else dhcpcd -b -q %s >/dev/null 2>&1; fi",
                 ifname, ifname, ifname, ifname, ifname);
    }

    DG_LOGI(TAG, "应用网络配置(%s %s): %s",
            r->is_static ? "static" : "dhcp", ifname, cmd);
    int st = system(cmd);
    if (st != 0) {
        DG_LOGW(TAG, "配置命令失败(exit=%d)", st);
        return DG_ERR_NETWORK;
    }

    /* 回读实际生效地址,顺手把结果交给调用方发事件 */
    net_info_addr_t got;
    net_info_read(&got);
    if (out_result)
        *out_result = got;
    if (r->is_static && strcmp(got.ip, r->ip) != 0) {
        DG_LOGW(TAG, "静态地址未生效(现 %s)", got.ip);
        return DG_ERR_NETWORK;
    }
    return DG_OK;
}

int net_cfg_apply(const net_cfg_req_t *r, net_info_addr_t *out_result)
{
    int vrc = net_cfg_validate(r);
    if (vrc != DG_OK)
        return vrc;

    pthread_mutex_lock(&s_apply_mu);
    int rc = apply_locked(r, out_result);
    pthread_mutex_unlock(&s_apply_mu);
    return rc;
}

int net_cfg_apply_saved(void)
{
    const dg_cfg_t *cfg = cfg_get();
    if (!cfg)
        return DG_OK;

    /* 互斥装配先于地址来源(2026-12-12):开机即把非目标侧压下,静态/DHCP
     * 都执行——这是 wifi 模式下有线口不再拿地址的唯一开机保障 */
    enforce_exclusive(cfg->net_if[0] ? cfg->net_if : "auto");

    if (strcmp(cfg->net_mode, "static") != 0)
        return DG_OK;                        /* dhcp/未知:交给 S41dhcpcd */

    net_cfg_req_t r;
    memset(&r, 0, sizeof(r));
    r.is_static = true;
    snprintf(r.net_if, sizeof(r.net_if), "%s",
             cfg->net_if[0] ? cfg->net_if : "auto");
    snprintf(r.ip, sizeof(r.ip), "%s", cfg->net_ip);
    snprintf(r.mask, sizeof(r.mask), "%s", cfg->net_mask);
    snprintf(r.gw, sizeof(r.gw), "%s", cfg->net_gw);
    DG_LOGI(TAG, "开机恢复静态配置(%s/%s 网关 %s)", r.ip, r.mask,
            r.gw[0] ? r.gw : "无");
    return net_cfg_apply(&r, NULL);
}
