/*
 * wubu_compositor_output.c -- wl_output v4 global and stored output queries.
 */

#include "wubu_compositor_internal.h"
#include <stdio.h>
#include <string.h>

/* ================================================================
 * wl_output v4: single local output from stored comp->output state.
 * Bind sends geometry, mode (current|preferred), scale (v2+),
 * name/description (v4+), then done (v2+) -- protocol order.
 * ================================================================ */

static void wl_output_release_impl(struct wl_client *c, struct wl_resource *res) {
    (void)c;
    wl_resource_destroy(res);
}
static const struct wl_output_interface wl_output_impl = {
    .release = wl_output_release_impl,
};

void wl_output_bind(struct wl_client *client, void *data,
                           uint32_t version, uint32_t id) {
    WuBuCompositor *comp = (WuBuCompositor *)data;
    struct wl_resource *res = wl_resource_create(client, &wl_output_interface, version, id);
    if (!res) { wl_client_post_no_memory(client); return; }
    wl_resource_set_implementation(res, &wl_output_impl, comp, NULL);
    WuBuOutput *o = comp->output;
    int32_t pw = o ? o->phys_width : 0;
    int32_t ph = o ? o->phys_height : 0;
    wl_output_send_geometry(res,
                            o ? o->x : 0, o ? o->y : 0, pw, ph,
                            WL_OUTPUT_SUBPIXEL_UNKNOWN,
                            "WuBuOS", o ? o->name : "wl-1",
                            WL_OUTPUT_TRANSFORM_NORMAL);
    wl_output_send_mode(res, WL_OUTPUT_MODE_CURRENT | WL_OUTPUT_MODE_PREFERRED,
                        o ? o->width : 0, o ? o->height : 0,
                        o ? o->refresh_rate : 0);
    if (version >= 2) {
        int32_t factor = o ? (int32_t)(o->scale + 0.5) : 1;
        if (factor < 1) factor = 1;
        wl_output_send_scale(res, factor);
    }
    if (version >= 4) {
        wl_output_send_name(res, o ? o->name : "wl-1");
        char desc[96];
        snprintf(desc, sizeof(desc), "WuBuOS %s %dx%d",
                 o ? o->name : "wl-1", o ? o->width : 0, o ? o->height : 0);
        wl_output_send_description(res, desc);
    }
    if (version >= 2) wl_output_send_done(res);
}


/* ================================================================
 * Output Management
 * ================================================================ */

int wubu_compositor_get_outputs(WuBuCompositor *comp, WuBuOutputInfo *out, int max) {
    if (!comp || !out || max <= 0 || !comp->output) return 0;

    WuBuOutputInfo info = {
        .x = comp->output->x, .y = comp->output->y,
        .width = comp->output->width, .height = comp->output->height,
        .phys_width = comp->output->phys_width,
        .phys_height = comp->output->phys_height,
        .scale = comp->output->scale,
        .refresh_rate = comp->output->refresh_rate,
        .enabled = comp->output->enabled
    };
    snprintf(info.name, sizeof(info.name), "%s", comp->output->name);

    int count = max > 1 ? 1 : max;
    for (int i = 0; i < count; i++) {
        out[i] = info;
    }
    return count;
}

WuBuOutput *wubu_compositor_get_output(WuBuCompositor *comp, const char *name) {
    if (!comp || !name || !comp->output) return NULL;
    return strcmp(name, comp->output->name) == 0 ? comp->output : NULL;
}
