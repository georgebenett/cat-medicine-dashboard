/* Sound goes down a pipe to aplay, which plays it on whichever Bluetooth
 * speaker connected last (bluez-alsa). Silence is sent between the sounds:
 * a Bluetooth speaker takes a second to wake, far too late for a hit.
 *
 * The speaker adds a delay of its own, often 200 ms, and nothing on this side
 * can take that away. It does say how long, so sound_lead() tells the game how
 * far ahead to play. The buffers here are as short as they go: OWN_MS. */
#ifdef __linux__
#define _GNU_SOURCE
#include "synth.h"
#include <fcntl.h>
#include <pthread.h>
#include <signal.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

#define OWN_MS 65                                 /* aplay 40, the pipe 23, a bit of the mixer */
#define QUEUE 32
static struct { int id; float pan, pitch; } queue[QUEUE];
static atomic_uint put_at, got_at;                /* no lock: the game must never wait for the mixer */
static atomic_int  want, hello, track = -1, lead;
int sound_sync, sound_vol = 70;

/* What the speaker says of itself, through bluez-alsa: "Delay: 202.8 ms". Takes
 * a moment, so it is asked for before the stream starts, not during. bluez-alsa
 * has a volume too: it stays at full, or there would be two to look for. */
static int speaker_ms(void)
{
    float ms = 0;
    FILE *f = popen("p=$(bluealsa-cli list-pcms 2>/dev/null | grep -m1 a2dpsrc) && bluealsa-cli volume $p 127 >/dev/null 2>&1; "
                    "bluealsa-cli -v list-pcms 2>/dev/null | sed -n 's/^Delay: //p'", "r");
    if (f) { if (fscanf(f, "%f", &ms) != 1) ms = 0; pclose(f); }
    return ms > 20 && ms < 600 ? ms : 200;
}

static void *run(void *arg)
{
    (void)arg;
    static synth_t syn;
    float gain = 0;
    synth_init(&syn);
    /* Ahead of everything but the kernel, aplay too, or short buffers run dry. */
    struct sched_param rt = { .sched_priority = 5 };
    if (pthread_setschedparam(pthread_self(), SCHED_RR, &rt)) fprintf(stderr, "sound: no realtime\n");
    char cmd[200];
    const char *dev = getenv("CAT_SOUND");        /* e.g. plughw:Headphones for a cable */
    snprintf(cmd, sizeof cmd, "exec aplay -q -D '%s' -t raw -f S16_LE -c 2 -r %d "
             "--period-time=10000 --buffer-time=40000 2>/dev/null", dev ? dev : "bluealsa", S_RATE);
    /* aplay quitting is how we learn the speaker went: an error here, not the end of the app. */
    sigset_t pipe_sig;
    sigemptyset(&pipe_sig);
    sigaddset(&pipe_sig, SIGPIPE);
    pthread_sigmask(SIG_BLOCK, &pipe_sig, NULL);

    for (;;) {
        if (!want) { usleep(200000); continue; }
        int delay = OWN_MS + (dev ? 0 : speaker_ms());
        FILE *p = popen(cmd, "w");
        if (p) fcntl(fileno(p), F_SETPIPE_SZ, 4096);
        for (int blocks = 0; p && want; blocks++) {
            int16_t out[2 * S_FRAMES];
            for (; got_at != put_at; got_at++)
                synth_fx(&syn, queue[got_at % QUEUE].id, queue[got_at % QUEUE].pan, queue[got_at % QUEUE].pitch);
            if (blocks >= 50 && atomic_exchange(&hello, 0)) synth_fx(&syn, S_HELLO, 0, 1);     /* it does play */
            if (blocks == 30) lead = delay;
            syn.level = track;
            synth_mix(&syn, out);
            float to = sound_vol * sound_vol / 10000.0f;      /* squared: even steps to the ear */
            for (int i = 0; i < 2 * S_FRAMES; i++) {
                gain += (to - gain) * 0.002f;                 /* glides, or dragging the slider crackles */
                out[i] = (int16_t)(out[i] * gain);
            }
            if (fwrite(out, sizeof out, 1, p) != 1 || fflush(p)) break;
        }
        lead = 0;
        if (p) pclose(p);
        for (int i = 0; i < 15 && want; i++) usleep(200000);      /* no speaker: look again in 3 s */
        synth_init(&syn);
        got_at = (unsigned)put_at;                /* what was missed stays missed */
    }
    return NULL;
}

void sound_want(int on)
{
    static int started;
    want = on;
    if (!on || started) return;
    pthread_t t;
    started = 1;
    if (pthread_create(&t, NULL, run, NULL)) perror("sound");
}
void sound_play(int id, float pan, float pitch)
{
    unsigned at = put_at;
    if (at - got_at >= QUEUE) return;             /* nobody is listening */
    queue[at % QUEUE].id = id;
    queue[at % QUEUE].pan = pan;
    queue[at % QUEUE].pitch = pitch;
    put_at = at + 1;
}
void sound_track(int level) { track = level; }
void sound_hello(void) { hello = 1; }
int  sound_lead(void) { int ms = lead; return ms ? ms + sound_sync > 0 ? ms + sound_sync : 1 : 0; }
#endif
