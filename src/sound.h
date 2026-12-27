#pragma once
/* The games' sounds, on a Bluetooth speaker. Made in a thread of its own:
 * nothing here ever holds up a frame. Silent if there is no speaker. */
enum { S_HIT, S_WALL, S_SMASH, S_SUPER, S_SAVE, S_READY, S_ORB, S_BLOCK, S_GOAL,
       S_COUNT, S_GO, S_WIN, S_LOSE, S_HELLO, N_SOUNDS };
void sound_want(int on);                          /* keep the speaker open: while the games are up */
void sound_play(int id, float pan, float pitch);  /* pan -1 (left) .. 1; pitch 1 = as written */
void sound_hello(void);                           /* a chime as soon as the speaker plays */
