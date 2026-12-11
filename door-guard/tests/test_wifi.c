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
        "bb:bb\t2412\t-55\t[WPA2-PSK-CCMP][ESS]\t150717\ttail\n"
        "cc:cc\t5180\t-30\t[ESS]\tOPENNET\n"
        "dd:dd\t2412\t-66\t[WEP]\tOLDWEP\n"
        "ee:ee\t2412\t-70\t[WPA2-PSK-CCMP][ESS]\t(hidden)\n"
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

int main(void)
{
    t_scan_parse();
    DG_TEST_EXIT();
}
