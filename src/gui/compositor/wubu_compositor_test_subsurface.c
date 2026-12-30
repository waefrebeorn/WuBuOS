/*
 * wubu_compositor_test_subsurface.c -- wl_subsurface sync, desync and restack checks.
 */

#include "wubu_compositor_test_internal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/socket.h>

int compositor_test_subsurface_protocol(WuBuCompositor *comp) {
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

    return 0;
}
