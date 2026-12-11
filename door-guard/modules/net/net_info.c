/*
 * net_info.c — 网络接口只读信息实现
 *
 * 注意点(踩过/易错处):
 *   1. 只认 AF_INET(不碰 IPv6):门禁局域网访问走 IPv4,mDNS A 记录同理;
 *   2. 必须跳过 IFF_LOOPBACK,**并且**要求 IFF_UP——接口 DOWN 时
 *      getifaddrs 仍可能带旧地址(实测 eth0 手动 up 前就是这状态);
 *   3. 169.254.x.x 是链路本地自配地址(无 DHCP 时的残值):通告/显示它
 *      只会让用户白等,直接排除;
 *   4. 外网可达性用 ping 外探(与 ntp_service 同一判据),结果缓存,
 *      避免每次 UI 刷新都 fork 一次 ping;
 *   5. 网关读 /proc/net/route 而不是 netlink dump:内核该表永远反映真实
 *      路由,DHCP/静态两条配网路都覆盖,纯文本解析零依赖(2026-09-27)。
 */
#include "net_info.h"
#include "timeutil.h"

#include <arpa/inet.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netinet/in.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define NET_ONLINE_CACHE_S 15
#define NET_ONLINE_PROBE   "ping -c1 -W2 223.5.5.5 > /dev/null 2>&1"

#define NET_ZERO_ADDR "0.0.0.0"

/* glibc 的 net/if.h 只在 __USE_MISC 下暴露 IFF_LOWER_UP(严格 POSIX 编译
 * 看不到);该位是内核 netlink 标志位的稳定 ABI,自行兜底 */
#ifndef IFF_LOWER_UP
#define IFF_LOWER_UP 0x10000
#endif

int net_info_default_route_ifname(char *out, size_t cap)
{
    if (!out || cap == 0)
        return DG_ERR_PARAM;

    FILE *f = fopen("/proc/net/route", "r");
    if (!f)
        return DG_ERR_IO;

    /* 每行 11 列:Iface Destination Gateway Flags RefCnt Use Metric ...
     * dest=0 的行里取 metric 最小者(metric 是内核选真实出口的依据) */
    char line[256];
    char best[64] = "";
    uint32_t best_metric = 0;
    bool have = false;
    while (fgets(line, sizeof(line), f)) {
        char ifc[64];
        uint32_t dest = 0, metric = 0;
        if (sscanf(line, "%63s %x %*x %*x %*x %*x %u",
                   ifc, &dest, &metric) != 3)
            continue;
        if (dest != 0)
            continue;
        if (!have || metric < best_metric) {
            snprintf(best, sizeof(best), "%s", ifc);
            best_metric = metric;
            have = true;
        }
    }
    fclose(f);
    if (!have)
        return DG_ERR_NOT_FOUND;
    snprintf(out, cap, "%s", best);
    return DG_OK;
}

/* primary 规则两级化(2026-12-11 v4 wifi 兼容):优先默认路由属主——eth0/eth1
 * 在 v4 上恒 UP,枚举序又在 wlan0 之前,单靠"首个有 IPv4"会在双网卡错位
 * (eth0 有地址无网关时展示/通告不可达 IP);属主不在候选/无默认路由时退回
 * 原"首个有 IPv4"规则,纯有线路径行为不变 */
static int find_primary(char *ip, size_t ip_cap, char *name, size_t name_cap,
                        char *mask, size_t mask_cap, bool *link_up)
{
    char owner[64] = "";
    if (net_info_default_route_ifname(owner, sizeof(owner)) != DG_OK)
        owner[0] = '\0';

    struct ifaddrs *ifa = NULL;
    if (getifaddrs(&ifa) != 0)
        return DG_ERR_IO;

    /* first = 原"首个有 IPv4"候选;hit = 默认路由属主候选(命中即停扫) */
    bool have_first = false, have_hit = false;
    char f_ip[64] = "", f_name[64] = "", f_mask[64] = "";
    bool f_link = false;
    char h_ip[64] = "", h_name[64] = "", h_mask[64] = "";
    bool h_link = false;

    for (struct ifaddrs *p = ifa; p; p = p->ifa_next) {
        if (!p->ifa_addr || p->ifa_addr->sa_family != AF_INET)
            continue;
        if ((p->ifa_flags & IFF_LOOPBACK) || !(p->ifa_flags & IFF_UP))
            continue;
        struct sockaddr_in *in = (struct sockaddr_in *)p->ifa_addr;
        if (in->sin_addr.s_addr == htonl(INADDR_ANY))
            continue;
        uint32_t host = ntohl(in->sin_addr.s_addr);
        if ((host & 0xFFFF0000u) == 0xA9FE0000u)
            continue;
        char tmp[64];
        if (inet_ntop(AF_INET, &in->sin_addr, tmp, sizeof(tmp)) == NULL)
            continue;

        bool is_owner = owner[0] && strcmp(p->ifa_name, owner) == 0;
        char *d_ip = is_owner ? h_ip : f_ip;
        char *d_name = is_owner ? h_name : f_name;
        char *d_mask = is_owner ? h_mask : f_mask;
        bool *d_link = is_owner ? &h_link : &f_link;

        snprintf(d_ip, sizeof(f_ip), "%s", tmp);
        snprintf(d_name, sizeof(f_name), "%s", p->ifa_name);
        *d_link = !!(p->ifa_flags & IFF_LOWER_UP);
        if (p->ifa_netmask && p->ifa_netmask->sa_family == AF_INET)
            inet_ntop(AF_INET,
                      &((struct sockaddr_in *)p->ifa_netmask)->sin_addr,
                      d_mask, sizeof(f_mask));
        else
            snprintf(d_mask, sizeof(f_mask), "%s", NET_ZERO_ADDR);

        if (is_owner) {
            have_hit = true;
            break;
        }
        have_first = true;
    }
    freeifaddrs(ifa);

    if (!have_hit && !have_first)
        return DG_ERR_NOT_FOUND;
    const char *s_ip = have_hit ? h_ip : f_ip;
    const char *s_name = have_hit ? h_name : f_name;
    const char *s_mask = have_hit ? h_mask : f_mask;
    bool s_link = have_hit ? h_link : f_link;

    if (ip && ip_cap)
        snprintf(ip, ip_cap, "%s", s_ip);
    if (name && name_cap)
        snprintf(name, name_cap, "%s", s_name);
    if (link_up)
        *link_up = s_link;
    if (mask && mask_cap)
        snprintf(mask, mask_cap, "%s", s_mask);
    return DG_OK;
}

int net_info_primary_ipv4(char *out, size_t cap)
{
    if (!out || cap == 0)
        return DG_ERR_PARAM;
    return find_primary(out, cap, NULL, 0, NULL, 0, NULL);
}

int net_info_primary_ifname(char *out, size_t cap)
{
    if (!out || cap == 0)
        return DG_ERR_PARAM;
    return find_primary(NULL, 0, out, cap, NULL, 0, NULL);
}

/* 主接口的默认网关(点分);无默认路由 → DG_ERR_NOT_FOUND。
 * /proc/net/route 每行:接口名 + 小端 hex 的目的/网关列;dest=0 即默认路由 */
static int read_default_gw(const char *ifname, char *out, size_t cap)
{
    FILE *f = fopen("/proc/net/route", "r");
    if (!f)
        return DG_ERR_IO;

    char line[256];
    int rc = DG_ERR_NOT_FOUND;
    while (fgets(line, sizeof(line), f)) {
        char ifc[64];
        uint32_t dest = 0, gw = 0;
        if (sscanf(line, "%63s %x %x", ifc, &dest, &gw) != 3)
            continue;
        if (dest != 0 || strcmp(ifc, ifname) != 0)
            continue;
        struct in_addr a = { .s_addr = gw };   /* 内核导出的就是主机序布局 */
        if (inet_ntop(AF_INET, &a, out, cap)) {
            rc = DG_OK;
            break;
        }
    }
    fclose(f);
    return rc;
}

int net_info_read(net_info_addr_t *out)
{
    if (!out)
        return DG_ERR_PARAM;
    memset(out, 0, sizeof(*out));
    snprintf(out->ip, sizeof(out->ip), "%s", NET_ZERO_ADDR);
    snprintf(out->mask, sizeof(out->mask), "%s", NET_ZERO_ADDR);
    snprintf(out->gw, sizeof(out->gw), "%s", NET_ZERO_ADDR);

    /* 没拿到地址不算错:保持 0.0.0.0 兜底(have_ip=false),展示层直接渲染 */
    if (find_primary(out->ip, sizeof(out->ip),
                     out->ifname, sizeof(out->ifname),
                     out->mask, sizeof(out->mask),
                     &out->have_link) != DG_OK)
        return DG_OK;
    out->have_ip = true;
    (void)read_default_gw(out->ifname, out->gw, sizeof(out->gw));
    return DG_OK;
}

bool net_info_is_online(void)
{
    static pthread_mutex_t mtx = PTHREAD_MUTEX_INITIALIZER;
    static bool cached = false;
    static int64_t cached_at_ms = 0;      /* 单调毫秒:探活缓存时效不受校时回拨影响 */

    char ip[64];
    if (net_info_primary_ipv4(ip, sizeof(ip)) != DG_OK)
        return false;                        /* 连 IP 都没有:必然未联网 */

    int64_t now = now_mono_ms();
    pthread_mutex_lock(&mtx);
    if (cached_at_ms != 0 && (now - cached_at_ms) < NET_ONLINE_CACHE_S * 1000) {
        bool v = cached;
        pthread_mutex_unlock(&mtx);
        return v;
    }
    pthread_mutex_unlock(&mtx);

    bool online = (system(NET_ONLINE_PROBE) == 0);

    pthread_mutex_lock(&mtx);
    cached = online;
    cached_at_ms = now;
    pthread_mutex_unlock(&mtx);
    return online;
}
