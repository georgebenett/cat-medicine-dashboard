#pragma once
/* The games' sounds and their backing track, on a Bluetooth speaker. Made in a
 * thread of its own: nothing here ever holds up a frame. Silent without one. */
enum { S_HIT, S_WALL, S_SMASH, S_SUPER, S_SAVE, S_READY, S_ORB, S_BLOCK, S_GOAL,
       S_COUNT, S_GO, S_WIN, S_LOSE, S_HELLO, N_SOUNDS };
void sound_want(int on);                          /* keep the speaker open: while the games are up */
void sound_play(int id, float pan, float pitch);  /* pan -1 (left) .. 1; pitch 1 = as written */
void sound_track(int level);                      /* the backing track: 0 calm .. 4 hectic, -1 none */
void sound_hello(void);                           /* a chime as soon as the speaker plays */
int  sound_lead(void);                            /* ms from sound_play to hearing it; 0 if nothing plays */
extern int sound_vol;                             /* 0..100 */
extern int sound_sync;                            /* added to that by hand, for a speaker that misreports */
