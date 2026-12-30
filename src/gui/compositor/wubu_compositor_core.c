/*
 * wubu_compositor_core.c -- compositor lifecycle: create, destroy, run, display access.
 */

#include "wubu_compositor_internal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <vulkan/vulkan.h>

static struct WuBuCompositor *g_compositor = NULL;

/* ================================================================
 * Compositor Lifecycle
 * ================================================================ */

WuBuCompositor *wubu_compositor_create(void) {
    if (g_compositor) return g_compositor;

    struct WuBuCompositor *comp = calloc(1, sizeof(*comp));
    if (!comp) return NULL;

    comp->display = wl_display_create();
    if (!comp->display) {
        free(comp);
        return NULL;
    }

    comp->event_loop = wl_display_get_event_loop(comp->display);
    comp->running = false;
    comp->window_count = 0;
    wl_list_init(&comp->windows);
    wl_list_init(&comp->wl_surfaces);
    comp->focused = NULL;

    /* The single local output. get_outputs()/get_output() both read
     * this stored state so they can never disagree. */
    comp->output = calloc(1, sizeof(*comp->output));
    if (!comp->output) {
        wl_display_destroy(comp->display);
        free(comp);
        return NULL;
    }
    snprintf(comp->output->name, sizeof(comp->output->name), "wl-1");
    comp->output->x = 0; comp->output->y = 0;
    comp->output->width = 1920; comp->output->height = 1080;
    comp->output->phys_width = 527; comp->output->phys_height = 296;
    comp->output->scale = 1.0;
    comp->output->refresh_rate = 60000;
    comp->output->enabled = true;

    /* Add Wayland globals.
     * wl_shm: provided by libwayland-server itself (advertises formats
     * on bind, validates pools/buffers). Do NOT hand-roll it.
     * wl_compositor v4: implemented below (surfaces, regions, frame
     * callbacks, buffer release). xdg_wm_base v2: implemented below
     * (xdg_surface/toplevel/popup/positioner with configure/ack
     * serial machine; popup positioning and interactive move/resize
     * are inert, no seat/window-management in this minimal module). */
    if (wl_display_init_shm(comp->display) != 0) {
        free(comp->output);
        wl_display_destroy(comp->display);
        free(comp);
        return NULL;
    }
    comp->compositor_global = wl_global_create(comp->display,
                                               &wl_compositor_interface, 4,
                                               comp, wl_compositor_bind);
    if (!comp->compositor_global) {
        free(comp->output);
        wl_display_destroy(comp->display);
        free(comp);
        return NULL;
    }
    comp->xdg_global = wl_global_create(comp->display,
                                        &xdg_wm_base_interface, 3,
                                        comp, wl_xdg_wm_base_bind);
    if (!comp->xdg_global) {
        free(comp->output);
        wl_display_destroy(comp->display);
        free(comp);
        return NULL;
    }
    comp->seat_global = wl_global_create(comp->display,
                                         &wl_seat_interface, 5,
                                         comp, wl_seat_bind);
    if (!comp->seat_global) {
        free(comp->output);
        wl_display_destroy(comp->display);
        free(comp);
        return NULL;
    }
    comp->output_global = wl_global_create(comp->display,
                                           &wl_output_interface, 4,
                                           comp, wl_output_bind);
    if (!comp->output_global) {
        free(comp->output);
        wl_display_destroy(comp->display);
        free(comp);
        return NULL;
    }
    comp->subcompositor_global = wl_global_create(comp->display,
                                                  &wl_subcompositor_interface, 1,
                                                  comp, wl_subcompositor_bind);
    if (!comp->subcompositor_global) {
        free(comp->output);
        wl_display_destroy(comp->display);
        free(comp);
        return NULL;
    }

    g_compositor = comp;
    return comp;
}

void wubu_compositor_destroy(WuBuCompositor *comp) {
    if (!comp) return;
    if (comp == g_compositor) g_compositor = NULL;
    if (comp->vk_instance) vkDestroyInstance(comp->vk_instance, NULL);
    free(comp->output);
    if (comp->display) wl_display_destroy(comp->display);
    free(comp);
}

int wubu_compositor_run(WuBuCompositor *comp) {
    if (!comp || !comp->display) return -1;
    comp->running = true;
    wl_display_run(comp->display);
    return 0;
}

struct wl_display *wubu_compositor_get_display(WuBuCompositor *comp) {
    return comp ? comp->display : NULL;
}
