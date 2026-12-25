/* Minimal LVGL 8.3 harness: Waveshare 9" DSI panel (fbdev) + Goodix touch (evdev).
 *
 * The panel is physically 720x1280 portrait. The UI is 1280x720 landscape,
 * so LVGL rotates in software: we hand LVGL the NATIVE size and set ROT_90,
 * and lv_disp_get_hor_res() then reports 1280x720 to the UI code.
 *
 * ponytail: software rotation costs a full-frame rotate per refresh (~1.8MB on
 * a Pi 3A+, so expect low double-digit fps). If that's too slow, the upgrade
 * path is the DRM backend with a hardware plane-rotation property.
 */
#define _GNU_SOURCE
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/ioctl.h>
#include <sys/time.h>
#include <drm/drm.h>
#include <linux/fb.h>
#include <linux/input.h>
#include <glob.h>
#include <lvgl/lvgl.h>
#include "src/ui.h"
#include "src/touch.h"
#include "src/promo.h"

#define FB_DEV     "/dev/fb0"

#define PANEL_W 720
#define PANEL_H 1280

/* Touch calibration knobs. The panel controller reports in native portrait
 * coords; flip these if the pointer moves the wrong way after rotation. */
/* Runtime-overridable: TOUCH_SWAP / TOUCH_INVX / TOUCH_INVY env vars (0|1). */
/* Pass NATIVE (unrotated) panel coords to LVGL: lv_indev.c's
 * indev_pointer_proc() already applies disp_drv.rotated itself. Rotating
 * here as well double-rotates and puts every touch 90 degrees off.
 * These stay as calibration knobs for a differently-mounted panel. */
static int t_swap = 0, t_invx = 0, t_invy = 0, t_debug = 0;
static void touch_cfg_from_env(void)
{
    const char *e;
    if ((e = getenv("TOUCH_SWAP"))) t_swap = atoi(e);
    if ((e = getenv("TOUCH_INVX"))) t_invx = atoi(e);
    if ((e = getenv("TOUCH_INVY"))) t_invy = atoi(e);
    if ((e = getenv("TOUCH_DEBUG"))) t_debug = atoi(e);
    printf("touch cfg: swap=%d invx=%d invy=%d\n", t_swap, t_invx, t_invy);
}

static int      fbfd = -1, touch_fd = -1;
static uint8_t *fbmem;
static int      fb_stride, fb_bytes_pp;
/* Touch raw ranges, read from the driver rather than assumed. */
static int      t_max_x = 0, t_max_y = 0;

/* Find the touchscreen by NAME, not by event index: /dev/input/eventN
 * numbering shifts with USB enumeration order across reboots. */
static int open_touch(void)
{
    char path[32], name[256];
    for (int i = 0; i < 32; i++) {
        snprintf(path, sizeof path, "/dev/input/event%d", i);
        int fd = open(path, O_RDONLY | O_NONBLOCK);
        if (fd < 0) continue;
        name[0] = 0;
        if (ioctl(fd, EVIOCGNAME(sizeof name), name) >= 0 && strcasestr(name, "goodix")) {
            struct input_absinfo ai;
            if (ioctl(fd, EVIOCGABS(ABS_MT_POSITION_X), &ai) == 0 && ai.maximum > 0) t_max_x = ai.maximum;
            else if (ioctl(fd, EVIOCGABS(ABS_X), &ai) == 0 && ai.maximum > 0) t_max_x = ai.maximum;
            if (ioctl(fd, EVIOCGABS(ABS_MT_POSITION_Y), &ai) == 0 && ai.maximum > 0) t_max_y = ai.maximum;
            else if (ioctl(fd, EVIOCGABS(ABS_Y), &ai) == 0 && ai.maximum > 0) t_max_y = ai.maximum;
            if (t_max_x <= 0) t_max_x = PANEL_W - 1;
            if (t_max_y <= 0) t_max_y = PANEL_H - 1;
            printf("touch: %s \"%s\" raw range %dx%d\n", path, name, t_max_x, t_max_y);
            return fd;
        }
        close(fd);
    }
    fprintf(stderr, "touch: no Goodix device found\n");
    return -1;
}

static void fb_flush(lv_disp_drv_t *drv, const lv_area_t *area, lv_color_t *color_p)
{
    int w = area->x2 - area->x1 + 1;
    for (int y = area->y1; y <= area->y2; y++) {
        memcpy(fbmem + y * fb_stride + area->x1 * fb_bytes_pp,
               color_p, w * fb_bytes_pp);
        color_p += w;
    }
    lv_disp_flush_ready(drv);
}

/* Redraw in columns of 16. lv_refr.c keeps "rows per rotated chunk" in an
 * int16, and with LV_DISP_ROT_MAX_BUF this large an area under 10px wide
 * overflows it: the flush then gets a negative width and memcpy crashes. The
 * rail sliding in is where such slivers come from. */
#define MIN_COLS 16
_Static_assert(LV_DISP_ROT_MAX_BUF / sizeof(lv_color_t) / MIN_COLS <= INT16_MAX,
               "rotation chunk overflows lv_coord_t: raise MIN_COLS");
static void widen_area(lv_disp_drv_t *drv, lv_area_t *a)
{
    (void)drv;
    a->x1 &= ~(MIN_COLS - 1);
    a->x2 |= MIN_COLS - 1;
}

static void touch_read(lv_indev_drv_t *drv, lv_indev_data_t *data)
{
    static int raw_x = 0, raw_y = 0, hw_pressed = 0, deferred = 0;
    struct input_event ev;
    int saw_press = 0;

    while (read(touch_fd, &ev, sizeof(ev)) == (ssize_t)sizeof(ev)) {
        if (ev.type == EV_ABS) {
            if (ev.code == ABS_X || ev.code == ABS_MT_POSITION_X) raw_x = ev.value;
            else if (ev.code == ABS_Y || ev.code == ABS_MT_POSITION_Y) raw_y = ev.value;
        } else if (ev.type == EV_KEY && ev.code == BTN_TOUCH) {
            if (ev.value) saw_press = 1;
            hw_pressed = ev.value;
        }
    }

    int pressed = touch_latch(saw_press, hw_pressed, &deferred);

    /* raw -> panel-native pixels */
    int nx = (int)((long)raw_x * (PANEL_W - 1) / t_max_x);
    int ny = (int)((long)raw_y * (PANEL_H - 1) / t_max_y);

    /* native portrait -> logical landscape, matching LV_DISP_ROT_90 */
    int x, y;
    if (t_swap) { x = ny; y = nx; } else { x = nx; y = ny; }
    if (t_invx) x = (PANEL_H - 1) - x;
    if (t_invy) y = (PANEL_W - 1) - y;

    data->point.x = (lv_coord_t)x;
    data->point.y = (lv_coord_t)y;
    data->state = pressed ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
    /* Opt-in only: stdout draws over the UI on the panel console. */
    if (t_debug && pressed) fprintf(stderr, "touch raw=%d,%d -> %d,%d\n", raw_x, raw_y, x, y);
}

/* --- panel backlight -------------------------------------------------
 * The Waveshare panel MCU exposes a standard sysfs backlight. Found by
 * glob, not hardcoded: the i2c address shows up in the device name. */
static char bl_path[512];
static int  bl_max;

static void backlight_find(void)
{
    glob_t g;
    if (glob("/sys/class/backlight/*/brightness", 0, NULL, &g) == 0 && g.gl_pathc > 0) {
        snprintf(bl_path, sizeof bl_path, "%s", g.gl_pathv[0]);
        char mp[512];
        snprintf(mp, sizeof mp, "%s", g.gl_pathv[0]);
        char *slash = strrchr(mp, '/');
        if (slash) snprintf(slash, sizeof mp - (slash - mp), "/max_brightness");
        FILE *f = fopen(mp, "r");
        if (f) { if (fscanf(f, "%d", &bl_max) != 1) bl_max = 0; fclose(f); }
        printf("backlight: %s (max %d)\n", bl_path, bl_max);
    } else {
        printf("backlight: none found\n");
    }
    globfree(&g);
}

static void backlight_set_raw(int v)
{
    static int last = -1;
    if (!bl_path[0] || bl_max <= 0) return;
    if (v < 1) v = 1;
    if (v > bl_max) v = bl_max;
    /* A fade steps tens of times a second and mostly lands on the same raw
     * value twice running; every one of those was an open/write/close. */
    if (v == last) return;
    last = v;
    FILE *f = fopen(bl_path, "w");
    if (!f) { perror("backlight write"); return; }
    fprintf(f, "%d\n", v);
    fclose(f);
}

/* src/ui.c owns the policy and speaks raw; this file owns only the sysfs
 * write and the "never fully dark" clamp inside backlight_set_raw(). */
void ui_backlight_set_raw(int raw) { backlight_set_raw(raw); }
int  ui_backlight_raw_max(void)    { return bl_max; }

static uint32_t millis(void)
{
    struct timeval tv;
    gettimeofday(&tv, NULL);
    return (uint32_t)(tv.tv_sec * 1000 + tv.tv_usec / 1000);
}

/* The promo video writes straight to the framebuffer, so LVGL is left alone
 * until it ends and then repaints everything. */
static int promo_on, promo_held;
int ui_promo(int on)
{
    if (on == promo_on) return 0;
    if (on && promo_open()) return -1;
    if (!on) {
        promo_close();
        lv_obj_invalidate(lv_scr_act());
    }
    promo_on = on;
    promo_held = 1;
    return 0;
}

/* A new tap ends it; the finger still down from starting it does not. */
static void promo_run(void)
{
    lv_indev_data_t d = { 0 };
    touch_read(NULL, &d);
    int down = d.state == LV_INDEV_STATE_PRESSED, tap = down && !promo_held;
    promo_held = down;
    if (tap || promo_step(millis(), fbmem, fb_stride) < 0) ui_promo(0);
}

/* Partial buffers, sized in LOGICAL (post-rotation) width.
 * NOT full_refresh: LVGL 8.3 refuses to software-rotate a full-refresh
 * display ("cannot rotate a full refreshed display!") and silently skips
 * flush_cb entirely, leaving the panel showing whatever was there before.
 *
 * 240 rows, not 40. lv_refr.c rotates in chunks of LV_DISP_ROT_MAX_BUF and
 * flushes after each, so the two have to be raised together - at 40 rows
 * and a 10KB rotate buffer a full redraw was 180 rotate+flush passes, which
 * is exactly the top-to-bottom wipe you could watch happen. Now 3. */
#define DRAW_LINES 240
static lv_color_t draw_buf_1[PANEL_H * DRAW_LINES];
static lv_color_t draw_buf_2[PANEL_H * DRAW_LINES];

/* One pass of the loop per refresh of the panel: motion lands evenly and the
 * drawing starts just as the panel does. fbdev's FBIO_WAITFORVSYNC returns at
 * once on this driver, so ask DRM, which wants the right one of its pipes. */
static void frame_wait(void)
{
    static int fd = -2, pipe;
    if (fd == -2 && (fd = open("/dev/dri/card0", O_RDWR | O_CLOEXEC)) >= 0)
        ioctl(fd, DRM_IOCTL_DROP_MASTER, 0);          /* only here to watch */
    for (int tries = 0; fd >= 0 && tries < 4; tries++) {
        union drm_wait_vblank w = { .request = {
            .type = _DRM_VBLANK_RELATIVE | (pipe << _DRM_VBLANK_HIGH_CRTC_SHIFT), .sequence = 1 } };
        if (!ioctl(fd, DRM_IOCTL_WAIT_VBLANK, &w)) return;
        if (errno == EINTR) return;
        pipe = (pipe + 1) % 4;
    }
    usleep(5000);
}

int main(void)
{
    struct fb_var_screeninfo vinfo;
    struct fb_fix_screeninfo finfo;

    /* Panel dark before a single pixel is drawn, so boot and UI construction
     * happen unlit. It fades up once there is something worth looking at. */
    backlight_find();
    backlight_set_raw(1);

    fbfd = open(FB_DEV, O_RDWR);
    if (fbfd < 0) { perror("open " FB_DEV); return 1; }
    if (ioctl(fbfd, FBIOGET_VSCREENINFO, &vinfo) < 0) { perror("VSCREENINFO"); return 1; }
    if (ioctl(fbfd, FBIOGET_FSCREENINFO, &finfo) < 0) { perror("FSCREENINFO"); return 1; }

    fb_stride   = finfo.line_length;
    fb_bytes_pp = vinfo.bits_per_pixel / 8;
    printf("fb: %ux%u %ubpp stride=%d\n", vinfo.xres, vinfo.yres,
           vinfo.bits_per_pixel, fb_stride);

    if (vinfo.bits_per_pixel != LV_COLOR_DEPTH) {
        fprintf(stderr, "WARNING: fb is %u bpp but LV_COLOR_DEPTH is %d\n",
                vinfo.bits_per_pixel, LV_COLOR_DEPTH);
    }

    fbmem = mmap(NULL, finfo.smem_len, PROT_READ | PROT_WRITE, MAP_SHARED, fbfd, 0);
    if (fbmem == MAP_FAILED) { perror("mmap"); return 1; }

    touch_cfg_from_env();
    touch_fd = open_touch();

    lv_init();

    static lv_disp_draw_buf_t draw_buf;
    lv_disp_draw_buf_init(&draw_buf, draw_buf_1, draw_buf_2, PANEL_H * DRAW_LINES);

    static lv_disp_drv_t disp_drv;
    lv_disp_drv_init(&disp_drv);
    disp_drv.draw_buf     = &draw_buf;
    disp_drv.hor_res      = PANEL_W;   /* native; LVGL swaps these for the UI */
    disp_drv.ver_res      = PANEL_H;
    disp_drv.flush_cb     = fb_flush;
    disp_drv.rounder_cb   = widen_area;
    disp_drv.rotated      = LV_DISP_ROT_90;
    disp_drv.sw_rotate    = 1;
    lv_disp_drv_register(&disp_drv);

    lv_indev_t *indev = NULL;
    if (touch_fd >= 0) {
        static lv_indev_drv_t indev_drv;
        lv_indev_drv_init(&indev_drv);
        indev_drv.type    = LV_INDEV_TYPE_POINTER;
        indev_drv.read_cb = touch_read;
        indev = lv_indev_drv_register(&indev_drv);
    }

    printf("lvgl reports %dx%d\n", (int)lv_disp_get_hor_res(NULL),
           (int)lv_disp_get_ver_res(NULL));

    ui_init();

    /* Fade up over ~1.2s. Here rather than in ui.c because main.c owns the
     * sysfs backlight and the loop below is what keeps LVGL drawing while
     * the fade runs. Only written when the value actually changes - at loop
     * speed this would otherwise be a few hundred sysfs writes. */
    const int fade_top = ui_backlight_raw();
    const uint32_t fade_ms = 1200;
    uint32_t fade_start = millis();
    int fading = fade_top > 1, last_raw = 1;

    /* Debug cursor on the system layer: shows where LVGL believes the
     * pointer is. Set TOUCH_CURSOR=0 to hide it once calibration is done. */
    const char *cur_env = getenv("TOUCH_CURSOR");   /* set to 1 to re-enable */
    if (indev && cur_env && atoi(cur_env)) {
        lv_obj_t *cur = lv_obj_create(lv_layer_sys());
        lv_obj_set_size(cur, 28, 28);
        lv_obj_set_style_radius(cur, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_color(cur, lv_color_hex(0xFF0000), 0);
        lv_obj_set_style_bg_opa(cur, LV_OPA_60, 0);
        lv_obj_set_style_border_width(cur, 2, 0);
        lv_obj_set_style_border_color(cur, lv_color_hex(0xFFFFFF), 0);
        lv_obj_clear_flag(cur, LV_OBJ_FLAG_CLICKABLE);
        lv_indev_set_cursor(indev, cur);
        printf("debug cursor enabled\n");
    }

    uint32_t prev = millis();
    for (;;) {
        uint32_t now = millis();
        lv_tick_inc(now - prev);
        prev = now;
        ui_tick();                       /* first: what it moves is drawn in this same frame */
        if (promo_on) promo_run();
        else          lv_timer_handler();

        if (fading) {
            uint32_t el = millis() - fade_start;
            if (el >= fade_ms) {
                backlight_set_raw(fade_top);
                fading = 0;
                printf("faded up to raw %d/%d\n", fade_top, bl_max);
            } else {
                int raw = 1 + (int)((long)(fade_top - 1) * el / fade_ms);
                if (raw != last_raw) { backlight_set_raw(raw); last_raw = raw; }
            }
        }

        frame_wait();
    }
    return 0;
}
