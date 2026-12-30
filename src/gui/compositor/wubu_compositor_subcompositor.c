/*
 * wubu_compositor_subcompositor.c -- wl_subcompositor and wl_subsurface role, sync cache and stacking.
 */

#include "wubu_compositor_internal.h"
#include <stdlib.h>

static void wl_subsurface_on_destroy(struct wl_listener *l, void *data) {
    (void)data;
    WuBuWlSurface *s = wl_container_of(l, s, sub_destroy_listener);
    s->sub_resource = NULL;
    if (s->role == 3) {
        if (s->sub_parent) {
            WuBuWlSurface **pp = &s->sub_parent->sub_children;
            while (*pp && *pp != s) pp = &(*pp)->sub_next;
            if (*pp) *pp = s->sub_next;
            s->sub_parent = NULL;
            s->sub_next = NULL;
        }
        if (s->sub_cached_buffer) {
            wl_buffer_send_release(s->sub_cached_buffer);
            s->sub_cached_buffer = NULL;
        }
        s->sub_cached_buf_set = 0;
        s->sub_cached_valid = 0;
        s->sub_pend_pos = 0;
        s->sub_pend_place = 0;
        s->role = 0;
    }
}

/* Parent state applied: apply each child's pending subsurface state
 * (position, restack) and, for synchronized children, their cached
 * commit (recursively for their own children). Desynchronized
 * children's cached state applies at their own commits instead. */
void wl_apply_subsurface_children(WuBuWlSurface *parent) {
    WuBuWlSurface *ch;
    for (ch = parent->sub_children; ch; ch = ch->sub_next) {
        if (ch->sub_pend_pos) {
            ch->sub_x = ch->sub_pend_x;
            ch->sub_y = ch->sub_pend_y;
            ch->sub_pend_pos = 0;
        }
        if (ch->sub_cached_valid && ch->sub_sync) {
            if (ch->sub_cached_buf_set) {
                ch->pending_buffer = ch->sub_cached_buffer;
                ch->pending_buf_set = 1;
                ch->sub_cached_buffer = NULL;
                ch->sub_cached_buf_set = 0;
            }
            ch->sub_cached_valid = 0;
            wl_surface_apply_commit_state(ch);
            wl_surface_fire_frame_callbacks(ch);
            wl_apply_subsurface_children(ch);
        }
    }
    /* Pending restacks (list mutation pass; sibling==parent means
     * just above the parent surface = bottom of the sub stack;
     * below-parent is not representable among siblings and also
     * lands at the bottom -- documented divergence). */
    for (ch = parent->sub_children; ch; ) {
        WuBuWlSurface *next = ch->sub_next;
        if (ch->sub_pend_place && ch->sub_pend_sibling) {
            WuBuWlSurface *sib = ch->sub_pend_sibling;
            int above = ch->sub_pend_above;
            ch->sub_pend_place = 0;
            ch->sub_pend_sibling = NULL;
            WuBuWlSurface **pp = &parent->sub_children;
            while (*pp && *pp != ch) pp = &(*pp)->sub_next;
            if (*pp) *pp = ch->sub_next;
            ch->sub_next = NULL;
            if (sib == parent) {
                ch->sub_next = parent->sub_children;
                parent->sub_children = ch;
            } else if (above) {
                ch->sub_next = sib->sub_next;
                sib->sub_next = ch;
            } else {
                WuBuWlSurface **sp = &parent->sub_children;
                while (*sp && *sp != sib) sp = &(*sp)->sub_next;
                if (*sp) { ch->sub_next = sib; *sp = ch; }
            }
        }
        ch = next;
    }
}

/* ================================================================
 * wl_subcompositor / wl_subsurface (v1 global)
 *
 * get_subsurface assigns role 3; child==parent is bad_surface on
 * wl_subcompositor, an already-roled surface is ALREADY_CONSTRUCTED
 * on wl_surface. Position and stacking are double-buffered pending
 * state applied at parent commit; sync/desync toggles are immediate
 * (set_desync drains cached state per protocol). Destroying the
 * wl_subsurface object removes the role (surface persists).
 * ================================================================ */

/* wl_surface already_constructed error value (5 on the wire; the
 * named constant is absent in this libwayland header revision). */
#define WUBU_WL_SURFACE_ERROR_ALREADY_CONSTRUCTED 5

static void wl_subsurface_destroy_impl(struct wl_client *c, struct wl_resource *res) {
    (void)c;
    wl_resource_destroy(res); /* destroy listener detaches the role */
}

static void wl_subsurface_set_position_impl(struct wl_client *c, struct wl_resource *res,
                                            int32_t x, int32_t y) {
    (void)c;
    WuBuWlSurface *s = wl_surface_from_resource(res);
    if (!s) return;
    s->sub_pend_x = x;
    s->sub_pend_y = y;
    s->sub_pend_pos = 1;
}

static int wl_subsurface_sibling(WuBuWlSurface *s, struct wl_resource *sibres,
                                 WuBuWlSurface **out) {
    WuBuWlSurface *parent = s->sub_parent;
    WuBuWlSurface *sib = sibres ? wl_surface_from_resource(sibres) : NULL;
    if (!parent || !sib || sib == s) return 0;
    if (sib == parent) { *out = parent; return 1; }
    for (WuBuWlSurface *ch = parent->sub_children; ch; ch = ch->sub_next)
        if (ch == sib) { *out = sib; return 1; }
    return 0;
}

static void wl_subsurface_place_impl(struct wl_client *c, struct wl_resource *res,
                                     struct wl_resource *sibling, int above) {
    (void)c;
    WuBuWlSurface *s = wl_surface_from_resource(res);
    WuBuWlSurface *sib = NULL;
    if (!s || !wl_subsurface_sibling(s, sibling, &sib)) {
        wl_resource_post_error(res, WL_SUBSURFACE_ERROR_BAD_SURFACE,
                               "sibling is not the parent or a sibling subsurface");
        return;
    }
    s->sub_pend_sibling = sib;
    s->sub_pend_above = above;
    s->sub_pend_place = 1;
}

static void wl_subsurface_place_above_impl(struct wl_client *c, struct wl_resource *res,
                                           struct wl_resource *sibling) {
    wl_subsurface_place_impl(c, res, sibling, 1);
}
static void wl_subsurface_place_below_impl(struct wl_client *c, struct wl_resource *res,
                                           struct wl_resource *sibling) {
    wl_subsurface_place_impl(c, res, sibling, 0);
}

static void wl_subsurface_set_sync_impl(struct wl_client *c, struct wl_resource *res) {
    (void)c;
    WuBuWlSurface *s = wl_surface_from_resource(res);
    if (s) s->sub_sync = 1;
}

static void wl_subsurface_set_desync_impl(struct wl_client *c, struct wl_resource *res) {
    (void)c;
    WuBuWlSurface *s = wl_surface_from_resource(res);
    if (!s) return;
    s->sub_sync = 0;
    if (s->sub_cached_valid) {
        if (s->sub_cached_buf_set) {
            if (!s->pending_buf_set) {
                s->pending_buffer = s->sub_cached_buffer;
                s->pending_buf_set = 1;
            } else if (s->sub_cached_buffer) {
                wl_buffer_send_release(s->sub_cached_buffer);
            }
            s->sub_cached_buffer = NULL;
            s->sub_cached_buf_set = 0;
        }
        s->sub_cached_valid = 0;
        wl_surface_apply_commit_state(s);
        wl_surface_fire_frame_callbacks(s);
        if (s->sub_children) wl_apply_subsurface_children(s);
    }
}

static const struct wl_subsurface_interface wl_subsurface_impl = {
    .destroy = wl_subsurface_destroy_impl,
    .set_position = wl_subsurface_set_position_impl,
    .place_above = wl_subsurface_place_above_impl,
    .place_below = wl_subsurface_place_below_impl,
    .set_sync = wl_subsurface_set_sync_impl,
    .set_desync = wl_subsurface_set_desync_impl,
};

static void wl_subcompositor_destroy_impl(struct wl_client *c, struct wl_resource *res) {
    (void)c;
    wl_resource_destroy(res);
}

static void wl_subcompositor_get_subsurface_impl(struct wl_client *c, struct wl_resource *res,
                                                 uint32_t id,
                                                 struct wl_resource *surface,
                                                 struct wl_resource *parent) {
    WuBuWlSurface *child = wl_surface_from_resource(surface);
    WuBuWlSurface *par = wl_surface_from_resource(parent);
    if (!child || !par) return;
    if (child == par) {
        wl_resource_post_error(res, WL_SUBCOMPOSITOR_ERROR_BAD_SURFACE,
                               "subsurface is its own parent");
        return;
    }
    if (child->role) {
        wl_resource_post_error(surface, WUBU_WL_SURFACE_ERROR_ALREADY_CONSTRUCTED,
                               "surface already has a role");
        return;
    }
    struct wl_resource *subres = wl_resource_create(c, &wl_subsurface_interface,
                                                    wl_resource_get_version(res), id);
    if (!subres) { wl_client_post_no_memory(c); return; }
    wl_resource_set_implementation(subres, &wl_subsurface_impl, child, NULL);
    child->role = 3;
    child->sub_sync = 1;
    child->sub_parent = par;
    child->sub_resource = subres;
    child->sub_destroy_listener.notify = wl_subsurface_on_destroy;
    wl_resource_add_destroy_listener(subres, &child->sub_destroy_listener);
    child->sub_next = NULL;
    WuBuWlSurface **pp = &par->sub_children; /* append on top */
    while (*pp) pp = &(*pp)->sub_next;
    *pp = child;
}

static const struct wl_subcompositor_interface wl_subcompositor_impl = {
    .destroy = wl_subcompositor_destroy_impl,
    .get_subsurface = wl_subcompositor_get_subsurface_impl,
};

void wl_subcompositor_bind(struct wl_client *client, void *data,
                                  uint32_t version, uint32_t id) {
    struct wl_resource *res = wl_resource_create(client, &wl_subcompositor_interface,
                                                 version, id);
    if (!res) { wl_client_post_no_memory(client); return; }
    wl_resource_set_implementation(res, &wl_subcompositor_impl, data, NULL);
}

bool wubu_compositor_wl_surface_get_subsurface(WuBuCompositor *comp, int index,
                                               int *parent_index, int *x, int *y) {
    if (!comp) return false;
    WuBuWlSurface *s = wl_surface_at(comp, index);
    if (!s || s->role != 3 || !s->sub_parent) return false;
    int pi = wl_surface_index_of(comp, s->sub_parent->resource);
    if (pi < 0) return false;
    if (parent_index) *parent_index = pi;
    if (x) *x = s->sub_x;
    if (y) *y = s->sub_y;
    return true;
}

int wubu_compositor_wl_surface_get_subsurface_order(WuBuCompositor *comp, int parent_index,
                                                    int *indices, int max) {
    if (!comp) return -1;
    WuBuWlSurface *parent = wl_surface_at(comp, parent_index);
    if (!parent) return -1;
    int n = 0;
    for (WuBuWlSurface *ch = parent->sub_children; ch; ch = ch->sub_next) {
        if (indices && n < max)
            indices[n] = wl_surface_index_of(comp, ch->resource);
        n++;
    }
    return n;
}
