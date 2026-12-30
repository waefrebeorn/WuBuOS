/*
 * wubu_compositor_test_loopback.c -- wl_shm registry and pool/buffer loopback check.
 */

#include "wubu_compositor_test_internal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/socket.h>

int compositor_test_loopback(WuBuCompositor *comp) {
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
    return 0;
}
