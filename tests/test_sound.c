/* Self-check for the games' sounds: `make test`. A path as argument also writes
 * them all to a WAV, to listen to. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include "src/sound_mix.h"

int main(int argc, char **argv)
{
    static int16_t out[2 * S_RATE * 3];
    voice_t v[S_VOICES] = { 0 };
    FILE *f = argc > 1 ? fopen(argv[1], "wb") : NULL;
    if (f) {
        uint32_t len = N_SOUNDS * sizeof out, h[11] = { 0x46464952, len + 36, 0x45564157, 0x20746d66, 16, 2 << 16 | 1,
                                                        S_RATE, S_RATE * 4, 16 << 16 | 4, 0x61746164, len };
        fwrite(h, sizeof h, 1, f);
    }
    for (int id = 0; id < N_SOUNDS; id++) {
        int peak = 0;
        voice_start(v, id, 0, 1);
        voices_mix(v, out, S_RATE * 3);
        for (int i = 0; i < 2 * S_RATE * 3; i++) peak = abs(out[i]) > peak ? abs(out[i]) : peak;
        assert(peak > 4000);                              /* it is heard */
        assert(!v[0].on && !out[2 * S_RATE * 3 - 1]);     /* and it ends */
        if (f) fwrite(out, sizeof out, 1, f);
    }
    if (f) fclose(f);

    long l = 0, r = 0;                                    /* the left side sounds from the left */
    voice_start(v, S_HIT, -0.6f, 1);
    voices_mix(v, out, 2000);
    for (int i = 0; i < 2000; i++) { l += abs(out[2 * i]); r += abs(out[2 * i + 1]); }
    assert(l > r && r > 0);

    memset(v, 0, sizeof v);                               /* a multiball mess: no slot out of range, never louder than the limit */
    for (int i = 0; i < 50; i++) { voice_start(v, S_SUPER, 0, 1); voices_mix(v, out, 100); }
    voices_mix(v, out, S_RATE);
    for (int i = 0; i < 2 * S_RATE; i++) assert(abs(out[i]) <= 32000);
    puts("sound: ok");
    return 0;
}
