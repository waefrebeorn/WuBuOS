/*
 * wubu_compositor_xdg_surface.c -- xdg_surface lifecycle, configure serials and xdg_wm_base global.
 */

#include "wubu_compositor_internal.h"
#include <stdlib.h>
#include <string.h>

/* ================================================================
 * xdg_shell v2: wm_base / surface / toplevel / popup / positioner
 *
 * Configure/ack serial machine per protocol: each configure
 * sequence is stamped with a fresh serial; ack_configure(serial)
 * is valid only for the latest sent, not-yet-acked serial (acking
 * consumes it and all earlier ones). The first commit after role
 * assignment (no buffer, per protocol) triggers the initial
 * configure; attaching a buffer before that configure is acked is
 * a protocol error (enforced in wl_surface attach). Unmapping
 * (toplevel destroy / set_minimized / null-buffer commit semantics
 * for toplevel state) discards toplevel attributes and requires a
 * fresh initial commit before the next buffer.
 * Popup placement is computed from the positioner at get_popup
 * (anchor/gravity/offset + flip/slide/resize constraints against
 * the output work area) and recomputed on reposition; reactive
 * repositioning on parent changes is stored-not-modeled, as is
 * interactive move/resize (no window management in this module).
 * ================================================================ */

void wl_xdg_send_configure(WuBuWlSurface *s) {
    uint32_t serial = ++s->serial_next;
    s->serial_last = serial;
    if (s->role == 1 && s->role_resource) {
        struct wl_array states;
        wl_array_init(&states);
        uint32_t *slot;
        if (s->tl_maximized && (slot = wl_array_add(&states, sizeof(uint32_t))))
            *slot = XDG_TOPLEVEL_STATE_MAXIMIZED;
        if (s->tl_fullscreen && (slot = wl_array_add(&states, sizeof(uint32_t))))
            *slot = XDG_TOPLEVEL_STATE_FULLSCREEN;
        xdg_toplevel_send_configure(s->role_resource, 0, 0, &states);
        wl_array_release(&states);
    } else if (s->role == 2 && s->role_resource) {
        xdg_popup_send_configure(s->role_resource, 0, 0, s->popup_w, s->popup_h);
    }
    xdg_surface_send_configure(s->xdg_resource, serial);
}

void wl_xdg_unmap(WuBuWlSurface *s) {
    if (s->current_buffer) {
        wl_buffer_send_release(s->current_buffer);
        s->current_buffer = NULL;
    }
    /* Popups parented to this surface are dismissed with it. */
    if (s->comp) {
        WuBuWlSurface *o;
        wl_list_for_each(o, &s->comp->wl_surfaces, link) {
            if (o->popup_parent == s && o->role == 2 && o->role_resource)
                xdg_popup_send_popup_done(o->role_resource);
        }
        if (s->comp->grab_mode == 3 && s->comp->grab_surface) {
            WuBuWlSurface *gs = wl_surface_from_resource(s->comp->grab_surface);
            if (gs && gs->popup_parent == s) {
                s->comp->grab_mode = 0;
                s->comp->grab_surface = NULL;
            }
        }
    }
    free(s->tl_title); s->tl_title = NULL;
    free(s->tl_app_id); s->tl_app_id = NULL;
    s->tl_maximized = 0;
    s->tl_fullscreen = 0;
    s->geo_x = s->geo_y = s->geo_w = s->geo_h = 0;
    s->pend_geo_set = false;
    s->initial_sent = 0;
    s->initial_acked = 0;
}

static void wl_xdg_on_destroy(struct wl_listener *l, void *d) {
    (void)d;
    WuBuWlSurface *s = wl_container_of(l, s, xdg_destroy_listener);
    s->xdg_resource = NULL;
}

static void wl_xdg_role_on_destroy(struct wl_listener *l, void *d) {
    (void)d;
    WuBuWlSurface *s = wl_container_of(l, s, role_destroy_listener);
    s->role = 0;
    s->role_resource = NULL;
}

/* ---- xdg_surface ---- */
static void wl_xdg_surface_destroy_impl(struct wl_client *c, struct wl_resource *res) {
    (void)c;
    WuBuWlSurface *s = wl_resource_get_user_data(res);
    if (s->role_resource) {
        wl_resource_post_error(res, XDG_SURFACE_ERROR_DEFUNCT_ROLE_OBJECT,
                               "xdg_surface destroyed before role object");
        return;
    }
    wl_resource_destroy(res); /* xdg listener nulls s->xdg_resource */
}

static int wl_xdg_assign_role(WuBuWlSurface *s, struct wl_client *client,
                              struct wl_resource *xres, uint32_t id,
                              const struct wl_interface *iface, int role) {
    struct wl_resource *rres = wl_resource_create(client, iface,
                                                  wl_resource_get_version(xres), id);
    if (!rres) { wl_client_post_no_memory(client); return 0; }
    const void *impl = (role == 1) ? (const void *)&wl_xdg_toplevel_impl
                                   : (const void *)&wl_xdg_popup_impl;
    wl_resource_set_implementation(rres, impl, s, NULL);
    s->role = role;
    s->role_resource = rres;
    s->role_destroy_listener.notify = wl_xdg_role_on_destroy;
    wl_resource_add_destroy_listener(rres, &s->role_destroy_listener);
    return 1;
}

static void wl_xdg_surface_get_toplevel_impl(struct wl_client *c, struct wl_resource *res,
                                             uint32_t id) {
    WuBuWlSurface *s = wl_resource_get_user_data(res);
    if (s->role) {
        wl_resource_post_error(res, XDG_SURFACE_ERROR_ALREADY_CONSTRUCTED,
                               "role already assigned");
        return;
    }
    wl_xdg_assign_role(s, c, res, id, &xdg_toplevel_interface, 1);
}

static void wl_xdg_surface_get_popup_impl(struct wl_client *c, struct wl_resource *res,
                                          uint32_t id, struct wl_resource *parent,
                                          struct wl_resource *positioner) {
    WuBuWlSurface *s = wl_resource_get_user_data(res);
    WuBuWlSurface *par = (parent && strcmp(wl_resource_get_class(parent), "xdg_surface") == 0)
                             ? wl_surface_from_resource(parent) : NULL;
    if (s->role) {
        wl_resource_post_error(res, XDG_SURFACE_ERROR_ALREADY_CONSTRUCTED,
                               "role already assigned");
        return;
    }
    s->popup_parent = par;
    s->popup_w = 0;
    s->popup_h = 0;
    s->popup_x = 0;
    s->popup_y = 0;
    if (positioner && strcmp(wl_resource_get_class(positioner), "xdg_positioner") == 0) {
        WuBuWlPositioner *p = wl_resource_get_user_data(positioner);
        if (p) wl_xdg_popup_compute(s, par, p);
    }
    wl_xdg_assign_role(s, c, res, id, &xdg_popup_interface, 2);
}

static void wl_xdg_surface_set_window_geometry_impl(struct wl_client *c, struct wl_resource *res,
                                                    int32_t x, int32_t y, int32_t w, int32_t h) {
    (void)c;
    WuBuWlSurface *s = wl_resource_get_user_data(res);
    if (!s->role) {
        wl_resource_post_error(res, XDG_SURFACE_ERROR_NOT_CONSTRUCTED,
                               "role must be assigned before set_window_geometry");
        return;
    }
    if (w <= 0 || h <= 0) {
        wl_resource_post_error(res, XDG_SURFACE_ERROR_INVALID_SIZE,
                               "window geometry size must be positive");
        return;
    }
    s->pend_geo_x = x; s->pend_geo_y = y;
    s->pend_geo_w = w; s->pend_geo_h = h;
    s->pend_geo_set = true;
}

static void wl_xdg_surface_ack_configure_impl(struct wl_client *c, struct wl_resource *res,
                                              uint32_t serial) {
    (void)c;
    WuBuWlSurface *s = wl_resource_get_user_data(res);
    if (serial != s->serial_last || serial <= s->serial_acked) {
        wl_resource_post_error(res, XDG_SURFACE_ERROR_INVALID_SERIAL,
                               "invalid configure serial");
        return;
    }
    s->serial_acked = serial;
    if (!s->initial_acked) s->initial_acked = 1;
}

static const struct xdg_surface_interface wl_xdg_surface_impl = {
    .destroy = wl_xdg_surface_destroy_impl,
    .get_toplevel = wl_xdg_surface_get_toplevel_impl,
    .get_popup = wl_xdg_surface_get_popup_impl,
    .set_window_geometry = wl_xdg_surface_set_window_geometry_impl,
    .ack_configure = wl_xdg_surface_ack_configure_impl,
};

/* ---- xdg_wm_base ---- */
static void wl_xdg_wm_base_destroy_impl(struct wl_client *c, struct wl_resource *res) {
    (void)c;
    WuBuCompositor *comp = wl_resource_get_user_data(res);
    WuBuWlSurface *s;
    wl_list_for_each(s, &comp->wl_surfaces, link) {
        if (s->xdg_resource) {
            wl_resource_post_error(res, XDG_WM_BASE_ERROR_DEFUNCT_SURFACES,
                                   "xdg_wm_base destroyed with live xdg_surfaces");
            return;
        }
    }
    wl_resource_destroy(res);
}

static void wl_xdg_wm_base_create_positioner_impl(struct wl_client *c, struct wl_resource *res,
                                                  uint32_t id) {
    struct wl_resource *pres = wl_resource_create(c, &xdg_positioner_interface,
                                                  wl_resource_get_version(res), id);
    if (!pres) { wl_client_post_no_memory(c); return; }
    WuBuWlPositioner *p = calloc(1, sizeof(*p));
    if (!p) { wl_resource_destroy(pres); wl_client_post_no_memory(c); return; }
    p->resource = pres;
    wl_resource_set_implementation(pres, &wl_positioner_impl, p, NULL);
    p->destroy_listener.notify = wl_positioner_on_destroy;
    wl_resource_add_destroy_listener(pres, &p->destroy_listener);
}

static void wl_xdg_wm_base_get_xdg_surface_impl(struct wl_client *c, struct wl_resource *res,
                                                uint32_t id, struct wl_resource *surface) {
    WuBuWlSurface *s = wl_surface_from_resource(surface);
    struct wl_resource *xres = wl_resource_create(c, &xdg_surface_interface,
                                                  wl_resource_get_version(res), id);
    if (!xres) { wl_client_post_no_memory(c); return; }
    if (s->xdg_resource) {
        wl_resource_post_error(xres, XDG_SURFACE_ERROR_ALREADY_CONSTRUCTED,
                               "wl_surface already has an xdg_surface");
        wl_resource_destroy(xres);
        return;
    }
    wl_resource_set_implementation(xres, &wl_xdg_surface_impl, s, NULL);
    s->xdg_resource = xres;
    s->xdg_destroy_listener.notify = wl_xdg_on_destroy;
    wl_resource_add_destroy_listener(xres, &s->xdg_destroy_listener);
}

static void wl_xdg_wm_base_pong_impl(struct wl_client *c, struct wl_resource *res,
                                     uint32_t serial) {
    (void)c; (void)res; (void)serial;  /* liveness reply accepted */
}

static const struct xdg_wm_base_interface wl_xdg_wm_base_impl = {
    .destroy = wl_xdg_wm_base_destroy_impl,
    .create_positioner = wl_xdg_wm_base_create_positioner_impl,
    .get_xdg_surface = wl_xdg_wm_base_get_xdg_surface_impl,
    .pong = wl_xdg_wm_base_pong_impl,
};

void wl_xdg_wm_base_bind(struct wl_client *client, void *data,
                                uint32_t version, uint32_t id) {
    struct wl_resource *res = wl_resource_create(client, &xdg_wm_base_interface, version, id);
    if (!res) { wl_client_post_no_memory(client); return; }
    wl_resource_set_implementation(res, &wl_xdg_wm_base_impl, data, NULL);
}

/* Protocol-surface introspection (creation-order indexes). */
