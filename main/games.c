/* Games mode (see games.h). Each game keeps its own state, moves in tick(dt) once per frame and draws itself
 * strip by strip like every other screen. No sound (the little speaker is not good enough for it). */
#include "games.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "button.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "gfx.h"
#include "nvs.h"
#include "screen.h"
#include "settings.h"
#include "ui.h"

static const char* TAG = "games";

#define W      SCR_W
#define H      SCR_H
#define NGAMES 4
#define TOP    26  // score bar height

#define C_BG    UI_RGB(10, 11, 15)
#define C_BAR   UI_RGB(22, 24, 32)
#define C_WHITE UI_RGB(255, 255, 255)
#define C_GREY  UI_RGB(150, 154, 162)

/* ---------------------------------------------------------------- shared */

static uint32_t s_rng = 0x9E3779B9u;
static uint32_t rnd(void)
{
    s_rng ^= s_rng << 13;
    s_rng ^= s_rng >> 17;
    s_rng ^= s_rng << 5;
    return s_rng;
}
static int     rnd_in(int a, int b) { return a + (int)(rnd() % (uint32_t)(b - a + 1)); }
static int64_t ms(void) { return esp_timer_get_time() / 1000; }

static int      s_cur = -1, s_sel;  // running game (-1 = picker), picked tile
static bool     s_over, s_paused, s_newbest;
static int64_t  s_over_at, s_last;
static uint32_t s_score, s_best[NGAMES];

/* Solid box clipped to the screen and the strip */
static void box(int x, int y, int w, int h, uint16_t c, uint16_t* s, int y0, int y1)
{
    const int xa = gfx_max(x, 0), xb = gfx_min(x + w, W), ya = gfx_max(y, y0), yb = gfx_min(y + h, y1);
    for (int py = ya; py < yb; py++) {
        uint16_t* row = s + (py - y0) * W;
        for (int px = xa; px < xb; px++) {
            row[px] = c;
        }
    }
}

static void text_left(const ui_font_t* f, const char* t, int x, int cy, uint16_t c, uint16_t* s, int y0, int y1)
{
    ui_text_center(f, t, x + ui_text_width(f, t) / 2, cy, c, s, y0, y1);
}
static void text_right(const ui_font_t* f, const char* t, int x, int cy, uint16_t c, uint16_t* s, int y0, int y1)
{
    ui_text_center(f, t, x - ui_text_width(f, t) / 2, cy, c, s, y0, y1);
}

/* Score bar: score left, best right, `mid` (may be NULL) in the middle */
static void topbar(const char* mid, uint16_t* s, int y0, int y1)
{
    if (y0 >= TOP) {
        return;
    }
    box(0, 0, W, TOP, C_BAR, s, y0, y1);
    char t[24];
    snprintf(t, sizeof t, "%lu", (unsigned long)s_score);
    text_left(&ui_font_m, t, 8, 13, C_WHITE, s, y0, y1);
    snprintf(t, sizeof t, "Best %lu", (unsigned long)s_best[s_cur]);
    text_right(&ui_font_s, t, W - 8, 13, C_GREY, s, y0, y1);
    if (mid) {
        ui_text_center(&ui_font_s, mid, W / 2, 13, C_GREY, s, y0, y1);
    }
}

static void game_over(void)
{
    s_over    = true;
    s_over_at = ms();
    if (s_score > s_best[s_cur]) {
        s_best[s_cur] = s_score;
        s_newbest     = true;
        nvs_handle_t h;
        char         key[4] = {'g', 'b', (char)('0' + s_cur), 0};
        if (nvs_open("buddy", NVS_READWRITE, &h) == ESP_OK) {
            nvs_set_u32(h, key, s_score);
            nvs_commit(h);
            nvs_close(h);
        }
    }
    ESP_LOGI(TAG, "game %d over, score %lu", s_cur, (unsigned long)s_score);
}

/* ---------------------------------------------------------------- 1 Snake: < > turn left / right */

#define SN_CELL 16
#define SN_COLS 17
#define SN_ROWS 12
#define SN_OX   4
#define SN_OY   (TOP + 6)
#define SN_MAX  (SN_COLS * SN_ROWS)

static uint8_t sn_x[SN_MAX], sn_y[SN_MAX];
static int     sn_len, sn_dir, sn_q[2], sn_nq, sn_fx, sn_fy, sn_acc, sn_step;
static const int SN_DX[4] = {1, 0, -1, 0}, SN_DY[4] = {0, 1, 0, -1};

static bool sn_on(int x, int y, int n)
{
    for (int i = 0; i < n; i++) {
        if (sn_x[i] == x && sn_y[i] == y) {
            return true;
        }
    }
    return false;
}

static void sn_food(void)
{
    do {
        sn_fx = rnd_in(0, SN_COLS - 1);
        sn_fy = rnd_in(0, SN_ROWS - 1);
    } while (sn_on(sn_fx, sn_fy, sn_len));
}

static void sn_reset(void)
{
    sn_len = 3;
    for (int i = 0; i < 3; i++) {
        sn_x[i] = (uint8_t)(5 - i);
        sn_y[i] = SN_ROWS / 2;
    }
    sn_dir  = 0;
    sn_nq   = 0;
    sn_acc  = 0;
    sn_step = 170;
    sn_food();
}

static void sn_tick(int dt)
{
    sn_acc += dt;
    while (sn_acc >= sn_step) {
        sn_acc -= sn_step;
        if (sn_nq) {
            sn_dir  = sn_q[0];
            sn_q[0] = sn_q[1];
            sn_nq--;
        }
        const int nx = sn_x[0] + SN_DX[sn_dir], ny = sn_y[0] + SN_DY[sn_dir];
        const bool eat = nx == sn_fx && ny == sn_fy;
        if (nx < 0 || ny < 0 || nx >= SN_COLS || ny >= SN_ROWS || sn_on(nx, ny, eat ? sn_len : sn_len - 1)) {
            game_over();
            return;
        }
        if (eat && sn_len < SN_MAX) {
            sn_len++;
        }
        for (int i = sn_len - 1; i > 0; i--) {
            sn_x[i] = sn_x[i - 1];
            sn_y[i] = sn_y[i - 1];
        }
        sn_x[0] = (uint8_t)nx;
        sn_y[0] = (uint8_t)ny;
        if (eat) {
            s_score += 10;
            sn_step = gfx_max(75, sn_step - 4);
            if (sn_len < SN_MAX) {
                sn_food();
            }
        }
    }
}

static void sn_turn(int t)
{
    if (sn_nq < 2) {
        const int base = sn_nq ? sn_q[sn_nq - 1] : sn_dir;
        sn_q[sn_nq++]  = (base + t + 4) % 4;
    }
}

static void sn_key(int ev)
{
    if (ev == BUTTON_LEFT) {
        sn_turn(-1);
    } else if (ev == BUTTON_RIGHT || (ev == BUTTON_DOWN && !g_set.keys)) {
        sn_turn(1);  // one key: every press turns right
    }
}

static void sn_render(uint16_t* s, int y0, int y1)
{
    box(0, TOP, W, H - TOP, UI_RGB(12, 20, 16), s, y0, y1);
    for (int r = 0; r < SN_ROWS; r++) {
        const int y = SN_OY + r * SN_CELL;
        if (y >= y1 || y + SN_CELL <= y0) {
            continue;
        }
        for (int c = 0; c < SN_COLS; c++) {
            box(SN_OX + c * SN_CELL, y, SN_CELL, SN_CELL, (r + c) & 1 ? UI_RGB(20, 36, 28) : UI_RGB(24, 42, 32), s, y0, y1);
        }
    }
    // food: an apple
    const float fx = SN_OX + sn_fx * SN_CELL + SN_CELL / 2.f, fy = SN_OY + sn_fy * SN_CELL + SN_CELL / 2.f;
    gfx_circle(fx, fy + 1, 6.2f, UI_RGB(235, 64, 64), 1, s, y0, y1);
    gfx_capsule(fx + 1, fy - 5, fx + 4, fy - 7, 1.4f, UI_RGB(120, 200, 90), 1, s, y0, y1);
    for (int i = sn_len - 1; i >= 0; i--) {
        const int      k = gfx_min(i * 16 / gfx_max(sn_len, 8), 10);
        const uint16_t c = gfx_blend(UI_RGB(140, 230, 110), UI_RGB(40, 140, 70), k);
        const int      x = SN_OX + sn_x[i] * SN_CELL, y = SN_OY + sn_y[i] * SN_CELL;
        if (y >= y1 || y + SN_CELL <= y0) {
            continue;
        }
        ui_rrect(x + 1, y + 1, SN_CELL - 2, SN_CELL - 2, i == 0 ? 6 : 4, c, s, y0, y1);
        if (i > 0) {  // fill the gap toward the previous segment
            const int dx = sn_x[i - 1] - sn_x[i], dy = sn_y[i - 1] - sn_y[i];
            box(x + 3 + (dx > 0 ? 8 : dx < 0 ? -8 : 0), y + 3 + (dy > 0 ? 8 : dy < 0 ? -8 : 0), SN_CELL - 6, SN_CELL - 6, c, s,
                y0, y1);
        }
    }
    // eyes, looking ahead
    const float hx = SN_OX + sn_x[0] * SN_CELL + 8, hy = SN_OY + sn_y[0] * SN_CELL + 8;
    const float ax = SN_DX[sn_dir], ay = SN_DY[sn_dir];
    for (int e = -1; e <= 1; e += 2) {
        const float ex = hx + ax * 2 - ay * e * 3.5f, ey = hy + ay * 2 + ax * e * 3.5f;
        gfx_circle(ex, ey, 2.6f, C_WHITE, 1, s, y0, y1);
        gfx_circle(ex + ax, ey + ay, 1.3f, UI_RGB(20, 20, 20), 1, s, y0, y1);
    }
    topbar(NULL, s, y0, y1);
}

/* ---------------------------------------------------------------- 2 Bricks: hold < > to move, OK launches */

#define BR_COLS 10
#define BR_ROWS 5
#define BR_BW   26
#define BR_BH   12
#define BR_Y0   (TOP + 18)
#define BR_PW   52
#define BR_PY   (222 - SCR_CUT_B)
#define BR_R    5.f

static uint8_t br_alive[BR_ROWS][BR_COLS];
static int     br_left, br_lives, br_level, br_mdir = 1;
static float   br_px, br_bx, br_by, br_vx, br_vy, br_speed;
static bool    br_stuck;
static const uint16_t BR_COL[BR_ROWS] = {UI_RGB(240, 84, 84), UI_RGB(245, 150, 60), UI_RGB(240, 210, 70),
                                         UI_RGB(90, 200, 110), UI_RGB(70, 160, 240)};

static void br_wall(void)
{
    memset(br_alive, 1, sizeof br_alive);
    br_left  = BR_ROWS * BR_COLS;
    br_stuck = true;
    br_speed = 170 + 25 * (br_level - 1);
}

static void br_reset(void)
{
    br_level = 1;
    br_lives = 3;
    br_px    = W / 2;
    br_wall();
}

static void br_launch(void)
{
    if (!br_stuck) {
        return;
    }
    br_stuck      = false;
    const float a = (rnd_in(-40, 40)) / 100.f;
    br_vx         = br_speed * sinf(a);
    br_vy         = -br_speed * cosf(a);
}

static void br_tick(int dt)
{
    const float sec = dt / 1000.f;
    if (!g_set.keys) {  // one key: the paddle runs by itself, a press turns it round
        br_px += br_mdir * 200 * sec;
    } else {
        br_px += ((button_is_down(BUTTON_RIGHT) ? 1 : 0) - (button_is_down(BUTTON_LEFT) ? 1 : 0)) * 260 * sec;
    }
    if (br_px < BR_PW / 2) {
        br_px   = BR_PW / 2;
        br_mdir = 1;
    } else if (br_px > W - BR_PW / 2) {
        br_px   = W - BR_PW / 2;
        br_mdir = -1;
    }
    if (br_stuck) {
        br_bx = br_px;
        br_by = BR_PY - BR_R - 1;
        return;
    }
    const float h = sec / 4;
    for (int step = 0; step < 4; step++) {
        br_bx += br_vx * h;
        br_by += br_vy * h;
        if (br_bx < BR_R) {
            br_bx = BR_R;
            br_vx = fabsf(br_vx);
        } else if (br_bx > W - BR_R) {
            br_bx = W - BR_R;
            br_vx = -fabsf(br_vx);
        }
        if (br_by < TOP + BR_R) {
            br_by = TOP + BR_R;
            br_vy = fabsf(br_vy);
        }
        if (br_vy > 0 && br_by + BR_R >= BR_PY && br_by + BR_R <= BR_PY + 14 && fabsf(br_bx - br_px) <= BR_PW / 2 + BR_R) {
            const float off = fmaxf(-1, fminf(1, (br_bx - br_px) / (BR_PW / 2 + BR_R)));
            br_vx           = br_speed * sinf(off * 1.05f);
            br_vy           = -br_speed * cosf(off * 1.05f);
            br_by           = BR_PY - BR_R;
        }
        if (br_by > H + BR_R) {
            if (--br_lives <= 0) {
                game_over();
            } else {
                br_stuck = true;
            }
            return;
        }
        for (int r = 0; r < BR_ROWS; r++) {
            for (int c = 0; c < BR_COLS; c++) {
                if (!br_alive[r][c]) {
                    continue;
                }
                const float x = 1 + c * 28, y = BR_Y0 + r * (BR_BH + 3);
                const float nx = fmaxf(x, fminf(br_bx, x + BR_BW)), ny = fmaxf(y, fminf(br_by, y + BR_BH));
                const float dx = br_bx - nx, dy = br_by - ny;
                if (dx * dx + dy * dy >= BR_R * BR_R) {
                    continue;
                }
                br_alive[r][c] = 0;
                s_score += (BR_ROWS - r) * 10;
                if (fabsf(dx) > fabsf(dy)) {
                    br_vx = copysignf(fabsf(br_vx), dx);
                } else if (dy != 0) {
                    br_vy = copysignf(fabsf(br_vy), dy);
                } else {
                    br_vy = -br_vy;
                }
                if (--br_left == 0) {
                    br_level++;
                    br_wall();
                }
                goto next_step;  // one brick per sub-step
            }
        }
    next_step:;
    }
}

static void br_key(int ev)
{
    if (ev == BUTTON_DOWN) {
        if (br_stuck) {
            br_launch();
        } else if (!g_set.keys) {
            br_mdir = -br_mdir;
        }
    } else if (ev == BUTTON_LEFT || ev == BUTTON_RIGHT) {  // a tap nudges (holding moves smoothly in tick)
        br_px += ev == BUTTON_LEFT ? -10 : 10;
    }
}

static void br_render(uint16_t* s, int y0, int y1)
{
    box(0, TOP, W, H - TOP, UI_RGB(12, 14, 24), s, y0, y1);
    for (int r = 0; r < BR_ROWS; r++) {
        const int y = BR_Y0 + r * (BR_BH + 3);
        if (y >= y1 || y + BR_BH <= y0) {
            continue;
        }
        for (int c = 0; c < BR_COLS; c++) {
            if (br_alive[r][c]) {
                box(1 + c * 28, y, BR_BW, BR_BH, BR_COL[r], s, y0, y1);
                box(1 + c * 28, y, BR_BW, 2, gfx_blend(BR_COL[r], C_WHITE, 7), s, y0, y1);
            }
        }
    }
    ui_rrect((int)br_px - BR_PW / 2, BR_PY, BR_PW, 8, 4, UI_RGB(220, 226, 240), s, y0, y1);
    gfx_circle(br_bx, br_by, BR_R, C_WHITE, 1, s, y0, y1);
    if (br_stuck && !s_over) {
        ui_text_center(&ui_font_s, g_set.keys ? "OK  launch" : "Press  launch", W / 2, 180, C_GREY, s, y0, y1);
    }
    char mid[24];
    snprintf(mid, sizeof mid, "Level %d", br_level);
    topbar(mid, s, y0, y1);
    for (int i = 0; i < br_lives; i++) {
        gfx_circle(W / 2 + 44 + i * 11, 13, 3.5f, UI_RGB(240, 84, 84), 1, s, y0, y1);
    }
}

/* ---------------------------------------------------------------- 3 Blocks: < > move, OK tap rotate / hold drop */

#define BK_W  10
#define BK_H  20
#define BK_C  10
#define BK_OX 90
#define BK_OY 10

static const uint16_t BK_SHAPE[7][4] = {
    {0x0F00, 0x2222, 0x00F0, 0x4444},  // I
    {0x8E00, 0x6440, 0x0E20, 0x44C0},  // J
    {0x2E00, 0x4460, 0x0E80, 0xC440},  // L
    {0x6600, 0x6600, 0x6600, 0x6600},  // O
    {0x6C00, 0x4620, 0x06C0, 0x8C40},  // S
    {0x4E00, 0x4640, 0x0E40, 0x4C40},  // T
    {0xC600, 0x2640, 0x0C60, 0x4C80},  // Z
};
static const uint16_t BK_COL[8] = {0,
                                   UI_RGB(70, 210, 230),
                                   UI_RGB(70, 110, 240),
                                   UI_RGB(245, 150, 50),
                                   UI_RGB(240, 210, 60),
                                   UI_RGB(90, 210, 100),
                                   UI_RGB(170, 90, 230),
                                   UI_RGB(235, 70, 70)};

static uint8_t bk_well[BK_H][BK_W];
static int     bk_p, bk_rot, bk_x, bk_y, bk_next, bk_bag[7], bk_bag_n, bk_lines, bk_level, bk_acc;
static bool    bk_ok, bk_soft;
static int64_t bk_ok_at, bk_lr_at[2], bk_lr_rep[2];

static bool bk_cell(int p, int rot, int r, int c) { return BK_SHAPE[p][rot] >> (15 - (r * 4 + c)) & 1; }

static bool bk_fits(int p, int rot, int x, int y)
{
    for (int r = 0; r < 4; r++) {
        for (int c = 0; c < 4; c++) {
            if (!bk_cell(p, rot, r, c)) {
                continue;
            }
            const int X = x + c, Y = y + r;
            if (X < 0 || X >= BK_W || Y >= BK_H || (Y >= 0 && bk_well[Y][X])) {
                return false;
            }
        }
    }
    return true;
}

static int bk_draw_bag(void)
{
    if (bk_bag_n == 0) {
        for (int i = 0; i < 7; i++) {
            bk_bag[i] = i;
        }
        for (int i = 6; i > 0; i--) {
            const int j = rnd_in(0, i), t = bk_bag[i];
            bk_bag[i]   = bk_bag[j];
            bk_bag[j]   = t;
        }
        bk_bag_n = 7;
    }
    return bk_bag[--bk_bag_n];
}

static void bk_spawn(void)
{
    bk_p    = bk_next;
    bk_next = bk_draw_bag();
    bk_rot  = 0;
    bk_x    = 3;
    bk_y    = -1;
    bk_acc  = 0;
    bk_soft = false;
    if (!bk_fits(bk_p, bk_rot, bk_x, bk_y)) {
        game_over();
    }
}

static void bk_reset(void)
{
    memset(bk_well, 0, sizeof bk_well);
    bk_bag_n = 0;
    bk_lines = 0;
    bk_level = 1;
    bk_ok    = false;
    bk_next  = bk_draw_bag();
    bk_spawn();
}

static void bk_lock(void)
{
    for (int r = 0; r < 4; r++) {
        for (int c = 0; c < 4; c++) {
            if (bk_cell(bk_p, bk_rot, r, c)) {
                if (bk_y + r < 0) {
                    game_over();
                    return;
                }
                bk_well[bk_y + r][bk_x + c] = (uint8_t)(bk_p + 1);
            }
        }
    }
    int n = 0;
    for (int r = BK_H - 1; r >= 0; r--) {
        bool full = true;
        for (int c = 0; c < BK_W; c++) {
            full = full && bk_well[r][c];
        }
        if (full) {
            memmove(bk_well[1], bk_well[0], (size_t)r * BK_W);
            memset(bk_well[0], 0, BK_W);
            n++;
            r++;  // look at the same row again
        }
    }
    static const int PTS[5] = {0, 100, 300, 500, 800};
    s_score += PTS[n] * bk_level;
    bk_lines += n;
    bk_level = 1 + bk_lines / 10;
    bk_ok    = false;  // a held OK does not soft-drop the next piece
    bk_spawn();
}

static void bk_move(int dx)
{
    if (bk_fits(bk_p, bk_rot, bk_x + dx, bk_y)) {
        bk_x += dx;
    }
}

static void bk_rotate(void)
{
    static const int KICK[5] = {0, -1, 1, -2, 2};
    const int        r       = (bk_rot + 1) & 3;
    for (int i = 0; i < 5; i++) {
        if (bk_fits(bk_p, r, bk_x + KICK[i], bk_y)) {
            bk_rot = r;
            bk_x += KICK[i];
            return;
        }
    }
}

static void bk_tick(int dt)
{
    const int64_t now = ms();
    for (int i = 0; i < 2; i++) {  // held < >: repeat after 200 ms, every 60 ms
        if (bk_lr_at[i] && button_is_down(i ? BUTTON_RIGHT : BUTTON_LEFT)) {
            if (now - bk_lr_at[i] >= 200 && now - bk_lr_rep[i] >= 60) {
                bk_lr_rep[i] = now;
                bk_move(i ? 1 : -1);
            }
        } else {
            bk_lr_at[i] = 0;
        }
    }
    if (bk_ok && now - bk_ok_at >= 250) {
        bk_soft = true;
    }
    const int interval = bk_soft ? 35 : gfx_max(90, 650 - (bk_level - 1) * 60);
    bk_acc += dt;
    while (bk_acc >= interval && !s_over) {
        bk_acc -= interval;
        if (bk_fits(bk_p, bk_rot, bk_x, bk_y + 1)) {
            bk_y++;
            if (bk_soft) {
                s_score += 1;
            }
        } else {
            bk_lock();
            break;
        }
    }
}

static void bk_key(int ev)
{
    if (ev == BUTTON_LEFT || ev == BUTTON_RIGHT) {
        const int i  = ev == BUTTON_RIGHT;
        bk_lr_at[i]  = ms();
        bk_lr_rep[i] = bk_lr_at[i];
        bk_move(i ? 1 : -1);
    } else if (ev == BUTTON_DOWN) {
        bk_ok    = true;
        bk_ok_at = ms();
    } else if (ev == BUTTON_UP) {
        if (bk_ok && !bk_soft) {
            bk_rotate();
        }
        bk_ok   = false;
        bk_soft = false;
    }
}

static void bk_cellbox(int x, int y, int sz, int col, uint16_t* s, int y0, int y1)
{
    box(x, y, sz - 1, sz - 1, BK_COL[col], s, y0, y1);
    box(x, y, sz - 1, 2, gfx_blend(BK_COL[col], C_WHITE, 8), s, y0, y1);
}

static void bk_render(uint16_t* s, int y0, int y1)
{
    box(0, 0, W, H, C_BG, s, y0, y1);
    box(BK_OX - 3, BK_OY - 3, BK_W * BK_C + 6, BK_H * BK_C + 6, UI_RGB(60, 64, 80), s, y0, y1);
    box(BK_OX, BK_OY, BK_W * BK_C, BK_H * BK_C, UI_RGB(18, 20, 28), s, y0, y1);
    for (int r = 0; r < BK_H; r++) {
        const int y = BK_OY + r * BK_C;
        if (y >= y1 || y + BK_C <= y0) {
            continue;
        }
        for (int c = 0; c < BK_W; c++) {
            if (bk_well[r][c]) {
                bk_cellbox(BK_OX + c * BK_C, y, BK_C, bk_well[r][c], s, y0, y1);
            } else {
                box(BK_OX + c * BK_C + 5, y + 5, 1, 1, UI_RGB(40, 44, 56), s, y0, y1);
            }
        }
    }
    if (!s_over) {
        int gy = bk_y;  // ghost: where it would land
        while (bk_fits(bk_p, bk_rot, bk_x, gy + 1)) {
            gy++;
        }
        for (int r = 0; r < 4; r++) {
            for (int c = 0; c < 4; c++) {
                if (bk_cell(bk_p, bk_rot, r, c) && gy + r >= 0) {
                    box(BK_OX + (bk_x + c) * BK_C, BK_OY + (gy + r) * BK_C, BK_C - 1, BK_C - 1, UI_RGB(48, 52, 66), s, y0, y1);
                }
            }
        }
        for (int r = 0; r < 4; r++) {
            for (int c = 0; c < 4; c++) {
                if (bk_cell(bk_p, bk_rot, r, c) && bk_y + r >= 0) {
                    bk_cellbox(BK_OX + (bk_x + c) * BK_C, BK_OY + (bk_y + r) * BK_C, BK_C, bk_p + 1, s, y0, y1);
                }
            }
        }
    }
    // left panel: numbers
    char t[16];
    const struct {
        const char* label;
        uint32_t    v;
    } rows[4] = {{"Score", s_score}, {"Lines", (uint32_t)bk_lines}, {"Level", (uint32_t)bk_level}, {"Best", s_best[2]}};
    for (int i = 0; i < 4; i++) {
        const int y = 30 + i * 50;
        ui_text_center(&ui_font_s, rows[i].label, 40, y, C_GREY, s, y0, y1);
        snprintf(t, sizeof t, "%lu", (unsigned long)rows[i].v);
        ui_text_center(&ui_font_m, t, 40, y + 20, C_WHITE, s, y0, y1);
    }
    // right panel: next piece
    ui_text_center(&ui_font_s, "Next", 238, 30, C_GREY, s, y0, y1);
    for (int r = 0; r < 4; r++) {
        for (int c = 0; c < 4; c++) {
            if (bk_cell(bk_next, 0, r, c)) {
                bk_cellbox(216 + c * 11, 46 + r * 11, 11, bk_next + 1, s, y0, y1);
            }
        }
    }
    if (g_set.keys) {
        ui_text_center(&ui_font_s, "OK: turn", 238, 170, UI_RGB(110, 114, 124), s, y0, y1);
        ui_text_center(&ui_font_s, "Hold: drop", 238, 188, UI_RGB(110, 114, 124), s, y0, y1);
    }
}

/* ---------------------------------------------------------------- 4 Jump: OK jumps (hold = higher) */

#define JP_GROUND 206
#define JP_X      50
#define JP_NOB    5

static struct {
    float x;
    int   w, h;
    bool  on;
} jp_ob[JP_NOB];
static float jp_y, jp_vy, jp_speed, jp_dist, jp_gap;

static void jp_reset(void)
{
    jp_y = jp_vy = 0;
    jp_speed     = 170;
    jp_dist      = 0;
    jp_gap       = 260;
    memset(jp_ob, 0, sizeof jp_ob);
}

static void jp_tick(int dt)
{
    const float sec = dt / 1000.f;
    jp_speed        = fminf(430, jp_speed + 5 * sec);
    jp_dist += jp_speed * sec;
    s_score = (uint32_t)(jp_dist / 12);
    jp_vy -= 1700 * sec;
    jp_y += jp_vy * sec;
    if (jp_y <= 0) {
        jp_y  = 0;
        jp_vy = 0;
    }
    jp_gap -= jp_speed * sec;
    for (int i = 0; i < JP_NOB; i++) {
        if (jp_ob[i].on) {
            jp_ob[i].x -= jp_speed * sec;
            if (jp_ob[i].x + jp_ob[i].w < 0) {
                jp_ob[i].on = false;
            }
        } else if (jp_gap <= 0) {
            jp_ob[i].on = true;
            jp_ob[i].x  = W + 4;
            jp_ob[i].w  = rnd_in(0, 4) == 0 ? rnd_in(34, 44) : rnd_in(12, 24);  // now and then a wide one
            jp_ob[i].h  = rnd_in(18, 40);
            jp_gap      = jp_speed * 0.8f + 70 + rnd_in(0, 230);
        }
    }
    // hit test (a little forgiving)
    const float rl = JP_X - 9, rr = JP_X + 9, rb = JP_GROUND - jp_y, rt = rb - 24;
    for (int i = 0; i < JP_NOB; i++) {
        if (jp_ob[i].on && rr > jp_ob[i].x + 3 && rl < jp_ob[i].x + jp_ob[i].w - 3 && rb > JP_GROUND - jp_ob[i].h + 3 &&
            rt < JP_GROUND) {
            game_over();
            return;
        }
    }
}

static void jp_key(int ev)
{
    if (ev == BUTTON_DOWN && jp_y == 0) {
        jp_vy = 560;
    } else if (ev == BUTTON_UP && jp_vy > 220) {
        jp_vy = 220;  // let go early = a lower jump
    }
}

static void jp_render(uint16_t* s, int y0, int y1)
{
    for (int y = gfx_max(y0, TOP); y < gfx_min(y1, JP_GROUND); y++) {  // night sky, lighter toward the ground
        const uint16_t c   = gfx_blend(UI_RGB(14, 16, 40), UI_RGB(70, 50, 100), (y - TOP) * 16 / (JP_GROUND - TOP));
        uint16_t*      row = s + (y - y0) * W;
        for (int x = 0; x < W; x++) {
            row[x] = c;
        }
    }
    for (int i = 0; i < 9; i++) {  // stars drifting slowly
        const float x = fmodf(i * 97 + 400 - jp_dist * 0.05f, W + 20) - 10, y = TOP + 14 + (i * 53) % 90;
        gfx_circle(x, y, i % 3 ? 1.1f : 1.6f, UI_RGB(200, 200, 230), 1, s, y0, y1);
    }
    const float mx = fmodf(W + 60 - jp_dist * 0.02f, W + 120) - 60;  // the moon
    gfx_circle(mx, 64, 14, UI_RGB(240, 232, 200), 1, s, y0, y1);
    box(0, JP_GROUND, W, H - JP_GROUND, UI_RGB(46, 36, 54), s, y0, y1);
    box(0, JP_GROUND, W, 3, UI_RGB(150, 110, 170), s, y0, y1);
    for (int i = 0; i < 8; i++) {  // ground dashes
        const int x = (int)fmodf(i * 40 + 1000 - fmodf(jp_dist, 1000), W + 40) - 20;
        box(x, JP_GROUND + 12 + (i % 3) * 7, 10, 2, UI_RGB(90, 70, 100), s, y0, y1);
    }
    for (int i = 0; i < JP_NOB; i++) {  // crystals
        if (!jp_ob[i].on) {
            continue;
        }
        const int x = (int)jp_ob[i].x, w = jp_ob[i].w, h = jp_ob[i].h;
        ui_rrect(x, JP_GROUND - h, w, h + 3, gfx_min(5, w / 3), UI_RGB(60, 200, 190), s, y0, y1);
        box(x + 3, JP_GROUND - h + 4, 3, h - 6, UI_RGB(170, 245, 235), s, y0, y1);
    }
    // the runner: a little orange robot
    const float by = JP_GROUND - jp_y;
    const int   leg = jp_y > 0 ? 0 : ((int)(jp_dist / 14) & 1);
    gfx_capsule(JP_X - 5, by - 7, JP_X - 5 - (leg ? 3 : -2), by - 1, 2.4f, UI_RGB(200, 90, 60), 1, s, y0, y1);
    gfx_capsule(JP_X + 5, by - 7, JP_X + 5 + (leg ? 2 : -3), by - 1, 2.4f, UI_RGB(200, 90, 60), 1, s, y0, y1);
    ui_rrect(JP_X - 11, (int)by - 27, 22, 20, 6, UI_RGB(235, 120, 80), s, y0, y1);
    gfx_circle(JP_X - 1, by - 19, 3, C_WHITE, 1, s, y0, y1);
    gfx_circle(JP_X + 6, by - 19, 3, C_WHITE, 1, s, y0, y1);
    gfx_circle(JP_X, by - 19, 1.4f, UI_RGB(30, 30, 30), 1, s, y0, y1);
    gfx_circle(JP_X + 7, by - 19, 1.4f, UI_RGB(30, 30, 30), 1, s, y0, y1);
    gfx_capsule(JP_X, by - 27, JP_X + 2, by - 32, 1.2f, UI_RGB(235, 120, 80), 1, s, y0, y1);
    gfx_circle(JP_X + 2, by - 33, 2, UI_RGB(255, 210, 90), 1, s, y0, y1);
    topbar(NULL, s, y0, y1);
}

/* ---------------------------------------------------------------- picker */

typedef struct {
    const char* name;
    uint16_t    color;
    void (*reset)(void);
    void (*tick)(int dt);
    void (*render)(uint16_t* s, int y0, int y1);
    void (*key)(int ev);
} game_t;

static const game_t G[NGAMES] = {
    {"Snake", UI_RGB(90, 200, 110), sn_reset, sn_tick, sn_render, sn_key},
    {"Bricks", UI_RGB(240, 150, 60), br_reset, br_tick, br_render, br_key},
    {"Blocks", UI_RGB(70, 160, 240), bk_reset, bk_tick, bk_render, bk_key},
    {"Jump", UI_RGB(235, 120, 80), jp_reset, jp_tick, jp_render, jp_key},
};

static void game_icon(int g, float x, float y, uint16_t* s, int y0, int y1)
{
    switch (g) {
    case 0:  // snake + apple
        gfx_capsule(x - 22, y + 6, x - 6, y + 6, 4.5f, UI_RGB(70, 170, 90), 1, s, y0, y1);
        gfx_capsule(x - 6, y + 6, x - 6, y - 6, 4.5f, UI_RGB(90, 200, 110), 1, s, y0, y1);
        gfx_capsule(x - 6, y - 6, x + 8, y - 6, 4.5f, UI_RGB(120, 220, 120), 1, s, y0, y1);
        gfx_circle(x + 9, y - 6, 2, C_WHITE, 1, s, y0, y1);
        gfx_circle(x + 20, y + 6, 5, UI_RGB(235, 64, 64), 1, s, y0, y1);
        break;
    case 1:  // bricks, ball, paddle
        for (int r = 0; r < 2; r++) {
            for (int c = 0; c < 4; c++) {
                box((int)x - 26 + c * 13, (int)y - 16 + r * 8, 12, 6, BR_COL[r * 2 + (c & 1)], s, y0, y1);
            }
        }
        gfx_circle(x + 6, y + 4, 3.2f, C_WHITE, 1, s, y0, y1);
        ui_rrect((int)x - 12, (int)y + 13, 24, 5, 2, UI_RGB(220, 226, 240), s, y0, y1);
        break;
    case 2:  // two pieces
        for (int r = 0; r < 4; r++) {
            for (int c = 0; c < 4; c++) {
                if (bk_cell(5, 0, r, c)) {
                    bk_cellbox((int)x - 22 + c * 10, (int)y - 14 + r * 10, 10, 6, s, y0, y1);
                }
                if (bk_cell(2, 1, r, c)) {
                    bk_cellbox((int)x + 2 + c * 10, (int)y - 14 + r * 10, 10, 3, s, y0, y1);
                }
            }
        }
        break;
    default:  // robot over a crystal
        ui_rrect((int)x + 8, (int)y - 2, 12, 20, 3, UI_RGB(60, 200, 190), s, y0, y1);
        ui_rrect((int)x - 20, (int)y - 18, 20, 18, 5, UI_RGB(235, 120, 80), s, y0, y1);
        gfx_circle(x - 12, y - 11, 2.6f, C_WHITE, 1, s, y0, y1);
        gfx_circle(x - 5, y - 11, 2.6f, C_WHITE, 1, s, y0, y1);
        break;
    }
}

static void picker_render(uint16_t* s, int y0, int y1)
{
    box(0, 0, W, H, C_BG, s, y0, y1);
    ui_text_center(&ui_font_s, "Games", W / 2, 16, UI_RGB(170, 174, 184), s, y0, y1);
    for (int g = 0; g < NGAMES; g++) {
        const int x = 10 + (g & 1) * 134, y = 30 + (g >> 1) * 86;
        if (y >= y1 || y + 84 <= y0) {
            continue;
        }
        const bool sel = g == s_sel;
        if (sel) {
            ui_rrect(x - 3, y - 3, 132, 84, 14, G[g].color, s, y0, y1);
        }
        ui_rrect(x, y, 126, 78, 12, sel ? UI_RGB(36, 40, 54) : UI_RGB(24, 26, 34), s, y0, y1);
        game_icon(g, x + 63, y + 22, s, y0, y1);
        ui_text_center(&ui_font_m, G[g].name, x + 63, y + 48, sel ? C_WHITE : UI_RGB(190, 194, 204), s, y0, y1);
        char t[20];
        snprintf(t, sizeof t, "Best %lu", (unsigned long)s_best[g]);
        ui_text_center(&ui_font_s, t, x + 63, y + 66, C_GREY, s, y0, y1);
    }
    ui_text_center(&ui_font_s, g_set.keys ? "< >  choose     OK  play     Back  menu" : "Short: next   Long: play   Double: menu",
                   W / 2, 228 - SCR_CUT_B, C_GREY, s, y0, y1);
}

static void play(int g)
{
    s_cur     = g;
    s_over    = false;
    s_paused  = false;
    s_newbest = false;
    s_score   = 0;
    s_rng ^= (uint32_t)esp_timer_get_time() | 1;
    G[g].reset();
    ESP_LOGI(TAG, "play %s", G[g].name);
}

/* ---------------------------------------------------------------- mode hooks */

void games_start(void)
{
    nvs_handle_t h;
    if (nvs_open("buddy", NVS_READONLY, &h) == ESP_OK) {
        for (int g = 0; g < NGAMES; g++) {
            char key[4] = {'g', 'b', (char)('0' + g), 0};
            nvs_get_u32(h, key, &s_best[g]);
        }
        nvs_close(h);
    }
    s_rng ^= (uint32_t)esp_timer_get_time() | 1;
}

void games_render(int64_t now, uint16_t* s, int y0, int y1)
{
    if (y0 == 0) {
        int dt = s_last ? (int)(now - s_last) : 0;
        s_last = now;
        if (dt > 50) {
            dt = 50;  // after a pause (menu, alarm): no jump
        }
        if (s_cur >= 0 && !s_over && !s_paused) {
            G[s_cur].tick(dt);
        }
    }
    if (s_cur < 0) {
        picker_render(s, y0, y1);
        return;
    }
    G[s_cur].render(s, y0, y1);
    const bool four = g_set.keys;
    if (s_over) {
        char t[32];
        snprintf(t, sizeof t, "Score %lu", (unsigned long)s_score);
        ui_message_box(s_newbest ? "New best!" : "Game over", t,
                       four ? "OK  again      Back  games" : "Press  again    Double  games", s, y0, y1);
    } else if (s_paused) {
        ui_message_box("Paused", four ? "OK  go on" : "Press  go on", four ? "Back  quit" : "Double  quit", s, y0, y1);
    }
}

bool games_key(int ev)
{
    const bool four = g_set.keys;
    if (s_cur < 0) {
        if (ev == BUTTON_LEFT || ev == BUTTON_RIGHT || (!four && ev == BUTTON_SHORT)) {
            s_sel = (s_sel + (ev == BUTTON_LEFT ? NGAMES - 1 : 1)) % NGAMES;
            return true;
        }
        if (four ? ev == BUTTON_SHORT : ev == BUTTON_LONG) {
            play(s_sel);
            return true;
        }
        return ev == BUTTON_DOWN || ev == BUTTON_UP;  // back / double: the main menu
    }
    const bool back = ev == BUTTON_BACK || (!four && ev == BUTTON_DOUBLE);
    if (s_over) {
        if (back) {
            s_cur = -1;
        } else if (ev == BUTTON_DOWN && ms() - s_over_at > 700) {
            play(s_cur);
        }
        return true;
    }
    if (s_paused) {
        if (back) {
            s_cur    = -1;
            s_paused = false;
        } else if (ev == BUTTON_DOWN) {
            s_paused = false;
        }
        return true;
    }
    if (back) {
        s_paused = true;
        return true;
    }
    G[s_cur].key(ev);
    return true;
}
