/*
 * wubu_compositor_xdg_test.c -- xdg_shell toplevel protocol loopback checks.
 */

#include "wubu_compositor_test_internal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/socket.h>

int compositor_test_xdg_protocol(WuBuCompositor *comp) {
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

    return 0;
}
