/* The photo's easter egg: promo.vid on a loop.
 *
 * The Pi's hardware decoder (bcm2835-codec, a V4L2 memory-to-memory device)
 * writes RGB565, which is what the panel takes, and the clips are stored in the
 * panel's own portrait orientation. So a frame costs one copy, with no library
 * to install and no scaling, rotation or colour conversion on the CPU. */
#include "promo.h"
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>
#include <linux/videodev2.h>

#define DEV      "/dev/video10"      /* fixed by the driver's decode_video_nr */
#define PANEL_W  720
#define PANEL_H  1280
#define FRAME_MS(n) ((uint32_t)((n) * 1000ull / 30))
#define N_BUF    4
#define AU_MAX   (512 * 1024)

enum { IN, OUT };                    /* H.264 into the decoder, pixels out of it */
static const int TYPE[2] = { V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE, V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE };
static int      fd = -1;
static FILE    *f;
static struct { void *p; size_t len; } mem[2][N_BUF];
static int      free_in[N_BUF], n_free, ready[N_BUF], n_ready, line;
static uint32_t t0, shown;

static int queue(int side, int i, unsigned used)
{
    struct v4l2_plane pl = { .bytesused = used, .length = mem[side][i].len };
    struct v4l2_buffer b = { .type = TYPE[side], .memory = V4L2_MEMORY_MMAP, .index = i,
                             .length = 1, .m.planes = &pl };
    return ioctl(fd, VIDIOC_QBUF, &b);
}

/* Buffer index, or -1 with errno EAGAIN when none is done yet. */
static int dequeue(int side)
{
    struct v4l2_plane pl = { 0 };
    struct v4l2_buffer b = { .type = TYPE[side], .memory = V4L2_MEMORY_MMAP, .length = 1, .m.planes = &pl };
    return ioctl(fd, VIDIOC_DQBUF, &b) ? -1 : (int)b.index;
}

static int setup(int side, unsigned fourcc, unsigned size)
{
    struct v4l2_format fm = { .type = TYPE[side] };
    fm.fmt.pix_mp.width = PANEL_W;
    fm.fmt.pix_mp.height = PANEL_H;
    fm.fmt.pix_mp.pixelformat = fourcc;
    fm.fmt.pix_mp.num_planes = 1;
    fm.fmt.pix_mp.plane_fmt[0].sizeimage = size;
    if (ioctl(fd, VIDIOC_S_FMT, &fm) || fm.fmt.pix_mp.pixelformat != fourcc) return -1;
    if (side == OUT) line = fm.fmt.pix_mp.plane_fmt[0].bytesperline;

    struct v4l2_requestbuffers rq = { .count = N_BUF, .type = TYPE[side], .memory = V4L2_MEMORY_MMAP };
    if (ioctl(fd, VIDIOC_REQBUFS, &rq) || rq.count != N_BUF) return -1;
    for (int i = 0; i < N_BUF; i++) {
        struct v4l2_plane pl = { 0 };
        struct v4l2_buffer b = { .type = TYPE[side], .memory = V4L2_MEMORY_MMAP, .index = i,
                                 .length = 1, .m.planes = &pl };
        if (ioctl(fd, VIDIOC_QUERYBUF, &b)) return -1;
        void *p = mmap(NULL, pl.length, PROT_READ | PROT_WRITE, MAP_SHARED, fd, pl.m.mem_offset);
        if (p == MAP_FAILED) return -1;
        mem[side][i].p = p;
        mem[side][i].len = pl.length;
        if (side == IN) free_in[n_free++] = i;
        else if (queue(OUT, i, 0)) return -1;
    }
    int type = TYPE[side];
    return ioctl(fd, VIDIOC_STREAMON, &type);
}

int promo_open(void)
{
    n_free = n_ready = 0;
    t0 = shown = 0;
    if (!(f = fopen("promo.vid", "rb"))) { perror("promo.vid"); return -1; }
    fd = open(DEV, O_RDWR | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0 || setup(IN, V4L2_PIX_FMT_H264, AU_MAX) || setup(OUT, V4L2_PIX_FMT_RGB565, 0) ||
        line < PANEL_W * 2 || mem[OUT][0].len < (size_t)line * PANEL_H) {
        perror("promo: " DEV);
        promo_close();
        return -1;
    }
    return 0;
}

/* Next access unit into buffer i, starting over at the end of the file. Every
 * clip begins with a keyframe, so the decoder needs no reset at the seam. */
static int feed(int i)
{
    uint32_t n;
    if (fread(&n, 4, 1, f) != 1) {
        rewind(f);
        if (fread(&n, 4, 1, f) != 1) return -1;
    }
    if (n == 0 || n > mem[IN][i].len || fread(mem[IN][i].p, 1, n, f) != n) return -1;
    return queue(IN, i, n);
}

int promo_step(uint32_t ms, uint8_t *fb, int stride)
{
    int i;
    while ((i = dequeue(IN)) >= 0) free_in[n_free++] = i;
    if (errno != EAGAIN) return -1;
    while (n_free > 0) if (feed(free_in[--n_free])) return -1;
    while ((i = dequeue(OUT)) >= 0) ready[n_ready++] = i;
    if (errno != EAGAIN) return -1;

    if (n_ready == 0) return 0;
    if (shown == 0) t0 = ms;
    uint32_t late = ms - t0 - FRAME_MS(shown);
    if ((int32_t)late < -8) return 0;                    /* the refresh nearest to when it is due */
    if (late > 200) t0 += late;                          /* fell behind: slip, do not race */

    i = ready[0];
    memmove(ready, ready + 1, --n_ready * sizeof ready[0]);
    const uint8_t *px = mem[OUT][i].p;
    if (line == stride) memcpy(fb, px, (size_t)stride * PANEL_H);
    else for (int y = 0; y < PANEL_H; y++) memcpy(fb + y * stride, px + y * line, PANEL_W * 2);
    shown++;
    return queue(OUT, i, 0) ? -1 : 1;
}

void promo_close(void)
{
    for (int s = 0; s < 2; s++)
        for (int i = 0; i < N_BUF; i++) {
            if (mem[s][i].p) munmap(mem[s][i].p, mem[s][i].len);
            mem[s][i].p = NULL;
        }
    if (fd >= 0) close(fd);                              /* also stops the stream */
    if (f) fclose(f);
    fd = -1;
    f = NULL;
}
