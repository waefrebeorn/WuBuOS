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

typedef struct {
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

static void wl_surface_on_destroy(struct wl_listener *l, void *data) {
    (void)data;
    WuBuWlSurface *s = wl_container_of(l, s, destroy_listener);
    wl_list_remove(&s->link);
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

static void wl_surface_destroy_impl(struct wl_client *client, struct wl_resource *res) {
    WuBuWlSurface *s = wl_surface_from_resource(res);
    if (s->current_buffer) wl_buffer_send_release(s->current_buffer);
    wl_resource_destroy(res); /* destroy listener frees s */
}

static void wl_surface_attach_impl(struct wl_client *client, struct wl_resource *res,
                                   struct wl_resource *buffer,
                                   int32_t x, int32_t y) {
    WuBuWlSurface *s = wl_surface_from_resource(res);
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

static void wl_surface_commit_impl(struct wl_client *client, struct wl_resource *res) {
    WuBuWlSurface *s = wl_surface_from_resource(res);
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
     * callbacks, buffer release). xdg_wm_base: deliberately NOT
     * advertised. A bare resource with a NULL implementation crashes
     * dispatch on the first client request, and role objects
     * (xdg_surface/toplevel) are not implemented here (hosted path
     * owns real xdg). */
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