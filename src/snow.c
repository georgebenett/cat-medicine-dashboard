/* The Christmas snow. Flakes drift down over the whole UI and settle on the
 * panels and buttons (snow_phys.h). A touch, or too much of it, and it breaks up
 * into clumps that fall onto whatever is below - which may then give way too.
 * Buttons are pushed in by the weight.
 *
 * A pile is drawn by its own object, so popups and the rail cover it. Flakes
 * and clumps are drawn on the system layer, in front of everything. */
#include "snow.h"
#include "snow_phys.h"

#define FLAKES  32
#define CLUMPS  56
#define DEPTH   7          /* how far a button stands out */
#define TALL    34         /* room to draw in; a drift peaks at about 25 */
#define GAIN    3          /* a flake brings a little more snow than it shows, or it takes all day */
#define LAYERS  5          /* the home screen is four surfaces deep; the rest pass in front */
#define COLLAPSE 9         /* it gives way under this average depth: a couple of minutes */

typedef struct btn_s {
    struct btn_s *next;
    lv_obj_t *obj;
    pile_t    pile;
    int       w, h, r, sliding, is_btn;
    uint32_t  in_at;       /* pushed in by the snow at this tick; 0 = not */
} btn_t;

static btn_t    *btns;
static lv_obj_t *sky;
static int       snowing, dark_theme;
static struct { float x, y, speed; int d, phase, skip; } flake[FLAKES];     /* skip: surfaces it falls in front of */
static struct { float x, y, vx, vy, d; const lv_obj_t *from; } clump[CLUMPS];      /* d 0 = free */

int snow_day(const struct tm *t) { return t->tm_mon == 11 && (t->tm_mday == 24 || t->tm_mday == 25); }

/* White is lost on the light theme's cards, so there it is a cold blue. */
static lv_color_t col_snow(void)  { return lv_color_hex(dark_theme ? 0xFFFFFF : 0xB4D4F0); }
static lv_color_t col_shade(void) { return lv_color_hex(dark_theme ? 0xBDD3E8 : 0x84B2DC); }

static void disc(lv_draw_ctx_t *dc, const lv_area_t *a, lv_color_t c)
{
    lv_draw_rect_dsc_t d;
    lv_draw_rect_dsc_init(&d);
    d.radius = LV_RADIUS_CIRCLE;
    d.bg_color = c;
    lv_draw_rect(dc, &d, a);
}
static lv_area_t ball(float x, float y, float d)       /* centre and size */
{
    int n = LV_MAX((int)d, 2), x1 = (int)(x - d / 2), y1 = (int)(y - d / 2);
    return (lv_area_t){ x1, y1, x1 + n - 1, y1 + n - 1 };
}
static lv_area_t flake_area(int i)
{
    int sway = lv_trigo_sin((flake[i].phase + (int)flake[i].y) % 360) * 14 / 32768;
    return ball(flake[i].x + sway, flake[i].y, flake[i].d);
}

/* --- panels and buttons -------------------------------------------------------- */
static void clump_add(float x, float y, float vx, float vy, float vol, const lv_obj_t *from)
{
    for (int k = 0; k < CLUMPS; k++) {
        if (clump[k].d > 0) continue;
        clump[k].x = x; clump[k].y = y; clump[k].vx = vx; clump[k].vy = vy;
        clump[k].d = LV_MIN(sqrtf(vol * 4 / 3.1416f), 20);
        clump[k].from = from;
        return;
    }
}
static void pile_dirty(btn_t *b)
{
    pile_t *p = &b->pile;
    if (p->hi < p->lo) return;
    lv_area_t a = b->obj->coords;
    a.x2 = a.x1 + p->hi * COL + COL - 1;
    a.x1 += p->lo * COL;
    a.y2 = a.y1 + b->r + 2;                            /* the curved ends reach this far down */
    a.y1 -= TALL + 6;
    lv_obj_invalidate_area(b->obj, &a);
    p->lo = p->n;
    p->hi = -1;
}

/* All of it comes off at once. It starts with the button's jolt and moves away
 * from the finger; gravity does the rest. */
static void shake_off(btn_t *b, int finger_x)
{
    pile_t *p = &b->pile;
    float piece = LV_MAX(pile_volume(p) / (CLUMPS * 0.7f), 45), vol = 0, mid = 0;
    if (!p->n) return;
    for (int i = 0; i < p->n; i++) {
        float v = p->h[i] * COL;
        vol += v;
        mid += v * i;
        if (vol < piece && i + 1 < p->n) continue;
        if (vol > 12) {
            int c = (int)(mid / vol);
            float x = b->obj->coords.x1 + c * COL, away = LV_CLAMP(-160, (x - finger_x) * 0.7f, 160);
            clump_add(x, b->obj->coords.y1 + p->top[c] - p->h[c] / 2,
                      away + rand() % 81 - 40, -(rand() % 260), vol, b->obj);
        }
        vol = mid = 0;
    }
    for (int i = 0; i < p->n; i++) pile_change(p, i, -p->h[i]);
    pile_dirty(b);
    b->sliding = 0;
}

/* Menu rows and arrows are only text until pressed: nothing to land on. */
static int solid(lv_obj_t *o) { return lv_obj_get_style_bg_opa(o, 0) == LV_OPA_COVER; }

static void btn_draw_rim(lv_event_t *e)                /* light catching the upper edge */
{
    lv_obj_t *o = lv_event_get_target(e);
    if (!solid(o)) return;
    lv_draw_rect_dsc_t d;
    lv_draw_rect_dsc_init(&d);
    d.radius = lv_obj_get_style_radius(o, 0);
    d.bg_opa = LV_OPA_TRANSP;
    d.border_width = 3;
    d.border_side = LV_BORDER_SIDE_TOP;
    d.border_color = lv_color_hex(0xFFFFFF);
    d.border_opa = LV_OPA_30;
    lv_draw_rect(lv_event_get_draw_ctx(e), &d, &o->coords);
}
static void btn_draw_under(lv_event_t *e)              /* the side you see under the face */
{
    lv_obj_t *o = lv_event_get_target(e);
    if (!solid(o)) return;
    lv_draw_rect_dsc_t d;
    lv_draw_rect_dsc_init(&d);
    d.radius = lv_obj_get_style_radius(o, 0);
    d.bg_color = lv_color_darken(lv_obj_get_style_bg_color(o, 0), LV_OPA_40);
    lv_area_t a = o->coords;
    a.y2 += LV_MAX(DEPTH - lv_obj_get_style_translate_y(o, 0), 0);     /* the foot stays put */
    lv_draw_rect(lv_event_get_draw_ctx(e), &d, &a);
}
static void btn_draw_snow(lv_event_t *e)
{
    btn_t *b = lv_event_get_user_data(e);
    lv_draw_ctx_t *dc = lv_event_get_draw_ctx(e);
    const lv_area_t *c = &b->obj->coords;
    lv_draw_rect_dsc_t d;
    lv_draw_rect_dsc_init(&d);
    for (int i = 0; i < b->pile.n; i++) {
        int x = c->x1 + i * COL, base = c->y1 + (int)b->pile.top[i], h = pile_px(&b->pile, i);
        if (h < 1 || x > dc->clip_area->x2 || x + COL <= dc->clip_area->x1) continue;
        /* A little below the edge too, or the button's smooth edge shines through. */
        lv_area_t a = { x, base - h, x + COL - 1, base + 1 };
        d.bg_color = col_snow();
        lv_draw_rect(dc, &d, &a);
        a.y1 = base - h / 4;
        d.bg_color = col_shade();
        lv_draw_rect(dc, &d, &a);
    }
}
static void btn_event(lv_event_t *e)
{
    btn_t *b = lv_event_get_user_data(e);
    switch (lv_event_get_code(e)) {
    case LV_EVENT_REFR_EXT_DRAW_SIZE:
        lv_event_set_ext_draw_size(e, TALL + 8);
        break;
    case LV_EVENT_PRESSED: {
        lv_point_t pt = { 0, 0 };
        if (lv_indev_get_act()) lv_indev_get_point(lv_indev_get_act(), &pt);
        shake_off(b, pt.x);
        break;
    }
    case LV_EVENT_DELETE:
        for (btn_t **q = &btns; *q; q = &(*q)->next)
            if (*q == b) { *q = b->next; break; }
        free(b->pile.h);
        free(b);
        break;
    default: break;
    }
}
static btn_t *catch(lv_obj_t *o)
{
    btn_t *b = calloc(1, sizeof *b);
    if (!b) return NULL;
    b->obj = o;
    b->next = btns;
    btns = b;
    lv_obj_add_event_cb(o, btn_draw_snow, LV_EVENT_DRAW_POST_END, b);
    lv_obj_add_event_cb(o, btn_event, LV_EVENT_ALL, b);
    lv_obj_refresh_ext_draw_size(o);
    return b;
}
void snow_catch(lv_obj_t *o) { catch(o); }
void snow_button(lv_obj_t *o)
{
    static const lv_style_prop_t props[] = { LV_STYLE_TRANSLATE_Y, LV_STYLE_COLOR_FILTER_OPA, 0 };
    static lv_style_transition_dsc_t in, out;
    btn_t *b = catch(o);
    if (!b) return;
    b->is_btn = 1;
    if (!in.props) {
        lv_style_transition_dsc_init(&in, props, lv_anim_path_ease_out, 70, 0, NULL);
        lv_style_transition_dsc_init(&out, props, lv_anim_path_overshoot, 220, 0, NULL);
    }
    lv_obj_set_style_transform_zoom(o, 256, LV_STATE_PRESSED);          /* it goes in, not smaller */
    lv_obj_set_style_translate_y(o, DEPTH - 2, LV_STATE_PRESSED);
    lv_obj_set_style_transition(o, &out, 0);
    lv_obj_set_style_transition(o, &in, LV_STATE_PRESSED);
    lv_obj_add_event_cb(o, btn_draw_under, LV_EVENT_DRAW_MAIN_BEGIN, NULL);
    lv_obj_add_event_cb(o, btn_draw_rim, LV_EVENT_DRAW_MAIN_END, NULL);
}

/* What fell from y0 to y1 at x: did it come down on something? */
static int land(float x, float y0, float y1, float d, float vol, const lv_obj_t *from, int *skip)
{
    for (btn_t *b = btns; b; b = b->next) {
        const lv_area_t *c = &b->obj->coords;
        if (b->obj == from || !b->w || x < c->x1 || x > c->x2 || y1 < c->y1 - TALL || y0 > c->y2) continue;
        int i = LV_MIN((int)(x - c->x1) / COL, b->pile.n - 1);
        float s = c->y1 + b->pile.top[i] - b->pile.h[i];
        if (y0 > s || y1 < s) continue;
        if (skip && (*skip)-- > 0) continue;
        pile_add(&b->pile, i, vol, (int)d + 6);
        b->sliding = 1;
        pile_dirty(b);
        return 1;
    }
    return 0;
}

static void btn_step(btn_t *b)
{
    /* Sizes are set after the button is made, and some change later. A hidden
     * button keeps its snow but gets no more (w = 0 is what land() checks). */
    int w = lv_obj_get_width(b->obj), h = lv_obj_get_height(b->obj);
    if (!solid(b->obj) || !lv_obj_is_visible(b->obj)) { b->w = 0; return; }
    if (b->pile.n != w / COL || b->h != h) {
        b->r = LV_MIN(lv_obj_get_style_radius(b->obj, 0), h / 2);
        if (pile_init(&b->pile, w, h, b->r)) { b->w = 0; return; }
    }
    b->w = w;
    b->h = h;

    if (b->in_at && lv_tick_elaps(b->in_at) > 260) {
        b->in_at = 0;
        lv_obj_clear_state(b->obj, LV_STATE_PRESSED);
    }
    if (!b->sliding) return;
    b->sliding = 0;
    for (int k = 0; k < 3; k++) b->sliding |= pile_settle(&b->pile);
    pile_dirty(b);
    for (int s = 0; s < 2; s++) {
        if (b->pile.off[s] < 30) continue;             /* wait for a clump's worth */
        clump_add(s ? b->obj->coords.x2 + 4 : b->obj->coords.x1 - 4, b->obj->coords.y1 + b->h / 3,
                  s ? 40 : -40, 40, b->pile.off[s], b->obj);
        b->pile.off[s] = 0;
    }
    /* Too heavy: in it goes. Only the look of a press - no click is sent, so
     * snow can never log a dose. */
    if (!lv_obj_has_state(b->obj, LV_STATE_PRESSED) && pile_volume(&b->pile) > COLLAPSE * w) {
        shake_off(b, (b->obj->coords.x1 + b->obj->coords.x2) / 2);
        if (!b->is_btn) return;
        lv_obj_add_state(b->obj, LV_STATE_PRESSED);
        b->in_at = LV_MAX(lv_tick_get(), 1);
    }
}

/* --- sky ------------------------------------------------------------ */
static void sky_draw(lv_event_t *e)
{
    lv_draw_ctx_t *dc = lv_event_get_draw_ctx(e);
    for (int i = 0; i < FLAKES; i++) {
        lv_area_t a = flake_area(i);
        disc(dc, &a, dark_theme ? col_snow() : col_shade());
    }
    for (int k = 0; k < CLUMPS; k++) {
        if (clump[k].d <= 0) continue;
        lv_area_t a = ball(clump[k].x, clump[k].y, clump[k].d);
        disc(dc, &a, col_shade());
        a.y2 -= LV_MAX(lv_area_get_height(&a) / 5, 1);
        disc(dc, &a, col_snow());
    }
}
static void moved(const lv_area_t *was, const lv_area_t *now)
{
    lv_area_t j;
    if (!memcmp(was, now, sizeof j)) return;
    _lv_area_join(&j, was, now);
    lv_obj_invalidate_area(sky, &j);
}
static void flake_new(int i, float y)
{
    flake[i].x = rand() % 1280;
    flake[i].y = y;
    flake[i].skip = rand() % LAYERS;
}
static void tick(lv_timer_t *t)
{
    static uint32_t last;
    float dt = LV_MIN((int)lv_tick_elaps(last), 60) / 1000.0f;
    (void)t;
    last = lv_tick_get();
    if (!snowing) return;

    for (btn_t *b = btns; b; b = b->next) btn_step(b);

    for (int i = 0; i < FLAKES; i++) {
        lv_area_t was = flake_area(i), now;
        float y0 = flake[i].y;
        flake[i].y += flake[i].speed * dt;
        now = flake_area(i);
        float x = (now.x1 + now.x2) / 2.0f, d = flake[i].d;
        if (flake[i].y > 720 + d ||
            land(x, y0, flake[i].y, d, 0.785f * d * d * GAIN, NULL, &flake[i].skip)) {
            lv_obj_invalidate_area(sky, &was);
            flake_new(i, -d);
        } else moved(&was, &now);
    }
    for (int k = 0; k < CLUMPS; k++) {
        if (clump[k].d <= 0) continue;
        float d = clump[k].d, y0 = clump[k].y;
        lv_area_t was = ball(clump[k].x, y0, d), now;
        fall(&clump[k].vx, &clump[k].vy, d, dt);
        clump[k].x += clump[k].vx * dt;
        clump[k].y += clump[k].vy * dt;
        if (clump[k].y > 720 + d || (clump[k].vy > 0 &&
            land(clump[k].x, y0, clump[k].y, d, 0.785f * d * d, clump[k].from, NULL))) {
            lv_obj_invalidate_area(sky, &was);
            clump[k].d = 0;
            continue;
        }
        now = ball(clump[k].x, clump[k].y, d);
        moved(&was, &now);
    }
}

void snow_show(int on, int dark)
{
    if (dark != dark_theme) { dark_theme = dark; lv_obj_invalidate(sky); }
    if (on == snowing) return;
    snowing = on;
    if (on) lv_obj_clear_flag(sky, LV_OBJ_FLAG_HIDDEN);
    else    lv_obj_add_flag(sky, LV_OBJ_FLAG_HIDDEN);
}

void snow_init(void)
{
    sky = lv_obj_create(lv_layer_sys());
    lv_obj_remove_style_all(sky);
    lv_obj_set_size(sky, 1280, 720);
    lv_obj_clear_flag(sky, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_flag(sky, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_event_cb(sky, sky_draw, LV_EVENT_DRAW_MAIN, NULL);
    for (int i = 0; i < FLAKES; i++) {
        flake[i].d = 5 + i % 7;                        /* big ones are near, so they look faster */
        flake[i].speed = 20 + flake[i].d * 5;
        flake[i].phase = rand() % 360;
        flake_new(i, rand() % 720);
    }
    lv_timer_create(tick, LV_DISP_DEF_REFR_PERIOD, NULL);
}
