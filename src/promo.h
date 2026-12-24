#pragma once
#include <stdint.h>
/* Plays promo.vid (scripts/promo.swift) through the Pi's H.264 decoder. */
int  promo_open(void);                                   /* 0 = playing */
int  promo_step(uint32_t ms, uint8_t *fb, int stride);   /* call often; <0 = decoder failed */
void promo_close(void);
