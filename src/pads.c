/* Any gamepad the kernel knows: the 8BitDo Lite 2 is a "Pro Controller" with
 * its switch on S (hid-nintendo) and a plain HID gamepad on D. Both use the
 * same button codes.
 *
 * Hot-plug: inotify says when /dev/input changes, and only then is it searched.
 * Closing an input device blocks for 40-100 ms, so searching on a timer froze
 * the whole screen once a second. */
#ifdef __linux__
#include "pads.h"
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/inotify.h>
#include <sys/ioctl.h>
#include <time.h>
#include <unistd.h>
#include <linux/input.h>

static struct {
    int fd, dev;                   /* dev = N of eventN; open while fd > 0 */
    int hat[2], stick[2];          /* -1, 0, 1 */
    struct input_absinfo abs[2];
    float tilt;                    /* the stick up and down, -1..1 */
    unsigned btn, held, taps;
    int rumble;                    /* effect id, or -1: cannot */
    int raw, seq;                  /* a Pro Controller's hidraw, if raw > 0 */
    long long hush;                /* when its rumble ends, ms; 0 = quiet */
} pad[PADS];

static long long now_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1000LL + t.tv_nsec / 1000000;
}

/* A Pro Controller is rumbled directly. hid-nintendo holds every packet until
 * reports arrive evenly, which this one's never do over Bluetooth, so each buzz
 * came late and they piled up. */
static int raw_of(int evdev)
{
    char dir[80], path[300];
    snprintf(dir, sizeof dir, "/sys/class/input/event%d/device/device/hidraw", evdev);
    DIR *d = opendir(dir);
    if (!d) return -1;
    int fd = -1;
    for (struct dirent *e; fd < 0 && (e = readdir(d));)
        if (!strncmp(e->d_name, "hidraw", 6)) {
            snprintf(path, sizeof path, "/dev/%s", e->d_name);
            fd = open(path, O_WRONLY | O_NONBLOCK);
        }
    closedir(d);
    return fd;
}

static void raw_rumble(int p, int strength)
{
    unsigned char m[10];
    pro_rumble(m, pad[p].seq++, strength);
    if (write(pad[p].raw, m, sizeof m) != sizeof m) perror("pads: rumble");
}

#define HAS(bits, n) ((bits)[(n) / 8] >> ((n) % 8) & 1)

static void look_for_pads(void)
{
    for (int i = 0; i < 32; i++) {
        int slot = -1, taken = 0;
        for (int p = PADS - 1; p >= 0; p--) {
            if (pad[p].fd <= 0) slot = p;
            else if (pad[p].dev == i) taken = 1;
        }
        if (slot < 0) return;
        if (taken) continue;
        char path[32], name[80] = "";
        unsigned char key[KEY_MAX / 8 + 1] = { 0 };
        struct input_absinfo ax, ay;
        snprintf(path, sizeof path, "/dev/input/event%d", i);
        int fd = open(path, O_RDWR | O_NONBLOCK);    /* writing is only for the rumble */
        if (fd < 0) fd = open(path, O_RDONLY | O_NONBLOCK);
        if (fd < 0) continue;
        /* The buttons tell a pad from the touch panel, a keyboard, or the
         * motion sensor that hid-nintendo adds as a second device. */
        if (ioctl(fd, EVIOCGBIT(EV_KEY, sizeof key), key) < 0 || !HAS(key, BTN_SOUTH) ||
            ioctl(fd, EVIOCGABS(ABS_X), &ax) < 0 || ioctl(fd, EVIOCGABS(ABS_Y), &ay) < 0) {
            close(fd);
            continue;
        }
        ioctl(fd, EVIOCGNAME(sizeof name - 1), name);
        printf("pad %d: %s \"%s\", stick %d..%d, at rest %d\n", slot + 1, path, name, ay.minimum, ay.maximum, ay.value);
        memset(&pad[slot], 0, sizeof pad[slot]);
        pad[slot].fd = fd;
        pad[slot].dev = i;
        pad[slot].abs[0] = ax;
        pad[slot].abs[1] = ay;
        struct ff_effect fx = { .type = FF_RUMBLE, .id = -1 };
        pad[slot].rumble = ioctl(fd, EVIOCSFF, &fx) < 0 ? -1 : fx.id;
        struct input_id id;
        if (ioctl(fd, EVIOCGID, &id) == 0 && id.vendor == 0x057e) pad[slot].raw = raw_of(i);
    }
}

static unsigned btn_bit(int code)
{
    if (code >= BTN_SOUTH && code <= BTN_Z) return P_A;
    if (code == BTN_TL || code == BTN_TL2)  return P_DROP | P_SL;
    if (code == BTN_TR || code == BTN_TR2)  return P_DROP | P_SR;
    switch (code) {
    case BTN_START:      return P_START;
    case BTN_SELECT:     return P_MENU;
    case BTN_DPAD_LEFT:  return P_LEFT;
    case BTN_DPAD_RIGHT: return P_RIGHT;
    case BTN_DPAD_UP:    return P_UP;
    case BTN_DPAD_DOWN:  return P_DOWN;
    }
    return 0;
}

static void on_event(int p, const struct input_event *e)
{
    if (e->type == EV_KEY) {
        unsigned b = btn_bit(e->code);
        if (e->value == 1) { pad[p].btn |= b; pad[p].taps |= b & (P_A | P_DROP); }
        else if (!e->value)  pad[p].btn &= ~b;
    } else if (e->type == EV_ABS) {
        if (e->code == ABS_HAT0X || e->code == ABS_HAT0Y) {
            pad[p].hat[e->code - ABS_HAT0X] = e->value;
        } else if (e->code == ABS_X || e->code == ABS_Y) {
            int k = e->code - ABS_X;
            int lo = pad[p].abs[k].minimum, hi = pad[p].abs[k].maximum;
            int off = e->value - (lo + hi) / 2, dead = (hi - lo) / 4;
            pad[p].stick[k] = off > dead ? 1 : off < -dead ? -1 : 0;
            if (k) pad[p].tilt = tilt_of(e->value, lo, hi);
        }
    }
    int x = pad[p].hat[0] ? pad[p].hat[0] : pad[p].stick[0];
    int y = pad[p].hat[1] ? pad[p].hat[1] : pad[p].stick[1];
    unsigned h = pad[p].btn | (x < 0 ? P_LEFT : x > 0 ? P_RIGHT : 0)
                            | (y < 0 ? P_UP : y > 0 ? P_DOWN : 0);
    pad[p].taps |= h & ~pad[p].held;
    pad[p].held = h;
}

void pads_poll(void)
{
    static int watch = -1, look = 1;
    char ev[1024];
    if (watch < 0 && look) {
        watch = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
        if (watch < 0 || inotify_add_watch(watch, "/dev/input", IN_CREATE | IN_ATTRIB) < 0) perror("pads: inotify");
    }
    while (watch >= 0 && read(watch, ev, sizeof ev) > 0) look = 1;
    if (look) { look = 0; look_for_pads(); }

    for (int p = 0; p < PADS; p++) {
        struct input_event e;
        ssize_t n;
        if (pad[p].fd <= 0) continue;
        if (pad[p].hush && now_ms() >= pad[p].hush) { raw_rumble(p, 0); pad[p].hush = 0; }
        while ((n = read(pad[p].fd, &e, sizeof e)) == (ssize_t)sizeof e) on_event(p, &e);
        if (n < 0 && errno != EAGAIN && errno != EINTR) {      /* switched off or out of range */
            printf("pad %d: gone\n", p + 1);
            close(pad[p].fd);
            if (pad[p].raw > 0) close(pad[p].raw);
            memset(&pad[p], 0, sizeof pad[p]);
            look = 1;                                          /* a third one may be waiting */
        }
    }
}

void pads_pack(void)
{
    if (pad[0].fd > 0 || pad[1].fd <= 0) return;
    pad[0] = pad[1];
    memset(&pad[1], 0, sizeof pad[1]);
}
void pads_rumble(int p, int strength, int ms)
{
    if (pad[p].fd <= 0) return;
    if (pad[p].raw > 0) {
        raw_rumble(p, strength);
        pad[p].hush = now_ms() + (ms < 80 ? 80 : ms);   /* shorter does not spin the motor up */
        return;
    }
    if (pad[p].rumble < 0) return;
    struct ff_effect fx = { .type = FF_RUMBLE, .id = pad[p].rumble };
    fx.u.rumble.strong_magnitude = fx.u.rumble.weak_magnitude = strength * 0xFFFF / 100;
    fx.replay.length = ms;
    struct input_event go = { .type = EV_FF, .code = pad[p].rumble, .value = 1 };
    if (ioctl(pad[p].fd, EVIOCSFF, &fx) < 0 || write(pad[p].fd, &go, sizeof go) != sizeof go) pad[p].rumble = -1;
}
int      pads_connected(int p) { return pad[p].fd > 0; }
unsigned pads_held(int p)      { return pad[p].held; }
unsigned pads_arrows(int p)
{
    const int *hat = pad[p].hat;
    return (pad[p].btn & (P_LEFT | P_RIGHT | P_UP | P_DOWN)) | (hat[0] < 0 ? P_LEFT : hat[0] > 0 ? P_RIGHT : 0)
                                                             | (hat[1] < 0 ? P_UP : hat[1] > 0 ? P_DOWN : 0);
}
float    pads_tilt(int p)      { return pad[p].hat[1] || pad[p].btn & (P_UP | P_DOWN) ? 0 : pad[p].tilt; }
unsigned pads_taps(int p)      { unsigned t = pad[p].taps; pad[p].taps = 0; return t; }
#endif
