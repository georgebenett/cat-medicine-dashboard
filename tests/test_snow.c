/* Self-check for the snow: `make test`. */
#include <assert.h>
#include <stdio.h>
#include "src/snow_phys.h"

int main(void)
{
    /* The dose button: a 345x108 pill. */
    pile_t p = { 0 };
    assert(pile_init(&p, 345, 108, 32767) == 0);
    assert(p.n == 172 && p.top[86] == 0 && p.top[0] > 40);

    /* A heap in the middle spreads to the angle of repose and loses nothing. */
    pile_add(&p, 86, 2000, 10);
    int k = 0;
    while (pile_settle(&p)) assert(++k < 20000);
    assert(fabsf(pile_volume(&p) + p.off[0] + p.off[1] - 2000) < 1);
    assert(p.off[0] == 0 && p.off[1] == 0);
    for (int i = 0; i + 1 < p.n; i++)
        if (p.h[i] > 0.05f && p.h[i + 1] > 0.05f)
            assert(fabsf(p.h[i] - p.top[i] - p.h[i + 1] + p.top[i + 1]) < REPOSE + 0.1f);

    /* On the steep rounded end it cannot stay: it leaves on that side only. */
    assert(pile_init(&p, 345, 108, 32767) == 0);
    pile_add(&p, 4, 100, 8);
    while (pile_settle(&p)) { }
    assert(p.off[0] > 90 && p.off[1] == 0);

    /* Landing half over the edge keeps its volume; missing it adds nothing. */
    assert(pile_init(&p, 200, 60, 0) == 0);
    pile_add(&p, 0, 50, 12);
    assert(fabsf(pile_volume(&p) - 50) < 0.01f);
    pile_add(&p, -40, 50, 12);
    assert(fabsf(pile_volume(&p) - 50) < 0.01f);

    /* From rest, both reach their terminal speed; the big clump is faster. */
    float x = 100, small = 0, big = 0, z = 0;
    for (int i = 0; i < 200; i++) { fall(&x, &small, 4, 0.03f); fall(&z, &big, 14, 0.03f); }
    assert(fabsf(small - 440) < 15 && fabsf(big - 990) < 30 && fabsf(x) < 1);

    assert(pile_init(&p, 1, 10, 0) < 0);      /* too narrow for a column */
    free(p.h);
    printf("snow: all checks passed\n");
    return 0;
}
