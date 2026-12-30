/*
 * wubu_compositor_xdg_positioner.c -- xdg_positioner state and popup placement computation.
 */

#include "wubu_compositor_internal.h"
#include <stdlib.h>
#include <string.h>

static void wl_xdg_combined_dirs(uint32_t combined, int *dx, int *dy) {
    *dx = 0;
    *dy = 0;
    switch (combined) {
    case XDG_POSITIONER_GRAVITY_TOP:
    case XDG_POSITIONER_GRAVITY_TOP_LEFT:
    case XDG_POSITIONER_GRAVITY_TOP_RIGHT:
        *dy = -1;
        break;
    case XDG_POSITIONER_GRAVITY_BOTTOM:
    case XDG_POSITIONER_GRAVITY_BOTTOM_LEFT:
    case XDG_POSITIONER_GRAVITY_BOTTOM_RIGHT:
        *dy = 1;
        break;
    default:
        break;
    }
    switch (combined) {
    case XDG_POSITIONER_GRAVITY_LEFT:
    case XDG_POSITIONER_GRAVITY_TOP_LEFT:
    case XDG_POSITIONER_GRAVITY_BOTTOM_LEFT:
        *dx = -1;
        break;
    case XDG_POSITIONER_GRAVITY_RIGHT:
    case XDG_POSITIONER_GRAVITY_TOP_RIGHT:
    case XDG_POSITIONER_GRAVITY_BOTTOM_RIGHT:
        *dx = 1;
        break;
    default:
        break;
    }
}

static int32_t wl_xdg_anchor_point(int32_t rect_pos, int32_t rect_size, int dir) {
    return rect_pos + (dir < 0 ? 0 : dir > 0 ? rect_size : rect_size / 2);
}

/* One axis of popup placement: anchor point + offset - gravity
 * shift, then constraint adjustment in protocol precedence
 * (flip, slide, resize) against the output work area. Inputs are
 * parent-surface coordinates; output is parent-relative. */
static void wl_xdg_popup_axis(int32_t rect_pos, int32_t rect_size, int edge_dir,
                              int grav_dir, int32_t offset, int32_t parent_abs,
                              int32_t work_lo, int32_t work_hi,
                              int do_flip, int do_slide, int do_resize,
                              int32_t size, int32_t *out_rel, int32_t *out_size) {
    int32_t pt = wl_xdg_anchor_point(rect_pos, rect_size, edge_dir);
    int32_t pos = parent_abs + pt + offset -
                  (grav_dir < 0 ? size : grav_dir > 0 ? 0 : size / 2);
    if (pos < work_lo || pos + size > work_hi) {
        if (do_flip) {
            int32_t fpt = wl_xdg_anchor_point(rect_pos, rect_size, -edge_dir);
            int fgd = -grav_dir;
            pos = parent_abs + fpt + offset -
                  (fgd < 0 ? size : fgd > 0 ? 0 : size / 2);
        }
        if (do_slide) {
            if (size >= work_hi - work_lo)
                pos = work_lo;
            else if (pos < work_lo)
                pos = work_lo;
            else if (pos + size > work_hi)
                pos = work_hi - size;
        }
        if (do_resize) {
            if (pos < work_lo) { size -= (work_lo - pos); pos = work_lo; }
            if (pos + size > work_hi) size = work_hi - pos;
            if (size < 0) size = 0;
        }
    }
    *out_rel = pos - parent_abs;
    *out_size = size;
}

/* Compute applied popup position/size (parent-relative) from a
 * positioner. Work area is the single local output rect. */
void wl_xdg_popup_compute(WuBuWlSurface *popup, WuBuWlSurface *parent,
                                 WuBuWlPositioner *p) {
    int edx, edy, gdx, gdy;
    wl_xdg_combined_dirs(p->anchor_edge, &edx, &edy);
    wl_xdg_combined_dirs(p->gravity, &gdx, &gdy);
    int32_t pax = parent ? parent->geo_x : 0;
    int32_t pay = parent ? parent->geo_y : 0;
    WuBuOutput *o = popup->comp->output;
    int32_t ox = o ? o->x : 0, oy = o ? o->y : 0;
    int32_t ohx = ox + (o ? o->width : 0), ohy = oy + (o ? o->height : 0);
    uint32_t cons = p->constraints;
    wl_xdg_popup_axis(p->anchor_x, p->anchor_w, edx, gdx, p->offset_x, pax,
                      ox, ohx,
                      (cons & XDG_POSITIONER_CONSTRAINT_ADJUSTMENT_FLIP_X) != 0,
                      (cons & XDG_POSITIONER_CONSTRAINT_ADJUSTMENT_SLIDE_X) != 0,
                      (cons & XDG_POSITIONER_CONSTRAINT_ADJUSTMENT_RESIZE_X) != 0,
                      p->size_w, &popup->popup_x, &popup->popup_w);
    wl_xdg_popup_axis(p->anchor_y, p->anchor_h, edy, gdy, p->offset_y, pay,
                      oy, ohy,
                      (cons & XDG_POSITIONER_CONSTRAINT_ADJUSTMENT_FLIP_Y) != 0,
                      (cons & XDG_POSITIONER_CONSTRAINT_ADJUSTMENT_SLIDE_Y) != 0,
                      (cons & XDG_POSITIONER_CONSTRAINT_ADJUSTMENT_RESIZE_Y) != 0,
                      p->size_h, &popup->popup_y, &popup->popup_h);
}


void wl_positioner_on_destroy(struct wl_listener *l, void *d) {
    (void)d;
    WuBuWlPositioner *p = wl_container_of(l, p, destroy_listener);
    free(p);
}

/* ---- xdg_positioner ---- */
static void wl_positioner_destroy_impl(struct wl_client *c, struct wl_resource *res) {
    (void)c;
    wl_resource_destroy(res);
}
static void wl_positioner_set_size_impl(struct wl_client *c, struct wl_resource *res,
                                        int32_t w, int32_t h) {
    (void)c;
    WuBuWlPositioner *p = wl_resource_get_user_data(res);
    if (w <= 0 || h <= 0) {
        wl_resource_post_error(res, XDG_POSITIONER_ERROR_INVALID_INPUT,
                               "positioner size must be positive");
        return;
    }
    if (p) { p->size_w = w; p->size_h = h; }
}
static void wl_positioner_set_anchor_rect_impl(struct wl_client *c, struct wl_resource *res,
                                               int32_t x, int32_t y, int32_t w, int32_t h) {
    (void)c;
    WuBuWlPositioner *p = wl_resource_get_user_data(res);
    if (w < 0 || h < 0) {
        wl_resource_post_error(res, XDG_POSITIONER_ERROR_INVALID_INPUT,
                               "anchor rect size must not be negative");
        return;
    }
    if (p) { p->anchor_x = x; p->anchor_y = y; p->anchor_w = w; p->anchor_h = h; }
}
static void wl_positioner_set_anchor_impl(struct wl_client *c, struct wl_resource *res,
                                          uint32_t v) {
    (void)c;
    WuBuWlPositioner *p = wl_resource_get_user_data(res);
    if (v > 8) {
        wl_resource_post_error(res, XDG_POSITIONER_ERROR_INVALID_INPUT,
                               "invalid anchor edge");
        return;
    }
    if (p) p->anchor_edge = v;
}
static void wl_positioner_set_gravity_impl(struct wl_client *c, struct wl_resource *res,
                                           uint32_t v) {
    (void)c;
    WuBuWlPositioner *p = wl_resource_get_user_data(res);
    if (v > 8) {
        wl_resource_post_error(res, XDG_POSITIONER_ERROR_INVALID_INPUT,
                               "invalid gravity");
        return;
    }
    if (p) p->gravity = v;
}
static void wl_positioner_set_constraint_impl(struct wl_client *c, struct wl_resource *res,
                                              uint32_t v) {
    (void)c;
    WuBuWlPositioner *p = wl_resource_get_user_data(res);
    if (v & ~0x3fu) {
        wl_resource_post_error(res, XDG_POSITIONER_ERROR_INVALID_INPUT,
                               "invalid constraint adjustment");
        return;
    }
    if (p) p->constraints = v;
}
static void wl_positioner_set_offset_impl(struct wl_client *c, struct wl_resource *res,
                                          int32_t x, int32_t y) {
    (void)c;
    WuBuWlPositioner *p = wl_resource_get_user_data(res);
    if (p) { p->offset_x = x; p->offset_y = y; }
}
static void wl_positioner_set_reactive_impl(struct wl_client *c, struct wl_resource *res) {
    (void)c; (void)res;
    /* Stored only: reactive repositioning on parent move/configure
     * changes is not modeled in this minimal module. */
    WuBuWlPositioner *p = wl_resource_get_user_data(res);
    if (p) p->reactive = 1;
}
static void wl_positioner_set_parent_size_impl(struct wl_client *c, struct wl_resource *res,
                                               int32_t w, int32_t h) {
    (void)c;
    WuBuWlPositioner *p = wl_resource_get_user_data(res);
    if (p) { p->parent_w = w; p->parent_h = h; }
}
static void wl_positioner_set_parent_configure_impl(struct wl_client *c, struct wl_resource *res,
                                                    uint32_t serial) {
    (void)c; (void)res; (void)serial;  /* v3+: informational only here */
}

const struct xdg_positioner_interface wl_positioner_impl = {
    .destroy = wl_positioner_destroy_impl,
    .set_size = wl_positioner_set_size_impl,
    .set_anchor_rect = wl_positioner_set_anchor_rect_impl,
    .set_anchor = wl_positioner_set_anchor_impl,
    .set_gravity = wl_positioner_set_gravity_impl,
    .set_constraint_adjustment = wl_positioner_set_constraint_impl,
    .set_offset = wl_positioner_set_offset_impl,
    .set_reactive = wl_positioner_set_reactive_impl,
    .set_parent_size = wl_positioner_set_parent_size_impl,
    .set_parent_configure = wl_positioner_set_parent_configure_impl,
};
