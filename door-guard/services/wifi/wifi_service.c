/*
 * wifi_service.c — WiFi 配网管理实现
 *
 * 关键决策(为什么这么做):
 *   1. fork+execvp 不走 shell:SSID/PSK 作为 argv 逐项传入,内核 exec 语义
 *      天然无注入面——比 system() 拼串+转义可靠一个量级;
 *   2. 凭据存储是唯一事实源,/etc/wpa_supplicant.conf 只是出厂兜底:每次
 *      push_store 先 remove_network 清运行态再加我们的块,conf 文件不动
 *      (不动它 = 不与 buildroot 出厂模板打架,重刷后 conf 回来也无所谓);
 *   3. wpa_cli -i wlan0 的控制口由 /etc/wpa_supplicant.conf 的
 *      ctrl_interface 提供(板上实测在),本服务不自己拉 supplicant——
 *      supplicant 生命周期仍归 rootfs S40/S41(与 net_cfg 的 dhcpcd 分工一致)。
 */
#include "wifi_service.h"

#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include <cJSON.h>

#include "dg_log.h"
#include "event_bus.h"
#include "events.h"

static const char *TAG = "[WIFI]";

#define WPA_CLI        "/usr/sbin/wpa_cli"
#define WPA_IFACE      "wlan0"
#define STORE_PATH     "/userdata/doorguard/wifi_networks.json"
#define SCAN_OUT_MAX   8192
#define CMD_OUT_MAX    512

/* ---- 服务态 ---- */
static pthread_mutex_t s_mu = PTHREAD_MUTEX_INITIALIZER;
static bool s_running;

/* 请求队列 + 常驻 worker(2026-12-12 板上实测:运行时 pthread_create 崩在
 * libc——栈解到 handle_wifi_join→pthread_create→SIGSEGV;启动期建线程未崩。
 * 规避:worker 只在 start 建一次,scan/join/remove 一律入队——顺带把 wpa
 * 控制口操作天然串行化(并发多线程同时打控制口本就不是好主意) */
enum { WIFI_OP_SCAN = 1, WIFI_OP_JOIN, WIFI_OP_REMOVE };
typedef struct {
    int op;
    char ssid[33];
    char psk[64];
} wifi_req_t;

#define WIFI_Q_MAX 8
static wifi_req_t s_q[WIFI_Q_MAX];
static int s_qh, s_qt;
static pthread_mutex_t s_qmu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t s_qcv;
static bool s_qcv_init;
static pthread_t s_wtid;
static bool s_wtid_valid;
static bool s_wquit;
static bool s_scan_pending;

/* 最近扫描结果(条目数组=单源;scan_json 由它现场拼,事件只通知完成) */
static wifi_scan_item_t s_scan_items[16];
static int s_scan_n;

/* ---- wpa_cli 执行(参数数组直 exec,免 shell) ---- */

static int run_wpa_cli(char *const argv_extra[], char *out, size_t cap)
{
    int fds[2];
    if (pipe(fds) != 0)
        return DG_ERR_IO;

    pid_t pid = fork();
    if (pid < 0) {
        close(fds[0]);
        close(fds[1]);
        return DG_ERR_IO;
    }
    if (pid == 0) {
        /* 子进程:stdout→管道,stderr→null(报错内容我们不展示) */
        dup2(fds[1], STDOUT_FILENO);
        close(fds[0]);
        close(fds[1]);
        int devnull = open("/dev/null", O_WRONLY);
        if (devnull >= 0) {
            dup2(devnull, STDERR_FILENO);
            close(devnull);
        }
        char *argv[24];
        int n = 0;
        argv[n++] = (char *)WPA_CLI;
        argv[n++] = (char *)"-i";
        argv[n++] = (char *)WPA_IFACE;
        for (int i = 0; argv_extra[i] && n < 22; i++)
            argv[n++] = argv_extra[i];
        argv[n] = NULL;
        execv(WPA_CLI, argv);
        _exit(127);
    }
    close(fds[1]);

    /* 硬超时:supplicant 忙时 wpa_cli 会卡在控制口(实测 join 卡死 mongoose
     * loop 的先例)——5s 未见 EOF 即 SIGKILL 子进程,返回 TIMEOUT */
    size_t got = 0;
    bool timed_out = false;
    long deadline = 5000;                /* ms */
    while (out && cap && got < cap - 1) {
        struct pollfd pfd = { .fd = fds[0], .events = POLLIN };
        int pr = poll(&pfd, 1, (int)deadline);
        if (pr == 0) {
            timed_out = true;
            break;
        }
        if (pr < 0)
            break;
        ssize_t r = read(fds[0], out + got, cap - 1 - got);
        if (r <= 0)
            break;
        got += (size_t)r;
        deadline = 2000;                 /* 首包后再给 2s 收尾 */
    }
    if (out && cap)
        out[got] = '\0';
    if (timed_out) {
        kill(pid, SIGKILL);
        close(fds[0]);
        waitpid(pid, NULL, 0);
        return DG_ERR_TIMEOUT;
    }
    /* 排空剩余输出(非收集模式 out==NULL 也读掉防子进程 SIGPIPE 卡住) */
    char sink[256];
    struct pollfd pfd = { .fd = fds[0], .events = POLLIN };
    while (poll(&pfd, 1, 300) > 0) {
        if (read(fds[0], sink, sizeof(sink)) <= 0)
            break;
    }
    close(fds[0]);

    int st = 0;
    waitpid(pid, &st, 0);
    if (!WIFEXITED(st) || WEXITSTATUS(st) != 0)
        return DG_ERR_NETWORK;
    return DG_OK;
}

/* ---- 存储(JSON 文件;唯一事实源) ---- */

static cJSON *store_load(void)
{
    FILE *f = fopen(STORE_PATH, "r");
    if (!f)
        return cJSON_CreateArray();
    char buf[4096];
    size_t n = fread(buf, 1, sizeof(buf) - 1, f);
    fclose(f);
    buf[n] = '\0';
    cJSON *arr = cJSON_Parse(buf);
    if (!arr || !cJSON_IsArray(arr)) {
        if (arr)
            cJSON_Delete(arr);
        return cJSON_CreateArray();
    }
    return arr;
}

static int store_save(cJSON *arr)
{
    char *s = cJSON_PrintUnformatted(arr);
    if (!s)
        return DG_ERR_NO_MEMORY;
    mkdir("/userdata/doorguard", 0755);
    FILE *f = fopen(STORE_PATH, "w");
    if (!f) {
        cJSON_free(s);
        return DG_ERR_IO;
    }
    fputs(s, f);
    fclose(f);
    chmod(STORE_PATH, 0600);             /* 凭据文件仅 root 可读 */
    cJSON_free(s);
    return DG_OK;
}

static int store_find(cJSON *arr, const char *ssid)
{
    cJSON *it;
    int i = 0;
    cJSON_ArrayForEach(it, arr)
    {
        cJSON *s = cJSON_GetObjectItemCaseSensitive(it, "ssid");
        if (cJSON_IsString(s) && strcmp(s->valuestring, ssid) == 0)
            return i;
        i++;
    }
    return -1;
}

/* ---- supplicant 同步 ---- */

/* 转义解码(实现见扫描段;list_networks/get_network 同样输出 \xNN 形态) */
static void wpa_unescape(const char *in, char *out, size_t cap);

/* 清运行态全部网络块(conf 文件不动):list_networks 解析 id 列 → 逐个 remove */
static void supplicant_clear(void)
{
    char out[CMD_OUT_MAX];
    if (run_wpa_cli((char *[]){"list_networks", NULL}, out, sizeof(out)) != DG_OK)
        return;
    char *line = strtok(out, "\n");      /* 首行=表头 */
    while ((line = strtok(NULL, "\n"))) {
        char *end = NULL;
        long id = strtol(line, &end, 10);
        if (end == line)
            continue;
        char idbuf[16];
        snprintf(idbuf, sizeof(idbuf), "%ld", id);
        run_wpa_cli((char *[]){"remove_network", idbuf, NULL}, NULL, 0);
    }
}

/* wpa_cli 字符串参数必须双引号包裹,否则 supplicant 按 HEX 串解析
 * (2026-12-12 板上实战:"150717" 变 \x15\x07\x17 连不上)。引号内按 wpa
 * 规则转义 \\ 与 \" */
static void quote_wpa(char *out, size_t cap, const char *in)
{
    size_t n = 0;
    if (cap < 3)
        return;
    out[n++] = '"';
    for (const char *p = in; *p && n + 3 < cap; p++) {
        if (*p == '"' || *p == '\\')
            out[n++] = '\\';
        out[n++] = *p;
    }
    out[n++] = '"';
    out[n] = '\0';
}

static void supplicant_add(const char *ssid, const char *psk)
{
    char idbuf[16];
    char out[CMD_OUT_MAX];
    if (run_wpa_cli((char *[]){"add_network", NULL}, out, sizeof(out)) != DG_OK)
        return;
    long id = strtol(out, NULL, 10);
    snprintf(idbuf, sizeof(idbuf), "%ld", id);

    char qssid[128], qpsk[192];
    quote_wpa(qssid, sizeof(qssid), ssid);
    run_wpa_cli((char *[]){"set_network", idbuf, "ssid", qssid, NULL}, NULL, 0);
    if (psk && psk[0]) {
        quote_wpa(qpsk, sizeof(qpsk), psk);
        run_wpa_cli((char *[]){"set_network", idbuf, "psk", qpsk, NULL},
                    NULL, 0);
    } else {
        /* 开放网络:key_mgmt NONE(值 "NONE" 本身是关键字,免引号) */
        run_wpa_cli((char *[]){"set_network", idbuf, "key_mgmt", "NONE", NULL},
                    NULL, 0);
    }
    run_wpa_cli((char *[]){"enable_network", idbuf, NULL}, NULL, 0);
}

/* 按 ssid 找网络块并 select_network(join 后立即连接,不等 supplicant 自选) */
static void supplicant_select(const char *ssid)
{
    char out[CMD_OUT_MAX];
    if (run_wpa_cli((char *[]){"list_networks", NULL}, out, sizeof(out)) != DG_OK)
        return;
    char *line = strtok(out, "\n");
    while ((line = strtok(NULL, "\n"))) {
        char *end = NULL;
        long id = strtol(line, &end, 10);
        if (end == line)
            continue;
        char *tab = strchr(line, '\t');
        if (!tab)
            continue;
        char *s2 = tab + 1;                  /* id\tssid\tbssid\tflags */
        char *t2 = strchr(s2, '\t');
        if (!t2)
            continue;
        *t2 = '\0';
        /* list_networks 对非 ASCII SSID 输出 \xNN 转义,须还原后再比 */
        char plain[33];
        wpa_unescape(s2, plain, sizeof(plain));
        if (strcmp(plain, ssid) == 0) {
            char idbuf[16];
            snprintf(idbuf, sizeof(idbuf), "%ld", id);
            run_wpa_cli((char *[]){"select_network", idbuf, NULL}, NULL, 0);
            /* select_network 会把其余网络块置为 disabled,选中者连不上时
             * 不会自动回退(2026-12-11 板测:join 不存在 AP → 永久断网,
             * 串口 enable_network all 才拉回)。立即重新启用全部,给失败
             * 路径留回退。 */
            run_wpa_cli((char *[]){"enable_network", "all", NULL}, NULL, 0);
            return;
        }
    }
}

/* 存储全量 → supplicant 运行态(开机与增删后共用)。锁内只做快照,
 * wpa_cli 慢调用放锁外——HTTP 侧 store_json/scan_json 也拿 s_mu,若在锁内
 * 逐个跑 wpa_cli,supplicant 忙时会把 netcore loop 堵到心跳超龄(2026-12-11
 * 板上实证:删网络后 web 被看门狗判死)。调用者不得持 s_mu 进入。 */
static void push_store(void)
{
    char ssids[WIFI_STORE_MAX][33];
    char psks[WIFI_STORE_MAX][64];
    int n = 0;

    pthread_mutex_lock(&s_mu);
    cJSON *arr = store_load();
    cJSON *it;
    cJSON_ArrayForEach(it, arr)
    {
        if (n >= WIFI_STORE_MAX)
            break;
        cJSON *s = cJSON_GetObjectItemCaseSensitive(it, "ssid");
        cJSON *p = cJSON_GetObjectItemCaseSensitive(it, "psk");
        if (!cJSON_IsString(s) || !s->valuestring[0])
            continue;
        snprintf(ssids[n], sizeof(ssids[n]), "%s", s->valuestring);
        snprintf(psks[n], sizeof(psks[n]), "%s",
                 cJSON_IsString(p) ? p->valuestring : "");
        n++;
    }
    cJSON_Delete(arr);
    pthread_mutex_unlock(&s_mu);

    supplicant_clear();
    for (int i = 0; i < n; i++)
        supplicant_add(ssids[i], psks[i]);
}

/* get_network 输出去引号(wpa_cli 回 "值" 形态;空串原样) */
static void unquote(char *s)
{
    size_t n = strlen(s);
    if (n >= 2 && s[0] == '"' && s[n - 1] == '"')
    {
        memmove(s, s + 1, n - 2);
        s[n - 2] = '\0';
    }
    s[strcspn(s, "\r\n")] = '\0';
}

/* 首次运行迁移(2026-12-12 板上实战教训):存储文件不存在=升级/首刷后
 * 第一次跑——若直接 push_store 清运行态块,supplicant 里出厂 conf 的网络
 * 会被清到零,设备当场断网(实测 150717 被清,串口救援)。故先把 conf 现有
 * 网络导入存储,再走统一 push;存储文件已存在(哪怕 0 条)=用户态权威,
 * conf 块照常被 push 取代 */
static void first_run_import(void)
{
    struct stat sb;
    if (stat(STORE_PATH, &sb) == 0)
        return;

    cJSON *arr = cJSON_CreateArray();
    char out[CMD_OUT_MAX];
    if (run_wpa_cli((char *[]){"list_networks", NULL}, out, sizeof(out)) == DG_OK)
    {
        char *line = strtok(out, "\n");      /* 首行=表头 */
        while ((line = strtok(NULL, "\n")))
        {
            char *end = NULL;
            long id = strtol(line, &end, 10);
            if (end == line)
                continue;
            char idbuf[16];
            snprintf(idbuf, sizeof(idbuf), "%ld", id);
            char ssid[33] = "", psk[64] = "";
            char o2[CMD_OUT_MAX];
            if (run_wpa_cli((char *[]){"get_network", idbuf, "ssid", NULL},
                            o2, sizeof(o2)) == DG_OK)
            {
                snprintf(ssid, sizeof(ssid), "%.32s", o2);   /* 精度限长,免截断告警 */
                unquote(ssid);
                char plain[33];                /* get_network 同样输出 \xNN */
                wpa_unescape(ssid, plain, sizeof(plain));
                snprintf(ssid, sizeof(ssid), "%.32s", plain);
            }
            if (run_wpa_cli((char *[]){"get_network", idbuf, "psk", NULL},
                            o2, sizeof(o2)) == DG_OK)
            {
                strncpy(psk, o2, sizeof(psk) - 1);
                psk[sizeof(psk) - 1] = '\0';
                unquote(psk);
            }
            if (ssid[0])
            {
                cJSON *o = cJSON_CreateObject();
                cJSON_AddStringToObject(o, "ssid", ssid);
                cJSON_AddStringToObject(o, "psk", psk);
                cJSON_AddItemToArray(arr, o);
            }
        }
    }
    int n = cJSON_GetArraySize(arr);
    if (n > 0)
        store_save(arr);
    cJSON_Delete(arr);
    DG_LOGI(TAG, "首次运行迁移:从 supplicant 导入 %d 条网络到存储", n);
}

/* ---- 扫描(worker 线程) ---- */

/* wpa 转义解码:wpa_cli 对非 ASCII SSID 输出 \xNN 序列(板测中文 SSID
 * 呈 \xe8\xbf\x9e…),按字节还原;\\ 与 \" 亦还原 */
static void wpa_unescape(const char *in, char *out, size_t cap)
{
    size_t n = 0;
    for (const char *p = in; *p && n + 1 < cap; p++) {
        if (*p != '\\') {
            out[n++] = *p;
            continue;
        }
        p++;
        if (*p == 'x' || *p == 'X') {
            unsigned v = 0;
            int cnt = 0;
            while (cnt < 2 && p[1] &&
                   ((p[1] >= '0' && p[1] <= '9') ||
                    (p[1] >= 'a' && p[1] <= 'f') ||
                    (p[1] >= 'A' && p[1] <= 'F'))) {
                char c = p[1];
                v = v * 16 + (unsigned)(c <= '9' ? c - '0'
                                                : (c | 0x20) - 'a' + 10);
                p++;
                cnt++;
            }
            if (cnt == 2)
                out[n++] = (char)v;
        } else if (*p == '\\' || *p == '"') {
            out[n++] = *p;
        } else if (*p == '\0') {
            break;
        } else {
            out[n++] = *p;               /* 未知转义:原样保留字符 */
        }
    }
    out[n] = '\0';
}

/* scan_results 行解析:bssid\tfreq\tsignal\tflags\tssid(rest,可含制表符)
 * 同名去重保最强;填充条目数组(单源,scan_json 从数组拼) */
static void parse_scan_results(char *raw)
{
    s_scan_n = 0;
    char *line = strtok(raw, "\n");      /* 首行=表头 */
    while ((line = strtok(NULL, "\n")) && s_scan_n < 16) {
        char *f1 = strchr(line, '\t');
        if (!f1)
            continue;
        char *f2 = strchr(f1 + 1, '\t');
        if (!f2)
            continue;
        char *f3 = strchr(f2 + 1, '\t');
        if (!f3)
            continue;
        char *f4 = strchr(f3 + 1, '\t');
        char *ssid = f4 ? f4 + 1 : NULL;
        if (!ssid || !ssid[0])
            continue;                    /* 隐藏网络:列表场景不展示(v1) */
        *f2 = '\0';
        *f3 = '\0';
        *f4 = '\0';
        const char *signal = f2 + 1;
        const char *flags = f3 + 1;
        bool locked = strstr(flags, "PSK") || strstr(flags, "EAP") ||
                      strstr(flags, "WEP");

        char ussid[128];
        wpa_unescape(ssid, ussid, sizeof(ussid));   /* \xNN → UTF-8 字节 */

        wifi_scan_item_t *dup = NULL;
        for (int i = 0; i < s_scan_n; i++) {
            if (strcmp(s_scan_items[i].ssid, ussid) == 0)
            {
                dup = &s_scan_items[i];
                break;
            }
        }
        if (dup) {
            if (atoi(signal) > atoi(dup->signal)) {
                snprintf(dup->signal, sizeof(dup->signal), "%s", signal);
                dup->locked = locked;
            }
            continue;
        }
        wifi_scan_item_t *o = &s_scan_items[s_scan_n++];
        snprintf(o->ssid, sizeof(o->ssid), "%.32s", ussid);   /* 精度限长免告警 */
        snprintf(o->signal, sizeof(o->signal), "%s", signal);
        o->locked = locked;
    }
}

/* wpa_cli status 原始输出是否仍处于扫描中(纯函数,test_wifi W4) */
static bool status_is_scanning(const char *raw)
{
    if (!raw)
        return false;
    /* 必须锚定行首:SSID 本身可以叫 "wpa_state=SCANNING",裸 strstr 会把
     * ssid= 行里的子串当成状态行(误等 6s 后把扫描判失败) */
    const char *p = raw;
    while ((p = strstr(p, "wpa_state=")) != NULL) {
        if ((p == raw || p[-1] == '\n') &&
            strncmp(p + 10, "SCANNING", 8) == 0) {
            char tail = p[18];
            if (tail == '\0' || tail == '\n' || tail == '\r')
                return true;             /* 防 SCANNINGX */
        }
        p += 10;
    }
    return false;
}

/* SCAN 命令只表示"已排队",扫描在 supplicant 内部异步跑;立刻读
 * scan_results 拿到的是上一轮结果(甚至空),用户会以为"重新扫描没生效"。
 * 这里等状态离开 SCANNING 再取结果:先最多 1s 等它进入 SCANNING(短扫
 * 可能已直接结束),进入后最多再等 6s。返回 false = 超时/status 失败,
 * 本次扫描按失败上报(事件 ok=false),UI 弹失败提示;旧结果保留但不冒充
 * 新扫描(do_scan 只在 ok 时 parse)。 */
static bool wait_scan_finish(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    long deadline = ts.tv_sec * 1000 + ts.tv_nsec / 1000000 + 6000;
    bool saw_scanning = false;
    for (int i = 0;; i++) {              /* 墙钟 6s 上限,不受单次 status 耗时放大 */
        clock_gettime(CLOCK_MONOTONIC, &ts);
        if (ts.tv_sec * 1000 + ts.tv_nsec / 1000000 >= deadline)
            return false;
        char st[CMD_OUT_MAX];
        if (run_wpa_cli((char *[]){"status", NULL}, st, sizeof(st)) != DG_OK)
            return false;
        if (status_is_scanning(st)) {
            saw_scanning = true;
        } else if (saw_scanning || i >= 4) {
            return true;                 /* 扫描已结束(或 1s 内没开扫) */
        }
        usleep(200 * 1000);
    }
}

static void do_scan(void)
{
    char raw[SCAN_OUT_MAX];
    bool ok = run_wpa_cli((char *[]){"scan", NULL}, raw, sizeof(raw)) == DG_OK;
    if (ok)
        ok = wait_scan_finish();
    if (ok)
        ok = run_wpa_cli((char *[]){"scan_results", NULL}, raw,
                         sizeof(raw)) == DG_OK;

    pthread_mutex_lock(&s_mu);
    if (ok)
        parse_scan_results(raw);
    int n = s_scan_n;
    pthread_mutex_unlock(&s_mu);

    ev_wifi_scan_done_t ev = { .ok = ok, .count = n };
    EVENT_BUS_PUBLISH(EV_WIFI_SCAN_DONE, &ev);
}

/* 常驻 worker:串行消费 scan/join/remove(启动期建一次,运行时零创建) */
static int join_sync(const char *ssid, const char *psk);
static int remove_sync(const char *ssid);

static void *req_worker(void *arg)
{
    (void)arg;
    for (;;) {
        pthread_mutex_lock(&s_qmu);
        while (s_qh == s_qt && !s_wquit)
            pthread_cond_wait(&s_qcv, &s_qmu);
        if (s_wquit && s_qh == s_qt) {
            pthread_mutex_unlock(&s_qmu);
            break;
        }
        wifi_req_t r = s_q[s_qt];
        s_qt = (s_qt + 1) % WIFI_Q_MAX;
        if (r.op == WIFI_OP_SCAN)
            s_scan_pending = false;
        pthread_mutex_unlock(&s_qmu);

        if (r.op == WIFI_OP_SCAN)
            do_scan();
        else if (r.op == WIFI_OP_JOIN)
            join_sync(r.ssid, r.psk);
        else if (r.op == WIFI_OP_REMOVE)
            remove_sync(r.ssid);
    }
    return NULL;
}

/* 入队(任意线程);满 → DG_ERR_BUSY */
static int enqueue(int op, const char *ssid, const char *psk)
{
    pthread_mutex_lock(&s_qmu);
    if (!s_wtid_valid) {
        pthread_mutex_unlock(&s_qmu);
        return DG_ERR_NOT_INIT;
    }
    int next = (s_qh + 1) % WIFI_Q_MAX;
    if (next == s_qt) {
        pthread_mutex_unlock(&s_qmu);
        return DG_ERR_BUSY;
    }
    s_q[s_qh].op = op;
    snprintf(s_q[s_qh].ssid, sizeof(s_q[s_qh].ssid), "%s", ssid ? ssid : "");
    snprintf(s_q[s_qh].psk, sizeof(s_q[s_qh].psk), "%s", psk ? psk : "");
    s_qh = next;
    pthread_cond_signal(&s_qcv);
    pthread_mutex_unlock(&s_qmu);
    return DG_OK;
}

/* ---- 生命周期 ---- */

int wifi_service_start(void)
{
    pthread_mutex_lock(&s_mu);
    if (s_running) {
        pthread_mutex_unlock(&s_mu);
        return DG_OK;
    }
    s_running = true;
    s_scan_n = 0;
    pthread_mutex_unlock(&s_mu);

    first_run_import();
    push_store();

    /* 常驻 worker:启动期建一次(运行时不再 pthread_create,板测崩点规避) */
    pthread_mutex_lock(&s_qmu);
    if (!s_qcv_init) {
        pthread_cond_init(&s_qcv, NULL);
        s_qcv_init = true;
    }
    s_qh = s_qt = 0;
    s_wquit = false;
    if (!s_wtid_valid &&
        pthread_create(&s_wtid, NULL, req_worker, NULL) == 0) {
        s_wtid_valid = true;
    }
    pthread_mutex_unlock(&s_qmu);

    DG_LOGI(TAG, "WiFi 管理就绪(存储已推送 supplicant)");
    return DG_OK;
}

void wifi_service_stop(void)
{
    pthread_mutex_lock(&s_mu);
    s_running = false;
    pthread_mutex_unlock(&s_mu);

    pthread_mutex_lock(&s_qmu);
    s_wquit = true;
    pthread_t tid = s_wtid;
    bool valid = s_wtid_valid;
    s_wtid_valid = false;
    if (s_qcv_init)
        pthread_cond_signal(&s_qcv);
    pthread_mutex_unlock(&s_qmu);
    if (valid)
        pthread_join(tid, NULL);
}

int wifi_service_scan(void)
{
    pthread_mutex_lock(&s_mu);
    if (!s_running) {
        pthread_mutex_unlock(&s_mu);
        return DG_ERR_NOT_INIT;
    }
    pthread_mutex_unlock(&s_mu);

    pthread_mutex_lock(&s_qmu);
    if (s_scan_pending) {
        pthread_mutex_unlock(&s_qmu);
        return DG_ERR_BUSY;              /* 已在队列里,别重复扫 */
    }
    s_scan_pending = true;
    pthread_mutex_unlock(&s_qmu);

    int rc = enqueue(WIFI_OP_SCAN, NULL, NULL);
    if (rc != DG_OK) {
        pthread_mutex_lock(&s_qmu);
        s_scan_pending = false;
        pthread_mutex_unlock(&s_qmu);
    }
    return rc;
}

int wifi_service_scan_json(char *out, size_t cap)
{
    if (!out || cap == 0)
        return DG_ERR_PARAM;
    pthread_mutex_lock(&s_mu);
    cJSON *arr = cJSON_CreateArray();
    for (int i = 0; i < s_scan_n; i++) {
        cJSON *o = cJSON_CreateObject();
        cJSON_AddStringToObject(o, "ssid", s_scan_items[i].ssid);
        cJSON_AddStringToObject(o, "signal", s_scan_items[i].signal);
        cJSON_AddBoolToObject(o, "locked", s_scan_items[i].locked);
        cJSON_AddItemToArray(arr, o);
    }
    char *s = cJSON_PrintUnformatted(arr);
    snprintf(out, cap, "%s", s ? s : "[]");
    cJSON_free(s);
    cJSON_Delete(arr);
    pthread_mutex_unlock(&s_mu);
    return DG_OK;
}

int wifi_service_scan_count(void)
{
    pthread_mutex_lock(&s_mu);
    int n = s_scan_n;
    pthread_mutex_unlock(&s_mu);
    return n;
}

int wifi_service_scan_item(int idx, wifi_scan_item_t *out)
{
    if (!out)
        return DG_ERR_PARAM;
    pthread_mutex_lock(&s_mu);
    if (idx < 0 || idx >= s_scan_n) {
        pthread_mutex_unlock(&s_mu);
        return DG_ERR_NOT_FOUND;
    }
    *out = s_scan_items[idx];
    pthread_mutex_unlock(&s_mu);
    return DG_OK;
}

int wifi_service_store_count(void)
{
    pthread_mutex_lock(&s_mu);
    cJSON *arr = store_load();
    int n = cJSON_GetArraySize(arr);
    cJSON_Delete(arr);
    pthread_mutex_unlock(&s_mu);
    return n;
}

int wifi_service_store_item(int idx, char *ssid, size_t cap)
{
    if (!ssid || cap == 0)
        return DG_ERR_PARAM;
    pthread_mutex_lock(&s_mu);
    cJSON *arr = store_load();
    cJSON *it = cJSON_GetArrayItem(arr, idx);
    int rc = DG_ERR_NOT_FOUND;
    if (it) {
        cJSON *s = cJSON_GetObjectItemCaseSensitive(it, "ssid");
        if (cJSON_IsString(s)) {
            snprintf(ssid, cap, "%s", s->valuestring);
            rc = DG_OK;
        }
    }
    cJSON_Delete(arr);
    pthread_mutex_unlock(&s_mu);
    return rc;
}

int wifi_service_store_json(char *out, size_t cap)
{
    if (!out || cap == 0)
        return DG_ERR_PARAM;
    pthread_mutex_lock(&s_mu);
    cJSON *arr = store_load();
    /* 只出 ssid——psk 永不出服务 */
    cJSON *pub = cJSON_CreateArray();
    cJSON *it;
    cJSON_ArrayForEach(it, arr)
    {
        cJSON *s = cJSON_GetObjectItemCaseSensitive(it, "ssid");
        if (cJSON_IsString(s)) {
            cJSON *o = cJSON_CreateObject();
            cJSON_AddStringToObject(o, "ssid", s->valuestring);
            cJSON_AddItemToArray(pub, o);
        }
    }
    char *s = cJSON_PrintUnformatted(pub);
    snprintf(out, cap, "%s", s ? s : "[]");
    cJSON_free(s);
    cJSON_Delete(pub);
    cJSON_Delete(arr);
    pthread_mutex_unlock(&s_mu);
    return DG_OK;
}

/* 同步实现(仅 worker 调用;公共入口见下方入队包装) */
static int join_sync(const char *ssid, const char *psk)
{
    if (!ssid || !ssid[0])
        return DG_ERR_PARAM;
    pthread_mutex_lock(&s_mu);
    if (!s_running) {
        pthread_mutex_unlock(&s_mu);
        return DG_ERR_NOT_INIT;
    }
    cJSON *arr = store_load();
    int idx = store_find(arr, ssid);
    if (idx < 0) {
        if (cJSON_GetArraySize(arr) >= WIFI_STORE_MAX) {
            cJSON_Delete(arr);
            pthread_mutex_unlock(&s_mu);
            DG_LOGW(TAG, "已存网络满 %d 条,拒绝加入 %s", WIFI_STORE_MAX, ssid);
            return DG_ERR_BUSY;
        }
        cJSON *o = cJSON_CreateObject();
        cJSON_AddStringToObject(o, "ssid", ssid);
        cJSON_AddStringToObject(o, "psk", psk ? psk : "");
        cJSON_AddItemToArray(arr, o);
    } else {
        cJSON *o = cJSON_GetArrayItem(arr, idx);
        cJSON_DeleteItemFromObject(o, "psk");
        cJSON_AddStringToObject(o, "psk", psk ? psk : "");
    }
    int rc = store_save(arr);
    cJSON_Delete(arr);
    pthread_mutex_unlock(&s_mu);         /* push_store/select 内含 wpa_cli,不持锁 */
    if (rc != DG_OK)
        return rc;
    push_store();
    supplicant_select(ssid);             /* 立即选网(不等 supplicant 扫描自选) */
    DG_LOGI(TAG, "加入网络 %s(psk %s)", ssid, psk && psk[0] ? "已设" : "开放");
    return DG_OK;
}

static int remove_sync(const char *ssid)
{
    if (!ssid || !ssid[0])
        return DG_ERR_PARAM;
    pthread_mutex_lock(&s_mu);
    if (!s_running) {
        pthread_mutex_unlock(&s_mu);
        return DG_ERR_NOT_INIT;
    }
    cJSON *arr = store_load();
    int idx = store_find(arr, ssid);
    if (idx < 0) {
        cJSON_Delete(arr);
        pthread_mutex_unlock(&s_mu);
        return DG_ERR_NOT_FOUND;
    }
    cJSON_DeleteItemFromArray(arr, idx);
    int rc = store_save(arr);
    cJSON_Delete(arr);
    pthread_mutex_unlock(&s_mu);         /* push_store 内含 wpa_cli,不持锁 */
    if (rc != DG_OK)
        return rc;
    push_store();
    DG_LOGI(TAG, "删除网络 %s", ssid);
    return DG_OK;
}

/* 公共入口:入队即返回(async;结果看日志与 GET /api/wifi 状态)。
 * 上限/存在性在入队前同步预检——HTTP 层要按契约立即回 400/404,
 * 不能等 worker 事后才知道(2026-12-11 板测:删不存在 ssid 回了 202)。 */
int wifi_service_join(const char *ssid, const char *psk)
{
    if (!ssid || !ssid[0])
        return DG_ERR_PARAM;
    pthread_mutex_lock(&s_mu);
    bool up = s_running;
    if (up) {
        cJSON *arr = store_load();
        int idx = store_find(arr, ssid);
        int n = cJSON_GetArraySize(arr);
        cJSON_Delete(arr);
        if (idx < 0 && n >= WIFI_STORE_MAX) {
            pthread_mutex_unlock(&s_mu);
            DG_LOGW(TAG, "已存网络满 %d 条,拒绝加入 %s", WIFI_STORE_MAX, ssid);
            return DG_ERR_BUSY;
        }
    }
    pthread_mutex_unlock(&s_mu);
    if (!up)
        return DG_ERR_NOT_INIT;
    return enqueue(WIFI_OP_JOIN, ssid, psk);
}

int wifi_service_remove(const char *ssid)
{
    if (!ssid || !ssid[0])
        return DG_ERR_PARAM;
    pthread_mutex_lock(&s_mu);
    bool up = s_running;
    int idx = -1;
    if (up) {
        cJSON *arr = store_load();
        idx = store_find(arr, ssid);
        cJSON_Delete(arr);
    }
    pthread_mutex_unlock(&s_mu);
    if (!up)
        return DG_ERR_NOT_INIT;
    if (idx < 0)
        return DG_ERR_NOT_FOUND;
    return enqueue(WIFI_OP_REMOVE, ssid, NULL);
}

int wifi_service_status_json(char *out, size_t cap)
{
    if (!out || cap == 0)
        return DG_ERR_PARAM;
    wifi_status_t st;
    if (wifi_service_status_get(&st) != DG_OK) {
        snprintf(out, cap, "{\"state\":\"unavailable\"}");
        return DG_OK;
    }
    cJSON *o = cJSON_CreateObject();
    cJSON_AddStringToObject(o, "state", st.state);
    cJSON_AddStringToObject(o, "ssid", st.ssid);
    char *s = cJSON_PrintUnformatted(o);
    snprintf(out, cap, "%s", s ? s : "{}");
    cJSON_free(s);
    cJSON_Delete(o);
    return DG_OK;
}

int wifi_service_status_get(wifi_status_t *out)
{
    if (!out)
        return DG_ERR_PARAM;
    memset(out, 0, sizeof(*out));
    char raw[CMD_OUT_MAX];
    if (run_wpa_cli((char *[]){"status", NULL}, raw, sizeof(raw)) != DG_OK) {
        snprintf(out->state, sizeof(out->state), "unavailable");
        return DG_OK;
    }
    char *line = strtok(raw, "\n");
    while (line) {
        if (!strncmp(line, "wpa_state=", 10))
            snprintf(out->state, sizeof(out->state), "%s", line + 10);
        else if (!strncmp(line, "ssid=", 5))
            snprintf(out->ssid, sizeof(out->ssid), "%s", line + 5);
        line = strtok(NULL, "\n");
    }
    return DG_OK;
}
