/*
 * wubu_compositor_popup_test.c -- xdg popup placement and constraint checks.
 */

#include "wubu_compositor_test_internal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/socket.h>

int compositor_test_popup_positioning(WuBuCompositor *comp) {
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

    return 0;
}
