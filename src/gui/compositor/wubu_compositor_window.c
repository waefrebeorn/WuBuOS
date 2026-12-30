/*
 * wubu_compositor_window.c -- compositor window lifecycle and state.
 */

#include "wubu_compositor_internal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../runtime/wubu_std.h"

/* ================================================================
 * Window Management
 * ================================================================ */

WuBuWindow *wubu_window_create(WuBuCompositor *comp, WuBuWindowType type) {
    if (!comp) return NULL;

    WuBuWindow *win = calloc(1, sizeof(*win));
    if (!win) return NULL;

    win->compositor = comp;
    win->type = type;
    win->title = NULL;
    win->geometry = (WuBuWindowGeometry){
        .x = 100, .y = 100,
        .width = 800, .height = 600,
        .scale = 1.0,
        .opacity = 1.0,
        .transform = {1,0,0, 0,1,0, 0,0,1}
    };
    win->caps = (WuBuWindowCaps){
        .can_minimize = true,
        .can_maximize = true,
        .can_fullscreen = true,
        .can_resize = true,
        .can_close = true,
        .accepts_input = true
    };
    win->opacity = 1.0f;
    win->minimized = false;
    win->maximized = false;
    win->fullscreen = false;

    wl_list_init(&win->link);
    wl_list_insert(&comp->windows, &win->link);
    comp->window_count++;

    return win;
}

void wubu_window_destroy(WuBuWindow *win) {
    if (!win) return;
    if (win->compositor) {
        win->compositor->window_count--;
        if (win->compositor->focused == win)
            win->compositor->focused = NULL;
    }
    wl_list_remove(&win->link);
    free(win->title);
    free(win);
}

void wubu_window_set_title(WuBuWindow *win, const char *title) {
    if (!win) return;
    free(win->title);
    win->title = title ? wubu_strdup(title) : NULL;
}

void wubu_window_set_geometry(WuBuWindow *win, const WuBuWindowGeometry *geom) {
    if (!win || !geom) return;
    win->geometry = *geom;
}

void wubu_window_get_geometry(WuBuWindow *win, WuBuWindowGeometry *geom) {
    if (!win || !geom) return;
    *geom = win->geometry;
}

void wubu_window_set_opacity(WuBuWindow *win, float opacity) {
    if (!win) return;
    win->opacity = opacity < 0.0f ? 0.0f : (opacity > 1.0f ? 1.0f : opacity);
}

void wubu_window_set_minimized(WuBuWindow *win, bool minimized) {
    if (!win) return;
    win->minimized = minimized;
}

void wubu_window_set_maximized(WuBuWindow *win, bool maximized) {
    if (!win) return;
    win->maximized = maximized;
}

void wubu_window_set_fullscreen(WuBuWindow *win, bool fullscreen, WuBuOutput *output) {
    (void)output;
    if (!win) return;
    win->fullscreen = fullscreen;
}

void wubu_window_activate(WuBuWindow *win) {
    if (!win) return;
    /* Give this window keyboard focus and raise it out of minimized
     * state (standard activation semantics). */
    win->activated = true;
    win->minimized = false;
    if (win->compositor) win->compositor->focused = win;
}

void wubu_window_close(WuBuWindow *win) {
    if (!win) return;
    /* Record the close request and drop focus. The window itself is
     * destroyed by its owner in response (wubu_window_destroy), which
     * unlinks it -- close never frees memory it does not own. */
    win->close_requested = true;
    win->activated = false;
    if (win->compositor && win->compositor->focused == win)
        win->compositor->focused = NULL;
}

WuBuWindow *wubu_compositor_get_focused(WuBuCompositor *comp) {
    return comp ? comp->focused : NULL;
}

bool wubu_window_is_activated(WuBuWindow *win) {
    return win ? win->activated : false;
}

bool wubu_window_close_requested(WuBuWindow *win) {
    return win ? win->close_requested : false;
}
