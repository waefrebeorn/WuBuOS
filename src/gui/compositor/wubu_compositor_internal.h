/*
 * wubu_compositor_internal.h -- shared internal state for the compositor leaves.
 * Opaque to callers; only the per-concern implementation leaves include this.
 */
#ifndef WUBU_COMPOSITOR_INTERNAL_H
#define WUBU_COMPOSITOR_INTERNAL_H

#include "wubu_compositor.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <wayland-server-core.h>
#include "../xdg-shell-server-protocol.h"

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

/* Cross-leaf helpers (defined once in their owning concern leaf). */
WuBuWlSurface *wl_surface_from_resource(struct wl_resource *res);
WuBuWlSurface *wl_surface_at(WuBuCompositor *comp, int index);
int wl_surface_index_of(WuBuCompositor *comp, struct wl_resource *res);
void wl_surface_apply_commit_state(WuBuWlSurface *s);
void wl_surface_fire_frame_callbacks(WuBuWlSurface *s);
void wl_apply_subsurface_children(WuBuWlSurface *parent);
void wl_xdg_send_configure(WuBuWlSurface *s);
void wl_xdg_unmap(WuBuWlSurface *s);
void wl_xdg_popup_compute(WuBuWlSurface *popup, WuBuWlSurface *parent,
                          WuBuWlPositioner *p);
void wl_xdg_popup_grab_dismiss(WuBuCompositor *comp);

extern const struct xdg_toplevel_interface wl_xdg_toplevel_impl;
extern const struct xdg_popup_interface wl_xdg_popup_impl;
extern const struct xdg_positioner_interface wl_positioner_impl;

void wl_compositor_bind(struct wl_client *client, void *data,
                        uint32_t version, uint32_t id);
void wl_compositor_create_region_impl(struct wl_client *client,
                                      struct wl_resource *cres, uint32_t id);
void wl_positioner_on_destroy(struct wl_listener *l, void *d);
void wl_subcompositor_bind(struct wl_client *client, void *data,
                           uint32_t version, uint32_t id);
void wl_xdg_wm_base_bind(struct wl_client *client, void *data,
                         uint32_t version, uint32_t id);
void wl_seat_bind(struct wl_client *client, void *data,
                  uint32_t version, uint32_t id);
void wl_output_bind(struct wl_client *client, void *data,
                    uint32_t version, uint32_t id);

#endif /* WUBU_COMPOSITOR_INTERNAL_H */
