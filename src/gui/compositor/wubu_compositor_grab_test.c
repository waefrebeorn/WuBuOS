/*
 * wubu_compositor_grab_test.c -- interactive move, resize and popup grab checks.
 */

#include "wubu_compositor_test_internal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/socket.h>

int compositor_test_interactive_grabs(WuBuCompositor *comp) {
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

    return 0;
}
