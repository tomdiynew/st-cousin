#pragma once

/*
 * robot-eyes: animated "robot eyes" (two glowing rounded shapes on black, like the little desktop voice assistants)
 * for small RGB565 screens. 11 expressions, smooth morphing between them, no fonts, no heap, plain C99.
 *
 * Drawing works in horizontal strips, so a 280x240 screen needs only e.g. 280x40x2 bytes of buffer.
 * The pixel loops use integer math only (fine on chips without an FPU such as the ESP32-C3); a few dozen floats
 * per frame describe the shapes.
 *
 *   robot_eyes_t eyes;
 *   re_init(&eyes, 280, 240);
 *   for (;;) {
 *       re_play(&eyes, now_ms());                      // or re_show(&eyes, RE_HAPPY, ms_since_start)
 *       for (int y = 0; y < 240; y += 40) {
 *           re_render(&eyes, strip, y, y + 40);         // strip: 280 * 40 uint16_t
 *           lcd_draw(0, y, 280, y + 40, strip);
 *       }
 *   }
 */

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    RE_NEUTRAL,     // looks around, blinks
    RE_HAPPY,       // arcs, hopping
    RE_SAD,         // blue, drooping lids, tears
    RE_ANGRY,       // red, slanted lids, shaking
    RE_SURPRISED,   // big round eyes, "!"
    RE_LOVE,        // beating pink hearts
    RE_WINK,        // one eye winks twice
    RE_CONFUSED,    // uneven eyes, "?"
    RE_SLEEPY,      // lids fall, "z z Z"
    RE_SCARED,      // small pale eyes darting, sweat drop
    RE_SUSPICIOUS,  // squinting side glance
    RE_COUNT
} re_expr_t;

#define RE_EXPR_MS  5000  // one cycle of an expression's animation (it repeats after that)
#define RE_MORPH_MS 420   // morph time from one expression into the next
#define RE_OPEN_MS  150   // eyes opening from closed (RE_OPEN)

/* flags for re_set() */
#define RE_OPEN 1  // the eyes open from closed during the first RE_OPEN_MS (e.g. waking up)

/* Shape of one eye, in design units: a 240 x 240 box centred on the screen (x right, y down, 0 = centre) */
typedef struct {
    float    cx, cy;  // centre
    float    w, h;    // size (heart: w = width, h/w squashes it)
    float    r;       // corner radius
    float    lid_t;   // top eyelid: fraction of h hidden, at the eye's centre line
    float    lid_ts;  // top eyelid slope dy/dx (+: lower toward +x)
    float    lid_b;   // bottom eyelid: fraction of h hidden
    float    lid_bs;  // bottom eyelid slope
    float    happy;   // 0..1: a circle eats the eye from below, leaving an arc
    float    heart;   // 0 = rounded box, 1 = heart, between = blend of the two
    uint16_t color;   // RGB565
} re_eye_t;

typedef enum { RE_MARK_DROP, RE_MARK_BANG, RE_MARK_QUESTION, RE_MARK_Z } re_mark_kind_t;

/* Small extras: tear / sweat drop, "!", "?", "z" (all drawn from shapes, no font) */
typedef struct {
    re_mark_kind_t kind;
    float          x, y;   // design units
    float          size;   // drop: radius; glyphs: height
    float          alpha;  // 0..1
    uint16_t       color;
} re_mark_t;

#define RE_MAX_MARKS 6

typedef struct {
    /* settings: change after re_init() if needed */
    int      width, height;  // screen size in pixels
    float    scale;          // pixels per design unit (re_init: min(width, height) / 240)
    uint16_t bg;             // background, RGB565 (default black)
    uint8_t  swap_bytes;     // 1 (default): write big-endian RGB565 as SPI panels want; 0: native order

    /* state of the current frame (set by re_set / re_show / re_play) */
    re_expr_t expr;
    re_eye_t  eye[2];  // [0] = left on screen, [1] = right
    re_mark_t mark[RE_MAX_MARKS];
    int       n_marks;
} robot_eyes_t;

/* RGB565 from 8-bit channels */
#define RE_RGB(r, g, b) ((uint16_t)((((r) & 0xF8) << 8) | (((g) & 0xFC) << 3) | ((b) >> 3)))

void re_init(robot_eyes_t* e, int width, int height);

/* Show expression `expr`, `t_ms` into it. prev >= 0: morph from expression `prev` during the first RE_MORPH_MS.
 * flags: RE_OPEN or 0. */
void re_set(robot_eyes_t* e, re_expr_t expr, int prev, uint32_t t_ms, int flags);

/* re_set() without morphing */
static inline void re_show(robot_eyes_t* e, re_expr_t expr, uint32_t t_ms) { re_set(e, expr, -1, t_ms, 0); }

/* Built-in playlist: every expression for RE_EXPR_MS in order, morphing between them, looping forever.
 * ms = time since the start of the playlist. */
void re_play(robot_eyes_t* e, uint32_t ms);

/* Draw rows [y0, y1) of the frame into `strip` (width pixels per row). Call re_set/re_show/re_play first. */
void re_render(const robot_eyes_t* e, uint16_t* strip, int y0, int y1);

/* The same for a part of the strip: screen columns [x0, x1) only, one buffer row = `stride` pixels, pixel (x, y) at
 * strip[(y - y0) * stride + x - x0]. Fills the whole buffer area (stride * (y1 - y0) pixels) with the background.
 * Not reentrant: one call at a time. */
void re_render_area(const robot_eyes_t* e, uint16_t* strip, int y0, int y1, int x0, int x1, int stride);

const char* re_name(re_expr_t expr);  // "neutral", "happy", ...

#ifdef __cplusplus
}
#endif
