#pragma once
#include <lvgl/lvgl.h>
#include <time.h>
/* Christmas Eve and Christmas Day: it snows, panels and buttons collect it, and
 * the buttons are 3D. */
int  snow_day(const struct tm *t);
void snow_init(void);                 /* once, after lv_init */
void snow_show(int on, int dark);     /* call it as often as you like */
void snow_catch(lv_obj_t *o);         /* snow piles on this panel */
void snow_button(lv_obj_t *btn);      /* and on this button, which also turns 3D */
