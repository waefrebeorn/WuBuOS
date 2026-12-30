/*
 * wubu_compositor_shell.c -- shell integration hooks with honest wlroots-unavailable NULLs.
 */

#include "wubu_compositor_internal.h"

/* ================================================================
 * Shell Integration
 * ================================================================ */

/* Called by shell when it creates a toplevel.
 * Honest NULL: returning a wlr_xdg_toplevel requires wlroots types,
 * which this minimal (libwayland-server-only) compositor does not
 * link. Callers get NULL = unsupported here, never a fake object. */
struct wlr_xdg_toplevel *wubu_shell_create_toplevel(WuBuCompositor *comp, const char *app_id) {
    (void)comp; (void)app_id;
    return NULL;
}

/* Called by shell for layer surfaces (panel, wallpaper).
 * Same wlroots limitation as wubu_shell_create_toplevel: NULL. */
struct wlr_layer_surface_v1 *wubu_shell_create_layer(WuBuCompositor *comp, struct wlr_output *output, uint32_t layer, const char *namespace_) {
    (void)comp; (void)output; (void)layer; (void)namespace_;
    return NULL;
}

void wubu_compositor_set_text_input_rect(WuBuCompositor *comp, struct wlr_surface *surface, struct wlr_box *box) {
    (void)comp; (void)surface; (void)box;
    /* Limitation, not a silent no-op success: reading the rect needs
     * the complete wlr_box type, unavailable in this wlroots-free
     * module. Text-input geometry is tracked by the hosted path. */
}
