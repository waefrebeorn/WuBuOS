/*
 * wubu_compositor_test_helpers.c -- shared test clients and listeners.
 */

#include "wubu_compositor_test_internal.h"
#include <stdio.h>
#include <string.h>

/* -- Test 17 protocol-loopback helpers ---------------------------- */
int t17_saw_shm = 0, t17_saw_xdg = 0, t17_saw_argb = 0;
uint32_t t17_shm_name = 0;
int t17_saw_compositor = 0;
uint32_t t17_comp_name = 0, t17_comp_ver = 0;
uint32_t t17_xdg_name = 0;
uint32_t t17_seat_name = 0, t17_seat_ver = 0;
uint32_t t17_output_name = 0, t17_output_ver = 0;
uint32_t t17_subcomp_name = 0;
pthread_t t17_server_thread;
int t17_server_running = 0;
void t17_reg_global(void *data, struct wl_registry *reg,
                           uint32_t name, const char *iface, uint32_t ver) {
    (void)data; (void)reg;
    if (strcmp(iface, "wl_shm") == 0) { t17_saw_shm = 1; t17_shm_name = name; }
    if (strcmp(iface, "xdg_wm_base") == 0) { t17_saw_xdg = 1; t17_xdg_name = name; }
    if (strcmp(iface, "wl_compositor") == 0) {
        t17_saw_compositor = 1; t17_comp_name = name; t17_comp_ver = ver;
    }
    if (strcmp(iface, "wl_seat") == 0) {
        t17_seat_name = name; t17_seat_ver = ver;
    }
    if (strcmp(iface, "wl_output") == 0) {
        t17_output_name = name; t17_output_ver = ver;
    }
    if (strcmp(iface, "wl_subcompositor") == 0) {
        t17_subcomp_name = name;
    }
}
void t17_reg_remove(void *d, struct wl_registry *r, uint32_t n) {
    (void)d; (void)r; (void)n;
}
void t17_shm_format(void *d, struct wl_shm *s, uint32_t fmt) {
    (void)d; (void)s;
    if (fmt == WL_SHM_FORMAT_ARGB8888) t17_saw_argb = 1;
}
void *t17_server(void *arg) {
    wl_display_run((struct wl_display *)arg);
    return NULL;
}

/* -- Test 18 wl_compositor helpers --------------------------------- */
int t18_buf_released = 0, t18_cb_done = 0;
void t18_buf_release(void *d, struct wl_buffer *b) {
    (void)d; (void)b; t18_buf_released = 1;
}
const struct wl_buffer_listener t18_buf_l = { t18_buf_release };
void t18_cb_done_fn(void *d, struct wl_callback *c, uint32_t t) {
    (void)d; (void)c; (void)t; t18_cb_done = 1;
}
const struct wl_callback_listener t18_cb_l = { t18_cb_done_fn };

/* -- Test 19 xdg helpers ------------------------------------------- */
int t19_surf_cfg_count = 0;
uint32_t t19_surf_serial = 0;
void t19_surf_configure(void *d, struct xdg_surface *s, uint32_t serial) {
    (void)d; (void)s; t19_surf_cfg_count++; t19_surf_serial = serial;
}
const struct xdg_surface_listener t19_surf_l = { t19_surf_configure };
int t19_tl_cfg_count = 0, t19_tl_closed = 0, t19_tl_maximized_seen = 0;
void t19_tl_configure(void *d, struct xdg_toplevel *t, int32_t w, int32_t h,
                             struct wl_array *states) {
    (void)d; (void)t; (void)w; (void)h;
    t19_tl_cfg_count++;
    t19_tl_maximized_seen = 0;
    if (states) {
        uint32_t *p;
        wl_array_for_each(p, states)
            if (*p == XDG_TOPLEVEL_STATE_MAXIMIZED) t19_tl_maximized_seen = 1;
    }
}
void t19_tl_close_fn(void *d, struct xdg_toplevel *t) {
    (void)d; (void)t; t19_tl_closed = 1;
}
void t19_tl_noop_bounds(void *d, struct xdg_toplevel *t, int32_t w, int32_t h) {
    (void)d; (void)t; (void)w; (void)h;
}
void t19_tl_noop_caps(void *d, struct xdg_toplevel *t, struct wl_array *a) {
    (void)d; (void)t; (void)a;
}
const struct xdg_toplevel_listener t19_tl_l = {
    t19_tl_configure, t19_tl_close_fn, t19_tl_noop_bounds, t19_tl_noop_caps
};
int t19_popup_w = -1, t19_popup_h = -1;
void t19_popup_configure(void *d, struct xdg_popup *p, int32_t x, int32_t y,
                                int32_t w, int32_t h) {
    (void)d; (void)p; (void)x; (void)y; t19_popup_w = w; t19_popup_h = h;
}
int t19_popup_done_seen = 0;
void t19_popup_noop_done(void *d, struct xdg_popup *p) {
    (void)d; (void)p; t19_popup_done_seen = 1;
}
uint32_t t19_popup_token = 0;
void t19_popup_noop_repos(void *d, struct xdg_popup *p, uint32_t token) {
    (void)d; (void)p; t19_popup_token = token;
}
const struct xdg_popup_listener t19_popup_l = {
    t19_popup_configure, t19_popup_noop_done, t19_popup_noop_repos
};

/* -- Test 20 seat helpers ------------------------------------------ */
int t20_got_name = 0;
uint32_t t20_caps = 0;
void t20_seat_name(void *d, struct wl_seat *s, const char *name) {
    (void)d; (void)s;
    if (name && strcmp(name, "seat0") == 0) t20_got_name = 1;
}
void t20_seat_caps(void *d, struct wl_seat *s, uint32_t caps) {
    (void)d; (void)s; t20_caps = caps;
}
const struct wl_seat_listener t20_seat_l = {
    .capabilities = t20_seat_caps,
    .name = t20_seat_name,
};
int t20_keymap_format = -1, t20_keymap_fd = -2;
uint32_t t20_keymap_size = 999;
int t20_kb_entered = 0, t20_kb_left = 0;
uint32_t t20_kb_enter_serial = 0;
struct wl_surface *t20_kb_surface = NULL;
uint32_t t20_key_code = 999;
int t20_key_state = -1;
uint32_t t20_mod_dep = 999;
void t20_kb_keymap(void *d, struct wl_keyboard *k, uint32_t format,
                          int32_t fd, uint32_t size) {
    (void)d; (void)k;
    t20_keymap_format = (int)format; t20_keymap_fd = fd; t20_keymap_size = size;
}
void t20_kb_enter(void *d, struct wl_keyboard *k, uint32_t serial,
                         struct wl_surface *surface, struct wl_array *keys) {
    (void)d; (void)k; (void)keys;
    t20_kb_entered = 1; t20_kb_enter_serial = serial; t20_kb_surface = surface;
}
void t20_kb_leave(void *d, struct wl_keyboard *k, uint32_t serial,
                         struct wl_surface *surface) {
    (void)d; (void)k; (void)serial; (void)surface; t20_kb_left = 1;
}
void t20_kb_key(void *d, struct wl_keyboard *k, uint32_t serial, uint32_t time,
                       uint32_t key, uint32_t state) {
    (void)d; (void)k; (void)serial; (void)time;
    t20_key_code = key; t20_key_state = (int)state;
}
void t20_kb_modifiers(void *d, struct wl_keyboard *k, uint32_t serial,
                             uint32_t dep, uint32_t lat, uint32_t lock, uint32_t grp) {
    (void)d; (void)k; (void)serial; (void)lat; (void)lock; (void)grp;
    t20_mod_dep = dep;
}
void t20_kb_repeat(void *d, struct wl_keyboard *k, int32_t rate, int32_t delay) {
    (void)d; (void)k; (void)rate; (void)delay;
}
const struct wl_keyboard_listener t20_kb_l = {
    .keymap = t20_kb_keymap,
    .enter = t20_kb_enter,
    .leave = t20_kb_leave,
    .key = t20_kb_key,
    .modifiers = t20_kb_modifiers,
    .repeat_info = t20_kb_repeat,
};
int t20_ptr_entered = 0, t20_ptr_left = 0;
uint32_t t20_ptr_serial = 0;
int32_t t20_ptr_x = 0, t20_ptr_y = 0;
uint32_t t20_btn_button = 0;
uint32_t t20_btn_serial = 0;
int t20_btn_state = -1;
void t20_ptr_enter(void *d, struct wl_pointer *p, uint32_t serial,
                          struct wl_surface *surface, wl_fixed_t x, wl_fixed_t y) {
    (void)d; (void)p; (void)surface;
    t20_ptr_entered = 1; t20_ptr_serial = serial; t20_ptr_x = x; t20_ptr_y = y;
}
void t20_ptr_leave(void *d, struct wl_pointer *p, uint32_t serial,
                          struct wl_surface *surface) {
    (void)d; (void)p; (void)serial; (void)surface; t20_ptr_left = 1;
}
void t20_ptr_motion(void *d, struct wl_pointer *p, uint32_t time,
                           wl_fixed_t x, wl_fixed_t y) {
    (void)d; (void)p; (void)time; t20_ptr_x = x; t20_ptr_y = y;
}
void t20_ptr_button(void *d, struct wl_pointer *p, uint32_t serial,
                           uint32_t time, uint32_t button, uint32_t state) {
    (void)d; (void)p; (void)time;
    t20_btn_serial = serial;
    t20_btn_button = button; t20_btn_state = (int)state;
}
const struct wl_pointer_listener t20_ptr_l = {
    .enter = t20_ptr_enter,
    .leave = t20_ptr_leave,
    .motion = t20_ptr_motion,
    .button = t20_ptr_button,
};

/* -- Test 21 output/axis helpers ----------------------------------- */
int t21_geo_x, t21_geo_y, t21_geo_pw, t21_geo_ph, t21_geo_sub;
char t21_geo_make[64], t21_geo_model[64];
int t21_geo_transform;
uint32_t t21_mode_flags;
int t21_mode_w, t21_mode_h, t21_mode_refresh;
int t21_scale = -1, t21_done_count = 0;
char t21_out_name[64], t21_out_desc[128];
void t21_out_geometry(void *d, struct wl_output *o, int32_t x, int32_t y,
                             int32_t pw, int32_t ph, int32_t subpixel,
                             const char *make, const char *model, int32_t transform) {
    (void)d; (void)o;
    t21_geo_x = x; t21_geo_y = y; t21_geo_pw = pw; t21_geo_ph = ph;
    t21_geo_sub = subpixel; t21_geo_transform = transform;
    snprintf(t21_geo_make, sizeof(t21_geo_make), "%s", make ? make : "");
    snprintf(t21_geo_model, sizeof(t21_geo_model), "%s", model ? model : "");
}
void t21_out_mode(void *d, struct wl_output *o, uint32_t flags,
                         int32_t w, int32_t h, int32_t refresh) {
    (void)d; (void)o;
    t21_mode_flags = flags; t21_mode_w = w; t21_mode_h = h; t21_mode_refresh = refresh;
}
void t21_out_done(void *d, struct wl_output *o) {
    (void)d; (void)o; t21_done_count++;
}
void t21_out_scale(void *d, struct wl_output *o, int32_t factor) {
    (void)d; (void)o; t21_scale = factor;
}
void t21_out_name_fn(void *d, struct wl_output *o, const char *name) {
    (void)d; (void)o;
    snprintf(t21_out_name, sizeof(t21_out_name), "%s", name ? name : "");
}
void t21_out_desc_fn(void *d, struct wl_output *o, const char *desc) {
    (void)d; (void)o;
    snprintf(t21_out_desc, sizeof(t21_out_desc), "%s", desc ? desc : "");
}
const struct wl_output_listener t21_out_l = {
    .geometry = t21_out_geometry,
    .mode = t21_out_mode,
    .done = t21_out_done,
    .scale = t21_out_scale,
    .name = t21_out_name_fn,
    .description = t21_out_desc_fn,
};
int t21_axis_seen = 0, t21_axis_source = -1, t21_frame_seen = 0;
uint32_t t21_axis_axis = 99;
int32_t t21_axis_value = 0;
void t21_ptr_axis(void *d, struct wl_pointer *p, uint32_t time,
                         uint32_t axis, wl_fixed_t value) {
    (void)d; (void)p; (void)time;
    t21_axis_seen = 1; t21_axis_axis = axis; t21_axis_value = value;
}
void t21_ptr_axis_source(void *d, struct wl_pointer *p, uint32_t source) {
    (void)d; (void)p; t21_axis_source = (int)source;
}
void t21_ptr_frame(void *d, struct wl_pointer *p) {
    (void)d; (void)p; t21_frame_seen = 1;
}
const struct wl_pointer_listener t21_ptr_l = {
    .enter = t20_ptr_enter,
    .leave = t20_ptr_leave,
    .motion = t20_ptr_motion,
    .button = t20_ptr_button,
    .axis = t21_ptr_axis,
    .axis_source = t21_ptr_axis_source,
    .frame = t21_ptr_frame,
};

/* -- Test 22 subsurface helpers ------------------------------------ */
int t22_frame_done = 0;
void t22_cb_done(void *d, struct wl_callback *cb, uint32_t time) {
    (void)d; (void)cb; (void)time; t22_frame_done = 1;
}
const struct wl_callback_listener t22_cb_l = { t22_cb_done };
