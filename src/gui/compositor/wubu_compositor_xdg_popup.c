/*
 * wubu_compositor_xdg_popup.c -- xdg_popup requests, grab dismissal and popup geometry.
 */

#include "wubu_compositor_internal.h"

/* ---- xdg_popup ---- */
static void wl_xdg_popup_destroy_impl(struct wl_client *c, struct wl_resource *res) {
    (void)c;
    WuBuWlSurface *s = wl_resource_get_user_data(res);
    if (s->current_buffer) {
        wl_buffer_send_release(s->current_buffer);
        s->current_buffer = NULL;
    }
    wl_resource_destroy(res);
}
/* Dismiss an explicit popup grab: popup_done + grab cleared. */
void wl_xdg_popup_grab_dismiss(WuBuCompositor *comp) {
    if (!comp || comp->grab_mode != 3 || !comp->grab_surface) return;
    WuBuWlSurface *s = wl_surface_from_resource(comp->grab_surface);
    comp->grab_mode = 0;
    comp->grab_surface = NULL;
    if (s && s->role_resource)
        xdg_popup_send_popup_done(s->role_resource);
}

static void wl_xdg_popup_grab_impl(struct wl_client *c, struct wl_resource *res,
                                   struct wl_resource *seat, uint32_t serial) {
    (void)c; (void)seat;
    WuBuWlSurface *s = wl_resource_get_user_data(res);
    if (!s || !s->comp) return;
    WuBuCompositor *comp = s->comp;
    if (serial == 0 || serial != comp->last_press_serial || comp->grab_mode != 0) {
        /* Denied grab: popup dismissed immediately per protocol. */
        xdg_popup_send_popup_done(res);
        return;
    }
    comp->grab_mode = 3;
    comp->grab_surface = s->resource;
    comp->grab_ptr_x = comp->ptr_x;
    comp->grab_ptr_y = comp->ptr_y;
}
static void wl_xdg_popup_reposition_impl(struct wl_client *c, struct wl_resource *res,
                                         struct wl_resource *positioner, uint32_t token) {
    (void)c;
    WuBuWlSurface *s = wl_resource_get_user_data(res);
    if (!s) return;
    if (positioner && strcmp(wl_resource_get_class(positioner), "xdg_positioner") == 0) {
        WuBuWlPositioner *p = wl_resource_get_user_data(positioner);
        if (p) wl_xdg_popup_compute(s, s->popup_parent, p);
    }
    if (wl_resource_get_version(res) >= 3)
        xdg_popup_send_repositioned(res, token);
    wl_xdg_send_configure(s);
}

const struct xdg_popup_interface wl_xdg_popup_impl = {
    .destroy = wl_xdg_popup_destroy_impl,
    .grab = wl_xdg_popup_grab_impl,
    .reposition = wl_xdg_popup_reposition_impl,
};


bool wubu_compositor_wl_surface_get_popup_geometry(WuBuCompositor *comp, int index,
                                                   int *x, int *y, int *w, int *h) {
    if (!comp) return false;
    WuBuWlSurface *s = wl_surface_at(comp, index);
    if (!s || s->role != 2) return false;
    if (x) *x = s->popup_x;
    if (y) *y = s->popup_y;
    if (w) *w = s->popup_w;
    if (h) *h = s->popup_h;
    return true;
}
