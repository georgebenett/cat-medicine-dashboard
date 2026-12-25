#pragma once
/* The leaderboard's file: one line per player per game, oldest first.
 *   2026-12-25T21:40,pong,2340,George,beat Anna 7-3
 * Pure, so `make test` can check it. */
#include <stdio.h>
#include <string.h>
#include <strings.h>

typedef struct { char when[17], game[8], name[24], note[48]; long pts; } score_t;

static inline int score_parse(const char *line, score_t *s)      /* 1 = good */
{
    s->note[0] = 0;
    return sscanf(line, "%16[^,\n],%7[^,\n],%ld,%23[^,\n],%47[^\n]",
                  s->when, s->game, &s->pts, s->name, s->note) >= 4 && strlen(s->when) == 16;
}
static inline int score_line(char *out, size_t n, const score_t *s)
{
    return snprintf(out, n, "%s,%s,%ld,%s,%s\n", s->when, s->game, s->pts, s->name, s->note);
}

/* Everybody's best in one game, best first; on a tie, whoever got there first.
 * Returns how many of max were filled. */
static inline int score_board(const score_t *all, int n, const char *game, score_t *out, int max)
{
    int k = 0;
    for (int i = 0; i < n; i++) {
        if (strcmp(all[i].game, game)) continue;
        int at = 0, old = k;
        while (at < k && out[at].pts >= all[i].pts) at++;
        for (int j = 0; j < k; j++) if (!strcasecmp(out[j].name, all[i].name)) old = j;
        if (old < at) continue;                      /* already up there with better */
        if (old == k && k < max) k++;
        if (old >= max) old = max - 1;
        if (at >= max) continue;
        memmove(&out[at + 1], &out[at], (old - at) * sizeof *out);
        out[at] = all[i];
    }
    return k;
}

/* Names seen lately, newest first, each once. */
static inline int score_names(const score_t *all, int n, char out[][24], int max)
{
    int k = 0;
    for (int i = n - 1; i >= 0 && k < max; i--) {
        int seen = 0;
        for (int j = 0; j < k; j++) seen |= !strcasecmp(out[j], all[i].name);
        if (!seen) strcpy(out[k++], all[i].name);
    }
    return k;
}

/* Typing: ch is a capital, UTF-8. Words get one, the rest go small. */
static inline int name_chars(const char *s)
{
    int n = 0;
    for (; *s; s++) n += (*s & 0xC0) != 0x80;
    return n;
}
static inline void name_add(char *name, const char *ch, int max)
{
    size_t l = strlen(name);
    if (name_chars(name) >= max || (*ch == ' ' && (!l || name[l - 1] == ' '))) return;
    strcpy(name + l, ch);
    if (l && name[l - 1] != ' ' && *ch != ' ') name[l + strlen(ch) - 1] += 32;      /* A-Z, and AE OE AA in Latin-1 */
}
static inline void name_del(char *name)
{
    size_t l = strlen(name);
    while (l && (name[--l] & 0xC0) == 0x80) { }
    name[l] = 0;
}
