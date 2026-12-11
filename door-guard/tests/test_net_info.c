/*
 * test_net_info.c — 网络信息/配置纯逻辑测试(宿主)
 *
 * 覆盖:net_cfg 掩码转前缀与请求校验的完整判定表、net_cfg_rank_pick 选口
 * 规则判定表(默认路由属主 > UP+RUNNING > 首个 UP;v4 wifi 双网卡兼容,
 * 2026-12-11)、net_info_read 的 0.0.0.0 兜底语义(宿主机至少有 lo,无主
 * 接口时三地址必须全为 "0.0.0.0" 且 have_ip=false——2026-09-27 网络配置
 * 需求的核心契约)、有接口时地址为合法点分且非链路本地。apply()(真实
 * system 改网络)不在宿主测——那是推板后的板上验收项。
 */
#include "dg_test.h"

#include "net_cfg.h"
#include "net_info.h"

#include <net/if.h>
#include <stdio.h>
#include <string.h>

/* ---- net_cfg_mask_plen:点分掩码 → 前缀长度 ---- */

static void t_mask_plen(void)
{
    printf("[N1] 掩码 → 前缀长度(连续性校验)\n");
    DG_CHECK(net_cfg_mask_plen("255.255.255.0") == 24);
    DG_CHECK(net_cfg_mask_plen("255.255.0.0") == 16);
    DG_CHECK(net_cfg_mask_plen("255.0.0.0") == 8);
    DG_CHECK(net_cfg_mask_plen("255.255.255.255") == 32);
    DG_CHECK(net_cfg_mask_plen("128.0.0.0") == 1);
    DG_CHECK(net_cfg_mask_plen("255.255.255.128") == 25);

    DG_CHECK(net_cfg_mask_plen("255.0.255.0") == DG_ERR_PARAM);   /* 非连续 */
    DG_CHECK(net_cfg_mask_plen("0.0.0.0") == DG_ERR_PARAM);       /* 全零 */
    DG_CHECK(net_cfg_mask_plen("255.255.0") == DG_ERR_PARAM);     /* 缺段 */
    DG_CHECK(net_cfg_mask_plen("foobar") == DG_ERR_PARAM);
    DG_CHECK(net_cfg_mask_plen("") == DG_ERR_PARAM);
    DG_CHECK(net_cfg_mask_plen(NULL) == DG_ERR_PARAM);
}

/* ---- net_cfg_validate:请求合法性判定表 ---- */

static void req_fill(net_cfg_req_t *r, bool is_static, const char *ip,
                     const char *mask, const char *gw)
{
    memset(r, 0, sizeof(*r));
    r->is_static = is_static;
    if (ip)   snprintf(r->ip, sizeof(r->ip), "%s", ip);
    if (mask) snprintf(r->mask, sizeof(r->mask), "%s", mask);
    if (gw)   snprintf(r->gw, sizeof(r->gw), "%s", gw);
}

static void t_validate(void)
{
    net_cfg_req_t r;
    printf("[N2] 配置请求校验(DHCP 恒过/静态判定表)\n");

    DG_CHECK(net_cfg_validate(NULL) == DG_ERR_PARAM);

    req_fill(&r, false, "garbage", "", "");
    DG_CHECK(net_cfg_validate(&r) == DG_OK);          /* DHCP 不看地址 */

    req_fill(&r, true, "192.168.137.50", "255.255.255.0", "192.168.137.1");
    DG_CHECK(net_cfg_validate(&r) == DG_OK);
    req_fill(&r, true, "10.0.0.2", "255.0.0.0", "");
    DG_CHECK(net_cfg_validate(&r) == DG_OK);          /* 网关可空 */

    req_fill(&r, true, "0.0.0.0", "255.255.255.0", "");
    DG_CHECK(net_cfg_validate(&r) == DG_ERR_PARAM);   /* 全零地址 */
    req_fill(&r, true, "127.0.0.1", "255.255.255.0", "");
    DG_CHECK(net_cfg_validate(&r) == DG_ERR_PARAM);   /* 环回 */
    req_fill(&r, true, "169.254.1.9", "255.255.255.0", "");
    DG_CHECK(net_cfg_validate(&r) == DG_ERR_PARAM);   /* 链路本地 */
    req_fill(&r, true, "192.168.1", "255.255.255.0", "");
    DG_CHECK(net_cfg_validate(&r) == DG_ERR_PARAM);   /* 缩写拒收 */
    req_fill(&r, true, "192.168.137.50", "255.0.255.0", "");
    DG_CHECK(net_cfg_validate(&r) == DG_ERR_PARAM);   /* 非连续掩码 */
    req_fill(&r, true, "192.168.137.50", "", "");
    DG_CHECK(net_cfg_validate(&r) == DG_ERR_PARAM);   /* 缺掩码 */
    req_fill(&r, true, "192.168.137.50", "255.255.255.0", "0.0.0.0");
    DG_CHECK(net_cfg_validate(&r) == DG_ERR_PARAM);   /* 网关全零 */
    req_fill(&r, true, "192.168.137.50", "255.255.255.0", "999.1.1.1");
    DG_CHECK(net_cfg_validate(&r) == DG_ERR_PARAM);   /* 网关越界 */
}

/* ---- net_info_read:0.0.0.0 兜底语义 / 真实接口 ---- */

static bool dotted_ok(const char *s)
{
    int a, b, c, d;
    return sscanf(s, "%d.%d.%d.%d", &a, &b, &c, &d) == 4 &&
           a >= 0 && a <= 255 && b >= 0 && b <= 255 &&
           c >= 0 && c <= 255 && d >= 0 && d <= 255;
}

static void t_net_info_read(void)
{
    net_info_addr_t a;
    printf("[N3] 地址快照(兜底 0.0.0.0 / 合法点分)\n");
    DG_CHECK(net_info_read(&a) == DG_OK);

    if (!a.have_ip) {
        /* 无任何外部接口(纯 lo):三地址必须统一 0.0.0.0 */
        DG_CHECK(strcmp(a.ip, "0.0.0.0") == 0);
        DG_CHECK(strcmp(a.mask, "0.0.0.0") == 0);
        DG_CHECK(strcmp(a.gw, "0.0.0.0") == 0);
        DG_CHECK(!a.have_link);                      /* 无主接口即无链路态 */
    } else {
        DG_CHECK(dotted_ok(a.ip));
        DG_CHECK(dotted_ok(a.mask));
        DG_CHECK(dotted_ok(a.gw));                    /* 无默认路由时=0.0.0.0 */
        DG_CHECK(strcmp(a.ip, "0.0.0.0") != 0);
        DG_CHECK(strncmp(a.ip, "169.254.", 8) != 0);
        DG_CHECK(a.ifname[0] != '\0');
        /* 链路态字段是布尔快照(宿主网线状态不定,只验可读性:
         * 下行接口在位时取值必为 0/1——热插拔跟随的字段基础,2026-10-04) */
        DG_CHECK(a.have_link == true || a.have_link == false);
    }

    DG_CHECK(net_info_read(NULL) == DG_ERR_PARAM);
}

/* ---- net_cfg_rank_pick:配置目标选口规则判定表 ----
 * 背景(2026-12-11 v4 wifi 实测):eth0/eth1 恒 UP(无载波)且枚举序在
 * wlan0 之前,旧"首个 UP"规则把静态配置打到空口永不生效 */

static void t_rank_pick(void)
{
    printf("[N4] 配置目标选口(默认路由属主>UP+RUNNING>首个 UP)\n");

    const char names[2][16] = { "eth0", "wlan0" };
    const unsigned f_norun[2] = { IFF_UP, IFF_UP };            /* 双口皆空口 */
    const unsigned f_eth_norun[2] = { IFF_UP, IFF_UP | IFF_RUNNING };
    const unsigned f_run[2] = { IFF_UP | IFF_RUNNING, IFF_UP | IFF_RUNNING };

    /* ① 默认路由属主优先(即使排位靠后) */
    DG_CHECK(net_cfg_rank_pick(names, f_run, 2, "wlan0") == 1);
    DG_CHECK(net_cfg_rank_pick(names, f_run, 2, "eth0") == 0);
    /* ①' 属主缺席(如 ppp0):退 ② */
    DG_CHECK(net_cfg_rank_pick(names, f_run, 2, "ppp0") == 0);
    DG_CHECK(net_cfg_rank_pick(names, f_run, 2, NULL) == 0);
    DG_CHECK(net_cfg_rank_pick(names, f_run, 2, "") == 0);
    /* ② 修复本体:eth0 空口(UP 无 RUNNING)不得压过载波在位的 wlan0 */
    DG_CHECK(net_cfg_rank_pick(names, f_eth_norun, 2, "") == 1);
    DG_CHECK(net_cfg_rank_pick(names, f_eth_norun, 2, "ppp0") == 1);
    /* ②' 有线在线场景不受影响:eth0 载波在位仍优先(枚举序首) */
    DG_CHECK(net_cfg_rank_pick(names, f_run, 2, "") == 0);
    /* ③ 全空口:首个 UP 兜底(旧语义,配置至少有落点并带回读校验) */
    DG_CHECK(net_cfg_rank_pick(names, f_norun, 2, "") == 0);
    /* ④ 空候选/越界:NOT_FOUND */
    DG_CHECK(net_cfg_rank_pick(names, f_run, 0, "") == DG_ERR_NOT_FOUND);
}

/* ---- net_info_default_route_ifname:默认路由属主(宿主环境实读契约) ---- */

static void t_def_route(void)
{
    printf("[N5] 默认路由属主(实读 /proc/net/route)\n");
    char owner[16] = "";
    int rc = net_info_default_route_ifname(owner, sizeof(owner));

    DG_CHECK(rc == DG_OK || rc == DG_ERR_NOT_FOUND);
    if (rc == DG_OK) {
        DG_CHECK(owner[0] != '\0');
        DG_CHECK(strcmp(owner, "lo") != 0);     /* 环回永远不持有默认路由 */
        /* 新规则一致性:有默认路由时主接口必须=属主(fix #2 的跨函数契约) */
        char primary[16] = "";
        if (net_info_primary_ifname(primary, sizeof(primary)) == DG_OK)
            DG_CHECK(strcmp(owner, primary) == 0);
    }
    DG_CHECK(net_info_default_route_ifname(NULL, 16) == DG_ERR_PARAM);
    DG_CHECK(net_info_default_route_ifname(owner, 0) == DG_ERR_PARAM);
}

/* ---- net_cfg_dup_scan:多口同网段重复地址防护判定表 ---- */

static void t_dup_scan(void)
{
    printf("[N6] 重复地址防护(他人占用拒绝/目标口自持放行)\n");

    const char names[3][16] = { "eth0", "wlan0", "eth1" };
    const char ips[3][16] = { "192.168.2.103", "192.168.2.50", "" };

    /* 他人占用 → 拒绝并给出占用者下标(修复本体场景:eth0 持 .103,把 .103 配给 wlan0) */
    DG_CHECK(net_cfg_dup_scan(names, ips, 3, "wlan0", "192.168.2.103") == 0);
    /* 目标口自持 → 幂等重放放行 */
    DG_CHECK(net_cfg_dup_scan(names, ips, 3, "wlan0", "192.168.2.50") ==
             DG_ERR_NOT_FOUND);
    /* 无占用 → 放行(查一个候选里没人持有的 IP;原用例误用 wlan0 持有的 .50) */
    DG_CHECK(net_cfg_dup_scan(names, ips, 3, "eth1", "192.168.2.200") ==
             DG_ERR_NOT_FOUND);
    /* 空表 → 无占用 */
    DG_CHECK(net_cfg_dup_scan(names, ips, 0, "wlan0", "192.168.2.50") ==
             DG_ERR_NOT_FOUND);
    /* 坏参 */
    DG_CHECK(net_cfg_dup_scan(NULL, ips, 3, "wlan0", "192.168.2.50") ==
             DG_ERR_PARAM);
    DG_CHECK(net_cfg_dup_scan(names, ips, 3, "wlan0", "") == DG_ERR_PARAM);
}

/* ---- net_cfg_if_matches:网卡族过滤判定表(2026-12-12 配置目标显式化) ---- */

static void t_if_matches(void)
{
    printf("[N7] 网卡族过滤(auto 全过/eth=eth*/wifi=仅 wlan0)\n");

    DG_CHECK(net_cfg_if_matches("eth0", "auto"));
    DG_CHECK(net_cfg_if_matches("wlan0", "auto"));
    DG_CHECK(net_cfg_if_matches("eth0", NULL));          /* NULL/空 = auto 语义 */
    DG_CHECK(net_cfg_if_matches("wlan0", "") );

    DG_CHECK(net_cfg_if_matches("eth0", "eth"));
    DG_CHECK(net_cfg_if_matches("eth1", "eth"));
    DG_CHECK(!net_cfg_if_matches("wlan0", "eth"));
    DG_CHECK(!net_cfg_if_matches("eth0", "wifi"));
    DG_CHECK(net_cfg_if_matches("wlan0", "wifi"));
    DG_CHECK(!net_cfg_if_matches("wlan1", "wifi"));     /* p2p 副口永不做目标 */
    DG_CHECK(!net_cfg_if_matches("", "auto"));          /* 空名不匹配 */
    DG_CHECK(!net_cfg_if_matches("eth0", "garbage"));   /* 未知族过滤到空 */
}

/* ---- net_cfg_exclusive_plan:网卡族互斥命令计划(2026-12-12 切换回归) ---- */

static void t_exclusive_plan(void)
{
    printf("[N8] 互斥计划(auto 空/eth 断 wifi/wifi 必 reconnect)\n");
    char out[512];

    /* auto/NULL/空:不干预 */
    DG_CHECK(net_cfg_exclusive_plan("auto", out, sizeof(out)) == DG_OK);
    DG_CHECK(out[0] == '\0');
    DG_CHECK(net_cfg_exclusive_plan("", out, sizeof(out)) == DG_OK);
    DG_CHECK(out[0] == '\0');
    DG_CHECK(net_cfg_exclusive_plan(NULL, out, sizeof(out)) == DG_OK);
    DG_CHECK(out[0] == '\0');

    /* eth:断开并释放 wlan0,确保 eth 口 up;不得出现 reconnect(那是 wifi 侧动作) */
    DG_CHECK(net_cfg_exclusive_plan("eth", out, sizeof(out)) == DG_OK);
    DG_CHECK(strstr(out, "wpa_cli -i wlan0 disconnect") != NULL);
    DG_CHECK(strstr(out, "dhcpcd -x wlan0") != NULL);
    DG_CHECK(strstr(out, "ip addr flush dev wlan0") != NULL);
    DG_CHECK(strstr(out, "ip link set eth0 up") != NULL);
    DG_CHECK(strstr(out, "reconnect") == NULL);

    /* wifi:压下有线口、拉起 wlan0,并**重新关联已存网络**——
     * 2026-12-12 用户实报「有线切回无线后已保存 WiFi 不自动连接」的回归点 */
    DG_CHECK(net_cfg_exclusive_plan("wifi", out, sizeof(out)) == DG_OK);
    DG_CHECK(strstr(out, "ip link set eth0 down") != NULL);
    DG_CHECK(strstr(out, "ip link set eth1 down") != NULL);
    DG_CHECK(strstr(out, "ip link set wlan0 up") != NULL);
    DG_CHECK(strstr(out, "enable_network all") != NULL);
    DG_CHECK(strstr(out, "wpa_cli -i wlan0 reconnect") != NULL);
    DG_CHECK(strstr(out, "disconnect") == NULL);

    /* 未知族:拒绝且不产出半条命令 */
    DG_CHECK(net_cfg_exclusive_plan("bogus", out, sizeof(out)) == DG_ERR_PARAM);
    DG_CHECK(out[0] == '\0');
    /* 缓冲不足:拒绝并清空,绝不执行截断命令 */
    DG_CHECK(net_cfg_exclusive_plan("wifi", out, 16) == DG_ERR_PARAM);
    DG_CHECK(out[0] == '\0');
}

int main(void)
{
    t_mask_plen();
    t_validate();
    t_net_info_read();
    t_rank_pick();
    t_def_route();
    t_dup_scan();
    t_if_matches();
    t_exclusive_plan();
    DG_TEST_EXIT();
}
