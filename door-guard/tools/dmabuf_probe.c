/*
 * dmabuf_probe.c — E1 实验:CPU 读 CMA dma-heap NV12 的一致性判定(2026-12-12)
 *
 * 背景:相机直通池设计口径「CPU 不 mmap,全程硬件读写」(camera_board.c vid_setup);
 * RTSP sink 将成为首个 CPU 读方。本探针在真机上回答三件事:
 *   ①新鲜度——CPU mmap 后能否读到 RGA(imrotate)新写的内容(校验和随帧变化);
 *   ②必要性——要不要 DMA_BUF_IOCTL_SYNC(BEGIN/END READ)包住读;
 *   ③代价——每帧 ~1.3MB memcpy 的耗时量级(喂 rtsp_sink 拷贝规则用)。
 *
 * 判读:A 相(无 SYNC)/B 相(带 SYNC)各采 200 帧。两相校验和都在变=不必
 * SYNC;仅 SYNC 相变化=必须 SYNC;两相都不变=读到陈旧页,方案否决回炉。
 *
 * 用法:停 S60doorguard 后板上直接跑(应用独占 /dev/video51);参数=每相帧数。
 */
#include "camera.h"
#include "dg_log.h"
#include "err.h"
#include "timeutil.h"

#include <errno.h>
#include <linux/dma-buf.h>
#include <sys/ioctl.h>
#include <sys/mman.h>

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define TAG "[E1]"
#define MAP_CACHE_MAX 8

static struct {
    int fd;
    void *addr;
    size_t size;
} s_maps[MAP_CACHE_MAX];

/* fd→映射缓存(池只 4 个 fd,轮转复用;同一 fd 只 mmap 一次) */
static void *map_of(int fd, size_t size)
{
    for (int i = 0; i < MAP_CACHE_MAX; i++) {
        if (s_maps[i].fd == fd)
            return s_maps[i].addr;
    }
    /* 双策略试探:先 RW;RO 只读映射个别导出器不收(EINVAL) */
    void *p = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    const char *how = "RW";
    if (p == MAP_FAILED) {
        DG_LOGW(TAG, "RW mmap fd=%d 失败:%s,退化试 RO", fd, strerror(errno));
        p = mmap(NULL, size, PROT_READ, MAP_SHARED, fd, 0);
        how = "RO";
    }
    if (p == MAP_FAILED) {
        DG_LOGE(TAG, "RO mmap fd=%d 也失败:%s", fd, strerror(errno));
        return NULL;
    }
    DG_LOGI(TAG, "mmap fd=%d 成功(%s,%zu 字节)", fd, how, size);
    for (int i = 0; i < MAP_CACHE_MAX; i++) {
        if (!s_maps[i].addr) {
            s_maps[i].fd = fd;
            s_maps[i].addr = p;
            s_maps[i].size = size;
            break;
        }
    }
    return p;
}

static void noop_frame(const camera_frame_t *frame, void *ud)
{
    (void)frame;
    (void)ud;
}

/* 一相采样:frames 帧,phase_b=带 SYNC。返回校验和变化次数 */
static int run_phase(int frames, bool phase_b, size_t size, uint8_t *local,
                     double *copy_us_avg)
{
    uint64_t last_sum = 0;
    int changes = 0, got = 0, seq_skips = 0;
    double copy_us_total = 0;
    int seen_seq = -1;

    for (int i = 0; got < frames; i++) {
        camera_poll();
        const camera_dmabuf_t *d = camera_latest_dmabuf();
        if (!d || d->seq == 0) {
            usleep(5000);
            if (i > 20000)
                break;                       /* ~100s 无帧,放弃 */
            continue;
        }
        if (d->seq == (uint32_t)seen_seq) {
            usleep(8000);                    /* 还没新帧,等一拍 */
            if (++seq_skips > 4000)
                break;
            continue;
        }
        seen_seq = (int)d->seq;

        void *p = map_of(d->fd, size);
        if (!p)
            break;
        size_t bytes = (size_t)d->stride * (d->h + d->h / 2);
        if (bytes > size)
            bytes = size;

        if (phase_b) {
            struct dma_buf_sync sync = {
                .flags = DMA_BUF_SYNC_START | DMA_BUF_SYNC_READ,
            };
            ioctl(d->fd, DMA_BUF_IOCTL_SYNC, &sync);
        }
        int64_t t0 = now_mono_ms();
        memcpy(local, p, bytes);
        int64_t t1 = now_mono_ms();
        if (phase_b) {
            struct dma_buf_sync sync = { .flags = DMA_BUF_SYNC_END };
            ioctl(d->fd, DMA_BUF_IOCTL_SYNC, &sync);
        }

        uint64_t sum = 0;
        for (size_t k = 0; k < bytes; k += 97)   /* 抽样求和,1.3MB 取 ~14K 样 */
            sum += local[k];
        if (got > 0 && sum != last_sum)
            changes++;
        last_sum = sum;
        copy_us_total += (double)(t1 - t0);
        got++;
    }
    *copy_us_avg = got ? copy_us_total / got : 0;
    DG_LOGI(TAG, "%s相:%d 帧新鲜读取,校验和变化 %d 次,平均 memcpy %.3f ms",
            phase_b ? "B(SYNC) " : "A(无SYNC)", got, changes, *copy_us_avg);
    return changes;
}

int main(int argc, char **argv)
{
    int frames = argc > 1 ? atoi(argv[1]) : 200;

    if (camera_init(NULL, noop_frame, NULL) != DG_OK) {
        DG_LOGE(TAG, "camera_init 失败");
        return 1;
    }
    for (int t = 0; t < 300; t++) {          /* 等 STREAMON+首帧(AIQ 起来要几秒) */
        camera_poll();
        if (camera_stream_on() && camera_last_frame_ms() > 0)
            break;
        usleep(100000);
    }
    if (!camera_stream_on()) {
        DG_LOGE(TAG, "取流 30s 未就绪");
        return 1;
    }

    /* 首次拉取只锁存 s_dbuf_requested,旋转在后续 poll 才开始——等首帧发布 */
    const camera_dmabuf_t *d = NULL;
    for (int t = 0; t < 500; t++) {
        camera_poll();
        d = camera_latest_dmabuf();
        if (d && d->seq > 0)
            break;
        usleep(20000);
    }
    if (!d || d->seq == 0) {
        DG_LOGE(TAG, "直通池 10s 无帧");
        return 1;
    }
    /* 映射长度必须 ≤ 缓冲分配值:vendor 堆按 len 校验,超了 EINVAL(首跑实测)。
     * 与 camera_board vid_setup 同款页对齐公式 */
    size_t nv12 = (size_t)d->stride * (d->h + d->h / 2);
    size_t size = (nv12 + 4095) & ~(size_t)4095;
    uint8_t *local = malloc(size);
    if (!local) {
        DG_LOGE(TAG, "local 缓冲分配失败");
        return 1;
    }
    DG_LOGI(TAG, "直通帧 %dx%d stride=%d seq=%u,读窗口 %zu 字节", d->w, d->h,
            d->stride, d->seq, (size_t)d->stride * (d->h + d->h / 2));

    double us_a = 0, us_b = 0;
    int ch_a = run_phase(frames, false, size, local, &us_a);
    int ch_b = run_phase(frames, true, size, local, &us_b);

    DG_LOGI(TAG, "结论:%s", (ch_a > 0 && ch_b > 0) ? "两相都新鲜→不必 SYNC"
                          : (ch_b > 0) ? "仅 SYNC 相新鲜→必须 SYNC"
                          : (ch_a > 0) ? "仅无 SYNC 相新鲜(异常,需人工研判)"
                                       : "两相都陈旧→CPU 读此堆不可行,方案回炉");
    free(local);
    return 0;
}
