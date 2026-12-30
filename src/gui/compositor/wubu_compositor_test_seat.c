/*
 * wubu_compositor_test_seat.c -- wl_seat keyboard and pointer loopback checks.
 */

#include "wubu_compositor_test_internal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/socket.h>

int compositor_test_seat_protocol(WuBuCompositor *comp) {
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

    return 0;
}
