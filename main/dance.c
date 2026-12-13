/* Copied from esp32-c3-eyes (main/dance.c), Chinese greeting left out (English-only screen).
 *
 * Dancing Santa Claus on a snowy night, with "Merry Christmas" on top and a name on the snow. 120 BPM; four moves of
 * 8 beats each (wave, side step, jump, disco point), blended into each other over 250 ms. Snow falls, the tree's
 * lights blink on the beat, stars twinkle. Stop-motion since v0.25.0-steps: the scene changes only every DANCE_STEP_MS.
 *
 * The figure is a set of joint angles (pose_t); joints are placed from the hip, then the whole figure is moved so
 * the lower foot stands on the ground (plus the jump height). Santa is drawn on top of that skeleton.
 */
#include <math.h>
#include <stdbool.h>
#include <stdio.h>

#include "dance.h"
#include "gfx.h"
#include "ui.h"

#define W DANCE_W
#define H DANCE_H

#define PI       3.14159265f
#define BEAT_MS  500.0f  // 120 BPM
#define MOVE_MS  (8 * BEAT_MS)
#define N_MOVES  4
#define BLEND_MS 250.0f
/* Stop-motion: everything moves only every STEP_MS (beats fall on steps), so the picture holds still in between and
 * main.c sends nothing then (no tearing between steps; see draw_frame). 0 = smooth motion as before. */
#ifndef DANCE_STEP_MS
#define DANCE_STEP_MS 125  // 4 poses per beat, 8 picture changes a second
#endif

#define FLOOR_Y (H - 24)  // 256 in portrait
#define RX      (W - 240)  // things on the right side move with the right edge (landscape: 40 px wider)
#define TY      ((H - 280) / 2)  // sky things move up in landscape (40 px shorter)
#define TORSO   38
#define UPPER   15  // upper arm
#define FORE    13
#define THIGH   11
#define SHIN    10
#define HEAD_R  26  // big chibi head
#define LIMB_R  7.5f  // Santa's sleeves and trousers

/* Angles: direction from the parent joint, 0 = straight down, +PI/2 = to the screen's right, PI = up.
 * The "left" limbs are on the screen's left. */
typedef struct {
    float hip_x;   // sideways shift of the hips, px
    float jump;    // px above the floor
    float lean;    // torso tilt, + = top to the right
    float tilt;    // head tilt (px sideways)
    float sh_l, el_l, sh_r, el_r;  // upper arm direction, elbow bend (added to the upper arm direction)
    float hp_l, kn_l, hp_r, kn_r;  // thigh direction, knee bend
} pose_t;

static int64_t s_ms;

static float clampf(float v, float a, float b) { return v < a ? a : (v > b ? b : v); }
static float lerpf(float a, float b, float k) { return a + (b - a) * k; }
static float ease(float k)
{
    k = clampf(k, 0, 1);
    return k * k * (3 - 2 * k);
}

/* ---------------------------------------------------------------------------------------------
 * Moves. t = ms since the move started; beat phase helpers below.
 * -------------------------------------------------------------------------------------------*/

static float beat_phase(float t) { return fmodf(t, BEAT_MS) / BEAT_MS; }
static int   beat_no(float t) { return (int)(t / BEAT_MS); }
/* 1 on the beat, falling to 0 just before the next one */
static float bounce(float t) { return fabsf(cosf(PI * beat_phase(t))); }

static pose_t base_pose(void)
{
    return (pose_t){.sh_l = -0.35f, .el_l = -0.25f, .sh_r = 0.35f, .el_r = 0.25f,
                    .hp_l = -0.16f, .kn_l = 0.05f, .hp_r = 0.16f, .kn_r = -0.05f};
}

/* Arms up, waving from side to side; knees bounce */
static pose_t mv_wave(float t)
{
    pose_t      p   = base_pose();
    const float sw  = sinf(2 * PI * t / (2 * BEAT_MS));
    const float dip = 1 - bounce(t);
    p.sh_l          = -2.55f + 0.30f * sw;
    p.el_l          = -0.45f + 0.55f * sw;
    p.sh_r          = 2.55f + 0.30f * sw;
    p.el_r          = 0.45f + 0.55f * sw;
    p.hip_x         = 8 * sw;
    p.lean          = -0.10f * sw;
    p.tilt          = 3 * sw;
    p.hp_l          = -0.16f - 0.28f * dip;
    p.kn_l          = 0.55f * dip;
    p.hp_r          = 0.16f + 0.28f * dip;
    p.kn_r          = -0.55f * dip;
    return p;
}

/* Step to one side per beat, lifting the other foot; arms pump */
static pose_t mv_step(float t)
{
    pose_t      p    = base_pose();
    const int   b    = beat_no(t);
    const float side = (b & 1) ? 1.0f : -1.0f;                       // moving to this side
    const float x    = lerpf(-side, side, ease(beat_phase(t) * 2.5f)); // arrives early in the beat
    const float lift = sinf(PI * clampf(beat_phase(t) * 1.6f, 0, 1));
    p.hip_x          = 16 * x;
    p.lean           = 0.08f * x;
    p.tilt           = -2 * x;
    if (side > 0) {  // stepping right: left foot comes off the floor
        p.hp_l = -0.20f - 0.55f * lift;
        p.kn_l = 1.25f * lift;
    } else {
        p.hp_r = 0.20f + 0.55f * lift;
        p.kn_r = -1.25f * lift;
    }
    const float pump = bounce(t);
    p.sh_l           = -0.55f - 0.55f * pump;
    p.el_l           = -1.70f;
    p.sh_r           = 0.55f + 0.55f * pump;
    p.el_r           = 1.70f;
    return p;
}

/* Crouch, jump with the arms in a V and the legs apart, land; every 2 beats */
static pose_t mv_jump(float t)
{
    pose_t      p   = base_pose();
    const float k   = fmodf(t, 2 * BEAT_MS) / (2 * BEAT_MS);  // 0..1 per jump
    const float air = (k > 0.25f && k < 0.75f) ? sinf(PI * (k - 0.25f) / 0.5f) : 0;
    const float crouch = (k < 0.25f) ? sinf(PI * k / 0.25f * 0.5f) : (k > 0.75f ? sinf(PI * (1 - k) / 0.25f * 0.5f) : 0);
    p.jump  = 20 * air;
    p.hp_l  = -0.16f - 0.35f * crouch - 0.30f * air;
    p.kn_l  = 0.75f * crouch;
    p.hp_r  = 0.16f + 0.35f * crouch + 0.30f * air;
    p.kn_r  = -0.75f * crouch;
    p.sh_l  = lerpf(-0.45f, -2.45f, ease(air * 1.6f));
    p.el_l  = lerpf(-0.60f, 0, air);
    p.sh_r  = lerpf(0.45f, 2.45f, ease(air * 1.6f));
    p.el_r  = lerpf(0.60f, 0, air);
    return p;
}

/* Disco: right arm points up-right, then down-left across the body; left hand on the hip; hips sway */
static pose_t mv_disco(float t)
{
    pose_t      p  = base_pose();
    const int   b  = beat_no(t);
    const float up = (b & 1) ? 1 - ease(beat_phase(t) * 3) : ease(beat_phase(t) * 3);
    p.sh_r         = lerpf(-0.45f, 2.35f, up);
    p.el_r         = lerpf(-0.15f, 0, up);
    p.sh_l         = -0.75f;
    p.el_l         = 1.95f;
    p.hip_x        = lerpf(-8, 8, up);
    p.lean         = lerpf(0.12f, -0.12f, up);
    p.tilt         = lerpf(-3, 4, up);
    const float dip = 1 - bounce(t);
    p.hp_l          = -0.12f - 0.18f * dip;
    p.kn_l          = 0.40f * dip;
    p.hp_r          = 0.28f + 0.10f * up;
    p.kn_r          = -0.25f;
    return p;
}

static pose_t (*const MOVES[N_MOVES])(float) = {mv_wave, mv_step, mv_jump, mv_disco};

static pose_t pose_lerp(pose_t a, pose_t b, float k)
{
    float*       pa = (float*)&a;
    const float* pb = (const float*)&b;
    for (unsigned i = 0; i < sizeof(pose_t) / sizeof(float); i++) {
        pa[i] = lerpf(pa[i], pb[i], k);
    }
    return a;
}

/* ---------------------------------------------------------------------------------------------
 * Frame
 * -------------------------------------------------------------------------------------------*/

typedef struct {
    float x, y;
} pt_t;

static pt_t step(pt_t a, float ang, float len) { return (pt_t){a.x + sinf(ang) * len, a.y + cosf(ang) * len}; }
static pt_t mix(pt_t a, pt_t b, float k) { return (pt_t){lerpf(a.x, b.x, k), lerpf(a.y, b.y, k)}; }

typedef struct {
    pt_t head, neck, hip, sh_l, sh_r, el_l, hd_l, el_r, hd_r, hp_l, hp_r, kn_l, ft_l, kn_r, ft_r;
    pt_t up, side;  // torso direction (hip -> neck) and its perpendicular (to the right), unit vectors
} body_t;

static body_t s_body;

/* Santa's guitar: body centre on the belly, neck pointing up to his right hand side of the screen's left */
typedef struct {
    pt_t c, d, n;  // centre of the body, unit vector along the neck (towards the head), normal to it
} guitar_t;
static guitar_t s_gtr;

static guitar_t guitar_of(const body_t* b)
{
    guitar_t g;
    const pt_t c = mix(b->hip, b->neck, 0.22f);
    g.c          = (pt_t){c.x + 8 * b->side.x, c.y + 8 * b->side.y};
    pt_t d       = {-0.9f * b->side.x + 0.44f * b->up.x, -0.9f * b->side.y + 0.44f * b->up.y};
    const float l = sqrtf(d.x * d.x + d.y * d.y);
    g.d          = (pt_t){d.x / l, d.y / l};
    g.n          = (pt_t){-g.d.y, g.d.x};
    return g;
}

/* two-bone IK: elbow and hand for shoulder s reaching for target t (elbow bends downwards) */
static void reach(pt_t s, pt_t t, pt_t* elbow, pt_t* hand)
{
    const float U = UPPER, F = FORE;
    float       dx = t.x - s.x, dy = t.y - s.y, D = sqrtf(dx * dx + dy * dy);
    if (D < 1e-3f) {
        dx = 0, dy = 1, D = 1;
    }
    const float ux = dx / D, uy = dy / D;
    D              = clampf(D, fabsf(U - F) + 0.5f, U + F - 0.5f);
    const float a  = (U * U - F * F + D * D) / (2 * D);
    const float h  = sqrtf(fmaxf(0, U * U - a * a));
    pt_t        e1 = {s.x + ux * a - uy * h, s.y + uy * a + ux * h};
    pt_t        e2 = {s.x + ux * a + uy * h, s.y + uy * a - ux * h};
    *elbow         = e1.y > e2.y ? e1 : e2;
    *hand          = (pt_t){s.x + ux * D, s.y + uy * D};
}
static float  s_t;     // ms, float
static float  s_hat;   // hat tip swing, px

void dance_set_time(int64_t ms)
{
#if DANCE_STEP_MS > 0
    ms -= ms % DANCE_STEP_MS;  // hold each pose until the next step
#endif
    s_ms = ms;
    s_t  = (float)ms;

    const int   mv = (int)(s_t / MOVE_MS) % N_MOVES;
    const float tm = fmodf(s_t, MOVE_MS);
    pose_t      p  = MOVES[mv](s_t);
    if (tm < BLEND_MS && s_t >= MOVE_MS) {
        p = pose_lerp(MOVES[(mv + N_MOVES - 1) % N_MOVES](s_t), p, ease(tm / BLEND_MS));
    }

    body_t b;
    b.up   = (pt_t){sinf(PI + p.lean), cosf(PI + p.lean)};
    b.side = (pt_t){-b.up.y, b.up.x};
    if (b.side.x < 0) {
        b.side = (pt_t){-b.side.x, -b.side.y};
    }
    b.hip  = (pt_t){W / 2 + p.hip_x, 0};
    b.neck = step(b.hip, PI + p.lean, TORSO);
    b.head = step(b.neck, PI + p.lean, 27);
    b.head.x += p.tilt;
    const pt_t sh = step(b.neck, p.lean, 8);
    b.sh_l        = (pt_t){sh.x - 23 * b.side.x, sh.y - 23 * b.side.y};
    b.sh_r        = (pt_t){sh.x + 23 * b.side.x, sh.y + 23 * b.side.y};
    b.el_l        = step(b.sh_l, p.sh_l, UPPER);
    b.hd_l        = step(b.el_l, p.sh_l + p.el_l, FORE);
    b.el_r        = step(b.sh_r, p.sh_r, UPPER);
    b.hd_r        = step(b.el_r, p.sh_r + p.el_r, FORE);
    b.hp_l        = (pt_t){b.hip.x - 12 * b.side.x, b.hip.y - 12 * b.side.y};
    b.hp_r        = (pt_t){b.hip.x + 12 * b.side.x, b.hip.y + 12 * b.side.y};
    b.kn_l        = step(b.hp_l, p.hp_l, THIGH);
    b.ft_l        = step(b.kn_l, p.hp_l + p.kn_l, SHIN);
    b.kn_r        = step(b.hp_r, p.hp_r, THIGH);
    b.ft_r        = step(b.kn_r, p.hp_r + p.kn_r, SHIN);

    /* stand the lower foot on the ground */
    const float dy  = FLOOR_Y - 7 - fmaxf(b.ft_l.y, b.ft_r.y) - p.jump;
    pt_t*       pts = (pt_t*)&b;
    for (unsigned i = 0; i < 15; i++) {  // the joints, not up/side
        pts[i].y += dy;
    }
    /* arms play the guitar: left hand on the neck (slides a little every 2 beats), right hand strums on the beat */
    s_gtr             = guitar_of(&b);
    const guitar_t g  = s_gtr;
    const float    fr = 44 + 5 * ((beat_no(s_t) / 2) % 3);
    const float    st = 6 * sinf(2 * PI * beat_phase(s_t));
    const pt_t     tl = {g.c.x + g.d.x * fr, g.c.y + g.d.y * fr};
    const pt_t     tr = {g.c.x - g.d.x * 2 + g.n.x * st, g.c.y - g.d.y * 2 + g.n.y * st};
    reach(b.sh_l, tl, &b.el_l, &b.hd_l);
    reach(b.sh_r, tr, &b.el_r, &b.hd_r);

    s_body = b;
    s_hat  = 5 * sinf(2 * PI * s_t / (2 * BEAT_MS)) - 1.5f * p.tilt;  // the floppy tip lags behind the head
}

/* ---------------------------------------------------------------------------------------------
 * Drawing
 * -------------------------------------------------------------------------------------------*/

#define C_RED    UI_RGB(214, 32, 40)
#define C_RED_D  UI_RGB(168, 20, 30)
#define C_FUR    UI_RGB(246, 246, 250)
#define C_SKIN   UI_RGB(255, 206, 172)
#define C_BLACK  UI_RGB(28, 22, 24)
#define C_GOLD   UI_RGB(255, 204, 64)
#define C_SNOW   UI_RGB(226, 236, 252)
#define C_TREE   UI_RGB(30, 130, 70)
#define C_TREE_D UI_RGB(20, 100, 52)

static const uint8_t BULB_RGB[4][3] = {{255, 70, 70}, {255, 210, 60}, {90, 200, 255}, {120, 255, 140}};

/* cheap repeatable pseudo-random 0..1 */
static float hash1(int i)
{
    uint32_t x = (uint32_t)i * 2654435761u;
    x ^= x >> 15;
    x *= 2246822519u;
    x ^= x >> 13;
    return (x & 0xFFFF) / 65535.0f;
}

static void draw_tree(float cx, float base, int beat, float flash, uint16_t* strip, int y0, int y1)
{
    gfx_rect((int)cx - 5, (int)base - 12, 10, 12, UI_RGB(110, 70, 40), strip, y0, y1);
    gfx_tri(cx - 30, base - 10, cx + 30, base - 10, cx, base - 52, C_TREE_D, 1, strip, y0, y1);
    gfx_tri(cx - 25, base - 34, cx + 25, base - 34, cx, base - 74, C_TREE, 1, strip, y0, y1);
    gfx_tri(cx - 19, base - 56, cx + 19, base - 56, cx, base - 94, C_TREE_D, 1, strip, y0, y1);
    static const int8_t BULBS[][2] = {{-18, -16}, {4, -20}, {20, -14}, {-12, -40}, {12, -44}, {-6, -62}, {9, -66},
                                      {0, -82}};
    for (int i = 0; i < (int)(sizeof BULBS / sizeof BULBS[0]); i++) {
        const uint8_t* c  = BULB_RGB[(i + beat) % 4];
        const bool     on = ((i + beat) % 2) == 0;
        gfx_circle(cx + BULBS[i][0], base + BULBS[i][1], 2.6f, gfx_rgb(c[0], c[1], c[2]), on ? 1 : 0.35f, strip, y0, y1);
    }
    /* star on top */
    const float r = 7 + 1.5f * flash, sy = base - 98;
    gfx_tri(cx - r, sy + r * 0.35f, cx + r, sy + r * 0.35f, cx, sy - r, C_GOLD, 1, strip, y0, y1);
    gfx_tri(cx - r, sy - r * 0.35f, cx + r, sy - r * 0.35f, cx, sy + r, C_GOLD, 1, strip, y0, y1);
}

static void draw_gift(int x, int y, int w, int h, uint16_t box, uint16_t ribbon, uint16_t* strip, int y0, int y1)
{
    gfx_rect(x, y, w, h, box, strip, y0, y1);
    gfx_rect(x + w / 2 - 2, y, 4, h, ribbon, strip, y0, y1);
    gfx_rect(x, y + h / 2 - 2, w, 4, ribbon, strip, y0, y1);
    gfx_circle(x + w / 2 - 4, y - 2, 3.5f, ribbon, 1, strip, y0, y1);
    gfx_circle(x + w / 2 + 4, y - 2, 3.5f, ribbon, 1, strip, y0, y1);
}

/* The letters S and T (ScanTrust: near-black letters, cyan accents) as two little dancers holding hands, on a snow
 * mound. Letters are drawn white with a dark shadow so they read on the night sky; arms and legs are brand cyan and the
 * hands are small cyan squares, like the two squares in the logo. They hop in turn, kick, sway together; the joined
 * hands swing on the beat while the outer arms wave. `ground` = y of their feet, cx = centre of the pair. */
#define C_ST_INK  UI_RGB(34, 34, 34)
#define C_ST_CYAN UI_RGB(21, 187, 240)

static void st_hand(float x, float y, uint16_t* strip, int y0, int y1)
{
    gfx_rect((int)x - 2, (int)y - 2, 5, 5, C_ST_CYAN, strip, y0, y1);
}

/* Stroke paths of the letters in a unit box (x, y in -1..1), drawn as thick round-capped lines */
static const float GLYPH_S[][2] = {{0.85f, -0.68f}, {0.52f, -0.95f}, {0.0f, -1.0f},   {-0.55f, -0.92f}, {-0.86f, -0.62f},
                                   {-0.80f, -0.26f}, {-0.40f, -0.06f}, {0.40f, 0.08f},  {0.82f, 0.30f},   {0.88f, 0.62f},
                                   {0.55f, 0.93f},   {0.0f, 1.0f},     {-0.55f, 0.95f}, {-0.88f, 0.68f}};

static void st_letter(int which, float cx, float cy, float hw, float hh, float r, uint16_t c, uint16_t* strip, int y0,
                      int y1)
{
    if (which == 0) {
        const int n = sizeof GLYPH_S / sizeof GLYPH_S[0];
        for (int i = 0; i + 1 < n; i++) {
            gfx_capsule(cx + GLYPH_S[i][0] * hw, cy + GLYPH_S[i][1] * hh, cx + GLYPH_S[i + 1][0] * hw,
                        cy + GLYPH_S[i + 1][1] * hh, r, c, 1, strip, y0, y1);
        }
    } else {
        gfx_capsule(cx - hw, cy - hh, cx + hw, cy - hh, r, c, 1, strip, y0, y1);
        gfx_capsule(cx, cy - hh, cx, cy + hh, r, c, 1, strip, y0, y1);
    }
}

static void draw_st_dancers(float cx, float ground, int beat_no, float phase, uint16_t* strip, int y0, int y1)
{
    const float HW = 10, HH = 16, R = 4.2f, LEG = 11, ARM = 11;
    const float hop  = (phase < 0.42f) ? sinf(PI * phase / 0.42f) : 0;
    const float sway = 2 * sinf(s_t * 2 * PI / (2 * BEAT_MS));
    const bool  even = (beat_no & 1) == 0;
    float       lx[2], base[2], mid[2];
    for (int i = 0; i < 2; i++) {
        lx[i]   = cx + sway + (i ? 16 : -16);
        base[i] = ground - LEG - (((i == 0) == even) ? 7 * hop : 0);  // bottom of the letter; the hopping one goes up
        mid[i]  = base[i] - HH - R;
    }
    /* legs: the hopping letter tucks its feet, the other one kicks its outer leg sideways */
    for (int i = 0; i < 2; i++) {
        const bool  hopping = (i == 0) == even;
        const float kick    = hopping ? 0 : sinf(PI * clampf((phase - 0.1f) / 0.6f, 0, 1));
        for (int k = -1; k <= 1; k += 2) {
            const float hx = lx[i] + k * 5, hy = base[i];
            float       fx = lx[i] + k * (7 + 2 * hop), fy = hopping ? hy + LEG - 2 : ground - 1;
            if (!hopping && k == (i ? 1 : -1)) {
                fx += k * 5 * kick;
                fy -= 5 * kick;
            }
            gfx_capsule(hx, hy, fx, fy, 1.9f, C_ST_CYAN, 1, strip, y0, y1);
            gfx_capsule(fx, fy, fx + k * 3, fy, 1.9f, C_ST_CYAN, 1, strip, y0, y1);
        }
    }
    /* arms: inner ones meet in the clasped hands, swinging with the beat; outer ones wave in turn */
    const float jx = (lx[0] + lx[1]) / 2, jy = (mid[0] + mid[1]) / 2 + 6 - 9 * sinf(PI * phase);
    gfx_capsule(lx[0] + HW, mid[0], jx, jy, 1.9f, C_ST_CYAN, 1, strip, y0, y1);
    gfx_capsule(lx[1] - 2, mid[1] - 4, jx, jy, 1.9f, C_ST_CYAN, 1, strip, y0, y1);
    for (int i = 0; i < 2; i++) {
        const float k   = i ? 1.0f : -1.0f;
        const bool  up  = (i == 0) == even;
        const float ang = up ? (2.4f - 0.5f * sinf(PI * phase)) : 0.8f;  // from straight down, mirrored by k
        const float sx = i ? lx[i] + 2 : lx[i] - HW, sy = i ? mid[i] - 4 : mid[i];
        const float hx = sx + k * sinf(ang) * ARM, hy = sy + cosf(ang) * ARM;
        gfx_capsule(sx, sy, hx, hy, 1.9f, C_ST_CYAN, 1, strip, y0, y1);
        st_hand(hx, hy, strip, y0, y1);
    }
    /* the letters: dark outline, then white */
    for (int i = 0; i < 2; i++) {
        st_letter(i, lx[i], mid[i], HW, HH, R + 1.6f, C_ST_INK, strip, y0, y1);
    }
    for (int i = 0; i < 2; i++) {
        st_letter(i, lx[i], mid[i], HW, HH, R, UI_RGB(255, 255, 255), strip, y0, y1);
    }
    st_hand(jx - 2, jy, strip, y0, y1);  // the two hands, clasped
    st_hand(jx + 2, jy, strip, y0, y1);
}

/* The Claude Code critter, 16 x 10 cells like the reference picture: body cols 2..13 rows 0..7, arms cols 0..1 and
 * 14..15 in rows 4..5 (one goes up a row on alternate beats), eyes = holes at cols 4 and 11, rows 2..3, four legs
 * (cols 3, 5, 10, 12) in rows 8..9. Color #CE6246. It hops on the beat, lifts its legs in pairs and blinks:
 * every 1.6 s, with a double blink every third time. `bottom` = y of its feet. */
static void draw_critter(float cx, float bottom, int beat_no, float phase, uint16_t* strip, int y0, int y1)
{
    const int      u    = 4;  // px per cell
    const uint16_t body = UI_RGB(206, 98, 70);
    const int      hop  = (phase < 0.45f) ? (int)(5 * sinf(PI * phase / 0.45f)) : 0;
    const int      x0   = (int)cx - 8 * u, top = (int)bottom - 10 * u - hop;
    const bool     even = (beat_no & 1) == 0;

    /* eyes closed? 150 ms blink every 1600 ms; every third one is a double blink */
    const int  cyc   = (int)(s_t / 1600);
    const int  tb    = (int)fmodf(s_t, 1600);
    const bool blink = tb < 150 || (cyc % 3 == 2 && tb >= 260 && tb < 400);

    gfx_rect(x0 + 2 * u, top, 12 * u, 2 * u, body, strip, y0, y1);  // rows 0..1
    if (blink) {
        gfx_rect(x0 + 2 * u, top + 2 * u, 12 * u, 2 * u, body, strip, y0, y1);  // lids closed
        gfx_rect(x0 + 4 * u, top + 3 * u, u, 1, UI_RGB(120, 52, 36), strip, y0, y1);   // lash line
        gfx_rect(x0 + 11 * u, top + 3 * u, u, 1, UI_RGB(120, 52, 36), strip, y0, y1);
    } else {  // rows 2..3 with the two eye holes left open
        gfx_rect(x0 + 2 * u, top + 2 * u, 2 * u, 2 * u, body, strip, y0, y1);
        gfx_rect(x0 + 5 * u, top + 2 * u, 6 * u, 2 * u, body, strip, y0, y1);
        gfx_rect(x0 + 12 * u, top + 2 * u, 2 * u, 2 * u, body, strip, y0, y1);
        gfx_rect(x0 + 4 * u, top + 2 * u, u, 2 * u, gfx_rgb(11, 22, 56), strip, y0, y1);  // eye "holes" (night sky)
        gfx_rect(x0 + 11 * u, top + 2 * u, u, 2 * u, gfx_rgb(11, 22, 56), strip, y0, y1);
    }
    gfx_rect(x0 + 2 * u, top + 4 * u, 12 * u, 4 * u, body, strip, y0, y1);  // rows 4..7
    gfx_rect(x0, top + (even ? 3 : 4) * u, 2 * u, 2 * u, body, strip, y0, y1);       // left arm
    gfx_rect(x0 + 14 * u, top + (even ? 4 : 3) * u, 2 * u, 2 * u, body, strip, y0, y1);  // right arm
    static const int LEGS[4] = {3, 5, 10, 12};
    for (int i = 0; i < 4; i++) {
        const bool lifted = (hop == 0) && ((i < 2) == even) && phase > 0.5f;
        gfx_rect(x0 + LEGS[i] * u, top + 8 * u, u, (lifted ? 1 : 2) * u, body, strip, y0, y1);
    }
}

/* Chibi Santa: big head with a cloud of beard, short round body, stubby arms and legs. Drawn twice: pass 0 paints
 * every shape 2 px larger in the outline color (the silhouette), pass 1 paints the fills on top. */
#define C_LINE   UI_RGB(74, 30, 26)
#define C_BROWN  UI_RGB(70, 40, 32)
#define C_RED_L  UI_RGB(232, 52, 48)
#define C_CHEEK  UI_RGB(255, 140, 130)

static __thread int s_pass;  // 0 = outline, 1 = fill (per thread: both cores draw halves of a strip)

static uint16_t col(uint16_t c) { return s_pass ? c : C_LINE; }
static float    rad(float r) { return s_pass ? r : r + 2; }

static void circ(float x, float y, float r, uint16_t c, uint16_t* strip, int y0, int y1)
{
    gfx_circle(x, y, rad(r), col(c), 1, strip, y0, y1);
}

static void caps(float ax, float ay, float bx, float by, float r, uint16_t c, uint16_t* strip, int y0, int y1)
{
    gfx_capsule(ax, ay, bx, by, rad(r), col(c), 1, strip, y0, y1);
}

static void limb(pt_t a, pt_t b, float r, uint16_t c, uint16_t* strip, int y0, int y1)
{
    caps(a.x, a.y, b.x, b.y, r, c, strip, y0, y1);
}

static void santa_shapes(const body_t* b, uint16_t* strip, int y0, int y1)
{
    const pt_t up = b->up, sd = b->side;

    /* stubby legs and boots (toes outward) */
    limb(b->hp_l, b->kn_l, LIMB_R + 1, C_RED_D, strip, y0, y1);
    limb(b->kn_l, b->ft_l, LIMB_R, C_RED_D, strip, y0, y1);
    limb(b->hp_r, b->kn_r, LIMB_R + 1, C_RED_D, strip, y0, y1);
    limb(b->kn_r, b->ft_r, LIMB_R, C_RED_D, strip, y0, y1);
    caps(b->ft_l.x + 2, b->ft_l.y, b->ft_l.x - 9, b->ft_l.y + 1, 7, C_BROWN, strip, y0, y1);
    caps(b->ft_r.x - 2, b->ft_r.y, b->ft_r.x + 9, b->ft_r.y + 1, 7, C_BROWN, strip, y0, y1);

    /* round coat, fur hem, fur strip down the front, wide belt */
    const pt_t belly = mix(b->hip, b->neck, 0.28f);
    limb(b->hip, b->neck, 26, C_RED, strip, y0, y1);
    circ(belly.x, belly.y, 30, C_RED, strip, y0, y1);
    const pt_t hem = {b->hip.x - up.x * 6, b->hip.y - up.y * 6};
    caps(hem.x - 27 * sd.x, hem.y - 27 * sd.y, hem.x + 27 * sd.x, hem.y + 27 * sd.y, 6.5f, C_FUR, strip, y0, y1);

    if (s_pass) {  /* fur strip down the front, wide belt with a gold buckle (no outline) */
        const pt_t top = mix(b->hip, b->neck, 0.80f);
        gfx_capsule(hem.x, hem.y, top.x, top.y, 4.5f, C_FUR, 1, strip, y0, y1);
        const pt_t belt = mix(b->hip, b->neck, 0.30f);
        gfx_capsule(belt.x - 29 * sd.x, belt.y - 29 * sd.y, belt.x + 29 * sd.x, belt.y + 29 * sd.y, 6, C_BROWN, 1,
                    strip, y0, y1);
        gfx_rect((int)belt.x - 8, (int)belt.y - 7, 16, 14, C_GOLD, strip, y0, y1);
        gfx_rect((int)belt.x - 4, (int)belt.y - 3, 8, 6, C_BROWN, strip, y0, y1);
    }

    /* guitar on the belly, under the arms */
    {
        const guitar_t g = s_gtr;
#define GP(k) g.c.x + g.d.x * (k), g.c.y + g.d.y * (k)
        caps(GP(22), GP(66), 3.0f, UI_RGB(96, 56, 30), strip, y0, y1);          // neck
        caps(GP(66), GP(76), 4.8f, UI_RGB(70, 40, 24), strip, y0, y1);          // headstock
        circ(GP(-9), 19, UI_RGB(222, 146, 62), strip, y0, y1);                  // lower bout
        circ(GP(10), 14, UI_RGB(222, 146, 62), strip, y0, y1);                  // upper bout
        if (s_pass) {
            gfx_circle(GP(3), 6, UI_RGB(48, 26, 16), 1, strip, y0, y1);         // sound hole
                        gfx_capsule(g.c.x - g.d.x * 19 - g.n.x * 5, g.c.y - g.d.y * 19 - g.n.y * 5, g.c.x - g.d.x * 19 + g.n.x * 5,
                        g.c.y - g.d.y * 19 + g.n.y * 5, 1.6f, UI_RGB(70, 40, 24), 1, strip, y0, y1);  // bridge
            for (int k = -1; k <= 1; k++) {  // strings
                gfx_capsule(g.c.x - g.d.x * 19 + g.n.x * 1.6f * k, g.c.y - g.d.y * 19 + g.n.y * 1.6f * k,
                            g.c.x + g.d.x * 68 + g.n.x * 0.8f * k, g.c.y + g.d.y * 68 + g.n.y * 0.8f * k, 0.45f,
                            UI_RGB(240, 230, 200), 0.85f, strip, y0, y1);
            }
            for (int k = 0; k < 3; k++) {  // tuning pegs
                gfx_circle(g.c.x + g.d.x * (68 + 3 * k) + g.n.x * 5.5f, g.c.y + g.d.y * (68 + 3 * k) + g.n.y * 5.5f, 1.4f,
                           UI_RGB(230, 210, 150), 1, strip, y0, y1);
            }
        }
#undef GP
    }

    /* arms: red sleeves, white cuffs, brown mittens */
    limb(b->sh_l, b->el_l, LIMB_R, C_RED, strip, y0, y1);
    limb(b->el_l, b->hd_l, LIMB_R, C_RED, strip, y0, y1);
    limb(b->sh_r, b->el_r, LIMB_R, C_RED, strip, y0, y1);
    limb(b->el_r, b->hd_r, LIMB_R, C_RED, strip, y0, y1);
    const pt_t cf_l = mix(b->el_l, b->hd_l, 0.70f), cf_r = mix(b->el_r, b->hd_r, 0.70f);
    circ(cf_l.x, cf_l.y, 8.5f, C_FUR, strip, y0, y1);
    circ(cf_r.x, cf_r.y, 8.5f, C_FUR, strip, y0, y1);
    circ(b->hd_l.x, b->hd_l.y, 7.5f, C_BROWN, strip, y0, y1);
    circ(b->hd_r.x, b->hd_r.y, 7.5f, C_BROWN, strip, y0, y1);

    /* head */
    const float hx = b->head.x, hy = b->head.y;
    /* hat: red cone of shrinking circles bending to the right, under the brim */
    static const float HAT[][3] = {{0, -27, 23}, {7, -40, 18}, {15, -49, 13.5f}, {25, -53, 10}, {34, -52, 7.5f}};
    for (int i = 0; i < 5; i++) {
        const float k = i / 4.0f;
        circ(hx + HAT[i][0] + s_hat * k * k, hy + HAT[i][1] + 2 * s_hat * k * k * 0.3f, HAT[i][2], C_RED_L, strip, y0,
             y1);
    }
    circ(hx, hy, HEAD_R, C_SKIN, strip, y0, y1);
    /* beard: a cloud of white circles under the face */
    circ(hx, hy + 25, 19, C_FUR, strip, y0, y1);
    circ(hx - 19, hy + 15, 12, C_FUR, strip, y0, y1);
    circ(hx + 19, hy + 15, 12, C_FUR, strip, y0, y1);
    circ(hx - 12, hy + 35, 10, C_FUR, strip, y0, y1);
    circ(hx + 12, hy + 35, 10, C_FUR, strip, y0, y1);
    circ(hx, hy + 41, 10, C_FUR, strip, y0, y1);
    /* fluffy brim and the pompom on the hat's tip */
    caps(hx - 26, hy - 18, hx + 26, hy - 18, 8.5f, C_FUR, strip, y0, y1);
    circ(hx + 41 + s_hat, hy - 47 + 0.6f * s_hat, 9.5f, C_FUR, strip, y0, y1);
}

static void santa_face(const body_t* b, uint16_t* strip, int y0, int y1)
{
    const float hx = b->head.x, hy = b->head.y;
    /* cheeks, eyes with a highlight, white eyebrows */
    gfx_circle(hx - 15, hy + 5, 6.5f, C_CHEEK, 0.75f, strip, y0, y1);
    gfx_circle(hx + 15, hy + 5, 6.5f, C_CHEEK, 0.75f, strip, y0, y1);
    for (int s = -1; s <= 1; s += 2) {
        gfx_capsule(hx + s * 9, hy - 3, hx + s * 9, hy + 1, 3.6f, UI_RGB(50, 26, 22), 1, strip, y0, y1);
        gfx_circle(hx + s * 9 + 1.3f, hy - 3.5f, 1.5f, UI_RGB(255, 255, 255), 1, strip, y0, y1);
        gfx_capsule(hx + s * 5, hy - 8, hx + s * 14, hy - 6.5f, 2.2f, C_FUR, 1, strip, y0, y1);
    }
    /* open smiling mouth under the moustache, nose on top */
    gfx_circle(hx, hy + 20, 5.5f, UI_RGB(150, 30, 40), 1, strip, y0, y1);
    gfx_circle(hx, hy + 22.5f, 2.8f, UI_RGB(255, 120, 120), 1, strip, y0, y1);
    for (int s = -1; s <= 1; s += 2) {
        gfx_capsule(hx + s * 2, hy + 12, hx + s * 14, hy + 14, 5.4f, UI_RGB(255, 255, 255), 1, strip, y0, y1);
        gfx_circle(hx + s * 16, hy + 12.5f, 4.2f, UI_RGB(255, 255, 255), 1, strip, y0, y1);
    }
    gfx_circle(hx, hy + 8, 5, UI_RGB(240, 96, 90), 1, strip, y0, y1);
    gfx_circle(hx - 1.6f, hy + 6.4f, 1.5f, UI_RGB(255, 190, 180), 1, strip, y0, y1);
}

static void draw_santa(const body_t* b, uint16_t* strip, int y0, int y1)
{
    for (s_pass = 0; s_pass < 2; s_pass++) {
        santa_shapes(b, strip, y0, y1);
    }
    santa_face(b, strip, y0, y1);
}

void dance_render(uint16_t* strip, int y0, int y1)
{
    const float   beat  = beat_phase(s_t);
    const int     bn    = beat_no(s_t);
    const float   flash = 1 - ease(beat * 2.2f);  // 1 on the beat, gone after half a beat
    const body_t* b     = &s_body;

    /* night sky: deep blue gradient */
    gfx_vgrad(0, FLOOR_Y, 0x080E28, 0x182C5A, strip, y0, y1);  // dithered: no bands
    /* stars and the moon */
    for (int i = 0; i < 14; i++) {
        const float x = 6 + hash1(i) * (W - 12), y = 78 + TY + hash1(i + 100) * (FLOOR_Y - 176);
        const float tw = 0.45f + 0.55f * (0.5f + 0.5f * sinf(s_t * 0.003f + i * 1.7f));
        gfx_circle(x, y, 1.1f + hash1(i + 200) * 0.8f, UI_RGB(255, 250, 220), tw, strip, y0, y1);
    }
    gfx_circle(210 + RX, 96 + TY, 13, UI_RGB(255, 244, 200), 1, strip, y0, y1);
    gfx_circle(204 + RX, 92 + TY, 12, gfx_rgb(11, 22, 56), 1, strip, y0, y1);  // crescent

    /* snowy ground with a soft edge */
    gfx_rect(0, FLOOR_Y, W, H - FLOOR_Y, C_SNOW, strip, y0, y1);
    for (int i = 0; i < (W + 37) / 48; i++) {
        gfx_circle(i * 48 + 10, FLOOR_Y + 3, 18, C_SNOW, 1, strip, y0, y1);
    }

    draw_tree(218 + RX, FLOOR_Y + 4, bn, flash, strip, y0, y1);
    draw_critter(200 + RX + 6 * sinf(s_t * 2 * PI / 6000), FLOOR_Y + 2, bn, beat, strip, y0, y1);
    /* snow mound on the left, the S and T dancers on it, gifts at its foot */
    gfx_circle(40, FLOOR_Y + 34, 58, UI_RGB(206, 220, 246), 1, strip, y0, y1);
    draw_st_dancers(40, FLOOR_Y - 22, bn, beat, strip, y0, y1);
    draw_gift(3, FLOOR_Y - 12, 18, 14, UI_RGB(60, 120, 230), C_GOLD, strip, y0, y1);
    draw_gift(58, FLOOR_Y - 9, 15, 11, UI_RGB(230, 60, 80), C_FUR, strip, y0, y1);

    /* shadow on the snow (smaller while jumping) */
    {
        const float lift = clampf((FLOOR_Y - 7 - fmaxf(b->ft_l.y, b->ft_r.y)) / 20, 0, 1);
        const float r    = 44 - 14 * lift;
        for (int py = gfx_max(FLOOR_Y - 2, y0); py < gfx_min(FLOOR_Y + 8, y1); py++) {
            uint16_t*   row = strip + (py - y0) * W;
            const float dy  = (py - (FLOOR_Y + 3)) / 5.0f;
            const float hw  = r * sqrtf(fmaxf(0, 1 - dy * dy));
            for (int px = gfx_max((int)(b->hip.x - hw), 0); px < gfx_min((int)(b->hip.x + hw), W); px++) {
                row[px] = gfx_blend(row[px], UI_RGB(120, 140, 180), 7);
            }
        }
    }

    draw_santa(b, strip, y0, y1);

    /* falling snow, in front of everything */
    for (int i = 0; i < 26; i++) {
        const float speed = 18 + 26 * hash1(i + 300);  // px/s
        const float y     = fmodf(hash1(i + 400) * (H + 20) + s_t * speed / 1000, H + 20) - 10;
        const float x     = fmodf(hash1(i + 500) * (W + 20) + 8 * sinf(s_t * 0.0012f + i), W + 20) - 10;
        gfx_circle(x, y, 1.2f + 1.4f * hash1(i + 600), C_FUR, 0.9f, strip, y0, y1);
    }

    /* greeting */
    const uint16_t gold = gfx_blend(C_GOLD, UI_RGB(255, 255, 230), (int)(8 * flash));
    /* English, Portuguese, Italian, Dutch, Spanish: 3 s each */
    static const char* const GREET[] = {"Merry Christmas", "Feliz Natal", "Buon Natale", "Vrolijk Kerstfeest",
                                        "Feliz Navidad"};
    const char* greet = GREET[(int)(s_t / 3000) % 5];
    ui_text_center(&ui_font_m, greet, W / 2 + 1, 23, C_BLACK, strip, y0, y1);
    ui_text_center(&ui_font_m, greet, W / 2, 22, gold, strip, y0, y1);
}
