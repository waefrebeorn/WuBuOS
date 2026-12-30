/*
 * wubu_compositor_surface.c -- wl_compositor and wl_surface protocol state machine.
 */

#include "wubu_compositor_internal.h"
#include <stdlib.h>
#include <string.h>
#include <time.h>

static void wl_rect_union(int *x, int *y, int *w, int *h, bool *dirty,
                          int nx, int ny, int nw, int nh) {
    if (nw <= 0 || nh <= 0) return;
    if (!*dirty) { *x = nx; *y = ny; *w = nw; *h = nh; *dirty = true; return; }
    int x2 = *x + *w, nx2 = nx + nw;
    int y2 = *y + *h, ny2 = ny + nh;
    if (nx < *x) *x = nx;
    if (ny < *y) *y = ny;
    if (nx2 > x2) x2 = nx2;
    if (ny2 > y2) y2 = ny2;
    *w = x2 - *x;
    *h = y2 - *y;
}

static void wl_surface_on_destroy(struct wl_listener *l, void *data) {
    (void)data;
    WuBuWlSurface *s = wl_container_of(l, s, destroy_listener);
    if (s->comp) {
        if (s->comp->grab_surface == s->resource) {
            s->comp->grab_mode = 0;
            s->comp->grab_surface = NULL;
        }
        if (s->comp->last_press_surface == s->resource)
            s->comp->last_press_surface = NULL;
    }
    /* Destroy owned sub-surfaces first; each unlinks itself from the
     * (already detached) list harmlessly. */
    WuBuWlSurface *kids = s->sub_children;
    s->sub_children = NULL;
    while (kids) {
        WuBuWlSurface *next = kids->sub_next;
        kids->sub_next = NULL;
        wl_resource_destroy(kids->resource);
        kids = next;
    }
    if (s->sub_parent) {
        WuBuWlSurface **pp = &s->sub_parent->sub_children;
        while (*pp && *pp != s) pp = &(*pp)->sub_next;
        if (*pp) *pp = s->sub_next;
        s->sub_parent = NULL;
        s->sub_next = NULL;
    }
    if (s->sub_resource) wl_resource_destroy(s->sub_resource);
    if (s->sub_cached_buffer) wl_buffer_send_release(s->sub_cached_buffer);
    wl_list_remove(&s->link);
    free(s->tl_title);
    free(s->tl_app_id);
    WuBuWlCallbackNode *cb, *tmp;
    wl_list_for_each_safe(cb, tmp, &s->frame_callbacks, link) {
        wl_list_remove(&cb->link);
        wl_resource_destroy(cb->resource);
        free(cb);
    }
    free(s);
}

WuBuWlSurface *wl_surface_from_resource(struct wl_resource *res) {
    return (WuBuWlSurface *)wl_resource_get_user_data(res);
}

static void wl_surface_destroy_impl(struct wl_client *client, struct wl_resource *res) {
    WuBuWlSurface *s = wl_surface_from_resource(res);
    if (s->current_buffer) wl_buffer_send_release(s->current_buffer);
    wl_resource_destroy(res); /* destroy listener frees s */
}

static void wl_surface_attach_impl(struct wl_client *client, struct wl_resource *res,
                                   struct wl_resource *buffer,
                                   int32_t x, int32_t y) {
    (void)client;
    WuBuWlSurface *s = wl_surface_from_resource(res);
    /* xdg construction rules: no buffer before role assignment, and
     * none before the initial configure is acked. */
    if (buffer && s->xdg_resource && !s->initial_acked) {
        if (!s->role)
            wl_resource_post_error(s->xdg_resource, XDG_SURFACE_ERROR_NOT_CONSTRUCTED,
                                   "attach before role assignment");
        else
            wl_resource_post_error(s->xdg_resource, XDG_SURFACE_ERROR_UNCONFIGURED_BUFFER,
                                   "attach before initial configure ack");
        return;
    }
    s->pending_buffer = buffer;
    s->pending_buf_set = 1;
    s->pending_x = x;
    s->pending_y = y;
}

static void wl_surface_damage_impl(struct wl_client *client, struct wl_resource *res,
                                   int32_t x, int32_t y, int32_t w, int32_t h) {
    WuBuWlSurface *s = wl_surface_from_resource(res);
    wl_rect_union(&s->dmg_x, &s->dmg_y, &s->dmg_w, &s->dmg_h, &s->dmg_dirty,
                  x, y, w, h);
}

static void wl_surface_damage_buffer_impl(struct wl_client *client,
                                          struct wl_resource *res,
                                          int32_t x, int32_t y, int32_t w, int32_t h) {
    /* Buffer coordinates (no buffer object arg in this protocol
     * revision); no scale/transform conversion modeled here. */
    wl_surface_damage_impl(client, res, x, y, w, h);
}

static void wl_surface_frame_impl(struct wl_client *client, struct wl_resource *res, uint32_t callback_id) {
    WuBuWlSurface *s = wl_surface_from_resource(res);
    struct wl_resource *cb = wl_resource_create(client, &wl_callback_interface, 1, callback_id);
    if (!cb) { wl_client_post_no_memory(client); return; }
    WuBuWlCallbackNode *n = calloc(1, sizeof(*n));
    if (!n) { wl_resource_destroy(cb); wl_client_post_no_memory(client); return; }
    n->resource = cb;
    wl_list_insert(&s->frame_callbacks, &n->link);
}

static void wl_surface_set_region_snapshot(WuBuWlSurface *s, bool input,
                                           struct wl_resource *region) {
    WuBuWlRect *dst = input ? s->input_rects : s->opaque_rects;
    int *count = input ? &s->input_count : &s->opaque_count;
    *count = 0;
    if (!region) return;
    WuBuWlRegion *r = (WuBuWlRegion *)wl_resource_get_user_data(region);
    if (!r) return;
    *count = r->count;
    memcpy(dst, r->rects, sizeof(WuBuWlRect) * (size_t)r->count);
}

static void wl_surface_set_input_region_impl(struct wl_client *client, struct wl_resource *res,
                                             struct wl_resource *region) {
    wl_surface_set_region_snapshot(wl_surface_from_resource(res), true, region);
}

static void wl_surface_set_opaque_region_impl(struct wl_client *client, struct wl_resource *res,
                                              struct wl_resource *region) {
    wl_surface_set_region_snapshot(wl_surface_from_resource(res), false, region);
}

static void wl_surface_set_transform_impl(struct wl_client *client, struct wl_resource *res, int32_t transform) {
    if (transform < 0 || transform > 7) {
        wl_resource_post_error(res, WL_SURFACE_ERROR_INVALID_TRANSFORM,
                               "invalid buffer transform");
        return;
    }
    wl_surface_from_resource(res)->pending_transform = transform;
}

static void wl_surface_set_scale_impl(struct wl_client *client, struct wl_resource *res, int32_t scale) {
    if (scale < 1) {
        wl_resource_post_error(res, WL_SURFACE_ERROR_INVALID_SCALE,
                               "invalid buffer scale");
        return;
    }
    wl_surface_from_resource(res)->pending_scale = scale;
}

/* Promote pending buffer/damage/scale/transform to current state.
 * Shared by normal commits, subsurface cached-state application on
 * parent commit, and set_desync draining. */
void wl_surface_apply_commit_state(WuBuWlSurface *s) {
    if (s->pending_buf_set) {
        if (s->current_buffer && s->current_buffer != s->pending_buffer)
            wl_buffer_send_release(s->current_buffer);
        s->current_buffer = s->pending_buffer;
        s->pending_buffer = NULL;
        s->pending_buf_set = 0;
    }
    if (s->dmg_dirty) {
        s->cur_dmg_x = s->dmg_x; s->cur_dmg_y = s->dmg_y;
        s->cur_dmg_w = s->dmg_w; s->cur_dmg_h = s->dmg_h;
        s->cur_dmg_dirty = true;
        s->dmg_dirty = false; s->dmg_w = 0; s->dmg_h = 0;
        WuBuOutput *o = s->comp->output;
        if (o) wl_rect_union(&o->dmg_x, &o->dmg_y, &o->dmg_w, &o->dmg_h,
                             &o->dmg_dirty, s->cur_dmg_x, s->cur_dmg_y,
                             s->cur_dmg_w, s->cur_dmg_h);
    }
    s->buffer_scale = s->pending_scale;
    s->buffer_transform = s->pending_transform;
}

void wl_surface_fire_frame_callbacks(WuBuWlSurface *s) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    uint32_t ms = (uint32_t)(ts.tv_sec * 1000 + ts.tv_nsec / 1000000);
    WuBuWlCallbackNode *cb, *tmp;
    wl_list_for_each_safe(cb, tmp, &s->frame_callbacks, link) {
        wl_list_remove(&cb->link);
        wl_callback_send_done(cb->resource, ms);
        wl_resource_destroy(cb->resource);
        free(cb);
    }
}

static void wl_surface_commit_impl(struct wl_client *client, struct wl_resource *res) {
    (void)client;
    WuBuWlSurface *s = wl_surface_from_resource(res);
    /* Synchronized subsurface: cache buffer (damage accumulates in
     * the pending fields); applied when the parent commits. Frame
     * callbacks are held until application. */
    if (s->role == 3 && s->sub_sync) {
        if (s->pending_buf_set) {
            if (s->sub_cached_buf_set && s->sub_cached_buffer &&
                s->sub_cached_buffer != s->pending_buffer)
                wl_buffer_send_release(s->sub_cached_buffer);
            s->sub_cached_buffer = s->pending_buffer;
            s->sub_cached_buf_set = 1;
            s->pending_buffer = NULL;
            s->pending_buf_set = 0;
        }
        s->sub_cached_valid = 1;
        return;
    }
    wl_surface_apply_commit_state(s);
    /* xdg: apply committed window geometry; first commit after role
     * assignment (without buffer, per protocol) triggers the initial
     * configure sequence. */
    if (s->xdg_resource && s->role) {
        if (s->pend_geo_set) {
            s->geo_x = s->pend_geo_x; s->geo_y = s->pend_geo_y;
            s->geo_w = s->pend_geo_w; s->geo_h = s->pend_geo_h;
            s->pend_geo_set = false;
        }
        if (!s->initial_sent) {
            s->initial_sent = 1;
            wl_xdg_send_configure(s);
        }
    }
    wl_surface_fire_frame_callbacks(s);
    if (s->sub_children) wl_apply_subsurface_children(s);
}

static const struct wl_surface_interface wl_surface_impl = {
    .destroy = wl_surface_destroy_impl,
    .attach = wl_surface_attach_impl,
    .damage = wl_surface_damage_impl,
    .frame = wl_surface_frame_impl,
    .set_opaque_region = wl_surface_set_opaque_region_impl,
    .set_input_region = wl_surface_set_input_region_impl,
    .commit = wl_surface_commit_impl,
    .set_buffer_transform = wl_surface_set_transform_impl,
    .set_buffer_scale = wl_surface_set_scale_impl,
    .damage_buffer = wl_surface_damage_buffer_impl,
};

static void wl_compositor_create_surface_impl(struct wl_client *client, struct wl_resource *cres, uint32_t id) {
    WuBuCompositor *comp = (WuBuCompositor *)wl_resource_get_user_data(cres);
    uint32_t version = wl_resource_get_version(cres);
    struct wl_resource *res = wl_resource_create(client, &wl_surface_interface, version, id);
    if (!res) { wl_client_post_no_memory(client); return; }
    WuBuWlSurface *s = calloc(1, sizeof(*s));
    if (!s) { wl_resource_destroy(res); wl_client_post_no_memory(client); return; }
    s->comp = comp;
    s->resource = res;
    s->pending_scale = 1;
    s->buffer_scale = 1;
    wl_list_init(&s->frame_callbacks);
    wl_resource_set_implementation(res, &wl_surface_impl, s, NULL);
    s->destroy_listener.notify = wl_surface_on_destroy;
    wl_resource_add_destroy_listener(res, &s->destroy_listener);
    wl_list_insert(comp->wl_surfaces.prev, &s->link);
}

static const struct wl_compositor_interface wl_compositor_impl = {
    .create_surface = wl_compositor_create_surface_impl,
    .create_region = wl_compositor_create_region_impl,
};

void wl_compositor_bind(struct wl_client *client, void *data,
                               uint32_t version, uint32_t id) {
    struct wl_resource *res = wl_resource_create(client, &wl_compositor_interface, version, id);
    if (!res) { wl_client_post_no_memory(client); return; }
    wl_resource_set_implementation(res, &wl_compositor_impl, data, NULL);
}

int wubu_compositor_wl_surface_count(WuBuCompositor *comp) {
    if (!comp) return 0;
    return wl_list_length(&comp->wl_surfaces);
}

WuBuWlSurface *wl_surface_at(WuBuCompositor *comp, int index) {
    if (!comp || index < 0) return NULL;
    WuBuWlSurface *s;
    int i = 0;
    wl_list_for_each(s, &comp->wl_surfaces, link) {
        if (i++ == index) return s;
    }
    return NULL;
}


bool wubu_compositor_wl_surface_get_damage(WuBuCompositor *comp, int index,
                                           int *x, int *y, int *w, int *h) {
    WuBuWlSurface *s = wl_surface_at(comp, index);
    if (!s || !s->cur_dmg_dirty) return false;
    if (x) *x = s->cur_dmg_x;
    if (y) *y = s->cur_dmg_y;
    if (w) *w = s->cur_dmg_w;
    if (h) *h = s->cur_dmg_h;
    return true;
}

struct wl_resource *wubu_compositor_wl_surface_current_buffer(WuBuCompositor *comp, int index) {
    WuBuWlSurface *s = wl_surface_at(comp, index);
    return s ? s->current_buffer : NULL;
}

bool wubu_compositor_wl_surface_get_geometry(WuBuCompositor *comp, int index,
                                             int *x, int *y, int *w, int *h) {
    WuBuWlSurface *s = wl_surface_at(comp, index);
    if (!s) return false;
    if (x) *x = s->geo_x;
    if (y) *y = s->geo_y;
    if (w) *w = s->geo_w;
    if (h) *h = s->geo_h;
    return true;
}

int wl_surface_index_of(WuBuCompositor *comp, struct wl_resource *res) {
    if (!comp || !res) return -1;
    WuBuWlSurface *s;
    int i = 0;
    wl_list_for_each(s, &comp->wl_surfaces, link) {
        if (s->resource == res) return i;
        i++;
    }
    return -1;
}
