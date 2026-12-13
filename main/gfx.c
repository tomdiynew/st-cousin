#include <math.h>
#include <stdbool.h>

#include "gfx.h"

#define W GFX_W

int gfx_x0 = 0, gfx_x1 = GFX_W, gfx_stride = GFX_W;

void gfx_fill(uint16_t color, uint16_t* strip, int y0, int y1)
{
    const int n = (y1 - y0) * gfx_stride;
    for (int i = 0; i < n; i++) {
        strip[i] = color;
    }
}

void gfx_circle(float cx, float cy, float r, uint16_t color, float alpha, uint16_t* strip, int y0, int y1)
{
    const int al = (int)(alpha * 16 + 0.5f);
    if (al <= 0 || r <= 0) {
        return;
    }
    const int ri = (int)(r * 16), cxi = (int)(cx * 16), cyi = (int)(cy * 16);
    const int ya = gfx_max((int)(cy - r) - 1, y0), yb = gfx_min((int)(cy + r) + 2, y1);
    const int xa = gfx_max((int)(cx - r) - 1, gfx_x0), xb = gfx_min((int)(cx + r) + 2, gfx_x1);
    if (xa >= xb) {
        return;  // not in this band
    }
    const int r2 = ri * ri, r16 = 16 * ri;
    const bool full = al >= 16;
    for (int py = ya; py < yb; py++) {
        uint16_t* row = GFX_ROW(strip, py, y0);
        const int y   = py * 16 + 8 - cyi;
        const int y2  = y * y;
        for (int px = xa; px < xb; px++) {
            const int x = px * 16 + 8 - cxi;
            const int d = x * x + y2 - r2;  // a = 8 - d / (2 ri): full inside, nothing outside, divide only at the edge
            if (d <= -r16) {
                row[px] = full ? color : gfx_blend(row[px], color, al);
            } else if (d < r16) {
                const int a = 8 - d / (2 * ri);
                row[px]     = gfx_blend(row[px], color, gfx_min(a, 16) * al >> 4);
            }
        }
    }
}

void gfx_capsule(float ax, float ay, float bx, float by, float r, uint16_t color, float alpha, uint16_t* strip, int y0,
                 int y1)
{
    const int al = (int)(alpha * 16 + 0.5f);
    if (al <= 0 || r <= 0) {
        return;
    }
    const int axi = (int)(ax * 16), ayi = (int)(ay * 16);
    const int dx = (int)((bx - ax) * 16), dy = (int)((by - ay) * 16);
    const int ri   = (int)(r * 16);
    const int len2 = dx * dx + dy * dy;
    const int div  = gfx_max(len2 >> 8, 1);
    const int r2 = ri * ri, r16 = 16 * ri;
    const bool full = al >= 16;
    const int ya   = gfx_max((int)(fminf(ay, by) - r) - 1, y0), yb = gfx_min((int)(fmaxf(ay, by) + r) + 2, y1);
    const int xa   = gfx_max((int)(fminf(ax, bx) - r) - 1, gfx_x0), xb = gfx_min((int)(fmaxf(ax, bx) + r) + 2, gfx_x1);
    if (xa >= xb) {
        return;
    }
    for (int py = ya; py < yb; py++) {
        uint16_t* row = GFX_ROW(strip, py, y0);
        const int y   = py * 16 + 8 - ayi;
        for (int px = xa; px < xb; px++) {
            const int x = px * 16 + 8 - axi;
            int       t = len2 > 0 ? (x * dx + y * dy) / div : 0;  // 0..256 along the segment
            t           = t < 0 ? 0 : (t > 256 ? 256 : t);
            const int ex = x - (dx * t >> 8), ey = y - (dy * t >> 8);
            const int d  = ex * ex + ey * ey - r2;  // as in gfx_circle: divide only at the edge
            if (d <= -r16) {
                row[px] = full ? color : gfx_blend(row[px], color, al);
            } else if (d < r16) {
                const int a = 8 - d / (2 * ri);
                row[px]     = gfx_blend(row[px], color, gfx_min(a, 16) * al >> 4);
            }
        }
    }
}

void gfx_rect(int x, int y, int w, int h, uint16_t color, uint16_t* strip, int y0, int y1)
{
    const int ya = gfx_max(y, y0), yb = gfx_min(y + h, y1);
    const int xa = gfx_max(x, gfx_x0), xb = gfx_min(x + w, gfx_x1);
    for (int py = ya; py < yb; py++) {
        uint16_t* row = GFX_ROW(strip, py, y0);
        for (int px = xa; px < xb; px++) {
            row[px] = color;
        }
    }
}

void gfx_tri(float ax, float ay, float bx, float by, float cx, float cy, uint16_t color, float alpha, uint16_t* strip,
             int y0, int y1)
{
    const int al = (int)(alpha * 16 + 0.5f);
    if (al <= 0) {
        return;
    }
    if ((int)fmaxf(ax, fmaxf(bx, cx)) + 2 <= gfx_x0 || (int)fminf(ax, fminf(bx, cx)) - 1 >= gfx_x1) {
        return;  // not in this band
    }
    /* make the winding counter-clockwise in screen space, so every edge's outward normal is (dy, -dx) */
    if ((bx - ax) * (cy - ay) - (by - ay) * (cx - ax) < 0) {
        float t = bx;
        bx      = cx;
        cx      = t;
        t       = by;
        by      = cy;
        cy      = t;
    }
    const float px[3] = {ax, bx, cx}, py[3] = {ay, by, cy};
    int         nx[3], ny[3], c[3];
    for (int i = 0; i < 3; i++) {
        const int   j  = (i + 1) % 3;
        const float dx = px[j] - px[i], dy = py[j] - py[i];
        const float len = sqrtf(dx * dx + dy * dy);
        if (len < 1e-3f) {
            return;
        }
        const float ux = dy / len, uy = -dx / len;  // outward for this winding
        nx[i]          = (int)(ux * 256);
        ny[i]          = (int)(uy * 256);
        c[i]           = (int)(-(ux * px[i] + uy * py[i]) * 16);
    }
    const int ya = gfx_max((int)fminf(ay, fminf(by, cy)) - 1, y0);
    const int yb = gfx_min((int)fmaxf(ay, fmaxf(by, cy)) + 2, y1);
    const int xa = gfx_max((int)fminf(ax, fminf(bx, cx)) - 1, gfx_x0);
    const int xb = gfx_min((int)fmaxf(ax, fmaxf(bx, cx)) + 2, gfx_x1);
    for (int y = ya; y < yb; y++) {
        uint16_t* row = GFX_ROW(strip, y, y0);
        const int Y   = y * 16 + 8;
        for (int x = xa; x < xb; x++) {
            const int X = x * 16 + 8;
            int       d = ((nx[0] * X + ny[0] * Y) >> 8) + c[0];
            d           = gfx_max(d, ((nx[1] * X + ny[1] * Y) >> 8) + c[1]);
            d           = gfx_max(d, ((nx[2] * X + ny[2] * Y) >> 8) + c[2]);
            const int a = 8 - d;
            if (a > 0) {
                row[x] = gfx_blend(row[x], color, gfx_min(a, 16) * al >> 4);
            }
        }
    }
}

void gfx_vgrad(int ya, int yb, uint32_t c0, uint32_t c1, uint16_t* strip, int y0, int y1)
{
    static const uint8_t BAYER[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};
    const int r0 = c0 >> 16 & 255, g0 = c0 >> 8 & 255, b0 = c0 & 255;
    const int r1 = c1 >> 16 & 255, g1 = c1 >> 8 & 255, b1 = c1 & 255;
    const int span = yb - ya > 1 ? yb - ya - 1 : 1;
    for (int y = gfx_max(ya, y0); y < gfx_min(yb, y1); y++) {
        const int t = (y - ya) * 256 / span;  // 0..256
        const int r = r0 * 16 + ((r1 - r0) * 16 * t >> 8), g = g0 * 16 + ((g1 - g0) * 16 * t >> 8),
                  b = b0 * 16 + ((b1 - b0) * 16 * t >> 8);  // 1/16 steps
        uint16_t pat[4];  // the row repeats every 4 px: work out 4 colours, then copy
        for (int i = 0; i < 4; i++) {
            const int d = BAYER[y & 3][i];  // 0..15
            const int R = gfx_min((r + d * 8) >> 7, 31);  // 8-bit * 16, plus up to one 5-bit step
            const int G = gfx_min((g + d * 4) >> 6, 63);
            const int B = gfx_min((b + d * 8) >> 7, 31);
            pat[i]      = UI_SWAP16((uint16_t)(R << 11 | G << 5 | B));
        }
        uint16_t* row = GFX_ROW(strip, y, y0);
        for (int x = gfx_x0; x < gfx_x1; x++) {
            row[x] = pat[x & 3];
        }
    }
}

void gfx_top_bar(uint16_t color, uint16_t* strip, int y0, int y1)
{
    ui_rrect(SCR_CORNER_R + 12, 0, W - 2 * (SCR_CORNER_R + 12), 5, 2, color, strip, y0, y1);
}

/* x inset of a quarter circle of radius r at `d` rows from the edge (0 = on the edge row) */
static int corner_in(int r, int d)
{
    if (d >= r) {
        return 0;
    }
    const float dy = r - d - 0.5f;
    return r - (int)sqrtf((float)(r * r) - dy * dy);
}

void gfx_round_frame(int t, uint16_t color, uint16_t* strip, int y0, int y1)
{
    const int R = SCR_CORNER_R, bottom = SCR_VIS_H;
    for (int y = gfx_max(y0, 0); y < gfx_min(y1, bottom); y++) {
        const int d  = gfx_min(y, bottom - 1 - y);
        const int xo = corner_in(R, d);
        const int xi = d < t ? W / 2 : t + corner_in(R - t, d - t);  // whole row inside the top / bottom band
        uint16_t* row = GFX_ROW(strip, y, y0);
        for (int x = xo; x < gfx_min(xi, W / 2); x++) {
            if (x >= gfx_x0 && x < gfx_x1) {
                row[x] = color;
            }
            if (W - 1 - x >= gfx_x0 && W - 1 - x < gfx_x1) {
                row[W - 1 - x] = color;
            }
        }
    }
}
