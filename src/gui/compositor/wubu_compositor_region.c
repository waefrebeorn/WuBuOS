/*
 * wubu_compositor_region.c -- wl_region rectangle list protocol implementation.
 */

#include "wubu_compositor_internal.h"
#include <stdlib.h>
#include <string.h>

static void wl_region_on_destroy(struct wl_listener *l, void *data) {
    (void)data;
    WuBuWlRegion *r = wl_container_of(l, r, destroy_listener);
    free(r);
}

static void wl_region_destroy_impl(struct wl_client *client, struct wl_resource *res) {
    wl_resource_destroy(res); /* destroy listener frees the region */
}

static void wl_region_add_impl(struct wl_client *client, struct wl_resource *res,
                               int32_t x, int32_t y, int32_t w, int32_t h) {
    WuBuWlRegion *r = (WuBuWlRegion *)wl_resource_get_user_data(res);
    if (!r || w <= 0 || h <= 0) return;
    if (r->count < 64) r->rects[r->count++] = (WuBuWlRect){x, y, w, h};
}

static void wl_region_subtract_impl(struct wl_client *client, struct wl_resource *res,
                                    int32_t x, int32_t y, int32_t w, int32_t h) {
    WuBuWlRegion *r = (WuBuWlRegion *)wl_resource_get_user_data(res);
    if (!r || w <= 0 || h <= 0) return;
    WuBuWlRect out[64];
    int n = 0, x2 = x + w, y2 = y + h;
    for (int i = 0; i < r->count; i++) {
        WuBuWlRect a = r->rects[i];
        int ax2 = a.x + a.w, ay2 = a.y + a.h;
        if (x >= ax2 || x2 <= a.x || y >= ay2 || y2 <= a.y) {
            if (n < 64) out[n++] = a;
            continue;
        }
        int iy1 = a.y > y ? a.y : y;
        int iy2 = ay2 < y2 ? ay2 : y2;
        if (y > a.y && n < 64) out[n++] = (WuBuWlRect){a.x, a.y, a.w, y - a.y};
        if (y2 < ay2 && n < 64) out[n++] = (WuBuWlRect){a.x, y2, a.w, ay2 - y2};
        if (x > a.x && n < 64) out[n++] = (WuBuWlRect){a.x, iy1, x - a.x, iy2 - iy1};
        if (x2 < ax2 && n < 64) out[n++] = (WuBuWlRect){x2, iy1, ax2 - x2, iy2 - iy1};
    }
    r->count = n;
    memcpy(r->rects, out, sizeof(WuBuWlRect) * (size_t)n);
}

static const struct wl_region_interface wl_region_impl = {
    .destroy = wl_region_destroy_impl,
    .add = wl_region_add_impl,
    .subtract = wl_region_subtract_impl,
};

void wl_compositor_create_region_impl(struct wl_client *client, struct wl_resource *cres, uint32_t id) {
    uint32_t version = wl_resource_get_version(cres);
    struct wl_resource *res = wl_resource_create(client, &wl_region_interface, version, id);
    if (!res) { wl_client_post_no_memory(client); return; }
    WuBuWlRegion *r = calloc(1, sizeof(*r));
    if (!r) { wl_resource_destroy(res); wl_client_post_no_memory(client); return; }
    r->resource = res;
    wl_resource_set_implementation(res, &wl_region_impl, r, NULL);
    r->destroy_listener.notify = wl_region_on_destroy;
    wl_resource_add_destroy_listener(res, &r->destroy_listener);
}
