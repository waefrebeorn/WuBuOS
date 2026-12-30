/*
 * wubu_compositor_test_output.c -- wl_output v4 and pointer axis checks.
 */

#include "wubu_compositor_test_internal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/socket.h>

int compositor_test_output_protocol(WuBuCompositor *comp) {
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

    return 0;
}
