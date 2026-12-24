/* Cat medicine dashboard - hand-written LVGL 8.3 UI. */
#pragma once
#include <lvgl/lvgl.h>

/* Implemented in main.c, which owns the sysfs backlight. Raw units, not
 * percent: percentages cannot express the panel's bottom step (1% of 255
 * truncates to 2), and they quantise the fade most coarsely exactly where
 * it should be smoothest. src/ui.c converts for the slider and the labels.
 * Raw 0 is clamped to 1, so this can never blank the panel. */
void ui_backlight_set_raw(int raw);

/* Full-scale raw value, so src/ui.c can convert percentages. */
int  ui_backlight_raw_max(void);

/* The level to fade up to after ui_init, in raw units. */
int  ui_backlight_raw(void);

/* Building blocks shared with games.c. */
lv_obj_t *box(lv_obj_t *parent, int x, int y, int w, int h, uint32_t bg, int radius);
lv_obj_t *text(lv_obj_t *parent, int x, int y, const char *s, const lv_font_t *font, uint32_t color);
lv_obj_t *vac_button(lv_obj_t *s, int x, int y, int w, int h, uint32_t bg,
                     const char *txt, lv_event_cb_t cb, int i, lv_obj_t **lbl);

void ui_init(void);
void ui_tick(void);
/* main.c: 1 starts the promo video over the UI, 0 stops it. 0 = done. */
int ui_promo(int on);
