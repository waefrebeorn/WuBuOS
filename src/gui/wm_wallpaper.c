/* wm_wallpaper.c -- see wm_wallpaper.h. Split out of wm_layout.c: "the wallpaper layer and its
 * cache key" is one concern, and the layout unit was past the line budget carrying it. */
#include <stdlib.h>
#include <string.h>

#include "wm.h"
#include "wm_internal.h"
#include "wm_wallpaper.h"
#include "vbe.h"

static uint32_t *wp_cache;
static int wp_cache_w, wp_cache_h, wp_cache_task_h;
static const uint32_t *wp_cache_src;
static int wp_cache_sw, wp_cache_sh, wp_cache_mode;
static uint32_t wp_cache_bg;

static int wallpaper_clip_is_full(int fb_w, int fb_h) {
    int x = 0, y = 0, w = 0, h = 0;
    vbe_get_clip(&x, &y, &w, &h);
    /* Zero size means no clip rect is active (the hosted target switch leaves
     * it cleared), which is the same thing as a full-surface clip. */
    if (w <= 0 || h <= 0) return 1;
    return x == 0 && y == 0 && w >= fb_w && h >= fb_h;
}

int wm_wallpaper_cache_hit(int fb_w, int fb_h, int task_h) {
    if (!wp_cache || wp_cache_w != fb_w || wp_cache_h != fb_h) return 0;
    if (wp_cache_task_h != task_h || wp_cache_src != g_dwm.wallpaper) return 0;
    if (wp_cache_sw != g_dwm.wallpaper_w || wp_cache_sh != g_dwm.wallpaper_h) return 0;
    if (wp_cache_mode != g_dwm.wallpaper_mode) return 0;
    if (wp_cache_bg != tc()->desktop_bg) return 0;
    /* The cache is valid for a PARTIAL clip too: wm_wallpaper_cache_blit copies only the clip span,
     * and the cache already holds the whole layer. Refusing the cache unless the clip was full meant
     * every scissored frame regenerated the wallpaper procedurally -- measured 9 ms of a 17.5 ms
     * scissored frame, i.e. the entire reason the region path lost to a full redraw. Only STORING
     * needs a full-surface snapshot. */
    return 1;
}

void wm_wallpaper_cache_blit(int fb_w, int fb_h) {
    /* A row-at-a-time memcpy of the whole layer is the single biggest way to break a scissored
     * region repaint: it rewrites every pixel of the desktop, including the parts the caller
     * promised not to touch (measured: 235k px escaping one window-move repaint). Copy the clip
     * span instead. */
    int cx = 0, cy = 0, cw = 0, ch = 0;
    vbe_get_clip(&cx, &cy, &cw, &ch);
    int x0 = 0, x1 = fb_w, y0 = 0, y1 = fb_h;
    if (cw > 0 && ch > 0) {
        x0 = cx < 0 ? 0 : cx;
        y0 = cy < 0 ? 0 : cy;
        x1 = cx + cw > fb_w ? fb_w : cx + cw;
        y1 = cy + ch > fb_h ? fb_h : cy + ch;
    }
    for (int y = y0; y < y1; y++) {
        uint32_t *dst = vbe_scanline(y);
        if (!dst) return;
        memcpy(dst + x0, wp_cache + (size_t)y * (size_t)fb_w + (size_t)x0,
               (size_t)(x1 - x0) * 4u);
    }
}

void wm_wallpaper_cache_store(int fb_w, int fb_h, int task_h) {
    /* Never capture a clipped repaint: the snapshot must be the whole layer. */
    if (!wallpaper_clip_is_full(fb_w, fb_h)) return;
    if (!wp_cache || wp_cache_w != fb_w || wp_cache_h != fb_h) {
        free(wp_cache);
        wp_cache = (uint32_t *)malloc((size_t)fb_w * (size_t)fb_h * 4u);
        if (!wp_cache) { wp_cache_w = wp_cache_h = 0; return; }
        wp_cache_w = fb_w;
        wp_cache_h = fb_h;
    }
    for (int y = 0; y < fb_h; y++) {
        const uint32_t *src = vbe_scanline(y);
        if (!src) return;
        memcpy(wp_cache + (size_t)y * (size_t)fb_w, src, (size_t)fb_w * 4u);
    }
    wp_cache_task_h = task_h;
    wp_cache_src = g_dwm.wallpaper;
    wp_cache_sw = g_dwm.wallpaper_w;
    wp_cache_sh = g_dwm.wallpaper_h;
    wp_cache_mode = g_dwm.wallpaper_mode;
    wp_cache_bg = tc()->desktop_bg;
}


