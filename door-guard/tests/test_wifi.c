/*
 * test_wifi.c — wifi_service 纯逻辑测试(宿主)
 *
 * 直连被测源文件取 static 函数:扫描结果解析判定表(表头跳过/制表符字段/
 * 同名去重保最强/隐藏网络跳过/加密标志 PSK·EAP·WEP/16 条上限);不跑任何
 * wpa_cli(fork/exec 路径属板上验收)。
 */
#include "dg_test.h"

#include "../../services/wifi/wifi_service.c"

static void t_scan_parse(void)
{
    printf("[W1] scan_results 解析(去重保最强/隐藏跳过/加密标志)\n");
    wifi_scan_item_t snap[16];
    int n;

    pthread_mutex_lock(&s_mu);
    char raw[] =
        "bssid\tfrequency\tsignal\tflags\tssid\n"
        "aa:aa\t2412\t-40\t[WPA2-PSK-CCMP][ESS]\t150717\n"
        "bb:bb\t2412\t-55\t[WPA2-PSK-CCMP][ESS]\t150717\n"
        "cc:cc\t5180\t-30\t[ESS]\tOPENNET\n"
        "dd:dd\t2412\t-66\t[WEP]\tOLDWEP\n"
        "ee:ee\t2412\t-70\t[WPA2-PSK-CCMP][ESS]\t\n"
        "ff:ff\t5180\t-45\t[WPA2-EAP-CCMP]\tCORP\n";
    parse_scan_results(raw);
    n = s_scan_n;
    memcpy(snap, s_scan_items, sizeof(snap));
    pthread_mutex_unlock(&s_mu);

    /* 5 行有效 → 去重后 4 条(同名 150717 两个 BSS 保 -40 最强);hidden 跳过 */
    DG_CHECK(n == 4);
    DG_CHECK(strcmp(snap[0].ssid, "150717") == 0);
    DG_CHECK(strcmp(snap[0].signal, "-40") == 0);
    DG_CHECK(snap[0].locked);
    DG_CHECK(strcmp(snap[1].ssid, "OPENNET") == 0 && !snap[1].locked);
    DG_CHECK(strcmp(snap[2].ssid, "OLDWEP") == 0 && snap[2].locked);
    DG_CHECK(strcmp(snap[3].ssid, "CORP") == 0 && snap[3].locked);

    /* 上限 16:17 条不同 SSID → 只收 16 */
    pthread_mutex_lock(&s_mu);
    char big[2048] =
        "bssid\tfrequency\tsignal\tflags\tssid\n";
    for (int i = 0; i < 17; i++) {
        char row[128];
        snprintf(row, sizeof(row), "aa:%02x\t2412\t-%d\t[WPA2-PSK]\tNET%d\n",
                 i, 40 + i, i);
        strncat(big, row, sizeof(big) - strlen(big) - 1);
    }
    parse_scan_results(big);
    n = s_scan_n;
    pthread_mutex_unlock(&s_mu);
    DG_CHECK(n == 16);
}

/* ---- quote_wpa:引号包裹与转义(裸参数会被 supplicant 当 HEX 串解析) ---- */

static void t_quote(void)
{
    printf("[W2] wpa 参数引号包裹/转义\n");
    char buf[64];

    quote_wpa(buf, sizeof(buf), "150717");
    DG_CHECK(strcmp(buf, "\"150717\"") == 0);

    quote_wpa(buf, sizeof(buf), "");
    DG_CHECK(strcmp(buf, "\"\"") == 0);

    /* 含引号/反斜杠:wpa 规则转义 */
    quote_wpa(buf, sizeof(buf), "a\"b\\c");
    DG_CHECK(strcmp(buf, "\"a\\\"b\\\\c\"") == 0);

    /* 超长截断仍闭合 */
    char big[300];
    memset(big, 'x', sizeof(big) - 1);
    big[sizeof(big) - 1] = '\0';
    quote_wpa(buf, sizeof(buf), big);
    DG_CHECK(buf[0] == '"' && buf[strlen(buf) - 1] == '"');
}

/* ---- wpa_unescape:\xNN 转义解码(中文 SSID 板上实测形态) ---- */

static void t_unescape(void)
{
    printf("[W3] wpa 转义解码(\\xNN→UTF-8 字节)\n");
    char out[64];

    wpa_unescape("\\xe8\\xbf\\x9e\\xe4\\xb8\\x80", out, sizeof(out));
    DG_CHECK(strcmp(out, "连一") == 0);          /* UTF-8 字节还原 */

    wpa_unescape("plain", out, sizeof(out));
    DG_CHECK(strcmp(out, "plain") == 0);

    wpa_unescape("a\\\\b", out, sizeof(out));    /* \\ → \ */
    DG_CHECK(strcmp(out, "a\\b") == 0);

    wpa_unescape("q\\\"q", out, sizeof(out));    /* \" → " */
    DG_CHECK(strcmp(out, "q\"q") == 0);

    wpa_unescape("bad\\xZZtail", out, sizeof(out)); /* 无效转义原样保留 */
    DG_CHECK(strstr(out, "tail") != NULL);
}

/* ---- status_is_scanning:扫描完成等待的判定核心(2026-12-12 扫描不生效) ---- */

static void t_status_scanning(void)
{
    printf("[W4] status 扫描态判定(SCANNING 才等;COMPLETED/缺失/近似值不等)\n");

    DG_CHECK(status_is_scanning("wpa_state=SCANNING\nbssid=aa:bb:cc:dd:ee:ff\n"));
    DG_CHECK(status_is_scanning("ssid=x\nwpa_state=SCANNING"));
    DG_CHECK(status_is_scanning("wpa_state=SCANNING\r\n"));
    DG_CHECK(!status_is_scanning("wpa_state=COMPLETED\n"));
    DG_CHECK(!status_is_scanning("wpa_state=DISCONNECTED\n"));
    DG_CHECK(!status_is_scanning("ssid=HOME\n"));
    DG_CHECK(!status_is_scanning("wpa_state=SCANNINGX\n"));   /* 前缀近似不算 */
    DG_CHECK(!status_is_scanning(NULL));
    DG_CHECK(!status_is_scanning(""));

    /* 行首锚定:SSID 叫 "wpa_state=SCANNING" 时,ssid= 行里的子串不得冒充状态 */
    DG_CHECK(!status_is_scanning("ssid=wpa_state=SCANNING\nwpa_state=COMPLETED\n"));
    DG_CHECK(status_is_scanning("wpa_state=SCANNING\nssid=wpa_state=COMPLETED\n"));
    DG_CHECK(status_is_scanning("\nwpa_state=SCANNING\n"));
}

int main(void)
{
    t_scan_parse();
    t_quote();
    t_unescape();
    t_status_scanning();
    DG_TEST_EXIT();
}
