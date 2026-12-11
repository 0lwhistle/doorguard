/*
 * stream_core.c — 统一推流层核心实现(2026-12-12)
 *
 * 线程契约:相机只在 worker 线程拉(camera_latest,只读窗口);连接/编码归
 * sink 与传输层。时钟按 D1 决议取「活跃 sink 帧率最大值」:WS-only=10fps,
 * RTSP 在看=20fps,订阅增减时重估——单线程分档节流,不起每 sink 线程。
 * park/唤醒/claim 语义与原 web_stream.c 逐行对应(2026-10-14 拍板不变):
 * 聚合订阅归零睡条件变量(零唤醒),停车时释放相机取帧开关。
 */
#define _GNU_SOURCE  /* pthread_cond_clockwait:等待时钟切 MONOTONIC */
#include "stream_core.h"

#include "camera.h"
#include "dg_log.h"
#include "err.h"
#include "timeutil.h"

#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static const char *TAG = "[STREAM]";

static pthread_t s_thread;
static pthread_mutex_t s_mtx = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t s_cv = PTHREAD_COND_INITIALIZER;
static bool s_running = false;        /* 线程生命周期(worker 自检退出) */

/* sink 表(start 传入,只读);enabled 由各自 start() 的返回值裁定 */
static const dg_stream_sink_t *s_sinks[DG_STREAM_SINK_MAX];
static bool s_enabled[DG_STREAM_SINK_MAX];
static int s_viewers[DG_STREAM_SINK_MAX];
static int s_sink_n;

static bool s_claimed;                /* 当前是否持有相机取帧开关 */

static int aggregate_viewers_locked(void)
{
    int total = 0;
    for (int i = 0; i < s_sink_n; i++)
        total += s_viewers[i];
    return total;
}

static bool any_enabled_locked(void)
{
    for (int i = 0; i < s_sink_n; i++) {
        if (s_enabled[i])
            return true;
    }
    return false;
}

static int count_enabled_locked(void)
{
    int n = 0;
    for (int i = 0; i < s_sink_n; i++) {
        if (s_enabled[i])
            n++;
    }
    return n;
}

/* 活跃(enabled 且有订阅)sink 的最大帧率;聚合>0 时必有 sink 有订阅
 * (被屏蔽 sink 的订阅请求在 add 处已拒),故恒 ≥1 */
static int active_fps_locked(void)
{
    int fps = 0;
    for (int i = 0; i < s_sink_n; i++) {
        if (s_enabled[i] && s_viewers[i] > 0 && s_sinks[i]->fps > fps)
            fps = s_sinks[i]->fps;
    }
    return fps > 0 ? fps : 1;
}

/* 睡到截止时刻(now_mono_ms 单调域;被调度惊醒则继续睡) */
static void sleep_to(int64_t deadline)
{
    while (true) {
        int64_t now = now_mono_ms();
        if (now >= deadline)
            return;
        struct timespec ts = {
            .tv_sec = 0,
            .tv_nsec = (long)(deadline - now) * 1000000L,
        };
        nanosleep(&ts, NULL);
    }
}

/* 停车:聚合无人时线程睡在条件变量上(用户拍板"平时不跑"),零唤醒零相机
 * 开销;订阅/退订/停服各经 broadcast 唤醒重判。超时 1s 只是 quit 兜底,
 * 正常增减订都走即时唤醒。返回 true = 停服退出 */
static bool park_until_viewer_or_quit(void)
{
    pthread_mutex_lock(&s_mtx);
    while (s_running && aggregate_viewers_locked() <= 0) {
        if (s_claimed) {
            camera_stream_preview_set(false);    /* 顺手释放取帧(纯标志写) */
            s_claimed = false;
            DG_LOGI(TAG, "无订阅者,推流取帧已停");
        }
        struct timespec ts;
        clock_gettime(CLOCK_MONOTONIC, &ts);
        ts.tv_sec += 1;                          /* 兜底周期,正常不走到 */
        pthread_cond_clockwait(&s_cv, &s_mtx, CLOCK_MONOTONIC, &ts);
    }
    bool quit = !s_running;
    pthread_mutex_unlock(&s_mtx);
    return quit;
}

static void *worker(void *arg)
{
    (void)arg;
    while (true) {
        if (park_until_viewer_or_quit())
            break;

        /* 时钟按当前活跃帧率取整周期;截止时刻先于工作确定——派发+编码
         * 耗时(板上 JPEG ~15ms/帧)不挤占节拍,「固定帧率」才名副其实。
         * 派发名单锁内快照(增减订并发安全;快照后新增订下拍自然赶上) */
        int fps, active;
        bool run[DG_STREAM_SINK_MAX];
        pthread_mutex_lock(&s_mtx);
        fps = active_fps_locked();
        active = 0;
        for (int i = 0; i < s_sink_n; i++) {
            run[i] = s_enabled[i] && s_viewers[i] > 0;
            if (run[i])
                active++;
        }
        pthread_mutex_unlock(&s_mtx);
        int64_t deadline = now_mono_ms() + 1000 / fps;

        if (!s_claimed) {
            camera_stream_preview_set(true);
            s_claimed = true;
            DG_LOGI(TAG, "开始推流取帧(时钟 %dfps,%d 路 sink 活跃)", fps, active);
        }

        const camera_frame_t *f = camera_latest();
        if (f) {
            for (int i = 0; i < s_sink_n; i++) {
                if (run[i] && s_sinks[i]->on_frame)
                    s_sinks[i]->on_frame(f, s_sinks[i]->ud);
            }
        }
        sleep_to(deadline);
    }
    if (s_claimed)
        camera_stream_preview_set(false);
    return NULL;
}

int stream_core_start(const dg_stream_sink_t *const *sinks, int n)
{
    if (n > DG_STREAM_SINK_MAX)
        return DG_ERR_INTERNAL;
    pthread_mutex_lock(&s_mtx);
    if (s_running) {
        pthread_mutex_unlock(&s_mtx);
        return DG_OK;
    }
    memset(s_enabled, 0, sizeof(s_enabled));
    memset(s_viewers, 0, sizeof(s_viewers));
    s_sink_n = n;
    for (int i = 0; i < n; i++)
        s_sinks[i] = sinks[i];

    int fatal = DG_OK;
    for (int i = 0; i < n; i++) {
        int rc = s_sinks[i]->start(s_sinks[i]->ud);
        if (rc == DG_OK) {
            s_enabled[i] = true;
        } else if (rc != DG_ERR_UNSUPPORTED) {
            fatal = rc;      /* 致命:按原错误码整体失败(语义同旧 start) */
            break;
        }
        /* DG_ERR_UNSUPPORTED:按配置屏蔽,标记停用继续 */
    }
    if (fatal != DG_OK) {
        for (int i = 0; i < n; i++) {
            if (s_enabled[i]) {
                s_sinks[i]->stop(s_sinks[i]->ud);
                s_enabled[i] = false;
            }
        }
        s_sink_n = 0;
        pthread_mutex_unlock(&s_mtx);
        return fatal;
    }
    if (!any_enabled_locked()) {
        /* 全部 sink 被配置屏蔽:空转成功,不建线程(订阅按 UNSUPPORTED 拒) */
        DG_LOGI(TAG, "推流服务空转(全部 sink 被配置屏蔽)");
        pthread_mutex_unlock(&s_mtx);
        return DG_OK;
    }
    s_running = true;
    s_claimed = false;
    int rc = pthread_create(&s_thread, NULL, worker, NULL);
    if (rc != 0) {
        s_running = false;
        for (int i = 0; i < n; i++) {
            if (s_enabled[i]) {
                s_sinks[i]->stop(s_sinks[i]->ud);
                s_enabled[i] = false;
            }
        }
        s_sink_n = 0;
        pthread_mutex_unlock(&s_mtx);
        DG_LOGE(TAG, "推流线程创建失败 rc=%d", rc);
        return DG_ERR_INTERNAL;
    }
    pthread_mutex_unlock(&s_mtx);
    DG_LOGI(TAG, "统一推流服务就绪(%d 路 sink,%d 路启用)", n, count_enabled_locked());
    return DG_OK;
}

void stream_core_stop(void)
{
    pthread_mutex_lock(&s_mtx);
    if (!s_running) {
        pthread_mutex_unlock(&s_mtx);
        return;
    }
    s_running = false;
    memset(s_viewers, 0, sizeof(s_viewers));
    pthread_cond_broadcast(&s_cv);           /* 唤醒停车中的 worker 走退出分支 */
    pthread_mutex_unlock(&s_mtx);
    pthread_join(s_thread, NULL);
    pthread_mutex_lock(&s_mtx);
    for (int i = 0; i < s_sink_n; i++) {
        if (s_enabled[i])
            s_sinks[i]->stop(s_sinks[i]->ud);
    }
    s_sink_n = 0;
    pthread_mutex_unlock(&s_mtx);
    DG_LOGI(TAG, "统一推流服务已停");
}

bool stream_core_available(int idx)
{
    pthread_mutex_lock(&s_mtx);
    bool ok = idx >= 0 && idx < s_sink_n && s_running && s_enabled[idx];
    pthread_mutex_unlock(&s_mtx);
    return ok;
}

int stream_core_viewer_add(int idx)
{
    pthread_mutex_lock(&s_mtx);
    if (idx < 0 || idx >= s_sink_n || !s_running || !s_enabled[idx]) {
        pthread_mutex_unlock(&s_mtx);
        return DG_ERR_UNSUPPORTED;   /* 配置关闭:能力不可用(语义同 err.h) */
    }
    if (s_viewers[idx] >= s_sinks[idx]->max_viewers) {
        pthread_mutex_unlock(&s_mtx);
        return DG_ERR_BUSY;
    }
    s_viewers[idx]++;
    int n = s_viewers[idx];
    const dg_stream_sink_t *sk = s_sinks[idx];
    pthread_cond_broadcast(&s_cv);           /* 唤醒停车中的 worker 开始取帧 */
    pthread_mutex_unlock(&s_mtx);
    if (n == 1) {
        DG_LOGI(TAG, "%s 客户端订阅监控画面", sk->name);
        if (sk->on_viewers)                  /* 锁外回调(S3:兴趣配对声明) */
            sk->on_viewers(1, sk->ud);
    }
    return DG_OK;
}

void stream_core_viewer_remove(int idx)
{
    pthread_mutex_lock(&s_mtx);
    if (idx >= 0 && idx < s_sink_n && s_viewers[idx] > 0)
        s_viewers[idx]--;
    bool now_zero = (idx >= 0 && idx < s_sink_n && s_viewers[idx] == 0);
    const dg_stream_sink_t *sk =
        (idx >= 0 && idx < s_sink_n) ? s_sinks[idx] : NULL;
    pthread_cond_broadcast(&s_cv);           /* 令 worker 尽快停车释放取帧 */
    pthread_mutex_unlock(&s_mtx);
    if (now_zero && sk && sk->on_viewers)
        sk->on_viewers(0, sk->ud);
}

bool stream_core_active(void)
{
    pthread_mutex_lock(&s_mtx);
    bool on = s_running && aggregate_viewers_locked() > 0;
    pthread_mutex_unlock(&s_mtx);
    return on;
}
