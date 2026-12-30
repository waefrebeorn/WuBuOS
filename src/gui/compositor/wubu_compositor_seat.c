/*
 * wubu_compositor_seat.c -- wl_seat v5 keyboard/pointer injection state and focus.
 */

#include "wubu_compositor_internal.h"
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

/* ================================================================
 * wl_seat v5 (keyboard + pointer; touch not advertised)
 *
 * One seat per compositor. name ("seat0") is sent before
 * capabilities on bind (protocol order). The keyboard reports raw
 * evdev keycodes with a minimal xkb_v1 keymap (empty sections, no
 * keysyms bound; clients fall back to raw codes + 8 per protocol).
 * Focus/enter/leave/key/
 * modifiers/motion/button are driven by the wubu_compositor_seat_*
 * APIs below; serials come from one per-seat counter. Multiple
 * binds: the latest keyboard/pointer resource receives events.
 * ================================================================ */

static uint32_t wl_seat_now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint32_t)(ts.tv_sec * 1000 + ts.tv_nsec / 1000000);
}

static uint32_t wl_seat_next_serial(WuBuCompositor *comp) {
    return ++comp->seat_serial;
}

static void wl_seat_kb_on_destroy(struct wl_listener *l, void *d) {
    (void)d;
    WuBuCompositor *comp = wl_container_of(l, comp, seat_kb_destroy_listener);
    comp->seat_keyboard = NULL;
    comp->kb_focus_surface = NULL;
}

static void wl_seat_ptr_on_destroy(struct wl_listener *l, void *d) {
    (void)d;
    WuBuCompositor *comp = wl_container_of(l, comp, seat_ptr_destroy_listener);
    comp->seat_pointer = NULL;
    comp->ptr_focus_surface = NULL;
}

static void wl_keyboard_release_impl(struct wl_client *c, struct wl_resource *res) {
    (void)c;
    wl_resource_destroy(res);
}
static const struct wl_keyboard_interface wl_keyboard_impl = {
    .release = wl_keyboard_release_impl,
};

static void wl_pointer_release_impl(struct wl_client *c, struct wl_resource *res) {
    (void)c;
    wl_resource_destroy(res);
}
static const struct wl_pointer_interface wl_pointer_impl = {
    .release = wl_pointer_release_impl,
};

static void wl_touch_destroy_impl(struct wl_client *c, struct wl_resource *res) {
    (void)c;
    wl_resource_destroy(res);
}
static const struct wl_touch_interface wl_touch_impl = {
    .release = wl_touch_destroy_impl,
};

static void wl_seat_get_keyboard_impl(struct wl_client *c, struct wl_resource *res, uint32_t id) {
    WuBuCompositor *comp = wl_resource_get_user_data(res);
    struct wl_resource *kb = wl_resource_create(c, &wl_keyboard_interface,
                                                wl_resource_get_version(res), id);
    if (!kb) { wl_client_post_no_memory(c); return; }
    wl_resource_set_implementation(kb, &wl_keyboard_impl, comp, NULL);
    comp->seat_keyboard = kb;
    comp->seat_kb_destroy_listener.notify = wl_seat_kb_on_destroy;
    wl_resource_add_destroy_listener(kb, &comp->seat_kb_destroy_listener);
    /* Minimal xkb_v1 keymap (empty sections: no keysyms bound;
     * clients fall back to raw evdev codes + 8 per protocol). */
    static const char keymap_text[] =
        "xkb_keymap {\n"
        "    xkb_keycodes { minimum = 8; maximum = 255; };\n"
        "    xkb_types { };\n"
        "    xkb_compat { };\n"
        "    xkb_symbols { };\n"
        "};\n";
    FILE *tf = tmpfile();
    int sent_keymap = 0;
    if (tf) {
        int mfd = fileno(tf);
        size_t len = sizeof(keymap_text) - 1;
        if (mfd >= 0 && fwrite(keymap_text, 1, len, tf) == len && fseek(tf, 0, SEEK_SET) == 0) {
            wl_keyboard_send_keymap(kb, WL_KEYBOARD_KEYMAP_FORMAT_XKB_V1, mfd, (uint32_t)len);
            sent_keymap = 1;
        }
        fclose(tf);
    }
    if (!sent_keymap)
        wl_keyboard_send_keymap(kb, WL_KEYBOARD_KEYMAP_FORMAT_NO_KEYMAP, -1, 0);
    if (wl_resource_get_version(kb) >= 4)
        wl_keyboard_send_repeat_info(kb, 30, 200);
}

static void wl_seat_get_pointer_impl(struct wl_client *c, struct wl_resource *res, uint32_t id) {
    WuBuCompositor *comp = wl_resource_get_user_data(res);
    struct wl_resource *ptr = wl_resource_create(c, &wl_pointer_interface,
                                                 wl_resource_get_version(res), id);
    if (!ptr) { wl_client_post_no_memory(c); return; }
    wl_resource_set_implementation(ptr, &wl_pointer_impl, comp, NULL);
    comp->seat_pointer = ptr;
    comp->seat_ptr_destroy_listener.notify = wl_seat_ptr_on_destroy;
    wl_resource_add_destroy_listener(ptr, &comp->seat_ptr_destroy_listener);
}

static void wl_seat_get_touch_impl(struct wl_client *c, struct wl_resource *res, uint32_t id) {
    /* Touch capability is not advertised; accept the request shape
     * with a destroy-only object if a client asks anyway. */
    struct wl_resource *t = wl_resource_create(c, &wl_touch_interface,
                                               wl_resource_get_version(res), id);
    if (!t) { wl_client_post_no_memory(c); return; }
    wl_resource_set_implementation(t, &wl_touch_impl,
                                   wl_resource_get_user_data(res), NULL);
}

static void wl_seat_release_impl(struct wl_client *c, struct wl_resource *res) {
    (void)c;
    wl_resource_destroy(res);
}

static const struct wl_seat_interface wl_seat_impl = {
    .get_pointer = wl_seat_get_pointer_impl,
    .get_keyboard = wl_seat_get_keyboard_impl,
    .get_touch = wl_seat_get_touch_impl,
    .release = wl_seat_release_impl,
};

void wl_seat_bind(struct wl_client *client, void *data,
                         uint32_t version, uint32_t id) {
    struct wl_resource *res = wl_resource_create(client, &wl_seat_interface, version, id);
    if (!res) { wl_client_post_no_memory(client); return; }
    wl_resource_set_implementation(res, &wl_seat_impl, data, NULL);
    if (version >= 2) wl_seat_send_name(res, "seat0");
    wl_seat_send_capabilities(res, WL_SEAT_CAPABILITY_POINTER | WL_SEAT_CAPABILITY_KEYBOARD);
}


bool wubu_compositor_seat_keyboard_enter(WuBuCompositor *comp, int surface_index,
                                         uint32_t *serial_out) {
    if (!comp) return false;
    WuBuWlSurface *s = wl_surface_at(comp, surface_index);
    if (!s) return false;
    uint32_t serial = wl_seat_next_serial(comp);
    if (comp->seat_keyboard && comp->kb_focus_surface &&
        comp->kb_focus_surface != s->resource)
        wl_keyboard_send_leave(comp->seat_keyboard, serial, comp->kb_focus_surface);
    comp->kb_focus_surface = s->resource;
    if (comp->seat_keyboard) {
        struct wl_array keys;
        wl_array_init(&keys);
        for (int i = 0; i < comp->kb_pressed_n; i++) {
            uint32_t *slot = wl_array_add(&keys, sizeof(uint32_t));
            if (slot) *slot = comp->kb_pressed[i];
        }
        wl_keyboard_send_enter(comp->seat_keyboard, serial, s->resource, &keys);
        wl_array_release(&keys);
    }
    if (serial_out) *serial_out = serial;
    return true;
}

bool wubu_compositor_seat_keyboard_leave(WuBuCompositor *comp) {
    if (!comp || !comp->kb_focus_surface) return false;
    if (comp->seat_keyboard)
        wl_keyboard_send_leave(comp->seat_keyboard, wl_seat_next_serial(comp),
                               comp->kb_focus_surface);
    comp->kb_focus_surface = NULL;
    return true;
}

bool wubu_compositor_seat_keyboard_key(WuBuCompositor *comp, uint32_t keycode, int pressed) {
    if (!comp) return false;
    int found = -1;
    for (int i = 0; i < comp->kb_pressed_n; i++)
        if (comp->kb_pressed[i] == keycode) { found = i; break; }
    if (pressed) {
        if (found < 0 && comp->kb_pressed_n < 128)
            comp->kb_pressed[comp->kb_pressed_n++] = keycode;
    } else if (found >= 0) {
        comp->kb_pressed[found] = comp->kb_pressed[--comp->kb_pressed_n];
    }
    if (!comp->seat_keyboard) return false;
    if (comp->kb_focus_surface)
        wl_keyboard_send_key(comp->seat_keyboard, wl_seat_next_serial(comp),
                             wl_seat_now_ms(), keycode, pressed ? 1 : 0);
    if (pressed && keycode == 1 && comp->grab_mode == 3)
        wl_xdg_popup_grab_dismiss(comp); /* Escape dismisses popup grab */
    return true;
}

bool wubu_compositor_seat_keyboard_modifiers(WuBuCompositor *comp, uint32_t depressed,
                                             uint32_t latched, uint32_t locked, uint32_t group) {
    if (!comp || !comp->seat_keyboard) return false;
    wl_keyboard_send_modifiers(comp->seat_keyboard, wl_seat_next_serial(comp),
                               depressed, latched, locked, group);
    return true;
}

bool wubu_compositor_seat_pointer_enter(WuBuCompositor *comp, int surface_index,
                                        double x, double y, uint32_t *serial_out) {
    if (!comp) return false;
    WuBuWlSurface *s = wl_surface_at(comp, surface_index);
    if (!s) return false;
    uint32_t serial = wl_seat_next_serial(comp);
    if (comp->seat_pointer && comp->ptr_focus_surface &&
        comp->ptr_focus_surface != s->resource)
        wl_pointer_send_leave(comp->seat_pointer, serial, comp->ptr_focus_surface);
    comp->ptr_focus_surface = s->resource;
    comp->ptr_axis_source_sent = 0;
    comp->ptr_x = x;
    comp->ptr_y = y;
    if (comp->seat_pointer)
        wl_pointer_send_enter(comp->seat_pointer, serial, s->resource,
                              wl_fixed_from_double(x), wl_fixed_from_double(y));
    if (serial_out) *serial_out = serial;
    return true;
}

bool wubu_compositor_seat_pointer_leave(WuBuCompositor *comp) {
    if (!comp || !comp->ptr_focus_surface) return false;
    if (comp->seat_pointer)
        wl_pointer_send_leave(comp->seat_pointer, wl_seat_next_serial(comp),
                              comp->ptr_focus_surface);
    comp->ptr_focus_surface = NULL;
    return true;
}

bool wubu_compositor_seat_pointer_motion(WuBuCompositor *comp, double x, double y) {
    if (!comp || !comp->seat_pointer || !comp->ptr_focus_surface) return false;
    wl_pointer_send_motion(comp->seat_pointer, wl_seat_now_ms(),
                           wl_fixed_from_double(x), wl_fixed_from_double(y));
    comp->ptr_x = x;
    comp->ptr_y = y;
    /* Interactive grab application (move/resize follow pointer). */
    if ((comp->grab_mode == 1 || comp->grab_mode == 2) && comp->grab_surface) {
        WuBuWlSurface *s = wl_surface_from_resource(comp->grab_surface);
        if (s) {
            int32_t dx = (int32_t)lround(x - comp->grab_ptr_x);
            int32_t dy = (int32_t)lround(y - comp->grab_ptr_y);
            if (comp->grab_mode == 1) {
                s->geo_x = comp->grab_geo_x + dx;
                s->geo_y = comp->grab_geo_y + dy;
            } else {
                if (comp->grab_edges & 4) {
                    s->geo_x = comp->grab_geo_x + dx;
                    s->geo_w = comp->grab_geo_w - dx;
                }
                if (comp->grab_edges & 8) s->geo_w = comp->grab_geo_w + dx;
                if (comp->grab_edges & 1) {
                    s->geo_y = comp->grab_geo_y + dy;
                    s->geo_h = comp->grab_geo_h - dy;
                }
                if (comp->grab_edges & 2) s->geo_h = comp->grab_geo_h + dy;
                if (s->geo_w < 1) s->geo_w = 1;
                if (s->geo_h < 1) s->geo_h = 1;
                wl_xdg_send_configure(s);
            }
        }
    }
    return true;
}

bool wubu_compositor_seat_pointer_button(WuBuCompositor *comp, uint32_t button, int pressed) {
    if (!comp || !comp->seat_pointer || !comp->ptr_focus_surface) return false;
    uint32_t serial = wl_seat_next_serial(comp);
    wl_pointer_send_button(comp->seat_pointer, serial,
                           wl_seat_now_ms(), button, pressed ? 1 : 0);
    if (pressed) {
        comp->last_press_serial = serial;
        comp->last_press_surface = comp->ptr_focus_surface;
        if (comp->grab_mode == 3 && comp->ptr_focus_surface != comp->grab_surface)
            wl_xdg_popup_grab_dismiss(comp);
    } else if (button == 272 && (comp->grab_mode == 1 || comp->grab_mode == 2)) {
        comp->grab_mode = 0;
        comp->grab_surface = NULL;
    }
    return true;
}

bool wubu_compositor_seat_pointer_axis(WuBuCompositor *comp, uint32_t axis, double value) {
    if (!comp || !comp->seat_pointer || !comp->ptr_focus_surface) return false;
    if (axis > WL_POINTER_AXIS_HORIZONTAL_SCROLL) return false;
    uint32_t version = wl_resource_get_version(comp->seat_pointer);
    if (version >= 5 && !comp->ptr_axis_source_sent) {
        wl_pointer_send_axis_source(comp->seat_pointer, WL_POINTER_AXIS_SOURCE_WHEEL);
        comp->ptr_axis_source_sent = 1;
    }
    wl_pointer_send_axis(comp->seat_pointer, wl_seat_now_ms(), axis,
                         wl_fixed_from_double(value));
    if (version >= 5) wl_pointer_send_frame(comp->seat_pointer);
    return true;
}

bool wubu_compositor_seat_get_grab(WuBuCompositor *comp, int *mode, int *surface_index) {
    if (!comp || comp->grab_mode == 0 || !comp->grab_surface) return false;
    int idx = wl_surface_index_of(comp, comp->grab_surface);
    if (idx < 0) return false;
    if (mode) *mode = comp->grab_mode;
    if (surface_index) *surface_index = idx;
    return true;
}

bool wubu_compositor_seat_get_keyboard_focus(WuBuCompositor *comp, int *surface_index) {
    if (!comp || !comp->kb_focus_surface) return false;
    int idx = wl_surface_index_of(comp, comp->kb_focus_surface);
    if (idx < 0) return false;
    if (surface_index) *surface_index = idx;
    return true;
}

bool wubu_compositor_seat_get_pointer_focus(WuBuCompositor *comp, int *surface_index) {
    if (!comp || !comp->ptr_focus_surface) return false;
    int idx = wl_surface_index_of(comp, comp->ptr_focus_surface);
    if (idx < 0) return false;
    if (surface_index) *surface_index = idx;
    return true;
}
