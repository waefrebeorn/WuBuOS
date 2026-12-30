/*
 * wubu_compositor_test_surface.c -- wl_compositor surface loopback checks.
 */

#include "wubu_compositor_test_internal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/socket.h>

int compositor_test_surface_protocol(WuBuCompositor *comp) {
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

    return 0;
}
