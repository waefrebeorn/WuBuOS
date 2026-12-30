/*
 * wubu_compositor_cursor.c -- cursor surface and hotspot observable state.
 */

#include "wubu_compositor_internal.h"

/* ================================================================
 * Cursor
 * ================================================================ */

void wubu_compositor_set_cursor(WuBuCompositor *comp, struct wlr_surface *surface, int hotspot_x, int hotspot_y) {
    if (!comp) return;
    /* Record the current cursor surface + hotspot as live state.
     * Actual pointer rendering is the hosted path's job; this module
     * tracks the request so it is observable (get_cursor below). */
    comp->cursor_surface = surface;
    comp->cursor_hotspot_x = hotspot_x;
    comp->cursor_hotspot_y = hotspot_y;
}

bool wubu_compositor_get_cursor(WuBuCompositor *comp, struct wlr_surface **surface, int *hotspot_x, int *hotspot_y) {
    if (!comp || !comp->cursor_surface) return false;
    if (surface) *surface = comp->cursor_surface;
    if (hotspot_x) *hotspot_x = comp->cursor_hotspot_x;
    if (hotspot_y) *hotspot_y = comp->cursor_hotspot_y;
    return true;
}
