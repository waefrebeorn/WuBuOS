/* wm_cursor.c -- see wm_cursor.h. Pixels only: the arrow bitmap stays in vbe_draw_cursor. */
#include "wm_cursor.h"

#include <string.h>

static struct {
    bool     valid;
    int      x, y, w, h;
    uint32_t px[WMB_CURSOR_H][WMB_CURSOR_W];
} g_save;

void wm_cursor_invalidate(void) { g_save.valid = false; }

bool wm_cursor_saved_rect(int *x, int *y, int *w, int *h) {
    if (!g_save.valid) return false;
    if (x) *x = g_save.x;
    if (y) *y = g_save.y;
    if (w) *w = g_save.w;
    if (h) *h = g_save.h;
    return true;
}

void wm_cursor_save(const uint32_t *fb, int fb_w, int fb_h, int x, int y) {
    g_save.valid = false;
    if (!fb || fb_w <= 0 || fb_h <= 0) return;

    int x0 = x < 0 ? 0 : x;
    int y0 = y < 0 ? 0 : y;
    int x1 = x + WMB_CURSOR_W; if (x1 > fb_w) x1 = fb_w;
    int y1 = y + WMB_CURSOR_H; if (y1 > fb_h) y1 = fb_h;
    if (x1 <= x0 || y1 <= y0) return;          /* entirely off-screen: nothing to save */

    for (int yy = y0; yy < y1; yy++)
        for (int xx = x0; xx < x1; xx++)
            g_save.px[yy - y0][xx - x0] = fb[(size_t)yy * (size_t)fb_w + (size_t)xx];

    g_save.x = x0; g_save.y = y0;
    g_save.w = x1 - x0; g_save.h = y1 - y0;
    g_save.valid = true;
}

bool wm_cursor_restore(uint32_t *fb, int fb_w, int fb_h) {
    if (!g_save.valid || !fb) return false;
    /* The surface must still be the one the pixels came from: a resolution change invalidates. */
    if (g_save.x + g_save.w > fb_w || g_save.y + g_save.h > fb_h) { g_save.valid = false; return false; }

    for (int yy = 0; yy < g_save.h; yy++)
        for (int xx = 0; xx < g_save.w; xx++)
            fb[(size_t)(g_save.y + yy) * (size_t)fb_w + (size_t)(g_save.x + xx)] = g_save.px[yy][xx];
    return true;
}
