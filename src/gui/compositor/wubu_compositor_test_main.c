/*
 * wubu_compositor_test_main.c -- compositor test driver.
 */

#include "wubu_compositor_test_internal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/socket.h>

int main(void) {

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
    if (compositor_test_core(comp, win)) return 1;
    if (compositor_test_surface_protocol(comp)) return 1;
    if (compositor_test_xdg_protocol(comp)) return 1;
    if (compositor_test_seat_protocol(comp)) return 1;
    if (compositor_test_output_protocol(comp)) return 1;
    if (compositor_test_subsurface_protocol(comp)) return 1;
    if (compositor_test_popup_positioning(comp)) return 1;
    if (compositor_test_interactive_grabs(comp)) return 1;
    if (compositor_test_loopback(comp)) return 1;

    /* Cleanup */
    wubu_compositor_gpu_fini(comp);
    wubu_window_destroy(win);
    wubu_compositor_destroy(comp);

    printf("\n=== All Compositor Tests Passed ===\n");
    return 0;
}
