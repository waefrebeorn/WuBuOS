/*
 * wubu_compositor_damage.c -- window/output damage union tracking and screenshot contract.
 */

#include "wubu_compositor_internal.h"

/* ================================================================
 * Damage / Rendering
 * ================================================================ */

/* Pending damage is the UNION of every rect added since the last
 * clear (wl_surface.damage semantics: "the new pending damage is the
 * union of old pending damage and the given rectangle"). The server
 * clears it as it repaints: wubu_*_clear_damage(). */
static void dmg_union(int *ox, int *oy, int *ow, int *oh, bool *dirty,
                      int x, int y, int w, int h) {
    if (w <= 0 || h <= 0) return;  /* empty rect damages nothing */
    if (!*dirty) {
        *ox = x; *oy = y; *ow = w; *oh = h; *dirty = true;
        return;
    }
    int x0 = *ox < x ? *ox : x;
    int y0 = *oy < y ? *oy : y;
    int x1 = *ox + *ow > x + w ? *ox + *ow : x + w;
    int y1 = *oy + *oh > y + h ? *oy + *oh : y + h;
    *ox = x0; *oy = y0; *ow = x1 - x0; *oh = y1 - y0;
}

void wubu_compositor_damage_window(WuBuCompositor *comp, WuBuWindow *win, int x, int y, int w, int h) {
    (void)comp;
    if (!win) return;
    dmg_union(&win->dmg_x, &win->dmg_y, &win->dmg_w, &win->dmg_h,
              &win->dmg_dirty, x, y, w, h);
}

void wubu_compositor_damage_output(WuBuCompositor *comp, WuBuOutput *out, int x, int y, int w, int h) {
    (void)comp;
    if (!out) return;
    dmg_union(&out->dmg_x, &out->dmg_y, &out->dmg_w, &out->dmg_h,
              &out->dmg_dirty, x, y, w, h);
}

bool wubu_window_get_damage(WuBuWindow *win, int *x, int *y, int *w, int *h) {
    if (!win || !win->dmg_dirty) return false;
    if (x) *x = win->dmg_x;
    if (y) *y = win->dmg_y;
    if (w) *w = win->dmg_w;
    if (h) *h = win->dmg_h;
    return true;
}

void wubu_window_clear_damage(WuBuWindow *win) {
    if (!win) return;
    win->dmg_dirty = false; win->dmg_w = 0; win->dmg_h = 0;
}

bool wubu_output_get_damage(WuBuOutput *out, int *x, int *y, int *w, int *h) {
    if (!out || !out->dmg_dirty) return false;
    if (x) *x = out->dmg_x;
    if (y) *y = out->dmg_y;
    if (w) *w = out->dmg_w;
    if (h) *h = out->dmg_h;
    return true;
}

void wubu_output_clear_damage(WuBuOutput *out) {
    if (!out) return;
    out->dmg_dirty = false; out->dmg_w = 0; out->dmg_h = 0;
}

int wubu_compositor_screenshot(WuBuCompositor *comp, WuBuOutput *out, void **data, size_t *size) {
    (void)comp; (void)out;
    /* Honest -1: this minimal compositor owns no framebuffer surface
     * to capture (rendering lives in the hosted/standalone paths).
     * Callers must treat -1 as "unsupported here", never as success. */
    if (data) *data = NULL;
    if (size) *size = 0;
    return -1;
}
