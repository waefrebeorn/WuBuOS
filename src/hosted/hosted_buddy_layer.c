/* hosted_buddy_layer.c -- see the header for why the companion is a layer and not scene content. */
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "hosted_buddy_layer.h"

/* The orb module owns the geometry; declared weak so a build without the companion still links. */
extern void wubu_bonzi_orb_rect(int, int, int *, int *, int *, int *) __attribute__((weak));
extern void wubu_bonzi_draw_orb(uint32_t *, int, int) __attribute__((weak));
extern bool wubu_bonzi_is_enabled(void) __attribute__((weak));
extern void vbe_set_render_target(uint32_t *fb, int w, int h);

static uint32_t *g_save;
static size_t    g_save_cap;
static int       g_sx, g_sy, g_sw, g_sh;   /* rect the save buffer holds */
static bool      g_have_save;
static long long g_last_ms;
static int       g_fps = -1;

static int buddy_fps(void) {
    if (g_fps < 0) {
        const char *e = getenv("WUBU_BUDDY_FPS");
        g_fps = e ? atoi(e) : 8;
        if (g_fps < 1) g_fps = 1;
        if (g_fps > 60) g_fps = 60;
    }
    return g_fps;
}

void hosted_buddy_layer_invalidate(void) { g_have_save = false; }

/* Wall-clock milliseconds, without POSIX: timespec_get is C11, and a tick-driven clock is exactly
 * what made the companion's rest timeout unreachable before, so this layer refuses to borrow one. */
static long long layer_now_ms(void) {
    struct timespec ts;
    if (timespec_get(&ts, TIME_UTC) != TIME_UTC) return 0;
    return (long long)ts.tv_sec * 1000LL + ts.tv_nsec / 1000000LL;
}

static void put_back(uint32_t *target, int tw) {
    if (!g_have_save || !g_save) return;
    for (int row = 0; row < g_sh; row++)
        memcpy(target + (size_t)(g_sy + row) * (size_t)tw + (size_t)g_sx,
               g_save + (size_t)row * (size_t)g_sw, (size_t)g_sw * 4u);
}

static void save_under(uint32_t *target, int tw, int x, int y, int w, int h) {
    size_t bytes = (size_t)w * (size_t)h * 4u;
    if (bytes > g_save_cap) {
        uint32_t *p = realloc(g_save, bytes);
        if (!p) return;                 /* without a save we draw over the scene without restoring */
        g_save = p;
        g_save_cap = bytes;
    }
    for (int row = 0; row < h; row++)
        memcpy(g_save + (size_t)row * (size_t)w,
               target + (size_t)(y + row) * (size_t)tw + (size_t)x, (size_t)w * 4u);
    g_sx = x; g_sy = y; g_sw = w; g_sh = h;
    g_have_save = true;
}

bool hosted_buddy_layer_compose(uint32_t *target, int tw, int th, int rect[4]) {
    if (!target || tw <= 0 || th <= 0) return false;

    /* Whatever the last call covered goes back, whether or not the orb is due this frame: that is
     * what keeps a throttled layer from leaving a ghost. */
    put_back(target, tw);

    if (getenv("WUBU_NO_BUDDY_LAYER")) return false;
    if (!wubu_bonzi_orb_rect || !wubu_bonzi_draw_orb) return false;
    if (wubu_bonzi_is_enabled && !wubu_bonzi_is_enabled()) return false;

    long long now = layer_now_ms();
    if (g_last_ms != 0 && now - g_last_ms < 1000 / buddy_fps()) return false;

    int bx = 0, by = 0, bw = 0, bh = 0;
    wubu_bonzi_orb_rect(tw, th, &bx, &by, &bw, &bh);
    if (bw <= 0 || bh <= 0 || bx < 0 || by < 0 || bx + bw > tw || by + bh > th) return false;

    g_last_ms = now;
    save_under(target, tw, bx, by, bw, bh);
    vbe_set_render_target(target, tw, th);
    wubu_bonzi_draw_orb(target, tw, th);

    rect[0] = bx; rect[1] = by; rect[2] = bw; rect[3] = bh;
    return true;
}
