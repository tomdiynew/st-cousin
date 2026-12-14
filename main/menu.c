/* See menu.h. Cards are drawn per strip with x clipping; positions animate in menu_tick (eased, ~200 ms). */
#include "menu.h"

#include <math.h>
#include <stdio.h>

#include "gfx.h"
#include "modes.h"
#include "screen.h"
#include "ui.h"

#define CARD_W   132
#define CARD_H   136
#define CARD_CY  110
#define SPACING  150
#define SIDE_K   0.78f  // size of a neighbour card

static int     s_target;  // unwrapped index (keeps sliding in one direction across the wrap)
static float   s_pos;
static int64_t s_last;

static int wrap(int i) { return ((i % MENU_COUNT) + MENU_COUNT) % MENU_COUNT; }

void menu_open(int sel)
{
    s_target = sel;
    s_pos    = (float)sel;
    s_last   = 0;
}

void menu_step(int dir) { s_target += dir; }
int  menu_sel(void) { return wrap(s_target); }

void menu_tick(int64_t now)
{
    float dt = s_last ? (float)(now - s_last) : 0;
    s_last   = now;
    if (dt > 100) {
        dt = 100;
    }
    s_pos += (s_target - s_pos) * (1.f - expf(-dt / 60.f));
    if (fabsf(s_target - s_pos) < 0.01f) {
        s_pos = (float)s_target;
    }
    if (s_pos > 1000 || s_pos < -1000) {  // keep the numbers small
        const int k = (int)(s_pos / MENU_COUNT) * MENU_COUNT;
        s_pos -= k;
        s_target -= k;
    }
}

/* Rounded rectangle clipped to the screen (ui_rrect does not clip x) */
static void rrect(int x, int y, int w, int h, int r, uint16_t c, uint16_t* s, int y0, int y1)
{
    const int ya = gfx_max(y, y0), yb = gfx_min(y + h, y1);
    for (int py = ya; py < yb; py++) {
        const int ly = py - y;
        int       in = 0;
        if (ly < r || ly >= h - r) {
            const float dy = ly < r ? r - ly - 0.5f : ly - (h - r) + 0.5f;
            in             = r - (int)sqrtf(fmaxf(0, r * r - dy * dy));
        }
        uint16_t* row = s + (py - y0) * SCR_W;
        for (int px = gfx_max(x + in, 0); px < gfx_min(x + w - in, SCR_W); px++) {
            row[px] = c;
        }
    }
}

/* Mode icons, white on the accent disc; k = scale, a = alpha */
static void icon(int m, float x, float y, float k, uint16_t fg, uint16_t acc, float a, uint16_t* s, int y0, int y1)
{
    switch (m) {
    case MODE_XMAS: {  // Santa's face: skin, white beard, red hat with brim and pompom
        const uint16_t skin = UI_RGB(255, 206, 172), hat = UI_RGB(150, 18, 30), dark = UI_RGB(60, 30, 26);
        gfx_circle(x, y + 2 * k, 12 * k, skin, a, s, y0, y1);
        gfx_circle(x, y + 16 * k, 10 * k, fg, a, s, y0, y1);  // beard
        gfx_circle(x - 10 * k, y + 10 * k, 7.5f * k, fg, a, s, y0, y1);
        gfx_circle(x + 10 * k, y + 10 * k, 7.5f * k, fg, a, s, y0, y1);
        gfx_circle(x - 6 * k, y + 21 * k, 6 * k, fg, a, s, y0, y1);
        gfx_circle(x + 6 * k, y + 21 * k, 6 * k, fg, a, s, y0, y1);
        gfx_capsule(x - 8 * k, y + 8 * k, x - 1.5f * k, y + 6.5f * k, 2.8f * k, fg, a, s, y0, y1);  // moustache
        gfx_capsule(x + 8 * k, y + 8 * k, x + 1.5f * k, y + 6.5f * k, 2.8f * k, fg, a, s, y0, y1);
        gfx_circle(x, y + 4 * k, 2.6f * k, UI_RGB(236, 110, 100), a, s, y0, y1);  // nose
        gfx_circle(x - 5 * k, y - 1 * k, 1.7f * k, dark, a, s, y0, y1);              // eyes
        gfx_circle(x + 5 * k, y - 1 * k, 1.7f * k, dark, a, s, y0, y1);
        gfx_tri(x - 16 * k, y - 8 * k, x + 16 * k, y - 8 * k, x + 15 * k, y - 30 * k, hat, a, s, y0, y1);  // hat
        gfx_capsule(x - 16 * k, y - 8 * k, x + 16 * k, y - 8 * k, 4.6f * k, fg, a, s, y0, y1);              // brim
        gfx_circle(x + 16 * k, y - 30 * k, 4.4f * k, fg, a, s, y0, y1);                                     // pompom
        break;
    }
    case MODE_CLAUDE:  // spark
        for (int i = 0; i < 8; i++) {
            const float t = i * (float)M_PI / 4 + 0.2f, r = (i & 1 ? 17 : 21) * k;
            gfx_capsule(x, y, x + r * cosf(t), y + r * sinf(t), 3.6f * k, fg, a, s, y0, y1);
        }
        gfx_circle(x, y, 7 * k, fg, a, s, y0, y1);
        break;
    case MODE_CAL: {  // page with rings and a grid
        const int w = (int)(40 * k), h = (int)(36 * k);
        rrect((int)(x - w / 2), (int)(y - h / 2 + 2 * k), w, h, (int)(5 * k), fg, s, y0, y1);
        rrect((int)(x - w / 2), (int)(y - h / 2 + 2 * k), w, (int)(10 * k), (int)(4 * k), gfx_blend(fg, acc, 7), s, y0,
              y1);
        gfx_capsule(x - 10 * k, y - 20 * k, x - 10 * k, y - 13 * k, 2.4f * k, fg, a, s, y0, y1);
        gfx_capsule(x + 10 * k, y - 20 * k, x + 10 * k, y - 13 * k, 2.4f * k, fg, a, s, y0, y1);
        for (int r = 0; r < 3; r++) {
            for (int c = 0; c < 4; c++) {
                gfx_circle(x - 13.5f * k + c * 9 * k, y + 1 * k + r * 7 * k, 2.2f * k, r == 1 && c == 2 ? acc :
                           gfx_blend(fg, acc, 9), a, s, y0, y1);
            }
        }
        break;
    }
    case MENU_LIGHTS:  // light bulb with rays
        gfx_circle(x, y - 4 * k, 13 * k, fg, a, s, y0, y1);
        gfx_tri(x - 9 * k, y + 3 * k, x + 9 * k, y + 3 * k, x, y + 14 * k, fg, a, s, y0, y1);
        rrect((int)(x - 7 * k), (int)(y + 10 * k), (int)(14 * k), (int)(8 * k), (int)(2 * k), fg, s, y0, y1);
        gfx_capsule(x - 5 * k, y + 14 * k, x + 5 * k, y + 14 * k, 1.2f * k, acc, a, s, y0, y1);
        for (int i = 0; i < 5; i++) {
            const float t = (float)M_PI * (1.0f + i / 4.f);
            gfx_capsule(x + 18 * k * cosf(t), y - 4 * k + 18 * k * sinf(t), x + 23 * k * cosf(t), y - 4 * k + 23 * k * sinf(t),
                        1.8f * k, fg, a, s, y0, y1);
        }
        break;
    case MENU_ALARMS:  // alarm clock: round face, two bells on top, hands
        gfx_circle(x - 13 * k, y - 15 * k, 7 * k, fg, a, s, y0, y1);
        gfx_circle(x + 13 * k, y - 15 * k, 7 * k, fg, a, s, y0, y1);
        gfx_capsule(x - 12 * k, y + 14 * k, x - 16 * k, y + 20 * k, 2.4f * k, fg, a, s, y0, y1);
        gfx_capsule(x + 12 * k, y + 14 * k, x + 16 * k, y + 20 * k, 2.4f * k, fg, a, s, y0, y1);
        gfx_circle(x, y + 1 * k, 18 * k, fg, a, s, y0, y1);
        gfx_circle(x, y + 1 * k, 14 * k, acc, a, s, y0, y1);
        gfx_capsule(x, y + 1 * k, x, y - 9 * k, 2 * k, fg, a, s, y0, y1);
        gfx_capsule(x, y + 1 * k, x + 7 * k, y + 5 * k, 2 * k, fg, a, s, y0, y1);
        break;
    case MENU_SETTINGS:  // gear
        for (int i = 0; i < 8; i++) {
            const float t = i * (float)M_PI / 4;
            gfx_capsule(x + 13 * k * cosf(t), y + 13 * k * sinf(t), x + 20 * k * cosf(t), y + 20 * k * sinf(t), 4.2f * k, fg, a, s, y0, y1);
        }
        gfx_circle(x, y, 15 * k, fg, a, s, y0, y1);
        gfx_circle(x, y, 6.5f * k, acc, a, s, y0, y1);
        break;
    case MODE_GAMES: {  // game pad
        rrect((int)(x - 24 * k), (int)(y - 12 * k), (int)(48 * k), (int)(26 * k), (int)(12 * k), fg, s, y0, y1);
        gfx_capsule(x - 15 * k, y + 1 * k, x - 7 * k, y + 1 * k, 2.2f * k, acc, a, s, y0, y1);
        gfx_capsule(x - 11 * k, y - 3 * k, x - 11 * k, y + 5 * k, 2.2f * k, acc, a, s, y0, y1);
        gfx_circle(x + 10 * k, y + 4 * k, 3 * k, acc, a, s, y0, y1);
        gfx_circle(x + 16 * k, y - 2 * k, 3 * k, acc, a, s, y0, y1);
        break;
    }
    case MODE_EYE:  // desk lamp: base, two-part arm, shade with a glow under it
        gfx_capsule(x - 16 * k, y + 21 * k, x + 2 * k, y + 21 * k, 3 * k, fg, a, s, y0, y1);
        gfx_capsule(x - 7 * k, y + 21 * k, x - 13 * k, y + 2 * k, 2.4f * k, fg, a, s, y0, y1);
        gfx_capsule(x - 13 * k, y + 2 * k, x + 1 * k, y - 14 * k, 2.4f * k, fg, a, s, y0, y1);
        gfx_tri(x - 3 * k, y - 18 * k, x + 21 * k, y - 4 * k, x + 9 * k, y - 23 * k, fg, a, s, y0, y1);
        gfx_circle(x + 13 * k, y + 2 * k, 5 * k, gfx_blend(fg, acc, 6), a, s, y0, y1);
        break;
    case MODE_TRELLO:  // kanban board: frame with three columns of cards
        rrect((int)(x - 22 * k), (int)(y - 20 * k), (int)(44 * k), (int)(40 * k), (int)(6 * k), fg, s, y0, y1);
        rrect((int)(x - 17 * k), (int)(y - 15 * k), (int)(10 * k), (int)(26 * k), (int)(2 * k), acc, s, y0, y1);
        rrect((int)(x - 5 * k), (int)(y - 15 * k), (int)(10 * k), (int)(16 * k), (int)(2 * k), acc, s, y0, y1);
        rrect((int)(x + 7 * k), (int)(y - 15 * k), (int)(10 * k), (int)(21 * k), (int)(2 * k), acc, s, y0, y1);
        break;
    case MODE_SITES:  // a screen with a pulse line
        rrect((int)(x - 22 * k), (int)(y - 17 * k), (int)(44 * k), (int)(32 * k), (int)(5 * k), fg, s, y0, y1);
        rrect((int)(x - 18 * k), (int)(y - 13 * k), (int)(36 * k), (int)(24 * k), (int)(3 * k), acc, s, y0, y1);
        gfx_capsule(x - 15 * k, y, x - 7 * k, y, 1.8f * k, fg, a, s, y0, y1);
        gfx_capsule(x - 7 * k, y, x - 3 * k, y - 8 * k, 1.8f * k, fg, a, s, y0, y1);
        gfx_capsule(x - 3 * k, y - 8 * k, x + 2 * k, y + 7 * k, 1.8f * k, fg, a, s, y0, y1);
        gfx_capsule(x + 2 * k, y + 7 * k, x + 6 * k, y, 1.8f * k, fg, a, s, y0, y1);
        gfx_capsule(x + 6 * k, y, x + 15 * k, y, 1.8f * k, fg, a, s, y0, y1);
        gfx_capsule(x - 8 * k, y + 21 * k, x + 8 * k, y + 21 * k, 2.4f * k, fg, a, s, y0, y1);
        break;
    default:  // to-do: three ticked / open rows
        for (int r = 0; r < 3; r++) {
            const float ry = y - 14 * k + r * 14 * k;
            if (r == 0) {
                gfx_capsule(x - 19 * k, ry, x - 15 * k, ry + 4 * k, 2 * k, fg, a, s, y0, y1);
                gfx_capsule(x - 15 * k, ry + 4 * k, x - 8 * k, ry - 4 * k, 2 * k, fg, a, s, y0, y1);
            } else {
                gfx_circle(x - 14 * k, ry, 5 * k, fg, a, s, y0, y1);
                gfx_circle(x - 14 * k, ry, 3 * k, acc, a, s, y0, y1);
            }
            gfx_capsule(x - 3 * k, ry, x + 19 * k, ry, 2.4f * k, fg, a * (r == 0 ? 0.55f : 1), s, y0, y1);
        }
        break;
    }
}

void menu_render(int running, bool four, uint16_t* s, int y0, int y1)
{
    rrect(0, 0, SCR_W, SCR_H, 0, UI_RGB(10, 11, 15), s, y0, y1);
    const uint16_t white = UI_RGB(255, 255, 255), card = UI_RGB(30, 33, 44);
    ui_text_center(&ui_font_s, "Menu", SCR_W / 2, 18, UI_RGB(170, 174, 184), s, y0, y1);
    const int first = (int)floorf(s_pos) - 2;
    // far cards first, the middle one last (on top)
    int order[5], n = 0;
    for (int i = 0; i < 5; i++) {
        order[n++] = first + i;
    }
    for (int a = 0; a < n; a++) {
        for (int b = a + 1; b < n; b++) {
            if (fabsf(order[b] - s_pos) > fabsf(order[a] - s_pos)) {
                const int t = order[a];
                order[a]    = order[b];
                order[b]    = t;
            }
        }
    }
    for (int i = 0; i < n; i++) {
        const float off = order[i] - s_pos, d = fminf(fabsf(off), 1.5f);
        const float k   = 1.f - (1.f - SIDE_K) * fminf(d, 1.f);
        const float cx  = SCR_W / 2 + off * SPACING * (0.85f + 0.15f * k);
        const int   w = (int)(CARD_W * k), h = (int)(CARD_H * k);
        if (cx + w / 2 < 0 || cx - w / 2 >= SCR_W) {
            continue;
        }
        const int               m   = wrap(order[i]);
        static const mode_def_t set = {.title = "Settings", .accent = UI_RGB(255, 170, 60)};
        static const mode_def_t lit_ = {.title = "Lights", .accent = UI_RGB(225, 170, 30)};
        static const mode_def_t alm  = {.title = "Alarms", .accent = UI_RGB(240, 120, 40)};
        const mode_def_t*       md   = m == MENU_SETTINGS ? &set : m == MENU_LIGHTS ? &lit_ : m == MENU_ALARMS ? &alm : &g_modes[m];
        const int               lit = (int)(16 - 9 * fminf(d, 1.f));  // 16 = full colour, 7 = dim
        const uint16_t          bg  = gfx_blend(UI_RGB(10, 11, 15), card, lit);
        const uint16_t          acc = gfx_blend(UI_RGB(10, 11, 15), md->accent, lit);
        const int               top = CARD_CY - h / 2;
        rrect((int)cx - w / 2, top, w, h, (int)(14 * k), bg, s, y0, y1);
        if (d < 0.5f) {
            rrect((int)cx - w / 2 + 18, top, w - 36, 4, 2, md->accent, s, y0, y1);
        }
        gfx_circle(cx, top + 52 * k, 36 * k, acc, 1, s, y0, y1);
        icon(m, cx, top + 52 * k, k, gfx_blend(UI_RGB(10, 11, 15), white, lit), acc, 1, s, y0, y1);
        if (d < 0.5f) {
            ui_text_center(&ui_font_m, md->title, (int)cx, top + (int)(110 * k), gfx_blend(UI_RGB(10, 11, 15), white, lit), s, y0, y1);
        }
        if (m == running && d < 0.5f) {
            ui_text_center(&ui_font_s, "now", (int)cx, top + (int)(128 * k), UI_RGB(120, 200, 150), s, y0, y1);
        }
    }
    // page dots
    const int sel = menu_sel();
    for (int i = 0; i < MENU_COUNT; i++) {
        const float dx = SCR_W / 2 + (i - (MENU_COUNT - 1) / 2.f) * 14;
        const uint16_t ac = i == MENU_SETTINGS ? UI_RGB(255, 170, 60) : i == MENU_LIGHTS ? UI_RGB(225, 170, 30)
                          : i == MENU_ALARMS ? UI_RGB(240, 120, 40) : g_modes[i].accent;
        gfx_circle(dx, 190, i == sel ? 4 : 2.6f, i == sel ? ac : UI_RGB(90, 94, 106), 1, s, y0, y1);
    }
    ui_text_center(&ui_font_s, four ? "< >  choose          OK  open" : "Short: next   Long: open", SCR_W / 2, 222 - SCR_CUT_B, UI_RGB(150, 154, 162), s, y0, y1);
}
