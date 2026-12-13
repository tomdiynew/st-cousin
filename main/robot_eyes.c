/*
 * robot-eyes: see robot_eyes.h.
 *
 * Every expression is a function of its local time t that fills in the parameters of the two eyes (position, size,
 * corner radius, top/bottom eyelid lines, a "happy" cut-out from below, heart shape) plus a few marks (tear, sweat
 * drop, "!", "?", "z"). Between two expressions every parameter (and the colour) is interpolated; box <-> heart by
 * blending the two distance fields; the old marks fade out.
 *
 * Drawing: per pixel only integer math in 1/16 px. Each shape is a distance estimate d (negative inside);
 * coverage = clamp(0.5 px - d) gives one pixel of anti-aliasing.
 */
#include "robot_eyes.h"

#include <math.h>
#include <string.h>

/* design units (240 x 240 box, 0 = centre of the screen) */
#define EYE_W  72
#define EYE_H  100
#define EYE_R  22
#define EYE_DX 54   // eye centre distance from the middle
#define EYE_CY -14  // eyes sit a little above the middle

#define C_CYAN RE_RGB(70, 226, 255)

/* ---------------------------------------------------------------------------------------------
 * Small helpers (float, a handful per frame)
 * -------------------------------------------------------------------------------------------*/

static float clampf(float v, float a, float b) { return v < a ? a : (v > b ? b : v); }
static float lerpf(float a, float b, float k) { return a + (b - a) * k; }

static float ease(float k)
{
    k = clampf(k, 0, 1);
    return k * k * (3 - 2 * k);
}

/* 0 -> 1 eased over [a, a+ramp], back to 0 over [b-ramp, b] */
static float win(float t, float a, float b, float ramp)
{
    return ease((t - a) / ramp) * (1 - ease((t - (b - ramp)) / ramp));
}

/* A blink centred on `at`: 0 -> 1 -> 0 over 160 ms */
static float blink(float t, float at)
{
    const float d = fabsf(t - at) / 80.0f;
    return d >= 1 ? 0 : 1 - d * d;
}

/* Short bump 0 -> 1 -> 0 starting at `at`, `len` ms long */
static float bump(float t, float at, float len)
{
    const float k = (t - at) / len;
    return (k <= 0 || k >= 1) ? 0 : sinf(k * 3.14159f);
}

static void add_mark(robot_eyes_t* c, re_mark_kind_t kind, float x, float y, float size, float alpha, uint16_t color)
{
    if (c->n_marks < RE_MAX_MARKS && alpha > 0.02f) {
        c->mark[c->n_marks++] = (re_mark_t){kind, x, y, size, clampf(alpha, 0, 1), color};
    }
}

/* side: -1 = left eye, +1 = right eye (as seen on the screen) */
static void eye_base(re_eye_t* e, int side)
{
    *e = (re_eye_t){.cx = side * EYE_DX, .cy = EYE_CY, .w = EYE_W, .h = EYE_H, .r = EYE_R, .color = C_CYAN};
}

/* ---------------------------------------------------------------------------------------------
 * Expressions. t = ms since the expression started (0..RE_EXPR_MS; a little more while morphing away).
 * -------------------------------------------------------------------------------------------*/

static void ex_neutral(robot_eyes_t* c, float t, re_eye_t e[2])
{
    const float gx = -20 * win(t, 1500, 2600, 220) + 20 * win(t, 2900, 4000, 220);
    const float gy = -4 * win(t, 1500, 2600, 220);
    const float b  = blink(t, 700) + blink(t, 3300) + blink(t, 4350) + blink(t, 4550);
    for (int i = 0; i < 2; i++) {
        e[i].cx += gx;
        e[i].cy += gy;
        e[i].h *= 1 - 0.94f * clampf(b, 0, 1);
        if (gx != 0) {  // the eye on the side we look at grows a little
            const int side = i ? 1 : -1;
            e[i].h *= 1 + 0.06f * (gx * side) / 20;
        }
    }
}

static void ex_happy(robot_eyes_t* c, float t, re_eye_t e[2])
{
    const float hop = fabsf(sinf(t * 3.14159f / 420));
    for (int i = 0; i < 2; i++) {
        e[i].w     = 80;
        e[i].h     = 84;
        e[i].r     = 40;
        e[i].happy = 1;
        e[i].cy    = EYE_CY + 4 - 7 * hop;
    }
}

static void ex_sad(robot_eyes_t* c, float t, re_eye_t e[2])
{
    const float sway = sinf(t * 2 * 3.14159f / 2500);
    for (int i = 0; i < 2; i++) {
        const int side = i ? 1 : -1;
        e[i].color     = RE_RGB(110, 160, 255);
        e[i].h         = 88;
        e[i].cy        = EYE_CY + 14 + 2 * sway;
        e[i].cx += 3 * sway;
        e[i].lid_t  = 0.30f;
        e[i].lid_ts = 0.50f * side;  // outer side lower
    }
    /* a tear rolls down from the outer corner of the left eye, every 1.6 s */
    for (float start = 500; start < RE_EXPR_MS - 400; start += 1600) {
        const float k = (t - start) / 1400;
        if (k > 0 && k < 1) {
            const float y = e[0].cy + e[0].h / 2 - 4 + 70 * k * k;
            add_mark(c, RE_MARK_DROP, e[0].cx - 18, y, 6 + 2 * ease(k * 3), 1 - ease((k - 0.6f) / 0.4f),
                     RE_RGB(150, 205, 255));
        }
    }
}

static void ex_angry(robot_eyes_t* c, float t, re_eye_t e[2])
{
    const float shake = (fmodf(t, 1300) < 420) ? 2.2f * sinf(t * 0.15f) : 0;
    for (int i = 0; i < 2; i++) {
        const int side = i ? 1 : -1;
        e[i].color     = RE_RGB(255, 78, 58);
        e[i].h         = 86;
        e[i].cy        = EYE_CY + 6;
        e[i].cx += shake - side * 2;
        e[i].lid_t  = 0.32f + 0.04f * sinf(t * 0.004f);
        e[i].lid_ts = -0.62f * side;  // inner side lower
        e[i].lid_b  = 0.06f;
    }
}

static void ex_surprised(robot_eyes_t* c, float t, re_eye_t e[2])
{
    float s = t < 260 ? lerpf(0.7f, 1.12f, ease(t / 260)) : lerpf(1.12f, 1.0f, ease((t - 260) / 300));
    s += 0.025f * sinf(t * 0.006f);
    for (int i = 0; i < 2; i++) {
        e[i].w = e[i].h = 88 * s;
        e[i].r          = 44 * s;
        e[i].cy         = EYE_CY - 6;
        e[i].cx += (i ? 4 : -4);
    }
    const float pop = ease((t - 150) / 200);
    add_mark(c, RE_MARK_BANG, 98, -84 - 6 * bump(t, 150, 400), 34, pop * (1 - ease((t - 4500) / 300)),
             RE_RGB(255, 214, 90));
}

static void ex_love(robot_eyes_t* c, float t, re_eye_t e[2])
{
    const float k    = fmodf(t, 1000);
    const float beat = 0.13f * bump(k, 0, 150) + 0.08f * bump(k, 220, 150);
    for (int i = 0; i < 2; i++) {
        e[i].heart = 1;
        e[i].color = RE_RGB(255, 92, 150);
        e[i].w = e[i].h = 86 * (1 + beat);
        e[i].cy         = EYE_CY - 2;
    }
}

static void ex_wink(robot_eyes_t* c, float t, re_eye_t e[2])
{
    const float w = win(t, 600, 1900, 180) + win(t, 2900, 4300, 180);
    e[1].happy    = w;
    e[1].r        = lerpf(EYE_R, 40, w);
    e[1].w        = lerpf(EYE_W, 80, w);
    e[1].h        = lerpf(EYE_H, 84, w);
    e[1].cy += 4 * w;
    e[0].cy -= 3 * w;
    e[0].h *= 1 + 0.05f * w;
}

static void ex_confused(robot_eyes_t* c, float t, re_eye_t e[2])
{
    const float look = ease(t / 400);
    for (int i = 0; i < 2; i++) {
        e[i].cx += 8 * look;
        e[i].cy -= 4 * look;
    }
    e[0].lid_t  = 0.10f;
    e[0].lid_ts = -0.15f;
    e[1].w      = 62;
    e[1].h      = 70;
    e[1].lid_t  = 0.12f;
    e[1].lid_ts = 0.35f;
    e[1].cy -= 8;
    const float a = ease((t - 250) / 300) * (1 - ease((t - 4500) / 300));
    add_mark(c, RE_MARK_QUESTION, 98, -84 + 5 * sinf(t * 0.004f), 34, a, RE_RGB(235, 240, 255));
}

static void ex_sleepy(robot_eyes_t* c, float t, re_eye_t e[2])
{
    float lid;
    if (t < 1300) {
        lid = lerpf(0.30f, 0.75f, ease(t / 1300));
    } else if (t < 1700) {  // nods off, jerks awake a little
        lid = lerpf(0.75f, 0.40f, ease((t - 1300) / 200));
    } else {
        lid = lerpf(0.40f, 0.92f, ease((t - 1700) / 900));
    }
    const float breathe = sinf(t * 2 * 3.14159f / 2400);
    for (int i = 0; i < 2; i++) {
        e[i].color = RE_RGB(52, 182, 214);
        e[i].lid_t = lid;
        e[i].cy    = EYE_CY + 8 + 2 * breathe;
    }
    static const float sizes[3] = {11, 15, 20};
    for (int j = 0; j < 3; j++) {
        const float k = fmodf(t - 2400 - j * 450 + 3000, 1350) / 1350;  // each letter rises and fades
        if (t > 2400 + j * 450) {
            add_mark(c, RE_MARK_Z, 58 + j * 21 + 10 * k, -50 - j * 25 - 26 * k, sizes[j], sinf(k * 3.14159f),
                     RE_RGB(150, 200, 230));
        }
    }
}

static void ex_scared(robot_eyes_t* c, float t, re_eye_t e[2])
{
    const float look   = -12 * win(t, 200, 1100, 120) + 12 * win(t, 1300, 2200, 120) - 12 * win(t, 2400, 3300, 120) +
                       12 * win(t, 3500, 4400, 120);
    const float jitter = 1.6f * sinf(t * 0.09f) + 0.9f * sinf(t * 0.23f);
    for (int i = 0; i < 2; i++) {
        e[i].color = RE_RGB(196, 238, 255);
        e[i].w     = 56;
        e[i].h     = 74;
        e[i].r     = 20;
        e[i].cx += look + jitter + (i ? -6 : 6);
        e[i].cy += 0.6f * sinf(t * 0.11f);
        e[i].lid_b = 0.10f;
    }
    const float k = fmodf(t, 1700) / 1700;
    add_mark(c, RE_MARK_DROP, e[1].cx + 40, e[1].cy - 46 + 30 * k * k, 5, sinf(k * 3.14159f), RE_RGB(120, 190, 255));
}

static void ex_suspicious(robot_eyes_t* c, float t, re_eye_t e[2])
{
    const float side = lerpf(-1, 1, ease((t - 2300) / 500)) * ease(t / 450);
    for (int i = 0; i < 2; i++) {
        e[i].cx += 20 * side;
        e[i].lid_t = 0.46f;
        e[i].lid_b = 0.12f;
        e[i].h     = 96;
    }
    /* the eye on the far side squints a bit more */
    e[side < 0 ? 1 : 0].lid_t += 0.06f * fabsf(side);
}

typedef struct {
    const char* name;
    void (*fn)(robot_eyes_t* c, float t, re_eye_t e[2]);
} expr_t;

static const expr_t EXPRS[RE_COUNT] = {
    {"neutral", ex_neutral}, {"happy", ex_happy},         {"sad", ex_sad},
    {"angry", ex_angry},     {"surprised", ex_surprised}, {"love", ex_love},
    {"wink", ex_wink},       {"confused", ex_confused},   {"sleepy", ex_sleepy},
    {"scared", ex_scared},   {"suspicious", ex_suspicious},
};

const char* re_name(re_expr_t x) { return (unsigned)x < RE_COUNT ? EXPRS[x].name : "?"; }

/* ---------------------------------------------------------------------------------------------
 * Colour (native RGB565 here; re_render swaps the bytes at the end if asked)
 * -------------------------------------------------------------------------------------------*/

static inline int imax(int a, int b) { return a > b ? a : b; }
static inline int imin(int a, int b) { return a < b ? a : b; }
static inline int iabs(int a) { return a < 0 ? -a : a; }

/* a = 0 -> bg, 16 -> fg */
static inline uint16_t blend(uint16_t b, uint16_t f, int a)
{
    if (a >= 16) {
        return f;
    }
    if (a <= 0) {
        return b;
    }
    const int rb = b >> 11, gb = (b >> 5) & 0x3F, bb = b & 0x1F;
    const int r  = rb + (((f >> 11) - rb) * a >> 4);
    const int g  = gb + ((((f >> 5) & 0x3F) - gb) * a >> 4);
    const int bl = bb + (((f & 0x1F) - bb) * a >> 4);
    return (uint16_t)((r << 11) | (g << 5) | bl);
}

static uint16_t mix_color(uint16_t a, uint16_t b, float k) { return blend(a, b, (int)lroundf(k * 16)); }

/* ---------------------------------------------------------------------------------------------
 * State
 * -------------------------------------------------------------------------------------------*/

void re_init(robot_eyes_t* e, int width, int height)
{
    memset(e, 0, sizeof *e);
    e->width      = width;
    e->height     = height;
    e->scale      = (width < height ? width : height) / 240.0f;
    e->bg         = 0x0000;
    e->swap_bytes = 1;
    re_show(e, RE_NEUTRAL, 0);
}

void re_set(robot_eyes_t* c, re_expr_t expr, int prev, uint32_t t_ms, int flags)
{
    if ((unsigned)expr >= RE_COUNT) {
        expr = RE_NEUTRAL;
    }
    const float t = (float)(t_ms % RE_EXPR_MS);
    c->expr       = expr;
    c->n_marks    = 0;
    eye_base(&c->eye[0], -1);
    eye_base(&c->eye[1], 1);
    EXPRS[expr].fn(c, t, c->eye);

    if (prev >= 0 && prev < RE_COUNT && t_ms < RE_MORPH_MS) {
        /* the previous expression keeps running past its end while we morph away from it */
        re_eye_t  p[2];
        const int n0 = c->n_marks;
        eye_base(&p[0], -1);
        eye_base(&p[1], 1);
        EXPRS[prev].fn(c, RE_EXPR_MS + t, p);
        const float k = ease(t / RE_MORPH_MS);
        for (int i = n0; i < c->n_marks; i++) {
            c->mark[i].alpha *= 1 - k;
        }
        for (int i = 0; i < 2; i++) {
            re_eye_t* e = &c->eye[i];
            e->cx       = lerpf(p[i].cx, e->cx, k);
            e->cy       = lerpf(p[i].cy, e->cy, k);
            e->w        = lerpf(p[i].w, e->w, k);
            e->h        = lerpf(p[i].h, e->h, k);
            e->r        = lerpf(p[i].r, e->r, k);
            e->lid_t    = lerpf(p[i].lid_t, e->lid_t, k);
            e->lid_ts   = lerpf(p[i].lid_ts, e->lid_ts, k);
            e->lid_b    = lerpf(p[i].lid_b, e->lid_b, k);
            e->lid_bs   = lerpf(p[i].lid_bs, e->lid_bs, k);
            e->happy    = lerpf(p[i].happy, e->happy, k);
            e->heart    = lerpf(p[i].heart, e->heart, k);
            e->color    = mix_color(p[i].color, e->color, k);
        }
    }

    if ((flags & RE_OPEN) && t_ms < RE_OPEN_MS) {
        const float open = ease(t / RE_OPEN_MS);
        for (int i = 0; i < 2; i++) {
            c->eye[i].h = 4 + (c->eye[i].h - 4) * open;
        }
    }
}

void re_play(robot_eyes_t* e, uint32_t ms)
{
    const uint32_t slot = ms / RE_EXPR_MS;
    const int      prev = slot > 0 ? (int)((slot - 1) % RE_COUNT) : -1;
    re_set(e, (re_expr_t)(slot % RE_COUNT), prev, ms % RE_EXPR_MS, 0);
}

/* ---------------------------------------------------------------------------------------------
 * Rendering: fixed point, 1/16 px
 * -------------------------------------------------------------------------------------------*/

/* Approximate signed distance (1/16 px) to a circle of radius r around the origin; exact near the edge */
static inline int d_circle(int x, int y, int r) { return (x * x + y * y - r * r) / (2 * r); }

/* Integer form of one eye, in pixels */
typedef struct {
    int      cx, cy;          // 1/16 px
    int      hw, hh, r;       // box half size, corner radius
    int      yt0, st, nt;     // top lid: y at the centre, slope (/256), 1/sqrt(1+s^2) (/256)
    int      yb0, sb, nb;     // bottom lid
    int      hole, hy, hr;    // happy cut-out circle (relative y of its centre, radius)
    int      heart, hs, hk;   // heart weight (/256, 0 = box only), half size, vertical scale (/256)
    int      x0, x1, y0, y1;  // pixel bounding box
    uint16_t color;
} eye_fx_t;

static void eye_prepare(const robot_eyes_t* c, const re_eye_t* d, eye_fx_t* f)
{
    const float s = c->scale;
    /* design units -> pixels */
    re_eye_t e = *d;
    e.cx       = c->width / 2.0f + d->cx * s;
    e.cy       = c->height / 2.0f + d->cy * s;
    e.w *= s;
    e.h *= s;
    e.r *= s;

    memset(f, 0, sizeof(*f));
    f->cx    = (int)lroundf(e.cx * 16);
    f->cy    = (int)lroundf(e.cy * 16);
    f->color = e.color;
    f->heart = (int)lroundf(clampf(e.heart, 0, 1) * 256);
    float x0 = 1e9f, x1 = -1e9f, y0 = 1e9f, y1 = -1e9f;
    if (f->heart > 0) {
        const float hs = e.w / 2, k = e.h / fmaxf(e.w, 1);
        f->hs          = (int)(hs * 16);
        f->hk          = (int)(256 * e.w / fmaxf(e.h, 1));
        x0 = e.cx - 1.05f * hs, x1 = e.cx + 1.05f * hs;
        y0 = e.cy - 0.90f * hs * k, y1 = e.cy + 0.90f * hs * k;
    }
    if (f->heart < 256) {
        const float r = fminf(e.r, fminf(e.w, e.h) / 2);
        f->hw         = (int)(e.w * 8);
        f->hh         = (int)(e.h * 8);
        f->r          = imax(1, (int)(r * 16));
        f->yt0        = (int)((-e.h / 2 + e.lid_t * e.h) * 16);
        f->st         = (int)(e.lid_ts * 256);
        f->nt         = (int)(256 / sqrtf(1 + e.lid_ts * e.lid_ts));
        f->yb0        = (int)((e.h / 2 - e.lid_b * e.h) * 16);
        f->sb         = (int)(e.lid_bs * 256);
        f->nb         = (int)(256 / sqrtf(1 + e.lid_bs * e.lid_bs));
        if (e.happy > 0.01f) {
            const float hr = e.w * 0.62f;
            f->hole        = 1;
            f->hr          = (int)(hr * 16);
            f->hy          = (int)(lerpf(e.h / 2 + hr + 2, -0.08f * e.h + hr, e.happy) * 16);
        }
        x0 = fminf(x0, e.cx - e.w / 2), x1 = fmaxf(x1, e.cx + e.w / 2);
        y0 = fminf(y0, e.cy - e.h / 2), y1 = fmaxf(y1, e.cy + e.h / 2);
    }
    f->x0 = (int)x0 - 1;
    f->x1 = (int)x1 + 2;
    f->y0 = (int)y0 - 1;
    f->y1 = (int)y1 + 2;
}

/* Signed distance (1/16 px) of the point (x, y) relative to the eye's centre */
static inline int heart_dist(const eye_fx_t* f, int x, int y)
{
    const int s  = f->hs;
    const int yy = (y * f->hk >> 8) + s * 9 / 100;  // squash, and centre the heart's ink box
    const int c1 = d_circle(x + s / 2, yy + s / 4, s * 52 / 100);
    const int c2 = d_circle(x - s / 2, yy + s / 4, s * 52 / 100);
    const int dm = ((iabs(x) + iabs(yy - s * 5 / 100) - s * 90 / 100) * 181) >> 8;
    const int dd = imax(dm, -s / 5 - yy);
    return imin(imin(c1, c2), dd);
}

static inline int box_dist(const eye_fx_t* f, int x, int y)
{
    const int ax = iabs(x) - (f->hw - f->r), ay = iabs(y) - (f->hh - f->r);
    int       d  = (ax > 0 && ay > 0) ? d_circle(ax, ay, f->r) : imax(ax, ay) - f->r;
    d            = imax(d, ((f->yt0 + (f->st * x >> 8)) - y) * f->nt >> 8);
    d            = imax(d, (y - (f->yb0 + (f->sb * x >> 8))) * f->nb >> 8);
    if (f->hole) {
        d = imax(d, -d_circle(x, y - f->hy, f->hr));
    }
    return d;
}

static inline int eye_dist(const eye_fx_t* f, int x, int y)
{
    if (f->heart >= 256) {
        return heart_dist(f, x, y);
    }
    if (f->heart <= 0) {
        return box_dist(f, x, y);
    }
    const int db = box_dist(f, x, y);  // morphing: blend the two distance fields
    return db + ((heart_dist(f, x, y) - db) * f->heart >> 8);
}

/* Drawing area of the running re_render_area call (one caller at a time) */
static int s_x0, s_x1, s_stride;

static void draw_eye(const eye_fx_t* f, int W, uint16_t* strip, int y0, int y1)
{
    const int ya = imax(f->y0, y0), yb = imin(f->y1, y1);
    const int xa = imax(f->x0, s_x0), xb = imin(f->x1, s_x1);
    for (int py = ya; py < yb; py++) {
        uint16_t* row = strip + (py - y0) * s_stride - s_x0;
        const int y   = py * 16 + 8 - f->cy;
        for (int px = xa; px < xb; px++) {
            const int a = 8 - eye_dist(f, px * 16 + 8 - f->cx, y);
            if (a > 0) {
                row[px] = blend(row[px], f->color, a);
            }
        }
    }
}

/* Filled disc, pixel coordinates */
static void draw_circle(float cx, float cy, float r, uint16_t color, int al, int W, uint16_t* strip, int y0, int y1)
{
    const int ri = (int)(r * 16), cxi = (int)(cx * 16), cyi = (int)(cy * 16);
    if (ri <= 0) {
        return;
    }
    const int ya = imax((int)(cy - r) - 1, y0), yb = imin((int)(cy + r) + 2, y1);
    const int xa = imax((int)(cx - r) - 1, s_x0), xb = imin((int)(cx + r) + 2, s_x1);
    for (int py = ya; py < yb; py++) {
        uint16_t* row = strip + (py - y0) * s_stride - s_x0;
        const int y   = py * 16 + 8 - cyi;
        for (int px = xa; px < xb; px++) {
            const int a = 8 - d_circle(px * 16 + 8 - cxi, y, ri);
            if (a > 0) {
                row[px] = blend(row[px], color, imin(a, 16) * al >> 4);
            }
        }
    }
}

/* Line from a to b with round ends, r = half the thickness, pixel coordinates */
static void draw_capsule(float ax, float ay, float bx, float by, float r, uint16_t color, int al, int W, uint16_t* strip,
                         int y0, int y1)
{
    const int axi = (int)(ax * 16), ayi = (int)(ay * 16);
    const int dx = (int)((bx - ax) * 16), dy = (int)((by - ay) * 16);
    const int ri = (int)(r * 16);
    if (ri <= 0) {
        return;
    }
    const int len2 = dx * dx + dy * dy;
    const int div  = imax(len2 >> 8, 1);
    const int ya = imax((int)(fminf(ay, by) - r) - 1, y0), yb = imin((int)(fmaxf(ay, by) + r) + 2, y1);
    const int xa = imax((int)(fminf(ax, bx) - r) - 1, s_x0), xb = imin((int)(fmaxf(ax, bx) + r) + 2, s_x1);
    for (int py = ya; py < yb; py++) {
        uint16_t* row = strip + (py - y0) * s_stride - s_x0;
        const int y   = py * 16 + 8 - ayi;
        for (int px = xa; px < xb; px++) {
            const int x = px * 16 + 8 - axi;
            int       t = len2 > 0 ? (x * dx + y * dy) / div : 0;  // 0..256 along the segment
            t           = t < 0 ? 0 : (t > 256 ? 256 : t);
            const int a = 8 - d_circle(x - (dx * t >> 8), y - (dy * t >> 8), ri);
            if (a > 0) {
                row[px] = blend(row[px], color, imin(a, 16) * al >> 4);
            }
        }
    }
}

/* Tear drop: a circle with a cone on top, pixel coordinates */
static void draw_drop(float fx, float fy, float size, uint16_t color, int al, int W, uint16_t* strip, int y0, int y1)
{
    const int r = (int)(size * 16), cx = (int)(fx * 16), cy = (int)(fy * 16);
    if (r <= 0) {
        return;
    }
    const int ya = imax((int)(fy - 2.4f * size) - 1, y0), yb = imin((int)(fy + size) + 2, y1);
    const int xa = imax((int)(fx - size) - 1, s_x0), xb = imin((int)(fx + size) + 2, s_x1);
    for (int py = ya; py < yb; py++) {
        uint16_t* row = strip + (py - y0) * s_stride - s_x0;
        const int y   = py * 16 + 8 - cy;
        for (int px = xa; px < xb; px++) {
            const int x    = px * 16 + 8 - cx;
            const int dc   = d_circle(x, y, r);
            const int cone = imax(((iabs(x) - ((y + r * 22 / 10) * 115 >> 8)) * 233) >> 8, y);
            const int a    = 8 - imin(dc, cone);
            if (a > 0) {
                row[px] = blend(row[px], color, imin(a, 16) * al >> 4);
            }
        }
    }
}

static void draw_mark(const robot_eyes_t* c, const re_mark_t* m, uint16_t* strip, int y0, int y1)
{
    const float s = c->scale, x = c->width / 2.0f + m->x * s, y = c->height / 2.0f + m->y * s, h = m->size * s;
    const int   al = (int)(m->alpha * 16 + 0.5f), W = c->width;
    if (al <= 0) {
        return;
    }
    /* quick reject: every mark fits in a box of 1.3 h around its centre */
    if (y + 1.3f * h < y0 || y - 2.5f * h > y1) {
        return;
    }
    switch (m->kind) {
    case RE_MARK_DROP:
        draw_drop(x, y, h, m->color, al, W, strip, y0, y1);
        break;
    case RE_MARK_BANG: {
        const float r = 0.13f * h;
        draw_capsule(x, y - 0.42f * h, x, y + 0.12f * h, r, m->color, al, W, strip, y0, y1);
        draw_circle(x, y + 0.40f * h, r * 1.05f, m->color, al, W, strip, y0, y1);
        break;
    }
    case RE_MARK_QUESTION: {
        const float r = 0.11f * h, R = 0.22f * h, ccx = x, ccy = y - 0.22f * h;
        /* hook: arc from the left, over the top, round to below the centre */
        float px = ccx + R * cosf(3.49f), py = ccy + R * sinf(3.49f);
        for (int i = 1; i <= 10; i++) {
            const float a  = 3.49f + (7.85f - 3.49f) * i / 10;  // 200 deg .. 450 deg
            const float nx = ccx + R * cosf(a), ny = ccy + R * sinf(a);
            draw_capsule(px, py, nx, ny, r, m->color, al, W, strip, y0, y1);
            px = nx, py = ny;
        }
        draw_capsule(px, py, x, y + 0.14f * h, r, m->color, al, W, strip, y0, y1);
        draw_circle(x, y + 0.40f * h, r * 1.15f, m->color, al, W, strip, y0, y1);
        break;
    }
    case RE_MARK_Z: {
        const float r = 0.10f * h, hw = 0.36f * h, hh = 0.40f * h;
        draw_capsule(x - hw, y - hh, x + hw, y - hh, r, m->color, al, W, strip, y0, y1);
        draw_capsule(x + hw, y - hh, x - hw, y + hh, r, m->color, al, W, strip, y0, y1);
        draw_capsule(x - hw, y + hh, x + hw, y + hh, r, m->color, al, W, strip, y0, y1);
        break;
    }
    }
}

void re_render(const robot_eyes_t* c, uint16_t* strip, int y0, int y1)
{
    re_render_area(c, strip, y0, y1, 0, c->width, c->width);
}

void re_render_area(const robot_eyes_t* c, uint16_t* strip, int y0, int y1, int x0, int x1, int stride)
{
    const int W = c->width;
    const int n = (y1 - y0) * stride;
    s_x0 = x0 > 0 ? x0 : 0, s_x1 = x1 < W ? x1 : W, s_stride = stride;
    for (int i = 0; i < n; i++) {
        strip[i] = c->bg;
    }
    for (int i = 0; i < 2; i++) {
        eye_fx_t f;
        eye_prepare(c, &c->eye[i], &f);
        draw_eye(&f, W, strip, y0, y1);
    }
    for (int i = 0; i < c->n_marks; i++) {
        draw_mark(c, &c->mark[i], strip, y0, y1);
    }
    if (c->swap_bytes) {
        for (int i = 0; i < n; i++) {
            strip[i] = (uint16_t)((strip[i] >> 8) | (strip[i] << 8));
        }
    }
}
