/*
 * wubu_compositor_test_internal.h -- declarations shared by compositor test leaves.
 */
#ifndef WUBU_COMPOSITOR_TEST_INTERNAL_H
#define WUBU_COMPOSITOR_TEST_INTERNAL_H

#include "wubu_compositor.h"
#include <pthread.h>
#include <stdint.h>
#include <wayland-client.h>
#include "../xdg-shell-client-protocol.h"

extern int t17_saw_shm;
extern int t17_saw_xdg;
extern int t17_saw_argb;
extern uint32_t t17_shm_name;
extern int t17_saw_compositor;
extern uint32_t t17_comp_name;
extern uint32_t t17_comp_ver;
extern uint32_t t17_xdg_name;
extern uint32_t t17_seat_name;
extern uint32_t t17_seat_ver;
extern uint32_t t17_output_name;
extern uint32_t t17_output_ver;
extern uint32_t t17_subcomp_name;
extern pthread_t t17_server_thread;
extern int t17_server_running;
extern void t17_reg_global(void *data, struct wl_registry *reg, uint32_t name, const char *iface, uint32_t ver);
extern void t17_reg_remove(void *d, struct wl_registry *r, uint32_t n);
extern void t17_shm_format(void *d, struct wl_shm *s, uint32_t fmt);
extern void *t17_server(void *arg);
extern int t18_buf_released;
extern int t18_cb_done;
extern void t18_buf_release(void *d, struct wl_buffer *b);
extern const struct wl_buffer_listener t18_buf_l;
extern void t18_cb_done_fn(void *d, struct wl_callback *c, uint32_t t);
extern const struct wl_callback_listener t18_cb_l;
extern int t19_surf_cfg_count;
extern uint32_t t19_surf_serial;
extern void t19_surf_configure(void *d, struct xdg_surface *s, uint32_t serial);
extern const struct xdg_surface_listener t19_surf_l;
extern int t19_tl_cfg_count;
extern int t19_tl_closed;
extern int t19_tl_maximized_seen;
extern void t19_tl_configure(void *d, struct xdg_toplevel *t, int32_t w, int32_t h, struct wl_array *states);
extern void t19_tl_close_fn(void *d, struct xdg_toplevel *t);
extern void t19_tl_noop_bounds(void *d, struct xdg_toplevel *t, int32_t w, int32_t h);
extern void t19_tl_noop_caps(void *d, struct xdg_toplevel *t, struct wl_array *a);
extern const struct xdg_toplevel_listener t19_tl_l;
extern int t19_popup_w;
extern int t19_popup_h;
extern void t19_popup_configure(void *d, struct xdg_popup *p, int32_t x, int32_t y, int32_t w, int32_t h);
extern int t19_popup_done_seen;
extern void t19_popup_noop_done(void *d, struct xdg_popup *p);
extern uint32_t t19_popup_token;
extern void t19_popup_noop_repos(void *d, struct xdg_popup *p, uint32_t token);
extern const struct xdg_popup_listener t19_popup_l;
extern int t20_got_name;
extern uint32_t t20_caps;
extern void t20_seat_name(void *d, struct wl_seat *s, const char *name);
extern void t20_seat_caps(void *d, struct wl_seat *s, uint32_t caps);
extern const struct wl_seat_listener t20_seat_l;
extern int t20_keymap_format;
extern int t20_keymap_fd;
extern uint32_t t20_keymap_size;
extern int t20_kb_entered;
extern int t20_kb_left;
extern uint32_t t20_kb_enter_serial;
extern struct wl_surface * t20_kb_surface;
extern uint32_t t20_key_code;
extern int t20_key_state;
extern uint32_t t20_mod_dep;
extern void t20_kb_keymap(void *d, struct wl_keyboard *k, uint32_t format, int32_t fd, uint32_t size);
extern void t20_kb_enter(void *d, struct wl_keyboard *k, uint32_t serial, struct wl_surface *surface, struct wl_array *keys);
extern void t20_kb_leave(void *d, struct wl_keyboard *k, uint32_t serial, struct wl_surface *surface);
extern void t20_kb_key(void *d, struct wl_keyboard *k, uint32_t serial, uint32_t time, uint32_t key, uint32_t state);
extern void t20_kb_modifiers(void *d, struct wl_keyboard *k, uint32_t serial, uint32_t dep, uint32_t lat, uint32_t lock, uint32_t grp);
extern void t20_kb_repeat(void *d, struct wl_keyboard *k, int32_t rate, int32_t delay);
extern const struct wl_keyboard_listener t20_kb_l;
extern int t20_ptr_entered;
extern int t20_ptr_left;
extern uint32_t t20_ptr_serial;
extern int32_t t20_ptr_x;
extern int32_t t20_ptr_y;
extern uint32_t t20_btn_button;
extern uint32_t t20_btn_serial;
extern int t20_btn_state;
extern void t20_ptr_enter(void *d, struct wl_pointer *p, uint32_t serial, struct wl_surface *surface, wl_fixed_t x, wl_fixed_t y);
extern void t20_ptr_leave(void *d, struct wl_pointer *p, uint32_t serial, struct wl_surface *surface);
extern void t20_ptr_motion(void *d, struct wl_pointer *p, uint32_t time, wl_fixed_t x, wl_fixed_t y);
extern void t20_ptr_button(void *d, struct wl_pointer *p, uint32_t serial, uint32_t time, uint32_t button, uint32_t state);
extern const struct wl_pointer_listener t20_ptr_l;
extern int t21_geo_x;
extern int t21_geo_y;
extern int t21_geo_pw;
extern int t21_geo_ph;
extern int t21_geo_sub;
extern char t21_geo_make[64];
extern char t21_geo_model[64];
extern int t21_geo_transform;
extern uint32_t t21_mode_flags;
extern int t21_mode_w;
extern int t21_mode_h;
extern int t21_mode_refresh;
extern int t21_scale;
extern int t21_done_count;
extern char t21_out_name[64];
extern char t21_out_desc[128];
extern void t21_out_geometry(void *d, struct wl_output *o, int32_t x, int32_t y, int32_t pw, int32_t ph, int32_t subpixel, const char *make, const char *model, int32_t transform);
extern void t21_out_mode(void *d, struct wl_output *o, uint32_t flags, int32_t w, int32_t h, int32_t refresh);
extern void t21_out_done(void *d, struct wl_output *o);
extern void t21_out_scale(void *d, struct wl_output *o, int32_t factor);
extern void t21_out_name_fn(void *d, struct wl_output *o, const char *name);
extern void t21_out_desc_fn(void *d, struct wl_output *o, const char *desc);
extern const struct wl_output_listener t21_out_l;
extern int t21_axis_seen;
extern int t21_axis_source;
extern int t21_frame_seen;
extern uint32_t t21_axis_axis;
extern int32_t t21_axis_value;
extern void t21_ptr_axis(void *d, struct wl_pointer *p, uint32_t time, uint32_t axis, wl_fixed_t value);
extern void t21_ptr_axis_source(void *d, struct wl_pointer *p, uint32_t source);
extern void t21_ptr_frame(void *d, struct wl_pointer *p);
extern const struct wl_pointer_listener t21_ptr_l;
extern int t22_frame_done;
extern void t22_cb_done(void *d, struct wl_callback *cb, uint32_t time);
extern const struct wl_callback_listener t22_cb_l;

int compositor_test_core(WuBuCompositor *comp, WuBuWindow *win);
int compositor_test_surface_protocol(WuBuCompositor *comp);
int compositor_test_xdg_protocol(WuBuCompositor *comp);
int compositor_test_seat_protocol(WuBuCompositor *comp);
int compositor_test_output_protocol(WuBuCompositor *comp);
int compositor_test_subsurface_protocol(WuBuCompositor *comp);
int compositor_test_popup_positioning(WuBuCompositor *comp);
int compositor_test_interactive_grabs(WuBuCompositor *comp);
int compositor_test_loopback(WuBuCompositor *comp);

#endif /* WUBU_COMPOSITOR_TEST_INTERNAL_H */
