/* Sound goes down a pipe to aplay, which plays it on whichever Bluetooth
 * speaker connected last (bluez-alsa). Silence is sent between the sounds:
 * a Bluetooth speaker takes a second to wake, far too late for a hit.
 *
 * The buffers here are short (about 100 ms). The speaker adds its own delay,
 * often 100-200 ms, and nothing on this side can take that away. */
#ifdef __linux__
#define _GNU_SOURCE
#include "sound_mix.h"
#include <fcntl.h>
#include <pthread.h>
#include <signal.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

#define BLOCK (S_RATE / 100)                      /* 10 ms */
#define QUEUE 32
static struct { int id; float pan, pitch; } queue[QUEUE];
static atomic_uint put_at, got_at;                /* no lock: the game must never wait for the mixer */
static atomic_int  want, hello;

static void *run(void *arg)
{
    (void)arg;
    static voice_t voice[S_VOICES];
    char cmd[200];
    const char *dev = getenv("CAT_SOUND");        /* e.g. plughw:Headphones for a cable */
    snprintf(cmd, sizeof cmd, "exec aplay -q -D '%s' -t raw -f S16_LE -c 2 -r %d "
             "--period-time=20000 --buffer-time=80000 2>/dev/null", dev ? dev : "bluealsa", S_RATE);
    /* aplay quitting is how we learn the speaker went: an error here, not the end of the app. */
    sigset_t pipe_sig;
    sigemptyset(&pipe_sig);
    sigaddset(&pipe_sig, SIGPIPE);
    pthread_sigmask(SIG_BLOCK, &pipe_sig, NULL);

    for (;;) {
        if (!want) { usleep(200000); continue; }
        FILE *p = popen(cmd, "w");
        if (p) fcntl(fileno(p), F_SETPIPE_SZ, 4096);
        for (int blocks = 0; p && want; blocks++) {
            int16_t out[2 * BLOCK];
            for (; got_at != put_at; got_at++)
                voice_start(voice, queue[got_at % QUEUE].id, queue[got_at % QUEUE].pan, queue[got_at % QUEUE].pitch);
            if (blocks >= 50 && atomic_exchange(&hello, 0)) voice_start(voice, S_HELLO, 0, 1);     /* it does play */
            voices_mix(voice, out, BLOCK);
            if (fwrite(out, sizeof out, 1, p) != 1 || fflush(p)) break;
        }
        if (p) pclose(p);
        for (int i = 0; i < 15 && want; i++) usleep(200000);      /* no speaker: look again in 3 s */
        memset(voice, 0, sizeof voice);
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
void sound_hello(void) { hello = 1; }
#endif
