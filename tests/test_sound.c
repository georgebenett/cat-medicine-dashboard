/* Self-check for the games' sounds: `make test`. With a path as argument it also
 * writes a WAV to listen to: every effect, then the track climbing its levels. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include "src/synth.h"

static FILE *wav;
static synth_t s;
static int run(int blocks, long *l, long *r)          /* the loudest sample */
{
    int peak = 0;
    while (blocks--) {
        int16_t out[2 * S_FRAMES];
        synth_mix(&s, out);
        for (int i = 0; i < 2 * S_FRAMES; i++) {
            if (abs(out[i]) > peak) peak = abs(out[i]);
            *(i % 2 ? r : l) += abs(out[i]);
        }
        if (wav) fwrite(out, sizeof out, 1, wav);
    }
    assert(peak <= 31000);
    return peak;
}

int main(int argc, char **argv)
{
    long l, r, was = 0;
    if (argc > 1 && (wav = fopen(argv[1], "wb"))) {
        uint32_t h[11] = { 0x46464952, 0x7FFFFFF0, 0x45564157, 0x20746d66, 16, 2 << 16 | 1, S_RATE, S_RATE * 4, 16 << 16 | 4, 0x61746164, 0x7FFFFF00 };
        fwrite(h, sizeof h, 1, wav);
    }
    synth_init(&s);
    for (int id = 0; id < N_SOUNDS; id++) {
        synth_fx(&s, id, 0, 1);
        l = r = 0;
        assert(run(180, &l, &r) > 5000);              /* it is heard */
        if (id == S_WIN || id == S_LOSE) run(200, &l, &r);
        FILE *f = wav; wav = NULL;
        run(500, &l, &r);
        assert(run(5, &l, &r) < 40);                  /* and it ends */
        wav = f;
        for (int i = 0; i < S_VOICES; i++) assert(!s.v[i].k);
    }
    synth_fx(&s, S_HIT, -0.6f, 1);
    l = r = 0; run(4, &l, &r);
    assert(l > r && r > 0);                           /* the left side sounds from the left */

    for (int lv = 0; lv <= 4; lv++) {                 /* the track: busier at every level */
        s.level = lv;
        l = r = 0;
        for (int k = 0; k < 8; k++) { synth_fx(&s, S_HIT, k % 2 ? 0.6f : -0.6f, 1); run(90, &l, &r); }
        assert(l + r > was);
        was = l + r;
    }
    synth_fx(&s, S_SUPER, 0, 1); run(150, &l, &r);
    synth_fx(&s, S_GOAL, 0, 1);
    s.level = 0; run(700, &l, &r);
    s.level = -1; run(500, &l, &r);
    assert(run(5, &l, &r) < 40);                      /* off is off */
    for (int i = 0; i < 100; i++) synth_fx(&s, S_WIN, 0, 1);       /* far too many: no crash, no overflow */
    run(100, &l, &r);
    if (wav) fclose(wav);
    puts("sound: ok");
    return 0;
}
