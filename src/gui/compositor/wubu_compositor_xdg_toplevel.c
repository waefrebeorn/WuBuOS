/*
 * wubu_compositor_xdg_toplevel.c -- xdg_toplevel requests, configure state and introspection.
 */

#include "wubu_compositor_internal.h"
#include <stdlib.h>
#include <string.h>

/* ---- xdg_toplevel ---- */
static void wl_xdg_toplevel_destroy_impl(struct wl_client *c, struct wl_resource *res) {
    (void)c;
    WuBuWlSurface *s = wl_resource_get_user_data(res);
    wl_xdg_unmap(s);
    wl_resource_destroy(res); /* role listener clears role fields */
}
static void wl_xdg_toplevel_set_parent_impl(struct wl_client *c, struct wl_resource *res,
                                            struct wl_resource *parent) {
    (void)c;
    WuBuWlSurface *s = wl_resource_get_user_data(res);
    if (parent) {
        if (parent == res ||
            strcmp(wl_resource_get_class(parent), "xdg_toplevel") != 0) {
            wl_resource_post_error(res, XDG_TOPLEVEL_ERROR_INVALID_PARENT,
                                   "invalid parent toplevel");
            return;
        }
    }
    s->tl_parent = parent;
}
static void wl_xdg_toplevel_set_title_impl(struct wl_client *c, struct wl_resource *res,
                                           const char *title) {
    (void)c;
    WuBuWlSurface *s = wl_resource_get_user_data(res);
    free(s->tl_title);
    s->tl_title = title ? strdup(title) : NULL;
}
static void wl_xdg_toplevel_set_app_id_impl(struct wl_client *c, struct wl_resource *res,
                                            const char *app_id) {
    (void)c;
    WuBuWlSurface *s = wl_resource_get_user_data(res);
    free(s->tl_app_id);
    s->tl_app_id = app_id ? strdup(app_id) : NULL;
}
static void wl_xdg_toplevel_noop_seat(struct wl_client *c, struct wl_resource *res,
                                      struct wl_resource *seat, uint32_t serial) {
    (void)c; (void)res; (void)seat; (void)serial;
    /* move/grab-class interactive requests: no seat/window manager
     * in this minimal module; accepted and ignored per protocol
     * allowance ("the server may ignore resize requests"). */
}
static void wl_xdg_toplevel_show_window_menu_impl(struct wl_client *c, struct wl_resource *res,
                                                  struct wl_resource *seat, uint32_t serial,
                                                  int32_t x, int32_t y) {
    (void)c; (void)res; (void)seat; (void)serial; (void)x; (void)y;
}
static void wl_xdg_toplevel_move_impl(struct wl_client *c, struct wl_resource *res,
                                      struct wl_resource *seat, uint32_t serial) {
    (void)c; (void)seat;
    WuBuWlSurface *s = wl_resource_get_user_data(res);
    if (!s || !s->comp) return;
    WuBuCompositor *comp = s->comp;
    /* Invalid serial (not the latest press on this surface): the
     * request is ignored, per protocol allowance. */
    if (serial == 0 || serial != comp->last_press_serial ||
        comp->last_press_surface != s->resource || comp->grab_mode != 0)
        return;
    comp->grab_mode = 1;
    comp->grab_surface = s->resource;
    comp->grab_ptr_x = comp->ptr_x;
    comp->grab_ptr_y = comp->ptr_y;
    comp->grab_geo_x = s->geo_x;
    comp->grab_geo_y = s->geo_y;
    comp->grab_geo_w = s->geo_w;
    comp->grab_geo_h = s->geo_h;
    comp->grab_edges = 0;
}
static void wl_xdg_toplevel_resize_impl(struct wl_client *c, struct wl_resource *res,
                                        struct wl_resource *seat, uint32_t serial,
                                        uint32_t edges) {
    (void)c; (void)seat;
    WuBuWlSurface *s = wl_resource_get_user_data(res);
    if (!s || !s->comp) return;
    WuBuCompositor *comp = s->comp;
    if (serial == 0 || serial != comp->last_press_serial ||
        comp->last_press_surface != s->resource || comp->grab_mode != 0 ||
        edges == 0 || edges > 15)
        return;
    comp->grab_mode = 2;
    comp->grab_surface = s->resource;
    comp->grab_ptr_x = comp->ptr_x;
    comp->grab_ptr_y = comp->ptr_y;
    comp->grab_geo_x = s->geo_x;
    comp->grab_geo_y = s->geo_y;
    comp->grab_geo_w = s->geo_w;
    comp->grab_geo_h = s->geo_h;
    comp->grab_edges = edges;
}
static void wl_xdg_toplevel_set_max_size_impl(struct wl_client *c, struct wl_resource *res,
                                              int32_t w, int32_t h) {
    (void)c;
    WuBuWlSurface *s = wl_resource_get_user_data(res);
    if (w < 0 || h < 0) {
        wl_resource_post_error(res, XDG_TOPLEVEL_ERROR_INVALID_SIZE, "negative size");
        return;
    }
    s->tl_max_w = w; s->tl_max_h = h;
}
static void wl_xdg_toplevel_set_min_size_impl(struct wl_client *c, struct wl_resource *res,
                                              int32_t w, int32_t h) {
    (void)c;
    WuBuWlSurface *s = wl_resource_get_user_data(res);
    if (w < 0 || h < 0) {
        wl_resource_post_error(res, XDG_TOPLEVEL_ERROR_INVALID_SIZE, "negative size");
        return;
    }
    s->tl_min_w = w; s->tl_min_h = h;
}
static void wl_xdg_toplevel_set_maximized_impl(struct wl_client *c, struct wl_resource *res) {
    (void)c;
    WuBuWlSurface *s = wl_resource_get_user_data(res);
    s->tl_maximized = 1;
    wl_xdg_send_configure(s);
}
static void wl_xdg_toplevel_unset_maximized_impl(struct wl_client *c, struct wl_resource *res) {
    (void)c;
    WuBuWlSurface *s = wl_resource_get_user_data(res);
    s->tl_maximized = 0;
    wl_xdg_send_configure(s);
}
static void wl_xdg_toplevel_set_fullscreen_impl(struct wl_client *c, struct wl_resource *res,
                                                struct wl_resource *output) {
    (void)c; (void)output;
    WuBuWlSurface *s = wl_resource_get_user_data(res);
    s->tl_fullscreen = 1;
    wl_xdg_send_configure(s);
}
static void wl_xdg_toplevel_unset_fullscreen_impl(struct wl_client *c, struct wl_resource *res) {
    (void)c;
    WuBuWlSurface *s = wl_resource_get_user_data(res);
    s->tl_fullscreen = 0;
    wl_xdg_send_configure(s);
}
static void wl_xdg_toplevel_set_minimized_impl(struct wl_client *c, struct wl_resource *res) {
    (void)c;
    WuBuWlSurface *s = wl_resource_get_user_data(res);
    wl_xdg_unmap(s);  /* minimizing unmaps the toplevel */
}

const struct xdg_toplevel_interface wl_xdg_toplevel_impl = {
    .destroy = wl_xdg_toplevel_destroy_impl,
    .set_parent = wl_xdg_toplevel_set_parent_impl,
    .set_title = wl_xdg_toplevel_set_title_impl,
    .set_app_id = wl_xdg_toplevel_set_app_id_impl,
    .show_window_menu = wl_xdg_toplevel_show_window_menu_impl,
    .move = wl_xdg_toplevel_move_impl,
    .resize = wl_xdg_toplevel_resize_impl,
    .set_max_size = wl_xdg_toplevel_set_max_size_impl,
    .set_min_size = wl_xdg_toplevel_set_min_size_impl,
    .set_maximized = wl_xdg_toplevel_set_maximized_impl,
    .unset_maximized = wl_xdg_toplevel_unset_maximized_impl,
    .set_fullscreen = wl_xdg_toplevel_set_fullscreen_impl,
    .unset_fullscreen = wl_xdg_toplevel_unset_fullscreen_impl,
    .set_minimized = wl_xdg_toplevel_set_minimized_impl,
};


bool wubu_compositor_wl_surface_get_toplevel(WuBuCompositor *comp, int index,
                                             char *title, size_t title_cap,
                                             char *app_id, size_t app_cap,
                                             int *maximized, int *fullscreen) {
    WuBuWlSurface *s = wl_surface_at(comp, index);
    if (!s || s->role != 1) return false;
    if (title && title_cap) {
        strncpy(title, s->tl_title ? s->tl_title : "", title_cap - 1);
        title[title_cap - 1] = 0;
    }
    if (app_id && app_cap) {
        strncpy(app_id, s->tl_app_id ? s->tl_app_id : "", app_cap - 1);
        app_id[app_cap - 1] = 0;
    }
    if (maximized) *maximized = s->tl_maximized;
    if (fullscreen) *fullscreen = s->tl_fullscreen;
    return true;
}

bool wubu_compositor_wl_surface_request_close(WuBuCompositor *comp, int index) {
    WuBuWlSurface *s = wl_surface_at(comp, index);
    if (!s || s->role != 1 || !s->role_resource) return false;
    xdg_toplevel_send_close(s->role_resource);
    return true;
}
