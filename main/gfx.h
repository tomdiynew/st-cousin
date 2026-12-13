#pragma once

/* Anti-aliased shapes for the strip renderer. Coordinates in px (float, per call); the pixel loops use 1/16 px
 * integers only (the ESP32-C3 has no FPU). Colors are RGB565 in panel byte order (see UI_RGB in ui.h). */

#include <stdint.h>

#include "screen.h"
#include "ui.h"

#define GFX_W SCR_W

/* Drawing area of the current render call. The frame is drawn in pieces (main.c draw_frame): every render(strip, y0, y1)
 * covers rows [y0, y1) and only the screen columns [gfx_x0, gfx_x1); one row of the buffer is gfx_stride pixels.
 * Pixel (x, y) lives at GFX_ROW(strip, y, y0)[x]. Draw nothing outside [gfx_x0, gfx_x1): that memory belongs to the
 * next row. Full-width strips (x 0..W, stride W) are the special case the code was first written for. */
extern int gfx_x0, gfx_x1, gfx_stride;
#define GFX_ROW(strip, y, y0) ((strip) + ((y) - (y0)) * gfx_stride - gfx_x0)
/* true for the first piece of a frame (per-frame work done once, in the render call that starts the frame) */
#define GFX_FIRST(y0) ((y0) == 0 && gfx_x0 == 0)

static inline int gfx_max(int a, int b) { return a > b ? a : b; }
static inline int gfx_min(int a, int b) { return a < b ? a : b; }
static inline int gfx_abs(int a) { return a < 0 ? -a : a; }

/* Mix panel-order RGB565: a = 0 -> bg, 16 -> fg */
static inline uint16_t gfx_blend(uint16_t bg, uint16_t fg, int a)
{
    if (a >= 16) {
        return fg;
    }
    if (a <= 0) {
        return bg;
    }
    const uint16_t b = UI_SWAP16(bg), f = UI_SWAP16(fg);
    const int      rb = b >> 11, gb = (b >> 5) & 0x3F, bb = b & 0x1F;
    const int      r  = rb + (((f >> 11) - rb) * a >> 4);
    const int      g  = gb + ((((f >> 5) & 0x3F) - gb) * a >> 4);
    const int      bl = bb + (((f & 0x1F) - bb) * a >> 4);
    return UI_SWAP16((uint16_t)((r << 11) | (g << 5) | bl));
}

/* Approximate signed distance (1/16 px) to a circle of radius r around the origin; exact near the edge */
static inline int gfx_d_circle(int x, int y, int r)
{
    return (x * x + y * y - r * r) / (2 * r);
}

/* Panel-order color from 8-bit channels, at run time */
static inline uint16_t gfx_rgb(int r, int g, int b)
{
    return UI_SWAP16((uint16_t)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3)));
}

/* Whole drawing area of this call in one colour */
void gfx_fill(uint16_t color, uint16_t* strip, int y0, int y1);

/* Vertical gradient over rows [ya, yb), full width: 0xRRGGBB c0 at ya to c1 at yb. Interpolated in 8 bits per
 * channel and dithered (4x4 ordered) down to RGB565, so it shows no bands */
void gfx_vgrad(int ya, int yb, uint32_t c0, uint32_t c1, uint16_t* strip, int y0, int y1);

/* Accent bar at the top edge, kept clear of the rounded corners (a short pill in the middle) */
void gfx_top_bar(uint16_t color, uint16_t* strip, int y0, int y1);

/* A frame `t` px thick along the visible screen edge, rounded like the panel's corners */
void gfx_round_frame(int t, uint16_t color, uint16_t* strip, int y0, int y1);

/* Filled disc */
void gfx_circle(float cx, float cy, float r, uint16_t color, float alpha, uint16_t* strip, int y0, int y1);

/* Line from a to b with round ends, `r` = half the thickness */
void gfx_capsule(float ax, float ay, float bx, float by, float r, uint16_t color, float alpha, uint16_t* strip, int y0,
                 int y1);

/* Solid rectangle (pixel aligned) */
void gfx_rect(int x, int y, int w, int h, uint16_t color, uint16_t* strip, int y0, int y1);

/* Filled triangle (any winding) */
void gfx_tri(float ax, float ay, float bx, float by, float cx, float cy, uint16_t color, float alpha, uint16_t* strip,
             int y0, int y1);
