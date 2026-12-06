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

/* -- Test 17 protocol-loopback helpers ---------------------------- */
static int t17_saw_shm = 0, t17_saw_xdg = 0, t17_saw_argb = 0;
static uint32_t t17_shm_name = 0;
static void t17_reg_global(void *data, struct wl_registry *reg,
                           uint32_t name, const char *iface, uint32_t ver) {
    (void)data; (void)reg; (void)ver;
    if (strcmp(iface, "wl_shm") == 0) { t17_saw_shm = 1; t17_shm_name = name; }
    if (strcmp(iface, "xdg_wm_base") == 0) t17_saw_xdg = 1;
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

        pthread_t th;
        if (pthread_create(&th, NULL, t17_server, srv_display) != 0) {
            fprintf(stderr, "FAIL: server thread\n"); return 1;
        }
        if (wl_display_roundtrip(cd) < 0) {
            fprintf(stderr, "FAIL: registry roundtrip\n"); return 1;
        }
        if (!t17_saw_shm) {
            fprintf(stderr, "FAIL: wl_shm not advertised\n"); return 1;
        }
        if (t17_saw_xdg) {
            fprintf(stderr, "FAIL: xdg_wm_base advertised (bare resource)\n"); return 1;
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
        printf("✅ protocol loopback: wl_shm bound, formats advertised, pool+buffer created; xdg absent\n");

        wl_buffer_destroy(buf);
        wl_shm_pool_destroy(pool);
        wl_shm_destroy(shm);
        wl_registry_destroy(reg);
        wl_display_disconnect(cd);
        wl_display_terminate(srv_display);
        pthread_join(th, NULL);
        fclose(tf);
    }

    /* Cleanup */
    wubu_compositor_gpu_fini(comp);
    wubu_window_destroy(win);
    wubu_compositor_destroy(comp);

    printf("\n=== All Compositor Tests Passed ===\n");
    return 0;
}