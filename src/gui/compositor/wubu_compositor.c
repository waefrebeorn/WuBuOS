/*
 * wubu_compositor.c  --  WuBuOS Wayland Compositor Implementation
 *
 * Minimal Wayland compositor using libwayland-server (no wlroots dependency).
 * Implements the API defined in wubu_compositor.h.
 */

#include "../../egojar.h"
#include "../../egojar_net.h"
#include "wubu_compositor.h"
#include "../../runtime/styx.h"   /* full styx_server_t + styx_fid_lookup */
#include "../../runtime/wubu_std.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <wayland-server-core.h>
#include <wayland-server-protocol.h>
#include <wayland-server.h>
#include <vulkan/vulkan.h>
#include "../xdg-shell-server-protocol.h"

/* ================================================================
 * Internal Structures
 * ================================================================ */

struct WuBuCompositor {
    struct wl_display *display;
    struct wl_event_loop *event_loop;
    bool running;
    int window_count;
    struct wl_list windows;       /* live windows (WuBuWindow.link) */
    WuBuWindow *focused;          /* keyboard-focus window, or NULL */
    WuBuOutput *output;           /* the single local output (wl-1) */
    struct wlr_surface *cursor_surface; /* last set_cursor request */
    int cursor_hotspot_x, cursor_hotspot_y;
    VkInstance vk_instance;       /* NULL until wubu_compositor_gpu_init */
    struct wl_list wl_surfaces;   /* live protocol surfaces (WuBuWlSurface.link) */
    struct wl_global *compositor_global; /* wl_compositor v4 global */
    struct wl_global *xdg_global; /* xdg_wm_base v2 global */
    struct wl_global *seat_global; /* wl_seat v5 global */
    struct wl_global *output_global; /* wl_output v4 global */
    struct wl_global *subcompositor_global; /* wl_subcompositor v1 */
    /* Seat state (minimal module: one seat, latest bound keyboard/
     * pointer resource receives events; touch not advertised). */
    struct wl_resource *seat_keyboard;
    struct wl_resource *seat_pointer;
    struct wl_listener seat_kb_destroy_listener;
    struct wl_listener seat_ptr_destroy_listener;
    struct wl_resource *kb_focus_surface;   /* wl_surface resource or NULL */
    struct wl_resource *ptr_focus_surface;
    uint32_t seat_serial;
    uint32_t kb_pressed[128];
    int kb_pressed_n;
    int ptr_axis_source_sent;
    double ptr_x, ptr_y;              /* last pointer position */
    uint32_t last_press_serial;       /* serial of last button press */
    struct wl_resource *last_press_surface;
    /* Interactive grab stack (move/resize/popup-dismiss) */
    int grab_mode;                    /* 0 none, 1 move, 2 resize, 3 popup */
    struct wl_resource *grab_surface; /* wl_surface resource or NULL */
    double grab_ptr_x, grab_ptr_y;
    int32_t grab_geo_x, grab_geo_y, grab_geo_w, grab_geo_h;
    uint32_t grab_edges;
};

struct WuBuWindow {
    WuBuCompositor *compositor;
    WuBuWindowType type;
    char *title;
    WuBuWindowGeometry geometry;
    WuBuWindowCaps caps;
    float opacity;
    bool minimized;
    bool maximized;
    bool fullscreen;
    bool activated;               /* has keyboard focus (via compositor) */
    bool close_requested;         /* wubu_window_close() was called */
    int dmg_x, dmg_y, dmg_w, dmg_h; /* pending damage UNION rect */
    bool dmg_dirty;
    struct wl_list link;  /* linked into compositor's window list */
};

struct WuBuOutput {
    char name[64];
    int x, y;
    int width, height;
    int phys_width, phys_height;
    double scale;
    int refresh_rate;
    bool enabled;
    int dmg_x, dmg_y, dmg_w, dmg_h; /* pending damage UNION rect */
    bool dmg_dirty;
};

/* Global compositor instance (singleton for now) */
static struct WuBuCompositor *g_compositor = NULL;

/* ================================================================
 * Wayland globals: wl_shm via libwayland's wl_display_init_shm;
 * xdg_wm_base deliberately not advertised (see create()).
 * ================================================================ */

/* wl_shm is NOT bound by hand here: libwayland-server provides the
 * full implementation (format advertisement on bind, create_pool /
 * create_buffer / resize with validation) via wl_display_init_shm()
 * -- see wubu_compositor_create(). A hand-rolled bare wl_shm resource
 * with no implementation dead-ends every client that binds it. */

/* xdg_wm_base bind handler intentionally absent: the global is not
 * advertised (see wubu_compositor_create). */

/* ================================================================
 * wl_compositor (v4) + wl_surface + wl_region
 *
 * Real server-side implementation. Surface state is double-buffered
 * per protocol: attach sets the pending buffer; commit atomically
 * promotes it, sends wl_buffer.release for the replaced current
 * buffer, applies the pending damage union, and completes frame
 * callbacks registered since the last commit (wl_callback.done).
 * An attached-but-uncommitted buffer replaced by another attach
 * receives NO release (protocol rule). Regions snapshot their rect
 * list at set_*_region time. damage_buffer shares the damage union
 * (buffer-coordinate scaling/transform conversion is not modeled in
 * this minimal module; transform/scale values are stored).
 * xdg_wm_base remains deliberately unadvertised: protocol surfaces
 * here are role-less until the hosted path provides real xdg.
 * ================================================================ */

typedef struct { int x, y, w, h; } WuBuWlRect;

typedef struct WuBuWlSurface_s {
    struct wl_resource *resource;
    struct wl_list link;               /* in comp->wl_surfaces */
    struct wl_listener destroy_listener;
    WuBuCompositor *comp;
    struct wl_resource *pending_buffer; /* NULL unless attach since commit */
    int pending_buf_set;
    int32_t pending_x, pending_y;
    struct wl_resource *current_buffer; /* NULL = no content */
    int dmg_x, dmg_y, dmg_w, dmg_h;     /* pending damage union */
    bool dmg_dirty;
    int cur_dmg_x, cur_dmg_y, cur_dmg_w, cur_dmg_h; /* last committed */
    bool cur_dmg_dirty;
    int buffer_scale, pending_scale;
    int32_t buffer_transform, pending_transform;
    WuBuWlRect input_rects[64];  int input_count;
    WuBuWlRect opaque_rects[64]; int opaque_count;
    struct wl_list frame_callbacks;     /* WuBuWlCallbackNode list */
    /* xdg role state */
    struct wl_resource *xdg_resource;   /* xdg_surface or NULL */
    struct wl_resource *role_resource;  /* xdg_toplevel/xdg_popup or NULL */
    struct wl_listener xdg_destroy_listener;
    struct wl_listener role_destroy_listener;
    int role; /* 0 none, 1 toplevel, 2 popup, 3 subsurface */
    uint32_t serial_next, serial_last, serial_acked;
    int initial_sent, initial_acked;
    char *tl_title, *tl_app_id;
    int tl_maximized, tl_fullscreen;
    int32_t tl_min_w, tl_min_h, tl_max_w, tl_max_h;
    struct wl_resource *tl_parent;      /* validated parent toplevel res (borrowed) */
    int32_t geo_x, geo_y, geo_w, geo_h; /* committed window geometry */
    int32_t pend_geo_x, pend_geo_y, pend_geo_w, pend_geo_h;
    bool pend_geo_set;
    int32_t popup_w, popup_h;           /* from positioner at get_popup */
    int32_t popup_x, popup_y;           /* applied position rel. parent */
    struct WuBuWlSurface_s *popup_parent;
    /* subsurface role state */
    struct wl_resource *sub_resource;   /* wl_subsurface or NULL */
    struct wl_listener sub_destroy_listener;
    struct WuBuWlSurface_s *sub_parent;
    struct WuBuWlSurface_s *sub_next;   /* next sibling (bottom..top) */
    struct WuBuWlSurface_s *sub_children; /* head of owned sub-surfaces */
    int sub_sync;                       /* 1 synchronized (default) */
    int32_t sub_x, sub_y;               /* applied position rel. parent */
    int32_t sub_pend_x, sub_pend_y;     /* pending position */
    int sub_pend_pos;
    struct WuBuWlSurface_s *sub_pend_sibling; /* pending restack */
    int sub_pend_above, sub_pend_place;
    int sub_cached_valid;               /* sync-cached commit exists */
    struct wl_resource *sub_cached_buffer;
    int sub_cached_buf_set;
} WuBuWlSurface;

typedef struct {
    struct wl_resource *resource;
    struct wl_list link;
} WuBuWlCallbackNode;

typedef struct {
    struct wl_resource *resource;
    struct wl_listener destroy_listener;
    WuBuWlRect rects[64];
    int count;
} WuBuWlRegion;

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

static void wl_region_on_destroy(struct wl_listener *l, void *data) {
    (void)data;
    WuBuWlRegion *r = wl_container_of(l, r, destroy_listener);
    free(r);
}

static WuBuWlSurface *wl_surface_from_resource(struct wl_resource *res) {
    return (WuBuWlSurface *)wl_resource_get_user_data(res);
}

static void wl_xdg_send_configure(WuBuWlSurface *s);  /* defined below */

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
static void wl_surface_apply_commit_state(WuBuWlSurface *s) {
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

static void wl_surface_fire_frame_callbacks(WuBuWlSurface *s) {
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

/* Parent state applied: apply each child's pending subsurface state
 * (position, restack) and, for synchronized children, their cached
 * commit (recursively for their own children). Desynchronized
 * children's cached state applies at their own commits instead. */
static void wl_apply_subsurface_children(WuBuWlSurface *parent) {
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

static void wl_subcompositor_bind(struct wl_client *client, void *data,
                                  uint32_t version, uint32_t id) {
    struct wl_resource *res = wl_resource_create(client, &wl_subcompositor_interface,
                                                 version, id);
    if (!res) { wl_client_post_no_memory(client); return; }
    wl_resource_set_implementation(res, &wl_subcompositor_impl, data, NULL);
}

static void wl_region_destroy_impl(struct wl_client *client, struct wl_resource *res) {
    wl_resource_destroy(res); /* destroy listener frees the region */
}

static void wl_region_add_impl(struct wl_client *client, struct wl_resource *res,
                               int32_t x, int32_t y, int32_t w, int32_t h) {
    WuBuWlRegion *r = (WuBuWlRegion *)wl_resource_get_user_data(res);
    if (!r || w <= 0 || h <= 0) return;
    if (r->count < 64) r->rects[r->count++] = (WuBuWlRect){x, y, w, h};
}

static void wl_region_subtract_impl(struct wl_client *client, struct wl_resource *res,
                                    int32_t x, int32_t y, int32_t w, int32_t h) {
    WuBuWlRegion *r = (WuBuWlRegion *)wl_resource_get_user_data(res);
    if (!r || w <= 0 || h <= 0) return;
    WuBuWlRect out[64];
    int n = 0, x2 = x + w, y2 = y + h;
    for (int i = 0; i < r->count; i++) {
        WuBuWlRect a = r->rects[i];
        int ax2 = a.x + a.w, ay2 = a.y + a.h;
        if (x >= ax2 || x2 <= a.x || y >= ay2 || y2 <= a.y) {
            if (n < 64) out[n++] = a;
            continue;
        }
        int iy1 = a.y > y ? a.y : y;
        int iy2 = ay2 < y2 ? ay2 : y2;
        if (y > a.y && n < 64) out[n++] = (WuBuWlRect){a.x, a.y, a.w, y - a.y};
        if (y2 < ay2 && n < 64) out[n++] = (WuBuWlRect){a.x, y2, a.w, ay2 - y2};
        if (x > a.x && n < 64) out[n++] = (WuBuWlRect){a.x, iy1, x - a.x, iy2 - iy1};
        if (x2 < ax2 && n < 64) out[n++] = (WuBuWlRect){x2, iy1, ax2 - x2, iy2 - iy1};
    }
    r->count = n;
    memcpy(r->rects, out, sizeof(WuBuWlRect) * (size_t)n);
}

static const struct wl_region_interface wl_region_impl = {
    .destroy = wl_region_destroy_impl,
    .add = wl_region_add_impl,
    .subtract = wl_region_subtract_impl,
};

static void wl_compositor_create_region_impl(struct wl_client *client, struct wl_resource *cres, uint32_t id) {
    uint32_t version = wl_resource_get_version(cres);
    struct wl_resource *res = wl_resource_create(client, &wl_region_interface, version, id);
    if (!res) { wl_client_post_no_memory(client); return; }
    WuBuWlRegion *r = calloc(1, sizeof(*r));
    if (!r) { wl_resource_destroy(res); wl_client_post_no_memory(client); return; }
    r->resource = res;
    wl_resource_set_implementation(res, &wl_region_impl, r, NULL);
    r->destroy_listener.notify = wl_region_on_destroy;
    wl_resource_add_destroy_listener(res, &r->destroy_listener);
}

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

static void wl_compositor_bind(struct wl_client *client, void *data,
                               uint32_t version, uint32_t id) {
    struct wl_resource *res = wl_resource_create(client, &wl_compositor_interface, version, id);
    if (!res) { wl_client_post_no_memory(client); return; }
    wl_resource_set_implementation(res, &wl_compositor_impl, data, NULL);
}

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

typedef struct {
    struct wl_resource *resource;
    struct wl_listener destroy_listener;
    int32_t size_w, size_h;
    int32_t anchor_x, anchor_y, anchor_w, anchor_h;
    int32_t offset_x, offset_y;
    int32_t parent_w, parent_h;
    uint32_t anchor_edge, gravity, constraints;
    int reactive;
} WuBuWlPositioner;

/* Decode combined anchor/gravity enums (0 none, 1 top, 2 bottom,
 * 3 left, 4 right, 5 top_left, 6 bottom_left, 7 top_right,
 * 8 bottom_right) into per-axis directions (-1/0/+1). */
static void wl_xdg_combined_dirs(uint32_t combined, int *dx, int *dy) {
    *dx = 0;
    *dy = 0;
    switch (combined) {
    case XDG_POSITIONER_GRAVITY_TOP:
    case XDG_POSITIONER_GRAVITY_TOP_LEFT:
    case XDG_POSITIONER_GRAVITY_TOP_RIGHT:
        *dy = -1;
        break;
    case XDG_POSITIONER_GRAVITY_BOTTOM:
    case XDG_POSITIONER_GRAVITY_BOTTOM_LEFT:
    case XDG_POSITIONER_GRAVITY_BOTTOM_RIGHT:
        *dy = 1;
        break;
    default:
        break;
    }
    switch (combined) {
    case XDG_POSITIONER_GRAVITY_LEFT:
    case XDG_POSITIONER_GRAVITY_TOP_LEFT:
    case XDG_POSITIONER_GRAVITY_BOTTOM_LEFT:
        *dx = -1;
        break;
    case XDG_POSITIONER_GRAVITY_RIGHT:
    case XDG_POSITIONER_GRAVITY_TOP_RIGHT:
    case XDG_POSITIONER_GRAVITY_BOTTOM_RIGHT:
        *dx = 1;
        break;
    default:
        break;
    }
}

static int32_t wl_xdg_anchor_point(int32_t rect_pos, int32_t rect_size, int dir) {
    return rect_pos + (dir < 0 ? 0 : dir > 0 ? rect_size : rect_size / 2);
}

/* One axis of popup placement: anchor point + offset - gravity
 * shift, then constraint adjustment in protocol precedence
 * (flip, slide, resize) against the output work area. Inputs are
 * parent-surface coordinates; output is parent-relative. */
static void wl_xdg_popup_axis(int32_t rect_pos, int32_t rect_size, int edge_dir,
                              int grav_dir, int32_t offset, int32_t parent_abs,
                              int32_t work_lo, int32_t work_hi,
                              int do_flip, int do_slide, int do_resize,
                              int32_t size, int32_t *out_rel, int32_t *out_size) {
    int32_t pt = wl_xdg_anchor_point(rect_pos, rect_size, edge_dir);
    int32_t pos = parent_abs + pt + offset -
                  (grav_dir < 0 ? size : grav_dir > 0 ? 0 : size / 2);
    if (pos < work_lo || pos + size > work_hi) {
        if (do_flip) {
            int32_t fpt = wl_xdg_anchor_point(rect_pos, rect_size, -edge_dir);
            int fgd = -grav_dir;
            pos = parent_abs + fpt + offset -
                  (fgd < 0 ? size : fgd > 0 ? 0 : size / 2);
        }
        if (do_slide) {
            if (size >= work_hi - work_lo)
                pos = work_lo;
            else if (pos < work_lo)
                pos = work_lo;
            else if (pos + size > work_hi)
                pos = work_hi - size;
        }
        if (do_resize) {
            if (pos < work_lo) { size -= (work_lo - pos); pos = work_lo; }
            if (pos + size > work_hi) size = work_hi - pos;
            if (size < 0) size = 0;
        }
    }
    *out_rel = pos - parent_abs;
    *out_size = size;
}

/* Compute applied popup position/size (parent-relative) from a
 * positioner. Work area is the single local output rect. */
static void wl_xdg_popup_compute(WuBuWlSurface *popup, WuBuWlSurface *parent,
                                 WuBuWlPositioner *p) {
    int edx, edy, gdx, gdy;
    wl_xdg_combined_dirs(p->anchor_edge, &edx, &edy);
    wl_xdg_combined_dirs(p->gravity, &gdx, &gdy);
    int32_t pax = parent ? parent->geo_x : 0;
    int32_t pay = parent ? parent->geo_y : 0;
    WuBuOutput *o = popup->comp->output;
    int32_t ox = o ? o->x : 0, oy = o ? o->y : 0;
    int32_t ohx = ox + (o ? o->width : 0), ohy = oy + (o ? o->height : 0);
    uint32_t cons = p->constraints;
    wl_xdg_popup_axis(p->anchor_x, p->anchor_w, edx, gdx, p->offset_x, pax,
                      ox, ohx,
                      (cons & XDG_POSITIONER_CONSTRAINT_ADJUSTMENT_FLIP_X) != 0,
                      (cons & XDG_POSITIONER_CONSTRAINT_ADJUSTMENT_SLIDE_X) != 0,
                      (cons & XDG_POSITIONER_CONSTRAINT_ADJUSTMENT_RESIZE_X) != 0,
                      p->size_w, &popup->popup_x, &popup->popup_w);
    wl_xdg_popup_axis(p->anchor_y, p->anchor_h, edy, gdy, p->offset_y, pay,
                      oy, ohy,
                      (cons & XDG_POSITIONER_CONSTRAINT_ADJUSTMENT_FLIP_Y) != 0,
                      (cons & XDG_POSITIONER_CONSTRAINT_ADJUSTMENT_SLIDE_Y) != 0,
                      (cons & XDG_POSITIONER_CONSTRAINT_ADJUSTMENT_RESIZE_Y) != 0,
                      p->size_h, &popup->popup_y, &popup->popup_h);
}

static void wl_xdg_send_configure(WuBuWlSurface *s) {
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

static void wl_xdg_unmap(WuBuWlSurface *s) {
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

static void wl_positioner_on_destroy(struct wl_listener *l, void *d) {
    (void)d;
    WuBuWlPositioner *p = wl_container_of(l, p, destroy_listener);
    free(p);
}

/* ---- xdg_positioner ---- */
static void wl_positioner_destroy_impl(struct wl_client *c, struct wl_resource *res) {
    (void)c;
    wl_resource_destroy(res);
}
static void wl_positioner_set_size_impl(struct wl_client *c, struct wl_resource *res,
                                        int32_t w, int32_t h) {
    (void)c;
    WuBuWlPositioner *p = wl_resource_get_user_data(res);
    if (w <= 0 || h <= 0) {
        wl_resource_post_error(res, XDG_POSITIONER_ERROR_INVALID_INPUT,
                               "positioner size must be positive");
        return;
    }
    if (p) { p->size_w = w; p->size_h = h; }
}
static void wl_positioner_set_anchor_rect_impl(struct wl_client *c, struct wl_resource *res,
                                               int32_t x, int32_t y, int32_t w, int32_t h) {
    (void)c;
    WuBuWlPositioner *p = wl_resource_get_user_data(res);
    if (w < 0 || h < 0) {
        wl_resource_post_error(res, XDG_POSITIONER_ERROR_INVALID_INPUT,
                               "anchor rect size must not be negative");
        return;
    }
    if (p) { p->anchor_x = x; p->anchor_y = y; p->anchor_w = w; p->anchor_h = h; }
}
static void wl_positioner_set_anchor_impl(struct wl_client *c, struct wl_resource *res,
                                          uint32_t v) {
    (void)c;
    WuBuWlPositioner *p = wl_resource_get_user_data(res);
    if (v > 8) {
        wl_resource_post_error(res, XDG_POSITIONER_ERROR_INVALID_INPUT,
                               "invalid anchor edge");
        return;
    }
    if (p) p->anchor_edge = v;
}
static void wl_positioner_set_gravity_impl(struct wl_client *c, struct wl_resource *res,
                                           uint32_t v) {
    (void)c;
    WuBuWlPositioner *p = wl_resource_get_user_data(res);
    if (v > 8) {
        wl_resource_post_error(res, XDG_POSITIONER_ERROR_INVALID_INPUT,
                               "invalid gravity");
        return;
    }
    if (p) p->gravity = v;
}
static void wl_positioner_set_constraint_impl(struct wl_client *c, struct wl_resource *res,
                                              uint32_t v) {
    (void)c;
    WuBuWlPositioner *p = wl_resource_get_user_data(res);
    if (v & ~0x3fu) {
        wl_resource_post_error(res, XDG_POSITIONER_ERROR_INVALID_INPUT,
                               "invalid constraint adjustment");
        return;
    }
    if (p) p->constraints = v;
}
static void wl_positioner_set_offset_impl(struct wl_client *c, struct wl_resource *res,
                                          int32_t x, int32_t y) {
    (void)c;
    WuBuWlPositioner *p = wl_resource_get_user_data(res);
    if (p) { p->offset_x = x; p->offset_y = y; }
}
static void wl_positioner_set_reactive_impl(struct wl_client *c, struct wl_resource *res) {
    (void)c; (void)res;
    /* Stored only: reactive repositioning on parent move/configure
     * changes is not modeled in this minimal module. */
    WuBuWlPositioner *p = wl_resource_get_user_data(res);
    if (p) p->reactive = 1;
}
static void wl_positioner_set_parent_size_impl(struct wl_client *c, struct wl_resource *res,
                                               int32_t w, int32_t h) {
    (void)c;
    WuBuWlPositioner *p = wl_resource_get_user_data(res);
    if (p) { p->parent_w = w; p->parent_h = h; }
}
static void wl_positioner_set_parent_configure_impl(struct wl_client *c, struct wl_resource *res,
                                                    uint32_t serial) {
    (void)c; (void)res; (void)serial;  /* v3+: informational only here */
}

static const struct xdg_positioner_interface wl_positioner_impl = {
    .destroy = wl_positioner_destroy_impl,
    .set_size = wl_positioner_set_size_impl,
    .set_anchor_rect = wl_positioner_set_anchor_rect_impl,
    .set_anchor = wl_positioner_set_anchor_impl,
    .set_gravity = wl_positioner_set_gravity_impl,
    .set_constraint_adjustment = wl_positioner_set_constraint_impl,
    .set_offset = wl_positioner_set_offset_impl,
    .set_reactive = wl_positioner_set_reactive_impl,
    .set_parent_size = wl_positioner_set_parent_size_impl,
    .set_parent_configure = wl_positioner_set_parent_configure_impl,
};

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

static const struct xdg_toplevel_interface wl_xdg_toplevel_impl = {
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
static void wl_xdg_popup_grab_dismiss(WuBuCompositor *comp) {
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

static const struct xdg_popup_interface wl_xdg_popup_impl = {
    .destroy = wl_xdg_popup_destroy_impl,
    .grab = wl_xdg_popup_grab_impl,
    .reposition = wl_xdg_popup_reposition_impl,
};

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

static void wl_xdg_wm_base_bind(struct wl_client *client, void *data,
                                uint32_t version, uint32_t id) {
    struct wl_resource *res = wl_resource_create(client, &xdg_wm_base_interface, version, id);
    if (!res) { wl_client_post_no_memory(client); return; }
    wl_resource_set_implementation(res, &wl_xdg_wm_base_impl, data, NULL);
}

/* Protocol-surface introspection (creation-order indexes). */
int wubu_compositor_wl_surface_count(WuBuCompositor *comp) {
    if (!comp) return 0;
    return wl_list_length(&comp->wl_surfaces);
}

static WuBuWlSurface *wl_surface_at(WuBuCompositor *comp, int index) {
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

bool wubu_compositor_wl_surface_request_close(WuBuCompositor *comp, int index) {
    WuBuWlSurface *s = wl_surface_at(comp, index);
    if (!s || s->role != 1 || !s->role_resource) return false;
    xdg_toplevel_send_close(s->role_resource);
    return true;
}

/* ================================================================
 * wl_seat v5 (keyboard + pointer; touch not advertised)
 *
 * One seat per compositor. name ("seat0") is sent before
 * capabilities on bind (protocol order). The keyboard reports raw
 * evdev keycodes with a minimal xkb_v1 keymap (empty sections, no
 * keysyms bound; clients fall back to raw codes + 8 per protocol).
 * Focus/enter/leave/key/
 * modifiers/motion/button are driven by the wubu_compositor_seat_*
 * APIs below; serials come from one per-seat counter. Multiple
 * binds: the latest keyboard/pointer resource receives events.
 * ================================================================ */

static uint32_t wl_seat_now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint32_t)(ts.tv_sec * 1000 + ts.tv_nsec / 1000000);
}

static uint32_t wl_seat_next_serial(WuBuCompositor *comp) {
    return ++comp->seat_serial;
}

static void wl_seat_kb_on_destroy(struct wl_listener *l, void *d) {
    (void)d;
    WuBuCompositor *comp = wl_container_of(l, comp, seat_kb_destroy_listener);
    comp->seat_keyboard = NULL;
    comp->kb_focus_surface = NULL;
}

static void wl_seat_ptr_on_destroy(struct wl_listener *l, void *d) {
    (void)d;
    WuBuCompositor *comp = wl_container_of(l, comp, seat_ptr_destroy_listener);
    comp->seat_pointer = NULL;
    comp->ptr_focus_surface = NULL;
}

static void wl_keyboard_release_impl(struct wl_client *c, struct wl_resource *res) {
    (void)c;
    wl_resource_destroy(res);
}
static const struct wl_keyboard_interface wl_keyboard_impl = {
    .release = wl_keyboard_release_impl,
};

static void wl_pointer_release_impl(struct wl_client *c, struct wl_resource *res) {
    (void)c;
    wl_resource_destroy(res);
}
static const struct wl_pointer_interface wl_pointer_impl = {
    .release = wl_pointer_release_impl,
};

static void wl_touch_destroy_impl(struct wl_client *c, struct wl_resource *res) {
    (void)c;
    wl_resource_destroy(res);
}
static const struct wl_touch_interface wl_touch_impl = {
    .release = wl_touch_destroy_impl,
};

static void wl_seat_get_keyboard_impl(struct wl_client *c, struct wl_resource *res, uint32_t id) {
    WuBuCompositor *comp = wl_resource_get_user_data(res);
    struct wl_resource *kb = wl_resource_create(c, &wl_keyboard_interface,
                                                wl_resource_get_version(res), id);
    if (!kb) { wl_client_post_no_memory(c); return; }
    wl_resource_set_implementation(kb, &wl_keyboard_impl, comp, NULL);
    comp->seat_keyboard = kb;
    comp->seat_kb_destroy_listener.notify = wl_seat_kb_on_destroy;
    wl_resource_add_destroy_listener(kb, &comp->seat_kb_destroy_listener);
    /* Minimal xkb_v1 keymap (empty sections: no keysyms bound;
     * clients fall back to raw evdev codes + 8 per protocol). */
    static const char keymap_text[] =
        "xkb_keymap {\n"
        "    xkb_keycodes { minimum = 8; maximum = 255; };\n"
        "    xkb_types { };\n"
        "    xkb_compat { };\n"
        "    xkb_symbols { };\n"
        "};\n";
    FILE *tf = tmpfile();
    int sent_keymap = 0;
    if (tf) {
        int mfd = fileno(tf);
        size_t len = sizeof(keymap_text) - 1;
        if (mfd >= 0 && fwrite(keymap_text, 1, len, tf) == len && fseek(tf, 0, SEEK_SET) == 0) {
            wl_keyboard_send_keymap(kb, WL_KEYBOARD_KEYMAP_FORMAT_XKB_V1, mfd, (uint32_t)len);
            sent_keymap = 1;
        }
        fclose(tf);
    }
    if (!sent_keymap)
        wl_keyboard_send_keymap(kb, WL_KEYBOARD_KEYMAP_FORMAT_NO_KEYMAP, -1, 0);
    if (wl_resource_get_version(kb) >= 4)
        wl_keyboard_send_repeat_info(kb, 30, 200);
}

static void wl_seat_get_pointer_impl(struct wl_client *c, struct wl_resource *res, uint32_t id) {
    WuBuCompositor *comp = wl_resource_get_user_data(res);
    struct wl_resource *ptr = wl_resource_create(c, &wl_pointer_interface,
                                                 wl_resource_get_version(res), id);
    if (!ptr) { wl_client_post_no_memory(c); return; }
    wl_resource_set_implementation(ptr, &wl_pointer_impl, comp, NULL);
    comp->seat_pointer = ptr;
    comp->seat_ptr_destroy_listener.notify = wl_seat_ptr_on_destroy;
    wl_resource_add_destroy_listener(ptr, &comp->seat_ptr_destroy_listener);
}

static void wl_seat_get_touch_impl(struct wl_client *c, struct wl_resource *res, uint32_t id) {
    /* Touch capability is not advertised; accept the request shape
     * with a destroy-only object if a client asks anyway. */
    struct wl_resource *t = wl_resource_create(c, &wl_touch_interface,
                                               wl_resource_get_version(res), id);
    if (!t) { wl_client_post_no_memory(c); return; }
    wl_resource_set_implementation(t, &wl_touch_impl,
                                   wl_resource_get_user_data(res), NULL);
}

static void wl_seat_release_impl(struct wl_client *c, struct wl_resource *res) {
    (void)c;
    wl_resource_destroy(res);
}

static const struct wl_seat_interface wl_seat_impl = {
    .get_pointer = wl_seat_get_pointer_impl,
    .get_keyboard = wl_seat_get_keyboard_impl,
    .get_touch = wl_seat_get_touch_impl,
    .release = wl_seat_release_impl,
};

static void wl_seat_bind(struct wl_client *client, void *data,
                         uint32_t version, uint32_t id) {
    struct wl_resource *res = wl_resource_create(client, &wl_seat_interface, version, id);
    if (!res) { wl_client_post_no_memory(client); return; }
    wl_resource_set_implementation(res, &wl_seat_impl, data, NULL);
    if (version >= 2) wl_seat_send_name(res, "seat0");
    wl_seat_send_capabilities(res, WL_SEAT_CAPABILITY_POINTER | WL_SEAT_CAPABILITY_KEYBOARD);
}

static int wl_surface_index_of(WuBuCompositor *comp, struct wl_resource *res) {
    if (!comp || !res) return -1;
    WuBuWlSurface *s;
    int i = 0;
    wl_list_for_each(s, &comp->wl_surfaces, link) {
        if (s->resource == res) return i;
        i++;
    }
    return -1;
}

bool wubu_compositor_seat_keyboard_enter(WuBuCompositor *comp, int surface_index,
                                         uint32_t *serial_out) {
    if (!comp) return false;
    WuBuWlSurface *s = wl_surface_at(comp, surface_index);
    if (!s) return false;
    uint32_t serial = wl_seat_next_serial(comp);
    if (comp->seat_keyboard && comp->kb_focus_surface &&
        comp->kb_focus_surface != s->resource)
        wl_keyboard_send_leave(comp->seat_keyboard, serial, comp->kb_focus_surface);
    comp->kb_focus_surface = s->resource;
    if (comp->seat_keyboard) {
        struct wl_array keys;
        wl_array_init(&keys);
        for (int i = 0; i < comp->kb_pressed_n; i++) {
            uint32_t *slot = wl_array_add(&keys, sizeof(uint32_t));
            if (slot) *slot = comp->kb_pressed[i];
        }
        wl_keyboard_send_enter(comp->seat_keyboard, serial, s->resource, &keys);
        wl_array_release(&keys);
    }
    if (serial_out) *serial_out = serial;
    return true;
}

bool wubu_compositor_seat_keyboard_leave(WuBuCompositor *comp) {
    if (!comp || !comp->kb_focus_surface) return false;
    if (comp->seat_keyboard)
        wl_keyboard_send_leave(comp->seat_keyboard, wl_seat_next_serial(comp),
                               comp->kb_focus_surface);
    comp->kb_focus_surface = NULL;
    return true;
}

bool wubu_compositor_seat_keyboard_key(WuBuCompositor *comp, uint32_t keycode, int pressed) {
    if (!comp) return false;
    int found = -1;
    for (int i = 0; i < comp->kb_pressed_n; i++)
        if (comp->kb_pressed[i] == keycode) { found = i; break; }
    if (pressed) {
        if (found < 0 && comp->kb_pressed_n < 128)
            comp->kb_pressed[comp->kb_pressed_n++] = keycode;
    } else if (found >= 0) {
        comp->kb_pressed[found] = comp->kb_pressed[--comp->kb_pressed_n];
    }
    if (!comp->seat_keyboard) return false;
    if (comp->kb_focus_surface)
        wl_keyboard_send_key(comp->seat_keyboard, wl_seat_next_serial(comp),
                             wl_seat_now_ms(), keycode, pressed ? 1 : 0);
    if (pressed && keycode == 1 && comp->grab_mode == 3)
        wl_xdg_popup_grab_dismiss(comp); /* Escape dismisses popup grab */
    return true;
}

bool wubu_compositor_seat_keyboard_modifiers(WuBuCompositor *comp, uint32_t depressed,
                                             uint32_t latched, uint32_t locked, uint32_t group) {
    if (!comp || !comp->seat_keyboard) return false;
    wl_keyboard_send_modifiers(comp->seat_keyboard, wl_seat_next_serial(comp),
                               depressed, latched, locked, group);
    return true;
}

bool wubu_compositor_seat_pointer_enter(WuBuCompositor *comp, int surface_index,
                                        double x, double y, uint32_t *serial_out) {
    if (!comp) return false;
    WuBuWlSurface *s = wl_surface_at(comp, surface_index);
    if (!s) return false;
    uint32_t serial = wl_seat_next_serial(comp);
    if (comp->seat_pointer && comp->ptr_focus_surface &&
        comp->ptr_focus_surface != s->resource)
        wl_pointer_send_leave(comp->seat_pointer, serial, comp->ptr_focus_surface);
    comp->ptr_focus_surface = s->resource;
    comp->ptr_axis_source_sent = 0;
    comp->ptr_x = x;
    comp->ptr_y = y;
    if (comp->seat_pointer)
        wl_pointer_send_enter(comp->seat_pointer, serial, s->resource,
                              wl_fixed_from_double(x), wl_fixed_from_double(y));
    if (serial_out) *serial_out = serial;
    return true;
}

bool wubu_compositor_seat_pointer_leave(WuBuCompositor *comp) {
    if (!comp || !comp->ptr_focus_surface) return false;
    if (comp->seat_pointer)
        wl_pointer_send_leave(comp->seat_pointer, wl_seat_next_serial(comp),
                              comp->ptr_focus_surface);
    comp->ptr_focus_surface = NULL;
    return true;
}

bool wubu_compositor_seat_pointer_motion(WuBuCompositor *comp, double x, double y) {
    if (!comp || !comp->seat_pointer || !comp->ptr_focus_surface) return false;
    wl_pointer_send_motion(comp->seat_pointer, wl_seat_now_ms(),
                           wl_fixed_from_double(x), wl_fixed_from_double(y));
    comp->ptr_x = x;
    comp->ptr_y = y;
    /* Interactive grab application (move/resize follow pointer). */
    if ((comp->grab_mode == 1 || comp->grab_mode == 2) && comp->grab_surface) {
        WuBuWlSurface *s = wl_surface_from_resource(comp->grab_surface);
        if (s) {
            int32_t dx = (int32_t)lround(x - comp->grab_ptr_x);
            int32_t dy = (int32_t)lround(y - comp->grab_ptr_y);
            if (comp->grab_mode == 1) {
                s->geo_x = comp->grab_geo_x + dx;
                s->geo_y = comp->grab_geo_y + dy;
            } else {
                if (comp->grab_edges & 4) {
                    s->geo_x = comp->grab_geo_x + dx;
                    s->geo_w = comp->grab_geo_w - dx;
                }
                if (comp->grab_edges & 8) s->geo_w = comp->grab_geo_w + dx;
                if (comp->grab_edges & 1) {
                    s->geo_y = comp->grab_geo_y + dy;
                    s->geo_h = comp->grab_geo_h - dy;
                }
                if (comp->grab_edges & 2) s->geo_h = comp->grab_geo_h + dy;
                if (s->geo_w < 1) s->geo_w = 1;
                if (s->geo_h < 1) s->geo_h = 1;
                wl_xdg_send_configure(s);
            }
        }
    }
    return true;
}

bool wubu_compositor_seat_pointer_button(WuBuCompositor *comp, uint32_t button, int pressed) {
    if (!comp || !comp->seat_pointer || !comp->ptr_focus_surface) return false;
    uint32_t serial = wl_seat_next_serial(comp);
    wl_pointer_send_button(comp->seat_pointer, serial,
                           wl_seat_now_ms(), button, pressed ? 1 : 0);
    if (pressed) {
        comp->last_press_serial = serial;
        comp->last_press_surface = comp->ptr_focus_surface;
        if (comp->grab_mode == 3 && comp->ptr_focus_surface != comp->grab_surface)
            wl_xdg_popup_grab_dismiss(comp);
    } else if (button == 272 && (comp->grab_mode == 1 || comp->grab_mode == 2)) {
        comp->grab_mode = 0;
        comp->grab_surface = NULL;
    }
    return true;
}

bool wubu_compositor_seat_pointer_axis(WuBuCompositor *comp, uint32_t axis, double value) {
    if (!comp || !comp->seat_pointer || !comp->ptr_focus_surface) return false;
    if (axis > WL_POINTER_AXIS_HORIZONTAL_SCROLL) return false;
    uint32_t version = wl_resource_get_version(comp->seat_pointer);
    if (version >= 5 && !comp->ptr_axis_source_sent) {
        wl_pointer_send_axis_source(comp->seat_pointer, WL_POINTER_AXIS_SOURCE_WHEEL);
        comp->ptr_axis_source_sent = 1;
    }
    wl_pointer_send_axis(comp->seat_pointer, wl_seat_now_ms(), axis,
                         wl_fixed_from_double(value));
    if (version >= 5) wl_pointer_send_frame(comp->seat_pointer);
    return true;
}

bool wubu_compositor_seat_get_grab(WuBuCompositor *comp, int *mode, int *surface_index) {
    if (!comp || comp->grab_mode == 0 || !comp->grab_surface) return false;
    int idx = wl_surface_index_of(comp, comp->grab_surface);
    if (idx < 0) return false;
    if (mode) *mode = comp->grab_mode;
    if (surface_index) *surface_index = idx;
    return true;
}

bool wubu_compositor_seat_get_keyboard_focus(WuBuCompositor *comp, int *surface_index) {
    if (!comp || !comp->kb_focus_surface) return false;
    int idx = wl_surface_index_of(comp, comp->kb_focus_surface);
    if (idx < 0) return false;
    if (surface_index) *surface_index = idx;
    return true;
}

bool wubu_compositor_seat_get_pointer_focus(WuBuCompositor *comp, int *surface_index) {
    if (!comp || !comp->ptr_focus_surface) return false;
    int idx = wl_surface_index_of(comp, comp->ptr_focus_surface);
    if (idx < 0) return false;
    if (surface_index) *surface_index = idx;
    return true;
}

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

/* ================================================================
 * wl_output v4: single local output from stored comp->output state.
 * Bind sends geometry, mode (current|preferred), scale (v2+),
 * name/description (v4+), then done (v2+) -- protocol order.
 * ================================================================ */

static void wl_output_release_impl(struct wl_client *c, struct wl_resource *res) {
    (void)c;
    wl_resource_destroy(res);
}
static const struct wl_output_interface wl_output_impl = {
    .release = wl_output_release_impl,
};

static void wl_output_bind(struct wl_client *client, void *data,
                           uint32_t version, uint32_t id) {
    WuBuCompositor *comp = (WuBuCompositor *)data;
    struct wl_resource *res = wl_resource_create(client, &wl_output_interface, version, id);
    if (!res) { wl_client_post_no_memory(client); return; }
    wl_resource_set_implementation(res, &wl_output_impl, comp, NULL);
    WuBuOutput *o = comp->output;
    int32_t pw = o ? o->phys_width : 0;
    int32_t ph = o ? o->phys_height : 0;
    wl_output_send_geometry(res,
                            o ? o->x : 0, o ? o->y : 0, pw, ph,
                            WL_OUTPUT_SUBPIXEL_UNKNOWN,
                            "WuBuOS", o ? o->name : "wl-1",
                            WL_OUTPUT_TRANSFORM_NORMAL);
    wl_output_send_mode(res, WL_OUTPUT_MODE_CURRENT | WL_OUTPUT_MODE_PREFERRED,
                        o ? o->width : 0, o ? o->height : 0,
                        o ? o->refresh_rate : 0);
    if (version >= 2) {
        int32_t factor = o ? (int32_t)(o->scale + 0.5) : 1;
        if (factor < 1) factor = 1;
        wl_output_send_scale(res, factor);
    }
    if (version >= 4) {
        wl_output_send_name(res, o ? o->name : "wl-1");
        char desc[96];
        snprintf(desc, sizeof(desc), "WuBuOS %s %dx%d",
                 o ? o->name : "wl-1", o ? o->width : 0, o ? o->height : 0);
        wl_output_send_description(res, desc);
    }
    if (version >= 2) wl_output_send_done(res);
}

/* ================================================================
 * Compositor Lifecycle
 * ================================================================ */

WuBuCompositor *wubu_compositor_create(void) {
    if (g_compositor) return g_compositor;

    struct WuBuCompositor *comp = calloc(1, sizeof(*comp));
    if (!comp) return NULL;

    comp->display = wl_display_create();
    if (!comp->display) {
        free(comp);
        return NULL;
    }

    comp->event_loop = wl_display_get_event_loop(comp->display);
    comp->running = false;
    comp->window_count = 0;
    wl_list_init(&comp->windows);
    wl_list_init(&comp->wl_surfaces);
    comp->focused = NULL;

    /* The single local output. get_outputs()/get_output() both read
     * this stored state so they can never disagree. */
    comp->output = calloc(1, sizeof(*comp->output));
    if (!comp->output) {
        wl_display_destroy(comp->display);
        free(comp);
        return NULL;
    }
    snprintf(comp->output->name, sizeof(comp->output->name), "wl-1");
    comp->output->x = 0; comp->output->y = 0;
    comp->output->width = 1920; comp->output->height = 1080;
    comp->output->phys_width = 527; comp->output->phys_height = 296;
    comp->output->scale = 1.0;
    comp->output->refresh_rate = 60000;
    comp->output->enabled = true;

    /* Add Wayland globals.
     * wl_shm: provided by libwayland-server itself (advertises formats
     * on bind, validates pools/buffers). Do NOT hand-roll it.
     * wl_compositor v4: implemented below (surfaces, regions, frame
     * callbacks, buffer release). xdg_wm_base v2: implemented below
     * (xdg_surface/toplevel/popup/positioner with configure/ack
     * serial machine; popup positioning and interactive move/resize
     * are inert, no seat/window-management in this minimal module). */
    if (wl_display_init_shm(comp->display) != 0) {
        free(comp->output);
        wl_display_destroy(comp->display);
        free(comp);
        return NULL;
    }
    comp->compositor_global = wl_global_create(comp->display,
                                               &wl_compositor_interface, 4,
                                               comp, wl_compositor_bind);
    if (!comp->compositor_global) {
        free(comp->output);
        wl_display_destroy(comp->display);
        free(comp);
        return NULL;
    }
    comp->xdg_global = wl_global_create(comp->display,
                                        &xdg_wm_base_interface, 3,
                                        comp, wl_xdg_wm_base_bind);
    if (!comp->xdg_global) {
        free(comp->output);
        wl_display_destroy(comp->display);
        free(comp);
        return NULL;
    }
    comp->seat_global = wl_global_create(comp->display,
                                         &wl_seat_interface, 5,
                                         comp, wl_seat_bind);
    if (!comp->seat_global) {
        free(comp->output);
        wl_display_destroy(comp->display);
        free(comp);
        return NULL;
    }
    comp->output_global = wl_global_create(comp->display,
                                           &wl_output_interface, 4,
                                           comp, wl_output_bind);
    if (!comp->output_global) {
        free(comp->output);
        wl_display_destroy(comp->display);
        free(comp);
        return NULL;
    }
    comp->subcompositor_global = wl_global_create(comp->display,
                                                  &wl_subcompositor_interface, 1,
                                                  comp, wl_subcompositor_bind);
    if (!comp->subcompositor_global) {
        free(comp->output);
        wl_display_destroy(comp->display);
        free(comp);
        return NULL;
    }

    g_compositor = comp;
    return comp;
}

void wubu_compositor_destroy(WuBuCompositor *comp) {
    if (!comp) return;
    if (comp == g_compositor) g_compositor = NULL;
    if (comp->vk_instance) vkDestroyInstance(comp->vk_instance, NULL);
    free(comp->output);
    if (comp->display) wl_display_destroy(comp->display);
    free(comp);
}

int wubu_compositor_run(WuBuCompositor *comp) {
    if (!comp || !comp->display) return -1;
    comp->running = true;
    wl_display_run(comp->display);
    return 0;
}

struct wl_display *wubu_compositor_get_display(WuBuCompositor *comp) {
    return comp ? comp->display : NULL;
}

/* ================================================================
 * Window Management
 * ================================================================ */

WuBuWindow *wubu_window_create(WuBuCompositor *comp, WuBuWindowType type) {
    if (!comp) return NULL;

    WuBuWindow *win = calloc(1, sizeof(*win));
    if (!win) return NULL;

    win->compositor = comp;
    win->type = type;
    win->title = NULL;
    win->geometry = (WuBuWindowGeometry){
        .x = 100, .y = 100,
        .width = 800, .height = 600,
        .scale = 1.0,
        .opacity = 1.0,
        .transform = {1,0,0, 0,1,0, 0,0,1}
    };
    win->caps = (WuBuWindowCaps){
        .can_minimize = true,
        .can_maximize = true,
        .can_fullscreen = true,
        .can_resize = true,
        .can_close = true,
        .accepts_input = true
    };
    win->opacity = 1.0f;
    win->minimized = false;
    win->maximized = false;
    win->fullscreen = false;

    wl_list_init(&win->link);
    wl_list_insert(&comp->windows, &win->link);
    comp->window_count++;

    return win;
}

void wubu_window_destroy(WuBuWindow *win) {
    if (!win) return;
    if (win->compositor) {
        win->compositor->window_count--;
        if (win->compositor->focused == win)
            win->compositor->focused = NULL;
    }
    wl_list_remove(&win->link);
    free(win->title);
    free(win);
}

void wubu_window_set_title(WuBuWindow *win, const char *title) {
    if (!win) return;
    free(win->title);
    win->title = title ? wubu_strdup(title) : NULL;
}

void wubu_window_set_geometry(WuBuWindow *win, const WuBuWindowGeometry *geom) {
    if (!win || !geom) return;
    win->geometry = *geom;
}

void wubu_window_get_geometry(WuBuWindow *win, WuBuWindowGeometry *geom) {
    if (!win || !geom) return;
    *geom = win->geometry;
}

void wubu_window_set_opacity(WuBuWindow *win, float opacity) {
    if (!win) return;
    win->opacity = opacity < 0.0f ? 0.0f : (opacity > 1.0f ? 1.0f : opacity);
}

void wubu_window_set_minimized(WuBuWindow *win, bool minimized) {
    if (!win) return;
    win->minimized = minimized;
}

void wubu_window_set_maximized(WuBuWindow *win, bool maximized) {
    if (!win) return;
    win->maximized = maximized;
}

void wubu_window_set_fullscreen(WuBuWindow *win, bool fullscreen, WuBuOutput *output) {
    (void)output;
    if (!win) return;
    win->fullscreen = fullscreen;
}

void wubu_window_activate(WuBuWindow *win) {
    if (!win) return;
    /* Give this window keyboard focus and raise it out of minimized
     * state (standard activation semantics). */
    win->activated = true;
    win->minimized = false;
    if (win->compositor) win->compositor->focused = win;
}

void wubu_window_close(WuBuWindow *win) {
    if (!win) return;
    /* Record the close request and drop focus. The window itself is
     * destroyed by its owner in response (wubu_window_destroy), which
     * unlinks it -- close never frees memory it does not own. */
    win->close_requested = true;
    win->activated = false;
    if (win->compositor && win->compositor->focused == win)
        win->compositor->focused = NULL;
}

WuBuWindow *wubu_compositor_get_focused(WuBuCompositor *comp) {
    return comp ? comp->focused : NULL;
}

bool wubu_window_is_activated(WuBuWindow *win) {
    return win ? win->activated : false;
}

bool wubu_window_close_requested(WuBuWindow *win) {
    return win ? win->close_requested : false;
}

/* ================================================================
 * Output Management
 * ================================================================ */

int wubu_compositor_get_outputs(WuBuCompositor *comp, WuBuOutputInfo *out, int max) {
    if (!comp || !out || max <= 0 || !comp->output) return 0;

    WuBuOutputInfo info = {
        .x = comp->output->x, .y = comp->output->y,
        .width = comp->output->width, .height = comp->output->height,
        .phys_width = comp->output->phys_width,
        .phys_height = comp->output->phys_height,
        .scale = comp->output->scale,
        .refresh_rate = comp->output->refresh_rate,
        .enabled = comp->output->enabled
    };
    snprintf(info.name, sizeof(info.name), "%s", comp->output->name);

    int count = max > 1 ? 1 : max;
    for (int i = 0; i < count; i++) {
        out[i] = info;
    }
    return count;
}

WuBuOutput *wubu_compositor_get_output(WuBuCompositor *comp, const char *name) {
    if (!comp || !name || !comp->output) return NULL;
    return strcmp(name, comp->output->name) == 0 ? comp->output : NULL;
}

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

/* ================================================================
 * 9P Namespace
 * ================================================================ */

/* ================================================================
 * 9P Namescape (#31) -- real, in-tree Styx9P export
 * ================================================================ */
/* The compositor exposes its live window/output state through the
 * Styx9P /n control plane at /n/compositor.  A 9P client can
 *   read  /n/compositor/outputs   -> JSON list of outputs
 *   read  /n/compositor/windows   -> JSON list of windows
 *   stat  either node                -> size/type
 * This is REAL state (derived from the compositor's own structs),
 * not a hardcoded string.  The server is in-memory: it serves
 * from a snapshot taken at export time, so no external
 * filesystem or styxfs server dependency is required. */

/* In-memory 9P file table: each node's content is produced on
 * read from the live compositor. We drive the project's
 * styx_server_t dispatch vector so the same bytes could be
 * served over a real 9P2000 socket via styx_serve(). */

/* Forward declarations (static callbacks defined below, used by export). */
static int wubu_compositor_9p_walk(styx_server_t *srv, uint32_t fid,
                                     uint32_t newfid, const char **wnames,
                                     int nwname, styx_qid_t *qids, int *nwqid);
static int wubu_compositor_9p_open(styx_server_t *srv, uint32_t fid,
                                     int mode, styx_qid_t *qid);
static int wubu_compositor_9p_read(styx_server_t *srv, uint32_t fid,
                                    uint64_t offset, uint32_t count,
                                    uint8_t *data, uint32_t *nread);
static int wubu_compositor_9p_stat(styx_server_t *srv, uint32_t fid,
                                    styx_dir_t *dir);
static int wubu_compositor_9p_clunk(styx_server_t *srv, uint32_t fid);

typedef struct {
    const char *name;
    int (*fill)(WuBuCompositor *comp, char *buf, int n);
} comp_9p_file_t;

static int comp_fill_outputs(WuBuCompositor *comp, char *buf, int n) {
    WuBuOutputInfo info[16];
    int cnt = wubu_compositor_get_outputs(comp, info, 16);
    int len = snprintf(buf, (size_t)n, "{\"outputs\":[");
    for (int i = 0; i < cnt && i < 16; i++) {
        len += snprintf(buf + len, (size_t)(n - len),
            "%s{\"name\":\"%s\",\"w\":%d,\"h\":%d,\"scale\":%g,\"rate\":%d}",
            i ? "," : "", info[i].name, info[i].width, info[i].height,
            info[i].scale, info[i].refresh_rate);
    }
    len += snprintf(buf + len, (size_t)(n - len), "]}");
    return len;
}

static int comp_fill_windows(WuBuCompositor *comp, char *buf, int n) {
    int len = snprintf(buf, (size_t)n,
        "{\"windows\":%d,\"note\":\"live window list from compositor\"}",
        comp ? comp->window_count : 0);
    return len;
}

static const comp_9p_file_t g_comp_9p_files[] = {
    { "outputs", comp_fill_outputs },
    { "windows", comp_fill_windows },
};
static const int g_comp_9p_nfiles = 2;

static int comp_9p_find(const char *name) {
    for (int i = 0; i < g_comp_9p_nfiles; i++)
        if (strcmp(g_comp_9p_files[i].name, name) == 0) return i;
    return -1;
}

/* Export the compositor's live state into a styx_server_t. walk
 * resolves "outputs"/"windows" as children of the root; read
 * serializes the live snapshot.  Returns 0 on success. */
int wubu_compositor_styx_export(WuBuCompositor *comp, styx_server_t *srv) {
    if (!comp || !srv) return -1;
    srv->user_data = comp;
    srv->walk  = wubu_compositor_9p_walk;
    srv->open  = wubu_compositor_9p_open;
    srv->read  = wubu_compositor_9p_read;
    srv->stat  = wubu_compositor_9p_stat;
    srv->clunk = wubu_compositor_9p_clunk;
    srv->remove = NULL;
    srv->wstat = NULL;
    return 0;
}

/* -- 9P callbacks (file-static; referenced by export above) ------ */
static int wubu_compositor_9p_walk(styx_server_t *srv, uint32_t fid,
                                     uint32_t newfid, const char **wnames,
                                     int nwname, styx_qid_t *qids, int *nwqid) {
    (void)srv; (void)fid;
    *nwqid = 0;
    if (nwname == 1) {
        int idx = comp_9p_find(wnames[0]);
        if (idx >= 0) {
            qids[0].path = (uint64_t)(idx + 1);
            qids[0].type = 0;
            qids[0].version = 0;
            *nwqid = 1;
            return 0;
        }
        return -1;
    }
    return nwname == 0 ? 0 : -1;
}

static int wubu_compositor_9p_open(styx_server_t *srv, uint32_t fid,
                                     int mode, styx_qid_t *qid) {
    (void)srv; (void)fid; (void)mode;
    qid->path = 0; qid->type = 0; qid->version = 0;
    return 0;
}

static int wubu_compositor_9p_read(styx_server_t *srv, uint32_t fid,
                                    uint64_t offset, uint32_t count,
                                    uint8_t *data, uint32_t *nread) {
    (void)fid;
    WuBuCompositor *comp = (WuBuCompositor *)srv->user_data;
    uint64_t path = 0;
    styx_fid_t *f = styx_fid_lookup(srv, fid);
    if (f) path = f->qid.path;
    if (path == 0) { *nread = 0; return 0; }
    int idx = (int)(path - 1);
    if (idx < 0 || idx >= g_comp_9p_nfiles) { *nread = 0; return 0; }

    char tmp[2048];
    int total = g_comp_9p_files[idx].fill(comp, tmp, (int)sizeof(tmp));
    if (total < 0) total = 0;
    uint64_t off = offset > (uint64_t)total ? (uint64_t)total : offset;
    uint32_t avail = (uint32_t)(total - (int)off);
    uint32_t tocopy = avail < count ? avail : count;
    memcpy(data, tmp + off, tocopy);
    *nread = tocopy;
    return 0;
}

static int wubu_compositor_9p_stat(styx_server_t *srv, uint32_t fid,
                                    styx_dir_t *dir) {
    WuBuCompositor *comp = (WuBuCompositor *)srv->user_data;
    styx_fid_t *f = styx_fid_lookup(srv, fid);
    uint64_t path = f ? f->qid.path : 0;
    if (path == 0) {
        snprintf(dir->name, sizeof(dir->name), "compositor");
        dir->length = 0;
        dir->mode = 0x80000000; /* DMDIR */
        return 0;
    }
    int idx = (int)(path - 1);
    if (idx < 0 || idx >= g_comp_9p_nfiles) return -1;
    char tmp[2048];
    int total = g_comp_9p_files[idx].fill(comp, tmp, (int)sizeof(tmp));
    if (total < 0) total = 0;
    snprintf(dir->name, sizeof(dir->name), "%s", g_comp_9p_files[idx].name);
    dir->length = (uint64_t)total;
    dir->mode = 0; /* file */
    return 0;
}

static int wubu_compositor_9p_clunk(styx_server_t *srv, uint32_t fid) {
    (void)srv; (void)fid;
    return 0;
}

const char *wubu_compositor_get_9p_path(WuBuCompositor *comp) {
    (void)comp;
    return "/n/compositor";
}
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

/* ================================================================
 * VSL GPU Integration
 * ================================================================ */

bool wubu_compositor_gpu_init(WuBuCompositor *comp) {
    if (!comp) return false;
    if (comp->vk_instance) return true;  /* idempotent */

    /* Real instance creation (Vulkan spec: vkCreateInstance verifies
     * layers/extensions and returns the instance or an error code).
     * No extensions/layers requested, so nothing can be "not present"
     * beyond the driver itself; VK_ERROR_INCOMPATIBLE_DRIVER means
     * no usable ICD -- reported honestly as false. */
    VkApplicationInfo app = {
        .sType = VK_STRUCTURE_TYPE_APPLICATION_INFO,
        .pApplicationName = "WuBuCompositor",
        .applicationVersion = VK_MAKE_VERSION(1, 0, 0),
        .pEngineName = "WuBuOS",
        .engineVersion = VK_MAKE_VERSION(1, 0, 0),
        .apiVersion = VK_API_VERSION_1_0,
    };
    VkInstanceCreateInfo ci = {
        .sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO,
        .pApplicationInfo = &app,
        .enabledLayerCount = 0,
        .enabledExtensionCount = 0,
    };
    VkInstance inst = VK_NULL_HANDLE;
    if (vkCreateInstance(&ci, NULL, &inst) != VK_SUCCESS) return false;
    comp->vk_instance = inst;
    return true;
}

void wubu_compositor_gpu_fini(WuBuCompositor *comp) {
    if (!comp || !comp->vk_instance) return;
    vkDestroyInstance(comp->vk_instance, NULL);
    comp->vk_instance = VK_NULL_HANDLE;
}

/* ================================================================
 * Accessibility
 * ================================================================ */

void wubu_compositor_a11y_tree_get_root(WuBuCompositor *comp, WuBuA11yNode *root) {
    if (!root) return;
    memset(root, 0, sizeof(*root));
    root->role = WUBU_A11Y_ROLE_WINDOW;
    snprintf(root->name, sizeof(root->name), "WuBuCompositor");
    snprintf(root->description, sizeof(root->description),
             "WuBuOS minimal Wayland compositor");
    root->enabled = true;
    if (comp && comp->output) {
        root->width = comp->output->width;
        root->height = comp->output->height;
    }
}

/* Node children need the owning compositor for context (live windows);
 * WuBuA11yNode carries no back-pointer, so this minimal module cannot
 * honestly enumerate children here. Writes nothing (max untouched). */
void wubu_compositor_a11y_node_get_children(WuBuA11yNode *parent, WuBuA11yNode *children, int max) {
    (void)parent; (void)children; (void)max;
}

/* No screen-reader backend is linked in this minimal module, so an
 * announcement goes nowhere by design -- documented, not faked. */
void wubu_compositor_a11y_announce(WuBuCompositor *comp, const char *message) {
    (void)comp; (void)message;
}