#include "zh.h"

#include "gfx.h"
#include "zh_texts.h"

int zh_width(int id) { return zh_bitmaps[id].w; }
int zh_height(int id) { return zh_bitmaps[id].h; }

void zh_draw(int id, int x, int y, uint16_t color, uint16_t* strip, int y0, int y1)
{
    const zh_bitmap_t* b = &zh_bitmaps[id];
    for (int yy = gfx_max(y, y0); yy < gfx_min(y + b->h, y1); yy++) {
        const uint8_t* a   = b->a + (yy - y) * b->w;
        uint16_t*      row = strip + (yy - y0) * GFX_W;
        for (int xx = 0; xx < b->w; xx++) {
            const int px = x + xx;
            if (a[xx] && px >= 0 && px < GFX_W) {
                row[px] = gfx_blend(row[px], color, a[xx]);
            }
        }
    }
}

void zh_draw_center(int id, int cx, int cy, uint16_t color, uint16_t* strip, int y0, int y1)
{
    zh_draw(id, cx - zh_bitmaps[id].w / 2, cy - zh_bitmaps[id].h / 2, color, strip, y0, y1);
}
