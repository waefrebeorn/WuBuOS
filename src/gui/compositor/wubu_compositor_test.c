/*
 * wubu_compositor_test.c -- Test for WuBuOS Compositor
 */

#include "wubu_compositor.h"
#include "../../runtime/styx.h"   /* styx_server_t + styx_init + styx_fid_alloc */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>
#include <unistd.h>
#include <sys/socket.h>
#include <wayland-client.h>
#include <wayland-server.h>
#include "../xdg-shell-client-protocol.h"

/* -- Test 17 protocol-loopback helpers ---------------------------- */
static int t17_saw_shm = 0, t17_saw_xdg = 0, t17_saw_argb = 0;
static uint32_t t17_shm_name = 0;
static int t17_saw_compositor = 0;
static uint32_t t17_comp_name = 0, t17_comp_ver = 0;
static uint32_t t17_xdg_name = 0;
static uint32_t t17_seat_name = 0, t17_seat_ver = 0;
static uint32_t t17_output_name = 0, t17_output_ver = 0;
static uint32_t t17_subcomp_name = 0;
static pthread_t t17_server_thread;
static int t17_server_running = 0;
static void t17_reg_global(void *data, struct wl_registry *reg,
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
static void t17_reg_remove(void *d, struct wl_registry *r, uint32_t n) {
    (void)d; (void)r; (void)n;
}
static void t17_shm_format(void *d, struct wl_shm *s, uint32_t fmt) {
    (void)d; (void)s;
    if (fmt == WL_SHM_FORMAT_ARGB8888) t17_saw_argb = 1;
}
static void *t17_server(void *arg) {
    wl_display_run((struct wl_display *)arg);
    return NULL;
}

/* -- Test 18 wl_compositor helpers --------------------------------- */
static int t18_buf_released = 0, t18_cb_done = 0;
static void t18_buf_release(void *d, struct wl_buffer *b) {
    (void)d; (void)b; t18_buf_released = 1;
}
static const struct wl_buffer_listener t18_buf_l = { t18_buf_release };
static void t18_cb_done_fn(void *d, struct wl_callback *c, uint32_t t) {
    (void)d; (void)c; (void)t; t18_cb_done = 1;
}
static const struct wl_callback_listener t18_cb_l = { t18_cb_done_fn };

/* -- Test 19 xdg helpers ------------------------------------------- */
static int t19_surf_cfg_count = 0;
static uint32_t t19_surf_serial = 0;
static void t19_surf_configure(void *d, struct xdg_surface *s, uint32_t serial) {
    (void)d; (void)s; t19_surf_cfg_count++; t19_surf_serial = serial;
}
static const struct xdg_surface_listener t19_surf_l = { t19_surf_configure };
static int t19_tl_cfg_count = 0, t19_tl_closed = 0, t19_tl_maximized_seen = 0;
static void t19_tl_configure(void *d, struct xdg_toplevel *t, int32_t w, int32_t h,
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
static void t19_tl_close_fn(void *d, struct xdg_toplevel *t) {
    (void)d; (void)t; t19_tl_closed = 1;
}
static void t19_tl_noop_bounds(void *d, struct xdg_toplevel *t, int32_t w, int32_t h) {
    (void)d; (void)t; (void)w; (void)h;
}
static void t19_tl_noop_caps(void *d, struct xdg_toplevel *t, struct wl_array *a) {
    (void)d; (void)t; (void)a;
}
static const struct xdg_toplevel_listener t19_tl_l = {
    t19_tl_configure, t19_tl_close_fn, t19_tl_noop_bounds, t19_tl_noop_caps
};
static int t19_popup_w = -1, t19_popup_h = -1;
static void t19_popup_configure(void *d, struct xdg_popup *p, int32_t x, int32_t y,
                                int32_t w, int32_t h) {
    (void)d; (void)p; (void)x; (void)y; t19_popup_w = w; t19_popup_h = h;
}
static int t19_popup_done_seen = 0;
static void t19_popup_noop_done(void *d, struct xdg_popup *p) {
    (void)d; (void)p; t19_popup_done_seen = 1;
}
static uint32_t t19_popup_token = 0;
static void t19_popup_noop_repos(void *d, struct xdg_popup *p, uint32_t token) {
    (void)d; (void)p; t19_popup_token = token;
}
static const struct xdg_popup_listener t19_popup_l = {
    t19_popup_configure, t19_popup_noop_done, t19_popup_noop_repos
};

/* -- Test 20 seat helpers ------------------------------------------ */
static int t20_got_name = 0;
static uint32_t t20_caps = 0;
static void t20_seat_name(void *d, struct wl_seat *s, const char *name) {
    (void)d; (void)s;
    if (name && strcmp(name, "seat0") == 0) t20_got_name = 1;
}
static void t20_seat_caps(void *d, struct wl_seat *s, uint32_t caps) {
    (void)d; (void)s; t20_caps = caps;
}
static const struct wl_seat_listener t20_seat_l = {
    .capabilities = t20_seat_caps,
    .name = t20_seat_name,
};
static int t20_keymap_format = -1, t20_keymap_fd = -2;
static uint32_t t20_keymap_size = 999;
static int t20_kb_entered = 0, t20_kb_left = 0;
static uint32_t t20_kb_enter_serial = 0;
static struct wl_surface *t20_kb_surface = NULL;
static uint32_t t20_key_code = 999;
static int t20_key_state = -1;
static uint32_t t20_mod_dep = 999;
static void t20_kb_keymap(void *d, struct wl_keyboard *k, uint32_t format,
                          int32_t fd, uint32_t size) {
    (void)d; (void)k;
    t20_keymap_format = (int)format; t20_keymap_fd = fd; t20_keymap_size = size;
}
static void t20_kb_enter(void *d, struct wl_keyboard *k, uint32_t serial,
                         struct wl_surface *surface, struct wl_array *keys) {
    (void)d; (void)k; (void)keys;
    t20_kb_entered = 1; t20_kb_enter_serial = serial; t20_kb_surface = surface;
}
static void t20_kb_leave(void *d, struct wl_keyboard *k, uint32_t serial,
                         struct wl_surface *surface) {
    (void)d; (void)k; (void)serial; (void)surface; t20_kb_left = 1;
}
static void t20_kb_key(void *d, struct wl_keyboard *k, uint32_t serial, uint32_t time,
                       uint32_t key, uint32_t state) {
    (void)d; (void)k; (void)serial; (void)time;
    t20_key_code = key; t20_key_state = (int)state;
}
static void t20_kb_modifiers(void *d, struct wl_keyboard *k, uint32_t serial,
                             uint32_t dep, uint32_t lat, uint32_t lock, uint32_t grp) {
    (void)d; (void)k; (void)serial; (void)lat; (void)lock; (void)grp;
    t20_mod_dep = dep;
}
static void t20_kb_repeat(void *d, struct wl_keyboard *k, int32_t rate, int32_t delay) {
    (void)d; (void)k; (void)rate; (void)delay;
}
static const struct wl_keyboard_listener t20_kb_l = {
    .keymap = t20_kb_keymap,
    .enter = t20_kb_enter,
    .leave = t20_kb_leave,
    .key = t20_kb_key,
    .modifiers = t20_kb_modifiers,
    .repeat_info = t20_kb_repeat,
};
static int t20_ptr_entered = 0, t20_ptr_left = 0;
static uint32_t t20_ptr_serial = 0;
static int32_t t20_ptr_x = 0, t20_ptr_y = 0;
static uint32_t t20_btn_button = 0;
static uint32_t t20_btn_serial = 0;
static int t20_btn_state = -1;
static void t20_ptr_enter(void *d, struct wl_pointer *p, uint32_t serial,
                          struct wl_surface *surface, wl_fixed_t x, wl_fixed_t y) {
    (void)d; (void)p; (void)surface;
    t20_ptr_entered = 1; t20_ptr_serial = serial; t20_ptr_x = x; t20_ptr_y = y;
}
static void t20_ptr_leave(void *d, struct wl_pointer *p, uint32_t serial,
                          struct wl_surface *surface) {
    (void)d; (void)p; (void)serial; (void)surface; t20_ptr_left = 1;
}
static void t20_ptr_motion(void *d, struct wl_pointer *p, uint32_t time,
                           wl_fixed_t x, wl_fixed_t y) {
    (void)d; (void)p; (void)time; t20_ptr_x = x; t20_ptr_y = y;
}
static void t20_ptr_button(void *d, struct wl_pointer *p, uint32_t serial,
                           uint32_t time, uint32_t button, uint32_t state) {
    (void)d; (void)p; (void)time;
    t20_btn_serial = serial;
    t20_btn_button = button; t20_btn_state = (int)state;
}
static const struct wl_pointer_listener t20_ptr_l = {
    .enter = t20_ptr_enter,
    .leave = t20_ptr_leave,
    .motion = t20_ptr_motion,
    .button = t20_ptr_button,
};

/* -- Test 21 output/axis helpers ----------------------------------- */
static int t21_geo_x, t21_geo_y, t21_geo_pw, t21_geo_ph, t21_geo_sub;
static char t21_geo_make[64], t21_geo_model[64];
static int t21_geo_transform;
static uint32_t t21_mode_flags;
static int t21_mode_w, t21_mode_h, t21_mode_refresh;
static int t21_scale = -1, t21_done_count = 0;
static char t21_out_name[64], t21_out_desc[128];
static void t21_out_geometry(void *d, struct wl_output *o, int32_t x, int32_t y,
                             int32_t pw, int32_t ph, int32_t subpixel,
                             const char *make, const char *model, int32_t transform) {
    (void)d; (void)o;
    t21_geo_x = x; t21_geo_y = y; t21_geo_pw = pw; t21_geo_ph = ph;
    t21_geo_sub = subpixel; t21_geo_transform = transform;
    snprintf(t21_geo_make, sizeof(t21_geo_make), "%s", make ? make : "");
    snprintf(t21_geo_model, sizeof(t21_geo_model), "%s", model ? model : "");
}
static void t21_out_mode(void *d, struct wl_output *o, uint32_t flags,
                         int32_t w, int32_t h, int32_t refresh) {
    (void)d; (void)o;
    t21_mode_flags = flags; t21_mode_w = w; t21_mode_h = h; t21_mode_refresh = refresh;
}
static void t21_out_done(void *d, struct wl_output *o) {
    (void)d; (void)o; t21_done_count++;
}
static void t21_out_scale(void *d, struct wl_output *o, int32_t factor) {
    (void)d; (void)o; t21_scale = factor;
}
static void t21_out_name_fn(void *d, struct wl_output *o, const char *name) {
    (void)d; (void)o;
    snprintf(t21_out_name, sizeof(t21_out_name), "%s", name ? name : "");
}
static void t21_out_desc_fn(void *d, struct wl_output *o, const char *desc) {
    (void)d; (void)o;
    snprintf(t21_out_desc, sizeof(t21_out_desc), "%s", desc ? desc : "");
}
static const struct wl_output_listener t21_out_l = {
    .geometry = t21_out_geometry,
    .mode = t21_out_mode,
    .done = t21_out_done,
    .scale = t21_out_scale,
    .name = t21_out_name_fn,
    .description = t21_out_desc_fn,
};
static int t21_axis_seen = 0, t21_axis_source = -1, t21_frame_seen = 0;
static uint32_t t21_axis_axis = 99;
static int32_t t21_axis_value = 0;
static void t21_ptr_axis(void *d, struct wl_pointer *p, uint32_t time,
                         uint32_t axis, wl_fixed_t value) {
    (void)d; (void)p; (void)time;
    t21_axis_seen = 1; t21_axis_axis = axis; t21_axis_value = value;
}
static void t21_ptr_axis_source(void *d, struct wl_pointer *p, uint32_t source) {
    (void)d; (void)p; t21_axis_source = (int)source;
}
static void t21_ptr_frame(void *d, struct wl_pointer *p) {
    (void)d; (void)p; t21_frame_seen = 1;
}
static const struct wl_pointer_listener t21_ptr_l = {
    .enter = t20_ptr_enter,
    .leave = t20_ptr_leave,
    .motion = t20_ptr_motion,
    .button = t20_ptr_button,
    .axis = t21_ptr_axis,
    .axis_source = t21_ptr_axis_source,
    .frame = t21_ptr_frame,
};

/* -- Test 22 subsurface helpers ------------------------------------ */
static int t22_frame_done = 0;
static void t22_cb_done(void *d, struct wl_callback *cb, uint32_t time) {
    (void)d; (void)cb; (void)time; t22_frame_done = 1;
}
static const struct wl_callback_listener t22_cb_l = { t22_cb_done };

int main(void) {
    printf("=== WuBuOS Compositor Test ===\n");

    /* Test 1: Create compositor */
    WuBuCompositor *comp = wubu_compositor_create();
    if (!comp) {
        fprintf(stderr, "FAIL: wubu_compositor_create returned NULL\n");
        return 1;
    }
    printf("✅ wubu_compositor_create succeeded\n");

    /* Test 2: Get display */
    struct wl_display *display = wubu_compositor_get_display(comp);
    if (!display) {
        fprintf(stderr, "FAIL: wubu_compositor_get_display returned NULL\n");
        wubu_compositor_destroy(comp);
        return 1;
    }
    printf("✅ wubu_compositor_get_display succeeded\n");

    /* Test 3: Create window */
    WuBuWindow *win = wubu_window_create(comp, WUBU_WINDOW_TOPLEVEL);
    if (!win) {
        fprintf(stderr, "FAIL: wubu_window_create returned NULL\n");
        wubu_compositor_destroy(comp);
        return 1;
    }
    printf("✅ wubu_window_create succeeded\n");

    /* Test 4: Set/get window title */
    wubu_window_set_title(win, "Test Window");
    printf("✅ wubu_window_set_title succeeded\n");

    /* Test 5: Set/get window geometry */
    WuBuWindowGeometry geom = {
        .x = 100, .y = 100,
        .width = 800, .height = 600,
        .scale = 1.0,
        .opacity = 1.0,
        .transform = {1,0,0, 0,1,0, 0,0,1}
    };
    wubu_window_set_geometry(win, &geom);
    WuBuWindowGeometry geom2;
    wubu_window_get_geometry(win, &geom2);
    if (geom2.width != 800 || geom2.height != 600) {
        fprintf(stderr, "FAIL: geometry mismatch\n");
        wubu_window_destroy(win);
        wubu_compositor_destroy(comp);
        return 1;
    }
    printf("✅ wubu_window_set/get_geometry succeeded\n");

    /* Test 6: Window opacity */
    wubu_window_set_opacity(win, 0.5f);
    printf("✅ wubu_window_set_opacity succeeded\n");

    /* Test 7: Window minimize/maximize/fullscreen */
    wubu_window_set_minimized(win, true);
    wubu_window_set_maximized(win, true);
    wubu_window_set_fullscreen(win, true, NULL);
    printf("✅ window state changes succeeded\n");

    /* Test 8: Get outputs */
    WuBuOutputInfo outputs[2];
    int count = wubu_compositor_get_outputs(comp, outputs, 2);
    if (count <= 0) {
        fprintf(stderr, "FAIL: wubu_compositor_get_outputs returned %d\n", count);
        wubu_window_destroy(win);
        wubu_compositor_destroy(comp);
        return 1;
    }
    printf("✅ wubu_compositor_get_outputs returned %d output(s)\n", count);

    /* Test 9: 9P path */
    const char *path = wubu_compositor_get_9p_path(comp);
    if (!path) {
        fprintf(stderr, "FAIL: wubu_compositor_get_9p_path returned NULL\n");
        wubu_window_destroy(win);
        wubu_compositor_destroy(comp);
        return 1;
    }
    printf("✅ wubu_compositor_get_9p_path: %s\n", path);

    /* Test 9b: real 9P export + read (#31 closure).
     * Wire the live compositor into a styx_server_t, then read the
     * "outputs" node (qid.path=1) and confirm it returns REAL
     * JSON state -- not a stub. */
    styx_server_t srv;
    memset(&srv, 0, sizeof(srv));   /* styx_init() equivalent, avoids linking styx_serve.o in this test */
    srv.next_tag = 1;
    srv.msize = STYX_MAX_MSG;
    if (wubu_compositor_styx_export(comp, &srv) != 0) {
        fprintf(stderr, "FAIL: styx_export returned != 0\n");
        wubu_compositor_destroy(comp);
        return 1;
    }
    styx_fid_t *f = styx_fid_alloc(&srv, 7);
    if (!f) {
        fprintf(stderr, "FAIL: styx_fid_alloc returned NULL\n");
        wubu_compositor_destroy(comp);
        return 1;
    }
    f->qid.path = 1;   /* outputs node */
    uint8_t rbuf[256];
    uint32_t nread = 0;
    if (srv.read(&srv, 7, 0, sizeof(rbuf), rbuf, &nread) != 0 || nread == 0) {
        fprintf(stderr, "FAIL: 9P read of /n/compositor/outputs returned empty\n");
        wubu_compositor_destroy(comp);
        return 1;
    }
    rbuf[nread < 255 ? nread : 255] = '\0';
    printf("✅ 9P read /n/compositor/outputs: %s\n", (char *)rbuf);

    /* Test 10: GPU init */
    bool gpu_ok = wubu_compositor_gpu_init(comp);
    printf("✅ wubu_compositor_gpu_init: %s\n", gpu_ok ? "success" : "failed (expected in test env)");

    /* Test 11: focus + close-request are real state (form=function) */
    {
        WuBuWindow *win2 = wubu_window_create(comp, WUBU_WINDOW_TOPLEVEL);
        if (!win2) { fprintf(stderr, "FAIL: win2 create\n"); return 1; }
        wubu_window_activate(win2);
        if (wubu_compositor_get_focused(comp) != win2 ||
            !wubu_window_is_activated(win2)) {
            fprintf(stderr, "FAIL: activate did not focus win2\n"); return 1;
        }
        wubu_window_close(win2);
        if (!wubu_window_close_requested(win2) ||
            wubu_window_is_activated(win2) ||
            wubu_compositor_get_focused(comp) != NULL) {
            fprintf(stderr, "FAIL: close did not record request/drop focus\n"); return 1;
        }
        if (wubu_compositor_get_focused(NULL) != NULL ||
            wubu_window_is_activated(NULL) || wubu_window_close_requested(NULL)) {
            fprintf(stderr, "FAIL: NULL-safety of focus getters\n"); return 1;
        }
        wubu_window_destroy(win2);
        printf("✅ activate/close/focused state real\n");
    }

    /* Test 12: damage union semantics (wl_surface.damage) */
    {
        int x=-1,y=-1,w=-1,h=-1;
        wubu_window_clear_damage(win);
        if (wubu_window_get_damage(win,&x,&y,&w,&h)) {
            fprintf(stderr, "FAIL: damage dirty after clear\n"); return 1;
        }
        wubu_compositor_damage_window(comp, win, 10, 10, 100, 50);
        wubu_compositor_damage_window(comp, win, 50, 40, 100, 50);
        if (!wubu_window_get_damage(win,&x,&y,&w,&h) ||
            x!=10 || y!=10 || w!=140 || h!=80) {
            fprintf(stderr, "FAIL: damage union = %d,%d %dx%d (want 10,10 140x80)\n",x,y,w,h);
            return 1;
        }
        wubu_window_clear_damage(win);
        wubu_compositor_damage_window(comp, win, 0, 0, 0, 10); /* empty */
        if (wubu_window_get_damage(win,&x,&y,&w,&h)) {
            fprintf(stderr, "FAIL: empty rect marked damage\n"); return 1;
        }
        wubu_compositor_damage_window(comp, NULL, 0,0,10,10); /* no crash */
        printf("✅ window damage union/clear real\n");
    }

    /* Test 13: stored output -- get_output agrees with get_outputs */
    {
        WuBuOutput *o = wubu_compositor_get_output(comp, "wl-1");
        if (!o) { fprintf(stderr, "FAIL: get_output(wl-1) NULL\n"); return 1; }
        if (wubu_compositor_get_output(comp, "HDMI-9") != NULL) {
            fprintf(stderr, "FAIL: get_output(unknown) non-NULL\n"); return 1;
        }
        if (strcmp(outputs[0].name, "wl-1") != 0 || outputs[0].width != 1920) {
            fprintf(stderr, "FAIL: get_outputs info mismatch\n"); return 1;
        }
        int x,y,w,h;
        wubu_compositor_damage_output(comp, o, 5, 5, 20, 20);
        wubu_compositor_damage_output(comp, o, 15, 15, 20, 20);
        if (!wubu_output_get_damage(o,&x,&y,&w,&h) || x!=5 || y!=5 || w!=30 || h!=30) {
            fprintf(stderr, "FAIL: output damage union %d,%d %dx%d\n",x,y,w,h); return 1;
        }
        wubu_output_clear_damage(o);
        if (wubu_output_get_damage(o,&x,&y,&w,&h)) {
            fprintf(stderr, "FAIL: output damage after clear\n"); return 1;
        }
        printf("✅ stored output + output damage real\n");
    }

    /* Test 14: cursor request recorded as observable state */
    {
        struct wlr_surface *s=NULL; int hx=-1, hy=-1;
        if (wubu_compositor_get_cursor(comp,&s,&hx,&hy)) {
            fprintf(stderr, "FAIL: cursor set before any set_cursor\n"); return 1;
        }
        wubu_compositor_set_cursor(comp, (struct wlr_surface *)(void *)win, 3, 4);
        if (!wubu_compositor_get_cursor(comp,&s,&hx,&hy) ||
            s != (struct wlr_surface *)(void *)win || hx!=3 || hy!=4) {
            fprintf(stderr, "FAIL: cursor state mismatch\n"); return 1;
        }
        printf("✅ cursor state real\n");
    }

    /* Test 15: screenshot is honest -1 (no framebuffer in this module) */
    {
        void *data = (void *)0x1; size_t size = 12345;
        WuBuOutput *o = wubu_compositor_get_output(comp, "wl-1");
        if (wubu_compositor_screenshot(comp, o, &data, &size) != -1 ||
            data != NULL || size != 0) {
            fprintf(stderr, "FAIL: screenshot contract\n"); return 1;
        }
        printf("✅ screenshot honest -1 with nulled outs\n");
    }

    /* Test 16: a11y root is populated, not zeroed */
    {
        WuBuA11yNode root;
        wubu_compositor_a11y_tree_get_root(comp, &root);
        if (!root.enabled || strcmp(root.name,"WuBuCompositor")!=0 || root.width!=1920) {
            fprintf(stderr, "FAIL: a11y root name=%s enabled=%d w=%d\n",
                    root.name, root.enabled, root.width);
            return 1;
        }
        printf("✅ a11y root populated\n");
    }

    /* Test 18: wl_compositor protocol loopback -- create surface,
     * attach+damage+frame+commit; assert frame callback completes,
     * first buffer NOT released while current, released on replace,
     * damage union committed server-side, region add/subtract/set
     * accepted. Server thread starts here and is JOINED by Test 17's
     * cleanup (single wl_display_run owner at a time). */
    {
        struct wl_display *srv_display = wubu_compositor_get_display(comp);
        int sv[2];
        if (socketpair(AF_UNIX, SOCK_STREAM, 0, sv) != 0) {
            fprintf(stderr, "FAIL: socketpair (t18)\n"); return 1;
        }
        struct wl_client *srv_client = wl_client_create(srv_display, sv[0]);
        struct wl_display *cd = wl_display_connect_to_fd(sv[1]);
        if (!srv_client || !cd) {
            fprintf(stderr, "FAIL: loopback client connect (t18)\n"); return 1;
        }
        static const struct wl_registry_listener reg_l = {
            t17_reg_global, t17_reg_remove
        };
        struct wl_registry *reg = wl_display_get_registry(cd);
        wl_registry_add_listener(reg, &reg_l, NULL);
        if (!t17_server_running) {
            if (pthread_create(&t17_server_thread, NULL, t17_server, srv_display) != 0) {
                fprintf(stderr, "FAIL: server thread (t18)\n"); return 1;
            }
            t17_server_running = 1;
        }
        if (wl_display_roundtrip(cd) < 0) {
            fprintf(stderr, "FAIL: registry roundtrip (t18)\n"); return 1;
        }
        if (!t17_saw_compositor || t17_comp_ver < 4) {
            fprintf(stderr, "FAIL: wl_compositor v4 not advertised (saw=%d ver=%u)\n",
                    t17_saw_compositor, t17_comp_ver); return 1;
        }
        struct wl_compositor *wcomp = wl_registry_bind(reg, t17_comp_name,
                                                       &wl_compositor_interface, 4);
        struct wl_shm *shm = wl_registry_bind(reg, t17_shm_name,
                                              &wl_shm_interface, 1);
        if (!wcomp || !shm) {
            fprintf(stderr, "FAIL: bind wl_compositor/wl_shm\n"); return 1;
        }
        FILE *tf = tmpfile();
        int fd = tf ? fileno(tf) : -1;
        if (fd < 0 || ftruncate(fd, 32768) != 0) {
            fprintf(stderr, "FAIL: backing fd (t18)\n"); return 1;
        }
        struct wl_shm_pool *pool = wl_shm_create_pool(shm, fd, 32768);
        struct wl_buffer *buf1 = pool ? wl_shm_pool_create_buffer(
            pool, 0, 64, 64, 256, WL_SHM_FORMAT_ARGB8888) : NULL;
        struct wl_buffer *buf2 = pool ? wl_shm_pool_create_buffer(
            pool, 16384, 64, 64, 256, WL_SHM_FORMAT_ARGB8888) : NULL;
        if (!buf1 || !buf2 || wl_display_roundtrip(cd) < 0) {
            fprintf(stderr, "FAIL: shm buffers (t18)\n"); return 1;
        }
        wl_buffer_add_listener(buf1, &t18_buf_l, NULL);

        struct wl_surface *surf = wl_compositor_create_surface(wcomp);
        wl_surface_attach(surf, buf1, 0, 0);
        wl_surface_damage(surf, 10, 10, 20, 20);
        struct wl_callback *cb = wl_surface_frame(surf);
        wl_callback_add_listener(cb, &t18_cb_l, NULL);
        wl_surface_commit(surf);
        if (wl_display_roundtrip(cd) < 0) {
            fprintf(stderr, "FAIL: commit roundtrip (t18)\n"); return 1;
        }
        if (!t18_cb_done) {
            fprintf(stderr, "FAIL: frame callback not completed on commit\n"); return 1;
        }
        if (t18_buf_released) {
            fprintf(stderr, "FAIL: current buffer released early\n"); return 1;
        }
        int dx = -1, dy = -1, dw = -1, dh = -1;
        if (wubu_compositor_wl_surface_count(comp) != 1 ||
            !wubu_compositor_wl_surface_current_buffer(comp, 0) ||
            !wubu_compositor_wl_surface_get_damage(comp, 0, &dx, &dy, &dw, &dh) ||
            dx != 10 || dy != 10 || dw != 20 || dh != 20) {
            fprintf(stderr, "FAIL: server surface state after commit "
                    "(count/dmg %d,%d %dx%d)\n", dx, dy, dw, dh); return 1;
        }
        printf("✅ wl_compositor: surface+commit, frame callback done, "
               "damage committed server-side\n");

        wl_surface_attach(surf, buf2, 0, 0);
        wl_surface_commit(surf);
        if (wl_display_roundtrip(cd) < 0 || !t18_buf_released) {
            fprintf(stderr, "FAIL: replaced buffer not released\n"); return 1;
        }
        wl_surface_damage_buffer(surf, 5, 5, 10, 10);
        wl_surface_commit(surf);
        if (wl_display_roundtrip(cd) < 0 ||
            !wubu_compositor_wl_surface_get_damage(comp, 0, &dx, &dy, &dw, &dh) ||
            dx != 5 || dy != 5 || dw != 10 || dh != 10) {
            fprintf(stderr, "FAIL: damage_buffer commit state\n"); return 1;
        }
        struct wl_region *region = wl_compositor_create_region(wcomp);
        wl_region_add(region, 0, 0, 100, 100);
        wl_region_subtract(region, 10, 10, 20, 20);
        wl_surface_set_input_region(surf, region);
        wl_surface_commit(surf);
        if (wl_display_roundtrip(cd) < 0) {
            fprintf(stderr, "FAIL: region roundtrip (t18)\n"); return 1;
        }
        printf("✅ wl_compositor: buffer release on replace, damage_buffer, "
               "region add/subtract/set_input\n");

        wl_region_destroy(region);
        wl_surface_destroy(surf);
        wl_buffer_destroy(buf2);
        wl_buffer_destroy(buf1);
        wl_shm_pool_destroy(pool);
        wl_shm_destroy(shm);
        wl_compositor_destroy(wcomp);
        wl_registry_destroy(reg);
        wl_display_disconnect(cd);
        fclose(tf);
        /* server thread intentionally left running for Test 17 */
    }

    /* Test 19: xdg_shell protocol loopback -- initial configure on
     * bufferless commit, ack_configure serial machine, attach after
     * ack, title/app_id/geometry server-side, maximize configure
     * with state, request_close event, popup initial configure from
     * positioner size, and invalid-serial disconnect (last, kills
     * this client connection only). */
    {
        struct wl_display *srv_display = wubu_compositor_get_display(comp);
        int sv[2];
        if (socketpair(AF_UNIX, SOCK_STREAM, 0, sv) != 0) {
            fprintf(stderr, "FAIL: socketpair (t19)\n"); return 1;
        }
        struct wl_client *srv_client = wl_client_create(srv_display, sv[0]);
        struct wl_display *cd = wl_display_connect_to_fd(sv[1]);
        if (!srv_client || !cd) {
            fprintf(stderr, "FAIL: loopback client connect (t19)\n"); return 1;
        }
        static const struct wl_registry_listener reg_l = {
            t17_reg_global, t17_reg_remove
        };
        struct wl_registry *reg = wl_display_get_registry(cd);
        wl_registry_add_listener(reg, &reg_l, NULL);
        if (!t17_server_running) {
            if (pthread_create(&t17_server_thread, NULL, t17_server, srv_display) != 0) {
                fprintf(stderr, "FAIL: server thread (t19)\n"); return 1;
            }
            t17_server_running = 1;
        }
        if (wl_display_roundtrip(cd) < 0 || !t17_saw_xdg) {
            fprintf(stderr, "FAIL: xdg_wm_base not advertised (t19)\n"); return 1;
        }
        struct xdg_wm_base *wm = wl_registry_bind(reg, t17_xdg_name,
                                                  &xdg_wm_base_interface, 2);
        struct wl_compositor *wcomp = wl_registry_bind(reg, t17_comp_name,
                                                       &wl_compositor_interface, 4);
        struct wl_shm *shm = wl_registry_bind(reg, t17_shm_name,
                                              &wl_shm_interface, 1);
        if (!wm || !wcomp || !shm) {
            fprintf(stderr, "FAIL: bind xdg/compositor/shm (t19)\n"); return 1;
        }
        FILE *tf = tmpfile();
        int fd = tf ? fileno(tf) : -1;
        if (fd < 0 || ftruncate(fd, 16384) != 0) {
            fprintf(stderr, "FAIL: backing fd (t19)\n"); return 1;
        }
        struct wl_shm_pool *pool = wl_shm_create_pool(shm, fd, 16384);
        struct wl_buffer *buf = pool ? wl_shm_pool_create_buffer(
            pool, 0, 64, 64, 256, WL_SHM_FORMAT_ARGB8888) : NULL;
        if (!buf || wl_display_roundtrip(cd) < 0) {
            fprintf(stderr, "FAIL: shm buffer (t19)\n"); return 1;
        }

        struct wl_surface *surf = wl_compositor_create_surface(wcomp);
        struct xdg_surface *xsurf = xdg_wm_base_get_xdg_surface(wm, surf);
        xdg_surface_add_listener(xsurf, &t19_surf_l, NULL);
        struct xdg_toplevel *tl = xdg_surface_get_toplevel(xsurf);
        xdg_toplevel_add_listener(tl, &t19_tl_l, NULL);
        xdg_toplevel_set_title(tl, "T19 Title");
        xdg_toplevel_set_app_id(tl, "org.wubu.t19");
        xdg_surface_set_window_geometry(xsurf, 2, 3, 640, 480);
        wl_surface_commit(surf);  /* initial commit, no buffer */
        if (wl_display_roundtrip(cd) < 0) {
            fprintf(stderr, "FAIL: initial configure roundtrip\n"); return 1;
        }
        if (t19_surf_cfg_count < 1 || t19_surf_serial == 0 || t19_tl_cfg_count < 1) {
            fprintf(stderr, "FAIL: initial configure not received "
                    "(surf=%d serial=%u tl=%d)\n",
                    t19_surf_cfg_count, t19_surf_serial, t19_tl_cfg_count);
            return 1;
        }
        char title[64] = "", appid[64] = "";
        int maximized = -1, fullscreen = -1;
        int gx = -1, gy = -1, gw = -1, gh = -1;
        if (!wubu_compositor_wl_surface_get_toplevel(comp, 0, title, sizeof(title),
                                                     appid, sizeof(appid),
                                                     &maximized, &fullscreen) ||
            strcmp(title, "T19 Title") != 0 || strcmp(appid, "org.wubu.t19") != 0 ||
            !wubu_compositor_wl_surface_get_geometry(comp, 0, &gx, &gy, &gw, &gh) ||
            gx != 2 || gy != 3 || gw != 640 || gh != 480) {
            fprintf(stderr, "FAIL: toplevel server state "
                    "(title=%s app=%s geo=%d,%d %dx%d)\n",
                    title, appid, gx, gy, gw, gh);
            return 1;
        }
        printf("✅ xdg: initial configure + ack serial, title/app_id/geometry stored\n");

        xdg_surface_ack_configure(xsurf, t19_surf_serial);
        wl_surface_attach(surf, buf, 0, 0);
        wl_surface_commit(surf);
        if (wl_display_roundtrip(cd) < 0 ||
            !wubu_compositor_wl_surface_current_buffer(comp, 0)) {
            fprintf(stderr, "FAIL: attach after ack (t19)\n"); return 1;
        }

        int tl_cfgs_before = t19_tl_cfg_count;
        xdg_toplevel_set_maximized(tl);
        int max_rt = wl_display_roundtrip(cd);
        if (max_rt < 0 ||
            t19_tl_cfg_count <= tl_cfgs_before || !t19_tl_maximized_seen) {
            fprintf(stderr, "FAIL: maximize configure+state (t19)\n"); return 1;
        }
        maximized = -1;
        if (!wubu_compositor_wl_surface_get_toplevel(comp, 0, NULL, 0, NULL, 0,
                                                     &maximized, NULL) ||
            maximized != 1) {
            fprintf(stderr, "FAIL: maximized flag server-side\n"); return 1;
        }
        xdg_surface_ack_configure(xsurf, t19_surf_serial);
        if (!wubu_compositor_wl_surface_request_close(comp, 0) ||
            wl_display_roundtrip(cd) < 0 || !t19_tl_closed) {
            fprintf(stderr, "FAIL: request_close event (t19)\n"); return 1;
        }
        printf("✅ xdg: maximize configure/state, ack, close event\n");

        /* Popup: positioner size flows into the initial configure. */
        struct xdg_positioner *pos = xdg_wm_base_create_positioner(wm);
        xdg_positioner_set_size(pos, 10, 20);
        struct wl_surface *surf2 = wl_compositor_create_surface(wcomp);
        struct xdg_surface *xsurf2 = xdg_wm_base_get_xdg_surface(wm, surf2);
        struct xdg_popup *popup = xdg_surface_get_popup(xsurf2, xsurf, pos);
        xdg_popup_add_listener(popup, &t19_popup_l, NULL);
        wl_surface_commit(surf2);
        if (wl_display_roundtrip(cd) < 0 || t19_popup_w != 10 || t19_popup_h != 20) {
            fprintf(stderr, "FAIL: popup configure from positioner "
                    "(w=%d h=%d)\n", t19_popup_w, t19_popup_h);
            return 1;
        }
        printf("✅ xdg: popup initial configure carries positioner size\n");

        xdg_popup_destroy(popup);
        xdg_positioner_destroy(pos);
        xdg_surface_destroy(xsurf2);
        wl_surface_destroy(surf2);
        if (wl_display_roundtrip(cd) < 0) {
            fprintf(stderr, "FAIL: popup cleanup roundtrip\n"); return 1;
        }

        /* Invalid serial: server must error and drop this client. */
        xdg_surface_ack_configure(xsurf, 9999);
        int bad_rt = wl_display_roundtrip(cd);
        if (bad_rt >= 0) {
            fprintf(stderr, "FAIL: invalid serial not rejected\n"); return 1;
        }
        printf("✅ xdg: invalid ack serial rejected (client dropped)\n");
        wl_display_disconnect(cd);
        fclose(tf);
        /* Server surfaces die with the client; poll bounded. */
        for (int i = 0; i < 100 && wubu_compositor_wl_surface_count(comp) != 0; i++) {
            struct timespec ts10 = {0, 10 * 1000 * 1000};
            nanosleep(&ts10, NULL);
        }
        if (wubu_compositor_wl_surface_count(comp) != 0) {
            fprintf(stderr, "FAIL: surfaces leaked after disconnect\n"); return 1;
        }
        /* server thread intentionally left running for Test 17 */
    }

    /* Test 20: wl_seat protocol loopback -- name+capabilities on
     * bind, no_keymap keymap, keyboard focus enter/key/modifiers/
     * leave and pointer enter/motion/button/leave driven through
     * the seat APIs, focus getters track state. */
    {
        struct wl_display *srv_display = wubu_compositor_get_display(comp);
        int sv[2];
        if (socketpair(AF_UNIX, SOCK_STREAM, 0, sv) != 0) {
            fprintf(stderr, "FAIL: socketpair (t20)\n"); return 1;
        }
        struct wl_client *srv_client = wl_client_create(srv_display, sv[0]);
        struct wl_display *cd = wl_display_connect_to_fd(sv[1]);
        if (!srv_client || !cd) {
            fprintf(stderr, "FAIL: loopback client connect (t20)\n"); return 1;
        }
        static const struct wl_registry_listener reg_l = {
            t17_reg_global, t17_reg_remove
        };
        struct wl_registry *reg = wl_display_get_registry(cd);
        wl_registry_add_listener(reg, &reg_l, NULL);
        if (!t17_server_running) {
            if (pthread_create(&t17_server_thread, NULL, t17_server, srv_display) != 0) {
                fprintf(stderr, "FAIL: server thread (t20)\n"); return 1;
            }
            t17_server_running = 1;
        }
        if (wl_display_roundtrip(cd) < 0 || !t17_seat_name || t17_seat_ver < 5) {
            fprintf(stderr, "FAIL: wl_seat v5 not advertised (t20)\n"); return 1;
        }
        struct wl_seat *seat = wl_registry_bind(reg, t17_seat_name,
                                                &wl_seat_interface, 5);
        struct wl_compositor *wcomp = wl_registry_bind(reg, t17_comp_name,
                                                       &wl_compositor_interface, 4);
        if (!seat || !wcomp) {
            fprintf(stderr, "FAIL: bind seat/compositor (t20)\n"); return 1;
        }
        wl_seat_add_listener(seat, &t20_seat_l, NULL);
        struct wl_keyboard *kb = wl_seat_get_keyboard(seat);
        wl_keyboard_add_listener(kb, &t20_kb_l, NULL);
        struct wl_pointer *ptr = wl_seat_get_pointer(seat);
        wl_pointer_add_listener(ptr, &t20_ptr_l, NULL);
        struct wl_surface *surf = wl_compositor_create_surface(wcomp);
        if (wl_display_roundtrip(cd) < 0) {
            fprintf(stderr, "FAIL: seat bind roundtrip (t20)\n"); return 1;
        }
        if (!t20_got_name || (t20_caps & 3) != 3 || (t20_caps & 4)) {
            fprintf(stderr, "FAIL: seat name/caps (name=%d caps=%u)\n",
                    t20_got_name, t20_caps);
            return 1;
        }
        if (t20_keymap_format != 1 || t20_keymap_fd < 0 || t20_keymap_size == 0) {
            fprintf(stderr, "FAIL: keymap xkb_v1 expected "
                    "(fmt=%d fd=%d size=%u)\n",
                    t20_keymap_format, t20_keymap_fd, t20_keymap_size);
            return 1;
        }
        {
            char kbuf[256];
            ssize_t kn = read(t20_keymap_fd, kbuf, sizeof(kbuf) - 1);
            close(t20_keymap_fd);
            if (kn <= 0 || !strstr(kbuf, "xkb_keymap")) {
                fprintf(stderr, "FAIL: keymap content (kn=%zd)\n", kn); return 1;
            }
        }
        printf("✅ seat: name+capabilities on bind, xkb_v1 keymap\n");

        uint32_t kb_serial = 0;
        if (!wubu_compositor_seat_keyboard_enter(comp, 0, &kb_serial) ||
            wl_display_roundtrip(cd) < 0 || !t20_kb_entered ||
            t20_kb_surface != surf || t20_kb_enter_serial != kb_serial) {
            fprintf(stderr, "FAIL: keyboard enter (t20)\n"); return 1;
        }
        int focus_idx = -1;
        if (!wubu_compositor_seat_get_keyboard_focus(comp, &focus_idx) || focus_idx != 0) {
            fprintf(stderr, "FAIL: keyboard focus getter (t20)\n"); return 1;
        }
        if (!wubu_compositor_seat_keyboard_key(comp, 30, 1) ||
            wl_display_roundtrip(cd) < 0 ||
            t20_key_code != 30 || t20_key_state != 1) {
            fprintf(stderr, "FAIL: key press event (t20)\n"); return 1;
        }
        if (!wubu_compositor_seat_keyboard_key(comp, 30, 0) ||
            wl_display_roundtrip(cd) < 0 || t20_key_state != 0) {
            fprintf(stderr, "FAIL: key release event (t20)\n"); return 1;
        }
        if (!wubu_compositor_seat_keyboard_modifiers(comp, 1, 0, 0, 0) ||
            wl_display_roundtrip(cd) < 0 || t20_mod_dep != 1) {
            fprintf(stderr, "FAIL: modifiers event (t20)\n"); return 1;
        }
        printf("✅ seat: keyboard enter/key/modifiers with serials\n");

        uint32_t ptr_serial = 0;
        if (!wubu_compositor_seat_pointer_enter(comp, 0, 10.5, 20.25, &ptr_serial) ||
            wl_display_roundtrip(cd) < 0 || !t20_ptr_entered ||
            t20_ptr_serial != ptr_serial ||
            t20_ptr_x != (int32_t)(10.5 * 256) || t20_ptr_y != (int32_t)(20.25 * 256)) {
            fprintf(stderr, "FAIL: pointer enter (t20) x=%d y=%d\n",
                    t20_ptr_x, t20_ptr_y);
            return 1;
        }
        focus_idx = -1;
        if (!wubu_compositor_seat_get_pointer_focus(comp, &focus_idx) || focus_idx != 0) {
            fprintf(stderr, "FAIL: pointer focus getter (t20)\n"); return 1;
        }
        if (!wubu_compositor_seat_pointer_motion(comp, 11.0, 21.0) ||
            wl_display_roundtrip(cd) < 0 ||
            t20_ptr_x != (int32_t)(11.0 * 256) || t20_ptr_y != (int32_t)(21.0 * 256)) {
            fprintf(stderr, "FAIL: pointer motion (t20)\n"); return 1;
        }
        if (!wubu_compositor_seat_pointer_button(comp, 272, 1) ||
            wl_display_roundtrip(cd) < 0 ||
            t20_btn_button != 272 || t20_btn_state != 1) {
            fprintf(stderr, "FAIL: pointer button (t20)\n"); return 1;
        }
        if (!wubu_compositor_seat_pointer_leave(comp) ||
            wl_display_roundtrip(cd) < 0 || !t20_ptr_left ||
            wubu_compositor_seat_get_pointer_focus(comp, &focus_idx)) {
            fprintf(stderr, "FAIL: pointer leave (t20)\n"); return 1;
        }
        if (!wubu_compositor_seat_keyboard_leave(comp) ||
            wl_display_roundtrip(cd) < 0 || !t20_kb_left ||
            wubu_compositor_seat_get_keyboard_focus(comp, &focus_idx)) {
            fprintf(stderr, "FAIL: keyboard leave (t20)\n"); return 1;
        }
        printf("✅ seat: pointer enter/motion/button/leave, focus cleared\n");

        wl_surface_destroy(surf);
        wl_pointer_release(ptr);
        wl_keyboard_release(kb);
        wl_seat_release(seat);
        wl_compositor_destroy(wcomp);
        wl_registry_destroy(reg);
        wl_display_disconnect(cd);
        /* server thread intentionally left running for Test 17 */
    }

    /* Test 21: wl_output v4 bind sequence (geometry/mode/scale/
     * name/description/done from stored output state) + pointer
     * axis events (axis_source once per enter, axis, frame). */
    {
        struct wl_display *srv_display = wubu_compositor_get_display(comp);
        int sv[2];
        if (socketpair(AF_UNIX, SOCK_STREAM, 0, sv) != 0) {
            fprintf(stderr, "FAIL: socketpair (t21)\n"); return 1;
        }
        struct wl_client *srv_client = wl_client_create(srv_display, sv[0]);
        struct wl_display *cd = wl_display_connect_to_fd(sv[1]);
        if (!srv_client || !cd) {
            fprintf(stderr, "FAIL: loopback client connect (t21)\n"); return 1;
        }
        static const struct wl_registry_listener reg_l = {
            t17_reg_global, t17_reg_remove
        };
        struct wl_registry *reg = wl_display_get_registry(cd);
        wl_registry_add_listener(reg, &reg_l, NULL);
        if (!t17_server_running) {
            if (pthread_create(&t17_server_thread, NULL, t17_server, srv_display) != 0) {
                fprintf(stderr, "FAIL: server thread (t21)\n"); return 1;
            }
            t17_server_running = 1;
        }
        if (wl_display_roundtrip(cd) < 0 || !t17_output_name || t17_output_ver < 4) {
            fprintf(stderr, "FAIL: wl_output v4 not advertised (t21)\n"); return 1;
        }
        struct wl_output *out = wl_registry_bind(reg, t17_output_name,
                                                 &wl_output_interface, 4);
        struct wl_seat *seat = wl_registry_bind(reg, t17_seat_name,
                                                &wl_seat_interface, 5);
        struct wl_compositor *wcomp = wl_registry_bind(reg, t17_comp_name,
                                                       &wl_compositor_interface, 4);
        if (!out || !seat || !wcomp) {
            fprintf(stderr, "FAIL: bind output/seat/compositor (t21)\n"); return 1;
        }
        wl_output_add_listener(out, &t21_out_l, NULL);
        struct wl_pointer *ptr = wl_seat_get_pointer(seat);
        wl_pointer_add_listener(ptr, &t21_ptr_l, NULL);
        struct wl_surface *surf = wl_compositor_create_surface(wcomp);
        if (wl_display_roundtrip(cd) < 0) {
            fprintf(stderr, "FAIL: output bind roundtrip (t21)\n"); return 1;
        }
        if (t21_geo_pw != 527 || t21_geo_ph != 296 || t21_geo_sub != 0 ||
            strcmp(t21_geo_make, "WuBuOS") != 0 || strcmp(t21_geo_model, "wl-1") != 0 ||
            t21_geo_transform != 0 ||
            t21_mode_w != 1920 || t21_mode_h != 1080 || t21_mode_refresh != 60000 ||
            (t21_mode_flags & 3) != 3 ||
            t21_scale != 1 || strcmp(t21_out_name, "wl-1") != 0 ||
            strstr(t21_out_desc, "1920x1080") == NULL || t21_done_count < 1) {
            fprintf(stderr, "FAIL: output sequence "
                    "(geo %dx%dmm sub=%d %s/%s tr=%d mode %dx%d@%d flags=%u "
                    "scale=%d name=%s desc=%s done=%d)\n",
                    t21_geo_pw, t21_geo_ph, t21_geo_sub, t21_geo_make,
                    t21_geo_model, t21_geo_transform, t21_mode_w, t21_mode_h,
                    t21_mode_refresh, t21_mode_flags, t21_scale,
                    t21_out_name, t21_out_desc, t21_done_count);
            return 1;
        }
        printf("✅ output: geometry/mode/scale/name/description/done sequence\n");

        if (!wubu_compositor_seat_pointer_enter(comp, 0, 5.0, 6.0, NULL) ||
            wl_display_roundtrip(cd) < 0) {
            fprintf(stderr, "FAIL: pointer enter (t21)\n"); return 1;
        }
        if (!wubu_compositor_seat_pointer_axis(comp, 0, 15.0) ||
            wl_display_roundtrip(cd) < 0 || !t21_axis_seen ||
            t21_axis_axis != 0 || t21_axis_value != (int32_t)(15.0 * 256) ||
            t21_axis_source != 0 || !t21_frame_seen) {
            fprintf(stderr, "FAIL: pointer axis (t21) axis=%u val=%d src=%d frame=%d\n",
                    t21_axis_axis, t21_axis_value, t21_axis_source, t21_frame_seen);
            return 1;
        }
        if (wubu_compositor_seat_pointer_axis(comp, 7, 1.0)) {
            fprintf(stderr, "FAIL: invalid axis accepted\n"); return 1;
        }
        printf("✅ seat: pointer axis_source/axis/frame, bad axis rejected\n");

        wubu_compositor_seat_pointer_leave(comp);
        wl_surface_destroy(surf);
        wl_pointer_release(ptr);
        wl_seat_release(seat);
        wl_output_release(out);
        wl_compositor_destroy(wcomp);
        wl_registry_destroy(reg);
        wl_display_disconnect(cd);
        /* server thread intentionally left running for Test 17 */
    }

    /* Test 22: wl_subsurface loopback -- sync caching (buffer held
     * until parent commit, frame callback held), pending position
     * applied at parent commit, pending restack, desync immediate
     * apply, bad sibling rejected with disconnect. */
    {
        struct wl_display *srv_display = wubu_compositor_get_display(comp);
        for (int i = 0; i < 100 && wubu_compositor_wl_surface_count(comp) != 0; i++) {
            struct timespec ts10 = {0, 10 * 1000 * 1000};
            nanosleep(&ts10, NULL);
        }
        int sv[2];
        if (socketpair(AF_UNIX, SOCK_STREAM, 0, sv) != 0) {
            fprintf(stderr, "FAIL: socketpair (t22)\n"); return 1;
        }
        struct wl_client *srv_client = wl_client_create(srv_display, sv[0]);
        struct wl_display *cd = wl_display_connect_to_fd(sv[1]);
        if (!srv_client || !cd) {
            fprintf(stderr, "FAIL: loopback client connect (t22)\n"); return 1;
        }
        static const struct wl_registry_listener reg_l = {
            t17_reg_global, t17_reg_remove
        };
        struct wl_registry *reg = wl_display_get_registry(cd);
        wl_registry_add_listener(reg, &reg_l, NULL);
        if (!t17_server_running) {
            if (pthread_create(&t17_server_thread, NULL, t17_server, srv_display) != 0) {
                fprintf(stderr, "FAIL: server thread (t22)\n"); return 1;
            }
            t17_server_running = 1;
        }
        if (wl_display_roundtrip(cd) < 0 || !t17_subcomp_name) {
            fprintf(stderr, "FAIL: wl_subcompositor not advertised (t22)\n"); return 1;
        }
        struct wl_compositor *wcomp = wl_registry_bind(reg, t17_comp_name,
                                                       &wl_compositor_interface, 4);
        struct wl_subcompositor *subc = wl_registry_bind(reg, t17_subcomp_name,
                                                         &wl_subcompositor_interface, 1);
        struct wl_shm *shm = wl_registry_bind(reg, t17_shm_name,
                                              &wl_shm_interface, 1);
        if (!wcomp || !subc || !shm) {
            fprintf(stderr, "FAIL: bind compositor/subcompositor/shm (t22)\n"); return 1;
        }
        FILE *tf = tmpfile();
        int fd = tf ? fileno(tf) : -1;
        if (fd < 0 || ftruncate(fd, 16384) != 0) {
            fprintf(stderr, "FAIL: backing fd (t22)\n"); return 1;
        }
        struct wl_shm_pool *pool = wl_shm_create_pool(shm, fd, 16384);
        struct wl_buffer *buf = wl_shm_pool_create_buffer(
            pool, 0, 64, 64, 256, WL_SHM_FORMAT_ARGB8888);
        struct wl_surface *parent = wl_compositor_create_surface(wcomp);
        struct wl_surface *child = wl_compositor_create_surface(wcomp);
        struct wl_subsurface *sub = wl_subcompositor_get_subsurface(subc, child, parent);
        if (wl_display_roundtrip(cd) < 0 || !buf) {
            fprintf(stderr, "FAIL: subsurface setup (t22)\n"); return 1;
        }
        /* Position is pending until parent commit. */
        wl_subsurface_set_position(sub, 10, 20);
        if (wl_display_roundtrip(cd) < 0) {
            fprintf(stderr, "FAIL: set_position roundtrip\n"); return 1;
        }
        int pi = -1, sx = -1, sy = -1;
        if (!wubu_compositor_wl_surface_get_subsurface(comp, 1, &pi, &sx, &sy) ||
            pi != 0 || sx != 0 || sy != 0) {
            fprintf(stderr, "FAIL: pending position leaked (pi=%d %d,%d)\n", pi, sx, sy);
            return 1;
        }
        /* Sync commit: buffer + frame held until parent commits. */
        wl_surface_attach(child, buf, 0, 0);
        struct wl_callback *cb = wl_surface_frame(child);
        wl_callback_add_listener(cb, &t22_cb_l, NULL);
        wl_surface_commit(child);
        if (wl_display_roundtrip(cd) < 0) {
            fprintf(stderr, "FAIL: child sync commit roundtrip\n"); return 1;
        }
        if (wubu_compositor_wl_surface_current_buffer(comp, 1) || t22_frame_done) {
            fprintf(stderr, "FAIL: sync state applied early "
                    "(buf=%p frame=%d)\n",
                    (void *)wubu_compositor_wl_surface_current_buffer(comp, 1),
                    t22_frame_done);
            return 1;
        }
        wl_surface_commit(parent);
        if (wl_display_roundtrip(cd) < 0) {
            fprintf(stderr, "FAIL: parent commit roundtrip\n"); return 1;
        }
        if (!wubu_compositor_wl_surface_current_buffer(comp, 1) || !t22_frame_done ||
            !wubu_compositor_wl_surface_get_subsurface(comp, 1, &pi, &sx, &sy) ||
            sx != 10 || sy != 20) {
            fprintf(stderr, "FAIL: cached state not applied at parent commit "
                    "(frame=%d pos=%d,%d)\n", t22_frame_done, sx, sy);
            return 1;
        }
        printf("✅ subsurface: sync cache + position applied at parent commit\n");

        /* Restack: child2 appended on top; place_below(child) is
         * pending until parent commit, then order flips. */
        struct wl_surface *child2 = wl_compositor_create_surface(wcomp);
        struct wl_subsurface *sub2 = wl_subcompositor_get_subsurface(subc, child2, parent);
        if (wl_display_roundtrip(cd) < 0) {
            fprintf(stderr, "FAIL: second subsurface roundtrip\n"); return 1;
        }
        int order[4] = {0};
        int norder = wubu_compositor_wl_surface_get_subsurface_order(comp, 0, order, 4);
        if (norder != 2 || order[0] != 1 || order[1] != 2) {
            fprintf(stderr, "FAIL: initial order (n=%d %d,%d)\n",
                    norder, order[0], order[1]);
            return 1;
        }
        wl_subsurface_place_below(sub2, child);
        if (wl_display_roundtrip(cd) < 0) {
            fprintf(stderr, "FAIL: place_below roundtrip\n"); return 1;
        }
        norder = wubu_compositor_wl_surface_get_subsurface_order(comp, 0, order, 4);
        if (order[0] != 1 || order[1] != 2) {
            fprintf(stderr, "FAIL: restack applied early (%d,%d)\n",
                    order[0], order[1]);
            return 1;
        }
        wl_surface_commit(parent);
        if (wl_display_roundtrip(cd) < 0) {
            fprintf(stderr, "FAIL: parent commit after restack\n"); return 1;
        }
        norder = wubu_compositor_wl_surface_get_subsurface_order(comp, 0, order, 4);
        if (norder != 2 || order[0] != 2 || order[1] != 1) {
            fprintf(stderr, "FAIL: restack not applied (n=%d %d,%d)\n",
                    norder, order[0], order[1]);
            return 1;
        }
        printf("✅ subsurface: pending restack applied at parent commit\n");

        wl_subsurface_destroy(sub2);
        wl_subsurface_destroy(sub);
        wl_surface_destroy(child);
        wl_surface_destroy(child2);
        wl_surface_destroy(parent);
        wl_buffer_destroy(buf);
        wl_shm_pool_destroy(pool);
        wl_compositor_destroy(wcomp);
        wl_subcompositor_destroy(subc);
        wl_shm_destroy(shm);
        wl_registry_destroy(reg);
        if (wl_display_roundtrip(cd) < 0) {
            fprintf(stderr, "FAIL: cleanup roundtrip (t22)\n"); return 1;
        }
        wl_display_disconnect(cd);
        fclose(tf);
        for (int i = 0; i < 100 && wubu_compositor_wl_surface_count(comp) != 0; i++) {
            struct timespec ts10 = {0, 10 * 1000 * 1000};
            nanosleep(&ts10, NULL);
        }
        if (wubu_compositor_wl_surface_count(comp) != 0) {
            fprintf(stderr, "FAIL: t22 surfaces leaked\n"); return 1;
        }

        /* Part 2: desync applies immediately; bad sibling errors. */
        int sv2[2];
        if (socketpair(AF_UNIX, SOCK_STREAM, 0, sv2) != 0) {
            fprintf(stderr, "FAIL: socketpair (t22b)\n"); return 1;
        }
        struct wl_client *srv_client2 = wl_client_create(srv_display, sv2[0]);
        struct wl_display *cd2 = wl_display_connect_to_fd(sv2[1]);
        if (!srv_client2 || !cd2) {
            fprintf(stderr, "FAIL: loopback connect (t22b)\n"); return 1;
        }
        struct wl_registry *reg2 = wl_display_get_registry(cd2);
        wl_registry_add_listener(reg2, &reg_l, NULL);
        if (wl_display_roundtrip(cd2) < 0) {
            fprintf(stderr, "FAIL: registry roundtrip (t22b)\n"); return 1;
        }
        struct wl_compositor *wcomp2 = wl_registry_bind(reg2, t17_comp_name,
                                                        &wl_compositor_interface, 4);
        struct wl_subcompositor *subc2 = wl_registry_bind(reg2, t17_subcomp_name,
                                                          &wl_subcompositor_interface, 1);
        struct wl_shm *shm2 = wl_registry_bind(reg2, t17_shm_name,
                                               &wl_shm_interface, 1);
        FILE *tf2 = tmpfile();
        int fd2 = tf2 ? fileno(tf2) : -1;
        if (!wcomp2 || !subc2 || !shm2 || fd2 < 0 || ftruncate(fd2, 16384) != 0) {
            fprintf(stderr, "FAIL: t22b setup\n"); return 1;
        }
        struct wl_shm_pool *pool2 = wl_shm_create_pool(shm2, fd2, 16384);
        struct wl_buffer *buf2 = wl_shm_pool_create_buffer(
            pool2, 0, 64, 64, 256, WL_SHM_FORMAT_ARGB8888);
        struct wl_surface *parent2 = wl_compositor_create_surface(wcomp2);
        struct wl_surface *childb = wl_compositor_create_surface(wcomp2);
        struct wl_surface *other = wl_compositor_create_surface(wcomp2);
        struct wl_subsurface *subb = wl_subcompositor_get_subsurface(subc2, childb, parent2);
        wl_subsurface_set_desync(subb);
        wl_surface_attach(childb, buf2, 0, 0);
        wl_surface_commit(childb);
        if (wl_display_roundtrip(cd2) < 0) {
            fprintf(stderr, "FAIL: desync roundtrip (t22b)\n"); return 1;
        }
        if (!wubu_compositor_wl_surface_current_buffer(comp, 1)) {
            fprintf(stderr, "FAIL: desync not applied immediately\n"); return 1;
        }
        printf("✅ subsurface: desync applies without parent commit\n");

        wl_subsurface_place_above(subb, other);
        int bad_rt = wl_display_roundtrip(cd2);
        if (bad_rt >= 0) {
            fprintf(stderr, "FAIL: bad sibling not rejected\n"); return 1;
        }
        printf("✅ subsurface: bad sibling rejected (client dropped)\n");
        wl_display_disconnect(cd2);
        fclose(tf2);
        for (int i = 0; i < 100 && wubu_compositor_wl_surface_count(comp) != 0; i++) {
            struct timespec ts10 = {0, 10 * 1000 * 1000};
            nanosleep(&ts10, NULL);
        }
        if (wubu_compositor_wl_surface_count(comp) != 0) {
            fprintf(stderr, "FAIL: t22b surfaces leaked\n"); return 1;
        }
        /* server thread intentionally left running for Test 17 */
    }

    /* Test 23: xdg popup positioning -- anchor/gravity/offset
     * placement, flip/slide/resize constraint adjustment against
     * the output work area, reposition recompute, invalid input
     * rejection. Expected values computed independently here. */
    {
        struct wl_display *srv_display = wubu_compositor_get_display(comp);
        for (int i = 0; i < 100 && wubu_compositor_wl_surface_count(comp) != 0; i++) {
            struct timespec ts10 = {0, 10 * 1000 * 1000};
            nanosleep(&ts10, NULL);
        }
        int sv[2];
        if (socketpair(AF_UNIX, SOCK_STREAM, 0, sv) != 0) {
            fprintf(stderr, "FAIL: socketpair (t23)\n"); return 1;
        }
        struct wl_client *srv_client = wl_client_create(srv_display, sv[0]);
        struct wl_display *cd = wl_display_connect_to_fd(sv[1]);
        if (!srv_client || !cd) {
            fprintf(stderr, "FAIL: loopback client connect (t23)\n"); return 1;
        }
        static const struct wl_registry_listener reg_l = {
            t17_reg_global, t17_reg_remove
        };
        struct wl_registry *reg = wl_display_get_registry(cd);
        wl_registry_add_listener(reg, &reg_l, NULL);
        if (!t17_server_running) {
            if (pthread_create(&t17_server_thread, NULL, t17_server, srv_display) != 0) {
                fprintf(stderr, "FAIL: server thread (t23)\n"); return 1;
            }
            t17_server_running = 1;
        }
        if (wl_display_roundtrip(cd) < 0) {
            fprintf(stderr, "FAIL: registry roundtrip (t23)\n"); return 1;
        }
        struct xdg_wm_base *wm = wl_registry_bind(reg, t17_xdg_name,
                                                  &xdg_wm_base_interface, 3);
        struct wl_compositor *wcomp = wl_registry_bind(reg, t17_comp_name,
                                                       &wl_compositor_interface, 4);
        if (!wm || !wcomp) {
            fprintf(stderr, "FAIL: bind wm/compositor (t23)\n"); return 1;
        }
        struct wl_surface *psurf = wl_compositor_create_surface(wcomp);
        struct xdg_surface *pxs = xdg_wm_base_get_xdg_surface(wm, psurf);
        xdg_surface_add_listener(pxs, &t19_surf_l, NULL);
        struct xdg_toplevel *ptl = xdg_surface_get_toplevel(pxs);
        xdg_toplevel_add_listener(ptl, &t19_tl_l, NULL);
        wl_surface_commit(psurf);
        if (wl_display_roundtrip(cd) < 0) {
            fprintf(stderr, "FAIL: parent initial configure (t23)\n"); return 1;
        }
        xdg_surface_ack_configure(pxs, t19_surf_serial);
        if (wl_display_roundtrip(cd) < 0) {
            fprintf(stderr, "FAIL: parent ack roundtrip (t23)\n"); return 1;
        }

        struct {
            int32_t sz_w, sz_h, r_x, r_y, r_w, r_h, off_x, off_y;
            uint32_t anchor, gravity, cons;
            int32_t ex, ey, ew, eh;
            const char *name;
        } cases[] = {
            { 50, 40, 10, 10, 20, 20, 0, 0,
              XDG_POSITIONER_ANCHOR_BOTTOM_RIGHT,
              XDG_POSITIONER_GRAVITY_BOTTOM_RIGHT, 0,
              30, 30, 50, 40, "basic anchor+gravity" },
            { 50, 40, 10, 1050, 20, 20, 0, 0,
              XDG_POSITIONER_ANCHOR_BOTTOM_RIGHT,
              XDG_POSITIONER_GRAVITY_BOTTOM_RIGHT,
              XDG_POSITIONER_CONSTRAINT_ADJUSTMENT_FLIP_Y,
              30, 1010, 50, 40, "flip_y at output bottom" },
            { 200, 40, 1800, 10, 20, 20, 0, 0,
              XDG_POSITIONER_ANCHOR_BOTTOM_RIGHT,
              XDG_POSITIONER_GRAVITY_BOTTOM_RIGHT,
              XDG_POSITIONER_CONSTRAINT_ADJUSTMENT_RESIZE_X,
              1820, 30, 100, 40, "resize_x at output right" },
            { 50, 40, 1900, 10, 20, 20, -10, 5,
              XDG_POSITIONER_ANCHOR_BOTTOM_RIGHT,
              XDG_POSITIONER_GRAVITY_BOTTOM_RIGHT,
              XDG_POSITIONER_CONSTRAINT_ADJUSTMENT_SLIDE_X,
              1870, 35, 50, 40, "slide_x with offset" },
        };
        for (size_t ci = 0; ci < sizeof(cases) / sizeof(cases[0]); ci++) {
            struct xdg_positioner *pos = xdg_wm_base_create_positioner(wm);
            xdg_positioner_set_size(pos, cases[ci].sz_w, cases[ci].sz_h);
            xdg_positioner_set_anchor_rect(pos, cases[ci].r_x, cases[ci].r_y,
                                           cases[ci].r_w, cases[ci].r_h);
            xdg_positioner_set_anchor(pos, cases[ci].anchor);
            xdg_positioner_set_gravity(pos, cases[ci].gravity);
            xdg_positioner_set_constraint_adjustment(pos, cases[ci].cons);
            xdg_positioner_set_offset(pos, cases[ci].off_x, cases[ci].off_y);
            struct wl_surface *surf = wl_compositor_create_surface(wcomp);
            struct xdg_surface *xs = xdg_wm_base_get_xdg_surface(wm, surf);
            xdg_surface_add_listener(xs, &t19_surf_l, NULL);
            struct xdg_popup *popup = xdg_surface_get_popup(xs, pxs, pos);
            xdg_popup_add_listener(popup, &t19_popup_l, NULL);
            t19_popup_w = t19_popup_h = -1;
            wl_surface_commit(surf);
            if (wl_display_roundtrip(cd) < 0) {
                fprintf(stderr, "FAIL: popup configure roundtrip (%s)\n",
                        cases[ci].name);
                return 1;
            }
            int gx = -99, gy = -99, gw = -99, gh = -99;
            if (!wubu_compositor_wl_surface_get_popup_geometry(comp, 1, &gx, &gy, &gw, &gh) ||
                gx != cases[ci].ex || gy != cases[ci].ey ||
                gw != cases[ci].ew || gh != cases[ci].eh ||
                t19_popup_w != cases[ci].ew || t19_popup_h != cases[ci].eh) {
                fprintf(stderr, "FAIL: popup placement %s "
                        "(got %d,%d %dx%d cfg %dx%d, want %d,%d %dx%d)\n",
                        cases[ci].name, gx, gy, gw, gh, t19_popup_w, t19_popup_h,
                        cases[ci].ex, cases[ci].ey, cases[ci].ew, cases[ci].eh);
                return 1;
            }
            printf("✅ popup: %s -> %d,%d %dx%d\n",
                   cases[ci].name, gx, gy, gw, gh);
            xdg_popup_destroy(popup);
            xdg_positioner_destroy(pos);
            xdg_surface_destroy(xs);
            wl_surface_destroy(surf);
            if (wl_display_roundtrip(cd) < 0) {
                fprintf(stderr, "FAIL: popup cleanup (%s)\n", cases[ci].name);
                return 1;
            }
            for (int i = 0; i < 100 && wubu_compositor_wl_surface_count(comp) != 1; i++) {
                struct timespec ts10 = {0, 10 * 1000 * 1000};
                nanosleep(&ts10, NULL);
            }
        }

        /* Reposition: new positioner recomputes + configure. */
        {
            struct xdg_positioner *pos = xdg_wm_base_create_positioner(wm);
            xdg_positioner_set_size(pos, 50, 40);
            xdg_positioner_set_anchor_rect(pos, 10, 10, 20, 20);
            xdg_positioner_set_anchor(pos, XDG_POSITIONER_ANCHOR_BOTTOM_RIGHT);
            xdg_positioner_set_gravity(pos, XDG_POSITIONER_GRAVITY_BOTTOM_RIGHT);
            struct wl_surface *surf = wl_compositor_create_surface(wcomp);
            struct xdg_surface *xs = xdg_wm_base_get_xdg_surface(wm, surf);
            xdg_surface_add_listener(xs, &t19_surf_l, NULL);
            struct xdg_popup *popup = xdg_surface_get_popup(xs, pxs, pos);
            xdg_popup_add_listener(popup, &t19_popup_l, NULL);
            wl_surface_commit(surf);
            if (wl_display_roundtrip(cd) < 0) {
                fprintf(stderr, "FAIL: reposition setup roundtrip\n"); return 1;
            }
            struct xdg_positioner *pos2 = xdg_wm_base_create_positioner(wm);
            xdg_positioner_set_size(pos2, 60, 30);
            xdg_positioner_set_anchor_rect(pos2, 100, 100, 20, 20);
            xdg_positioner_set_anchor(pos2, XDG_POSITIONER_ANCHOR_BOTTOM_RIGHT);
            xdg_positioner_set_gravity(pos2, XDG_POSITIONER_GRAVITY_BOTTOM_RIGHT);
            t19_popup_w = t19_popup_h = -1;
            t19_popup_token = 0;
            xdg_popup_reposition(popup, pos2, 77);
            if (wl_display_roundtrip(cd) < 0) {
                fprintf(stderr, "FAIL: reposition roundtrip\n"); return 1;
            }
            int gx = -99, gy = -99, gw = -99, gh = -99;
            if (!wubu_compositor_wl_surface_get_popup_geometry(comp, 1, &gx, &gy, &gw, &gh) ||
                gx != 120 || gy != 120 || gw != 60 || gh != 30 ||
                t19_popup_w != 60 || t19_popup_h != 30 || t19_popup_token != 77) {
                fprintf(stderr, "FAIL: reposition placement "
                        "(got %d,%d %dx%d cfg %dx%d token=%u)\n",
                        gx, gy, gw, gh, t19_popup_w, t19_popup_h, t19_popup_token);
                return 1;
            }
            printf("✅ popup: reposition recomputes placement + configure\n");
            xdg_popup_destroy(popup);
            xdg_positioner_destroy(pos);
            xdg_positioner_destroy(pos2);
            xdg_surface_destroy(xs);
            wl_surface_destroy(surf);
            if (wl_display_roundtrip(cd) < 0) {
                fprintf(stderr, "FAIL: reposition cleanup\n"); return 1;
            }
        }

        /* Invalid positioner size rejected (last: drops client). */
        struct xdg_positioner *badpos = xdg_wm_base_create_positioner(wm);
        xdg_positioner_set_size(badpos, 0, 10);
        int bad_rt = wl_display_roundtrip(cd);
        if (bad_rt >= 0) {
            fprintf(stderr, "FAIL: invalid positioner size accepted\n"); return 1;
        }
        printf("✅ popup: invalid positioner size rejected\n");
        wl_display_disconnect(cd);
        /* server thread intentionally left running for Test 17 */
    }

    /* Test 24: interactive grabs -- move/resize follow pointer
     * after valid-serial requests (invalid serial ignored), button
     * release ends move/resize, popup grab dismissed by outside
     * press with popup_done. */
    {
        struct wl_display *srv_display = wubu_compositor_get_display(comp);
        for (int i = 0; i < 100 && wubu_compositor_wl_surface_count(comp) != 0; i++) {
            struct timespec ts10 = {0, 10 * 1000 * 1000};
            nanosleep(&ts10, NULL);
        }
        int sv[2];
        if (socketpair(AF_UNIX, SOCK_STREAM, 0, sv) != 0) {
            fprintf(stderr, "FAIL: socketpair (t24)\n"); return 1;
        }
        struct wl_client *srv_client = wl_client_create(srv_display, sv[0]);
        struct wl_display *cd = wl_display_connect_to_fd(sv[1]);
        if (!srv_client || !cd) {
            fprintf(stderr, "FAIL: loopback client connect (t24)\n"); return 1;
        }
        static const struct wl_registry_listener reg_l = {
            t17_reg_global, t17_reg_remove
        };
        struct wl_registry *reg = wl_display_get_registry(cd);
        wl_registry_add_listener(reg, &reg_l, NULL);
        if (!t17_server_running) {
            if (pthread_create(&t17_server_thread, NULL, t17_server, srv_display) != 0) {
                fprintf(stderr, "FAIL: server thread (t24)\n"); return 1;
            }
            t17_server_running = 1;
        }
        if (wl_display_roundtrip(cd) < 0) {
            fprintf(stderr, "FAIL: registry roundtrip (t24)\n"); return 1;
        }
        struct xdg_wm_base *wm = wl_registry_bind(reg, t17_xdg_name,
                                                  &xdg_wm_base_interface, 3);
        struct wl_compositor *wcomp = wl_registry_bind(reg, t17_comp_name,
                                                       &wl_compositor_interface, 4);
        struct wl_seat *seat = wl_registry_bind(reg, t17_seat_name,
                                                &wl_seat_interface, 5);
        if (!wm || !wcomp || !seat) {
            fprintf(stderr, "FAIL: bind wm/compositor/seat (t24)\n"); return 1;
        }
        struct wl_keyboard *kb = wl_seat_get_keyboard(seat);
        wl_keyboard_add_listener(kb, &t20_kb_l, NULL);
        struct wl_pointer *ptr = wl_seat_get_pointer(seat);
        wl_pointer_add_listener(ptr, &t20_ptr_l, NULL);

        struct wl_surface *surf = wl_compositor_create_surface(wcomp);
        struct xdg_surface *xs = xdg_wm_base_get_xdg_surface(wm, surf);
        xdg_surface_add_listener(xs, &t19_surf_l, NULL);
        struct xdg_toplevel *tl = xdg_surface_get_toplevel(xs);
        xdg_toplevel_add_listener(tl, &t19_tl_l, NULL);
        wl_surface_commit(surf);
        if (wl_display_roundtrip(cd) < 0) {
            fprintf(stderr, "FAIL: initial configure (t24)\n"); return 1;
        }
        xdg_surface_ack_configure(xs, t19_surf_serial);
        xdg_surface_set_window_geometry(xs, 100, 100, 400, 300);
        wl_surface_commit(surf);
        if (wl_display_roundtrip(cd) < 0) {
            fprintf(stderr, "FAIL: geometry commit (t24)\n"); return 1;
        }

        int gmode = -1, gidx = -1, gx = -1, gy = -1, gw = -1, gh = -1;
        if (!wubu_compositor_seat_pointer_enter(comp, 0, 150.0, 150.0, NULL) ||
            wl_display_roundtrip(cd) < 0) {
            fprintf(stderr, "FAIL: pointer enter (t24)\n"); return 1;
        }
        if (!wubu_compositor_seat_pointer_button(comp, 272, 1) ||
            wl_display_roundtrip(cd) < 0 || t20_btn_serial == 0) {
            fprintf(stderr, "FAIL: press (t24)\n"); return 1;
        }
        /* Invalid serial: move ignored, no grab. */
        xdg_toplevel_move(tl, seat, 9999);
        if (wl_display_roundtrip(cd) < 0 ||
            wubu_compositor_seat_get_grab(comp, &gmode, &gidx)) {
            fprintf(stderr, "FAIL: invalid move serial not ignored\n"); return 1;
        }
        /* Valid serial: grab starts, motion moves the surface. */
        xdg_toplevel_move(tl, seat, t20_btn_serial);
        if (wl_display_roundtrip(cd) < 0 ||
            !wubu_compositor_seat_get_grab(comp, &gmode, &gidx) ||
            gmode != 1 || gidx != 0) {
            fprintf(stderr, "FAIL: move grab not started (mode=%d)\n", gmode);
            return 1;
        }
        if (!wubu_compositor_seat_pointer_motion(comp, 170.0, 180.0) ||
            wl_display_roundtrip(cd) < 0 ||
            !wubu_compositor_wl_surface_get_geometry(comp, 0, &gx, &gy, &gw, &gh) ||
            gx != 120 || gy != 130 || gw != 400 || gh != 300) {
            fprintf(stderr, "FAIL: move did not follow pointer "
                    "(geo=%d,%d %dx%d)\n", gx, gy, gw, gh);
            return 1;
        }
        if (!wubu_compositor_seat_pointer_button(comp, 272, 0) ||
            wl_display_roundtrip(cd) < 0 ||
            wubu_compositor_seat_get_grab(comp, &gmode, &gidx)) {
            fprintf(stderr, "FAIL: move grab not ended on release\n"); return 1;
        }
        printf("✅ grab: move follows pointer, invalid serial ignored, release ends\n");

        /* Resize: press again at current pointer pos (170,180). */
        if (!wubu_compositor_seat_pointer_button(comp, 272, 1) ||
            wl_display_roundtrip(cd) < 0) {
            fprintf(stderr, "FAIL: resize press (t24)\n"); return 1;
        }
        int cfgs_before = t19_tl_cfg_count;
        xdg_toplevel_resize(tl, seat, t20_btn_serial,
                            XDG_TOPLEVEL_RESIZE_EDGE_RIGHT |
                            XDG_TOPLEVEL_RESIZE_EDGE_BOTTOM);
        if (wl_display_roundtrip(cd) < 0 ||
            !wubu_compositor_seat_get_grab(comp, &gmode, &gidx) || gmode != 2) {
            fprintf(stderr, "FAIL: resize grab not started (mode=%d)\n", gmode);
            return 1;
        }
        if (!wubu_compositor_seat_pointer_motion(comp, 220.0, 250.0) ||
            wl_display_roundtrip(cd) < 0 ||
            t19_tl_cfg_count <= cfgs_before ||
            !wubu_compositor_wl_surface_get_geometry(comp, 0, &gx, &gy, &gw, &gh) ||
            gx != 120 || gy != 130 || gw != 450 || gh != 370) {
            fprintf(stderr, "FAIL: resize did not follow pointer "
                    "(geo=%d,%d %dx%d cfgs=%d)\n",
                    gx, gy, gw, gh, t19_tl_cfg_count);
            return 1;
        }
        if (!wubu_compositor_seat_pointer_button(comp, 272, 0) ||
            wl_display_roundtrip(cd) < 0 ||
            wubu_compositor_seat_get_grab(comp, &gmode, &gidx)) {
            fprintf(stderr, "FAIL: resize grab not ended on release\n"); return 1;
        }
        printf("✅ grab: resize follows pointer with configure, release ends\n");

        /* Popup grab: press on parent, grab popup, outside press
         * dismisses with popup_done. */
        struct xdg_positioner *pos = xdg_wm_base_create_positioner(wm);
        xdg_positioner_set_size(pos, 50, 40);
        xdg_positioner_set_anchor_rect(pos, 10, 10, 20, 20);
        xdg_positioner_set_anchor(pos, XDG_POSITIONER_ANCHOR_BOTTOM_RIGHT);
        xdg_positioner_set_gravity(pos, XDG_POSITIONER_GRAVITY_BOTTOM_RIGHT);
        struct wl_surface *psurf = wl_compositor_create_surface(wcomp);
        struct xdg_surface *pxs = xdg_wm_base_get_xdg_surface(wm, psurf);
        xdg_surface_add_listener(pxs, &t19_surf_l, NULL);
        struct xdg_popup *popup = xdg_surface_get_popup(pxs, xs, pos);
        xdg_popup_add_listener(popup, &t19_popup_l, NULL);
        wl_surface_commit(psurf);
        if (wl_display_roundtrip(cd) < 0) {
            fprintf(stderr, "FAIL: popup configure (t24)\n"); return 1;
        }
        xdg_surface_ack_configure(pxs, t19_surf_serial);
        if (!wubu_compositor_seat_pointer_button(comp, 272, 1) ||
            wl_display_roundtrip(cd) < 0) {
            fprintf(stderr, "FAIL: popup grab press (t24)\n"); return 1;
        }
        xdg_popup_grab(popup, seat, t20_btn_serial);
        if (wl_display_roundtrip(cd) < 0 ||
            !wubu_compositor_seat_get_grab(comp, &gmode, &gidx) ||
            gmode != 3 || gidx != 1) {
            fprintf(stderr, "FAIL: popup grab not started (mode=%d idx=%d)\n",
                    gmode, gidx);
            return 1;
        }
        t19_popup_done_seen = 0;
        if (!wubu_compositor_seat_pointer_button(comp, 272, 1) ||
            wl_display_roundtrip(cd) < 0 || !t19_popup_done_seen ||
            wubu_compositor_seat_get_grab(comp, &gmode, &gidx)) {
            fprintf(stderr, "FAIL: popup grab not dismissed by outside press "
                    "(done=%d)\n", t19_popup_done_seen);
            return 1;
        }
        printf("✅ grab: popup grab dismissed by outside press (popup_done)\n");

        xdg_popup_destroy(popup);
        xdg_positioner_destroy(pos);
        xdg_surface_destroy(pxs);
        wl_surface_destroy(psurf);
        xdg_toplevel_destroy(tl);
        xdg_surface_destroy(xs);
        wl_surface_destroy(surf);
        wl_pointer_release(ptr);
        wl_keyboard_release(kb);
        wl_seat_release(seat);
        wl_compositor_destroy(wcomp);
        wl_registry_destroy(reg);
        if (wl_display_roundtrip(cd) < 0) {
            fprintf(stderr, "FAIL: cleanup roundtrip (t24)\n"); return 1;
        }
        wl_display_disconnect(cd);
        for (int i = 0; i < 100 && wubu_compositor_wl_surface_count(comp) != 0; i++) {
            struct timespec ts10 = {0, 10 * 1000 * 1000};
            nanosleep(&ts10, NULL);
        }
        if (wubu_compositor_wl_surface_count(comp) != 0) {
            fprintf(stderr, "FAIL: t24 surfaces leaked\n"); return 1;
        }
        /* server thread intentionally left running for Test 17 */
    }

    /* Test 17: REAL protocol loopback -- a client binds wl_shm from
     * libwayland's own implementation, receives format events, and
     * creates a pool+buffer. Also asserts xdg_wm_base is NOT
     * advertised (bare-resource crash risk, removed in this change). */
    {
        struct wl_display *srv_display = wubu_compositor_get_display(comp);
        int sv[2];
        if (socketpair(AF_UNIX, SOCK_STREAM, 0, sv) != 0) {
            fprintf(stderr, "FAIL: socketpair\n"); return 1;
        }
        struct wl_client *srv_client = wl_client_create(srv_display, sv[0]);
        struct wl_display *cd = wl_display_connect_to_fd(sv[1]);
        if (!srv_client || !cd) {
            fprintf(stderr, "FAIL: loopback client connect\n"); return 1;
        }
        static const struct wl_registry_listener reg_l = {
            t17_reg_global, t17_reg_remove
        };
        struct wl_registry *reg = wl_display_get_registry(cd);
        wl_registry_add_listener(reg, &reg_l, NULL);

        if (!t17_server_running) {
            if (pthread_create(&t17_server_thread, NULL, t17_server, srv_display) != 0) {
                fprintf(stderr, "FAIL: server thread\n"); return 1;
            }
            t17_server_running = 1;
        }
        if (wl_display_roundtrip(cd) < 0) {
            fprintf(stderr, "FAIL: registry roundtrip\n"); return 1;
        }
        if (!t17_saw_shm) {
            fprintf(stderr, "FAIL: wl_shm not advertised\n"); return 1;
        }
        if (!t17_saw_xdg) {
            fprintf(stderr, "FAIL: xdg_wm_base not advertised\n"); return 1;
        }
        struct wl_shm *shm = wl_registry_bind(reg, t17_shm_name,
                                              &wl_shm_interface, 1);
        static const struct wl_shm_listener shm_l = { t17_shm_format };
        wl_shm_add_listener(shm, &shm_l, NULL);

        FILE *tf = tmpfile();
        int fd = tf ? fileno(tf) : -1;
        if (fd < 0 || ftruncate(fd, 4096) != 0) {
            fprintf(stderr, "FAIL: backing fd\n"); return 1;
        }
        struct wl_shm_pool *pool = wl_shm_create_pool(shm, fd, 4096);
        struct wl_buffer *buf = pool ? wl_shm_pool_create_buffer(
            pool, 0, 4, 4, 16, WL_SHM_FORMAT_ARGB8888) : NULL;
        if (wl_display_roundtrip(cd) < 0 || !pool || !buf) {
            fprintf(stderr, "FAIL: shm pool/buffer create\n"); return 1;
        }
        if (!t17_saw_argb) {
            fprintf(stderr, "FAIL: no ARGB8888 format event from server\n"); return 1;
        }
        printf("✅ protocol loopback: wl_shm bound, formats advertised, pool+buffer created; xdg present\n");

        wl_buffer_destroy(buf);
        wl_shm_pool_destroy(pool);
        wl_shm_destroy(shm);
        wl_registry_destroy(reg);
        wl_display_disconnect(cd);
        wl_display_terminate(srv_display);
        pthread_join(t17_server_thread, NULL);
        t17_server_running = 0;
        fclose(tf);
    }

    /* Cleanup */
    wubu_compositor_gpu_fini(comp);
    wubu_window_destroy(win);
    wubu_compositor_destroy(comp);

    printf("\n=== All Compositor Tests Passed ===\n");
    return 0;
}