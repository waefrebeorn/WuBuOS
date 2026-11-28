/*
 * wm_window.c -- WuBuOS DosGui WM: window lifecycle + virtual desktops
 *
 * Self-contained concern split out of wm.c (the WM facade):
 *   - Window lifecycle: spawn / close / raise / destroy / focus / lookup
 *   - Z-order + focus management
 *   - Virtual-desktop migration (Ctrl+Alt+Left/Right, Win+Shift+arrows)
 *   - Wallpaper state + reload (the icon registry moved to wm_icon_registry.c)
 *
 * Depends only on the shared WM state (wm_internal.h) and the settings
 * public API. No rendering, no input dispatch, no theme engine wiring.
 */

#include "wm_internal.h"
#include "wubu_gui_metrics.h"
#include "wubu_settings.h"

#include <string.h>
#include <stddef.h>
#include <stdio.h>
#include <time.h>
#include <stddef.h>   /* wm_clock_ms */

/* -- Z-order + window lifecycle ----------------------------------- */

void raise_win(int i) {
    int j = 0;
    while (j < g_dwm.nz && g_dwm.zorder[j] != i) j++;
    if (j == g_dwm.nz) return;
    for (; j < g_dwm.nz - 1; j++)
        g_dwm.zorder[j] = g_dwm.zorder[j + 1];
    g_dwm.zorder[g_dwm.nz - 1] = i;
}

int spawn_window(int x, int y, int w, int h, const char *title) {
    DosGuiWindow *win = NULL;
    int i;
    for (i = 0; i < DOSGUI_MAX_WINDOWS; i++) {
        if (!g_dwm.windows[i].alive) { win = &g_dwm.windows[i]; break; }
    }
    if (!win) return -1;

    memset(win, 0, sizeof(*win));
    win->id = g_dwm.next_id++;
    win->flags = DOSGUI_WIN_NORMAL;
    win->x = x; win->y = y; win->w = w; win->h = h;
    win->desktop = g_dwm.current_desktop;  /* Assign to current virtual desktop */
    win->alive = true;
    strncpy(win->title, title ? title : "Window", sizeof(win->title) - 1);

    g_dwm.zorder[g_dwm.nz++] = i;
    g_dwm.focused_id = i;
    return i;
}

void close_win(int i) {
    if (i < 0 || i >= DOSGUI_MAX_WINDOWS) return;
    g_dwm.windows[i].alive = false;
    g_dwm.windows[i].flags = DOSGUI_WIN_UNUSED;
    int j = 0;
    while (j < g_dwm.nz && g_dwm.zorder[j] != i) j++;
    for (; j < g_dwm.nz - 1; j++)
        g_dwm.zorder[j] = g_dwm.zorder[j + 1];
    if (j < g_dwm.nz) g_dwm.nz--;
    if (g_dwm.drag_id == i) g_dwm.drag_id = -1;
    if (g_dwm.focused_id == i)
        g_dwm.focused_id = g_dwm.nz ? g_dwm.zorder[g_dwm.nz - 1] : -1;
}

int hit_test(int x, int y) {
    /* A window that is closing is drawn for its transition but must not accept input. */
    for (int j = g_dwm.nz - 1; j >= 0; j--) {
        DosGuiWindow *w = &g_dwm.windows[g_dwm.zorder[j]];
        if (w->alive && !w->close_t0 && w->desktop == g_dwm.current_desktop &&
            x >= w->x && x < w->x + w->w &&
            y >= w->y && y < w->y + w->h)
            return g_dwm.zorder[j];
    }
    return -1;
}

void wm_get_mouse(int *x, int *y) {
    if (x) *x = g_dwm.mouse_x;
    if (y) *y = g_dwm.mouse_y;
}

/* ONE clock for the whole WM. There were already three static wm_now_ms() copies
 * (wm_input.c, wm_taskbar.c, and this file would have been the fourth); animation timing that
 * disagrees between the module that starts it and the module that renders it is a bug waiting
 * to happen. */
/* The height a window is DRAWN at right now. Settled windows return w->h unchanged; a window
 * inside its open animation returns an interpolated height. The hit rect is never touched. */
int wm_window_render_h(const DosGuiWindow *w) {
    if (!w || w->h <= 0) return w ? w->h : 0;
    /* Closing: shrink from full height toward the same opening scale. Reuses the one clock and
     * the one duration, so open and close cannot drift apart. */
    if (w->close_t0) {
        uint32_t cel = wm_clock_ms() - w->close_t0;
        if (cel >= WUBU_ANIM_OPEN_MS) return w->h * WUBU_ANIM_OPEN_FROM_PCT / 100;
        int to = w->h * WUBU_ANIM_OPEN_FROM_PCT / 100;
        return w->h - (int)((long)(w->h - to) * (long)cel / (long)WUBU_ANIM_OPEN_MS);
    }
    if (!w->anim_t0) return w->h;
    uint32_t el = wm_clock_ms() - w->anim_t0;
    if (el >= WUBU_ANIM_OPEN_MS) return w->h;
    int from = w->h * WUBU_ANIM_OPEN_FROM_PCT / 100;
    if (from < WUBU_METRIC_CONTROL_H) from = w->h;      /* too small to animate meaningfully */
    /* ease-out: fast at the start, settling at the end */
    uint32_t t = WUBU_ANIM_OPEN_MS - el;
    uint32_t ease = WUBU_ANIM_OPEN_MS - (t * t) / WUBU_ANIM_OPEN_MS;
    return from + (int)((long)(w->h - from) * (long)ease / (long)WUBU_ANIM_OPEN_MS);
}

/* Live desktop-icon count: the boot path checks it after the greeter, because the greeter
 * resets the WM and the icons seeded before it are gone. */
int wm_icon_count(void) {
    if (getenv("WUBU_ICON_PROBE"))
        fprintf(stderr, "[probe] wm_icon_count: &g_dwm=%p off=%zu size=%zu count=%d\n",
                (void *)&g_dwm, offsetof(DosGuiWM, icon_count), sizeof(DosGuiWM),
                g_dwm.icon_count);
    return g_dwm.icon_count;
}

uint32_t wm_clock_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint32_t)((uint64_t)ts.tv_sec * 1000u + (uint64_t)ts.tv_nsec / 1000000u);
}

DosGuiWindow *wm_create(int x, int y, int w, int h,
                      const char *title) {
    if (getenv("WUBU_WIN_DEBUG"))
        fprintf(stderr, "[win] create '%s' at %d,%d %dx%d\n", title ? title : "(null)", x, y, w, h);
    /* A window may not be born larger than the screen, or positioned so it cannot be reached.
     *
     * Measured on a 900x380 session: the Control Panel created a larger window, believed it had room for every
     * row, painted them past the bottom edge and showed no scrollbar -- the tail of every list was unreachable
     * and the window looked clipped. Windows never opens a window bigger than the work area either. */
    /* SCALE TO THE MONITOR. Every app asks for a size designed against 1024x768; on a 1920x1080 display
     * those windows cover less than half the screen. Scaling HERE means one change covers every app,
     * instead of twenty apps each learning about the display. Percent is clamped so a huge monitor does
     * not blow a dialog past its content, and the screen clamp below still guarantees reachability. */
    if (g_dwm.screen_w > 0 && g_dwm.screen_h > 0) {
        int pw = g_dwm.screen_w * 100 / WUBU_METRIC_DESIGN_W;
        int ph = g_dwm.screen_h * 100 / WUBU_METRIC_DESIGN_H;
        int pct = pw < ph ? pw : ph;
        if (pct < WUBU_METRIC_UI_SCALE_MIN) pct = WUBU_METRIC_UI_SCALE_MIN;
        if (pct > WUBU_METRIC_UI_SCALE_MAX) pct = WUBU_METRIC_UI_SCALE_MAX;
        int nw = w * pct / 100, nh = h * pct / 100;
        /* keep the requested centre: a window that was centred stays centred when it grows */
        x -= (nw - w) / 2;
        y -= (nh - h) / 2;
        w = nw; h = nh;
        if (getenv("WUBU_WIN_DEBUG"))
            fprintf(stderr, "[win] ui scale %d%% -> %dx%d\n", pct, w, h);
    }
    {
        int maxw = g_dwm.screen_w > 0 ? g_dwm.screen_w : w;
        int maxh = g_dwm.screen_h > 0 ? g_dwm.screen_h : h;
        if (w > maxw) w = maxw;
        if (h > maxh) h = maxh;
        if (x + w > maxw) x = maxw - w;
        if (y + h > maxh) y = maxh - h;
        if (x < 0) x = 0;
        if (y < 0) y = 0;
        if (getenv("WUBU_WIN_DEBUG") && (w != maxw || h != maxh))
            fprintf(stderr, "[win] clamped to the screen (%dx%d)\n", w, h);
    }
    int i = spawn_window(x, y, w, h, title);
    if (i < 0) return NULL;
    /* Windows grow into place; they do not pop. The stamp is the animation clock -- the
     * renderer interpolates the FRAME from it, and hit-testing always uses the real rect, so
     * an animation can never make a click land somewhere the window is not. */
    g_dwm.windows[i].anim_t0 = wm_clock_ms();
    /* A window born from a pinned task links to that pin, so the bar shows ONE tile for the app instead of
     * the pin plus a new tile at the end of the row (the "taskbar shuffles" report). Weak: a test graph that
     * carries no taskbar module must still link. */
    {
        extern void taskbar_link_new_window(int win_id, const char *title) __attribute__((weak));
        if (taskbar_link_new_window) taskbar_link_new_window(g_dwm.windows[i].id, title);
    }
    return &g_dwm.windows[i];
}

/* The WM's Alt+F4 semantics as one call, for the HOST shell: close the focused window, or refuse.
 * Returns 1 when a window was told to close, 0 when nothing was focused. The hosted layer uses this to decide
 * what a WM_DELETE_WINDOW (Alt+F4 or the title-bar X on the HOST window) means: in Windows, Alt+F4 on an empty
 * desktop does nothing, and it must not end the session -- measured: it closed the hosted window and the OS
 * vanished. */
int wm_close_focused(void) {
    if (g_dwm.focused_id < 0) return 0;
    wm_request_close(g_dwm.focused_id);
    return 1;
}

/* Interactive close: start the shrink, do NOT destroy yet. wm_destroy stays immediate so
 * every existing caller keeps its semantics; only the X button / Alt+F4 animate. */
void wm_request_close(int idx) {
    if (idx < 0 || idx >= DOSGUI_MAX_WINDOWS) return;
    DosGuiWindow *w = &g_dwm.windows[idx];
    if (!w->alive || w->close_t0) return;
    w->close_t0 = wm_clock_ms() ? wm_clock_ms() : 1;
    /* A closing window must not keep focus: the next window gets it now, not after 140ms. */
    if (g_dwm.focused_id == idx) {
        for (int k = 0; k < g_dwm.nz; k++) {
            int cand = g_dwm.zorder[k];
            if (cand != idx && g_dwm.windows[cand].alive && !g_dwm.windows[cand].close_t0) {
                g_dwm.focused_id = cand;
                break;
            }
        }
    }
}

/* Finish any close animation whose time is up. Called once per frame from the renderer. */
void wm_close_tick(void) {
    uint32_t now = wm_clock_ms();
    for (int i = 0; i < DOSGUI_MAX_WINDOWS; i++) {
        DosGuiWindow *w = &g_dwm.windows[i];
        if (!w->alive || !w->close_t0) continue;
        if (now - w->close_t0 >= WUBU_ANIM_OPEN_MS) close_win(i);
    }
}

void wm_destroy(DosGuiWindow *win) {
    if (!win) return;
    for (int i = 0; i < DOSGUI_MAX_WINDOWS; i++) {
        if (&g_dwm.windows[i] == win) { close_win(i); return; }
    }
}

void wm_set_focus(DosGuiWindow *win) {
    if (!win) return;
    for (int i = 0; i < DOSGUI_MAX_WINDOWS; i++) {
        if (&g_dwm.windows[i] == win) {
            raise_win(i);
            g_dwm.focused_id = i;
            return;
        }
    }
}

DosGuiWindow *wm_get_focused(void) {
    if (g_dwm.focused_id < 0) return NULL;
    return &g_dwm.windows[g_dwm.focused_id];
}

DosGuiWindow *wm_find_by_id(int id) {
    for (int i = 0; i < DOSGUI_MAX_WINDOWS; i++)
        if (g_dwm.windows[i].alive && g_dwm.windows[i].id == id)
            return &g_dwm.windows[i];
    return NULL;
}

/* -- Live-window list -------------------------------------------------- */
/* Index over the ALIVE windows, in creation order. Task Manager enumerates
 * these: a single-process OS has no fabricated process table, so the window
 * set IS the process set. All return NULL/0/false for an out-of-range index. */
static int window_at(int i) {
    if (i < 0) return -1;
    int seen = 0;
    for (int k = 0; k < DOSGUI_MAX_WINDOWS; k++) {
        if (!g_dwm.windows[k].alive) continue;
        if (seen++ == i) return k;
    }
    return -1;
}

const char *wm_window_title_at(int i) {
    int k = window_at(i);
    return k < 0 ? NULL : g_dwm.windows[k].title;
}

int wm_window_id_at(int i) {
    int k = window_at(i);
    return k < 0 ? 0 : g_dwm.windows[k].id;
}

bool wm_window_minimized_at(int i) {
    int k = window_at(i);
    return k >= 0 && (g_dwm.windows[k].flags & DOSGUI_WIN_MINIMIZED) != 0;
}

int wm_window_count(void) {
    return g_dwm.nz;
}

/* -- Virtual Desktop Migration ------------------------------------- */

void wm_move_window_to_desktop(DosGuiWindow *win, int desktop) {
    if (!win) return;
    if (desktop < 0 || desktop >= g_dwm.desktop_count) return;
    win->desktop = desktop;
    /* If moved away from current desktop, unfocus it */
    if (win->desktop != g_dwm.current_desktop && g_dwm.focused_id >= 0) {
        DosGuiWindow *focused = &g_dwm.windows[g_dwm.focused_id];
        if (focused == win) {
            g_dwm.focused_id = -1;
        }
    }
}

int wm_get_current_desktop(void) {
    return g_dwm.current_desktop;
}

void wm_add_desktop(void) {
    if (g_dwm.desktop_count >= DOSGUI_MAX_DESKTOPS) return;
    g_dwm.desktop_count++;
}

void wm_set_current_desktop(int desktop) {
    if (desktop < 0 || desktop >= g_dwm.desktop_count) return;
    g_dwm.current_desktop = desktop;
    /* Unfocus window if it's not on the new desktop */
    if (g_dwm.focused_id >= 0) {
        DosGuiWindow *w = &g_dwm.windows[g_dwm.focused_id];
        if (w->alive && w->desktop != g_dwm.current_desktop) {
            g_dwm.focused_id = -1;
        }
    }
}

/* Move focused window to adjacent desktop (Win+Shift+Left/Right) */
/* Taskbar progress badge. Clamped here, once, so a caller that passes 150 cannot paint a
 * bar wider than its button and a caller that passes -5 cannot paint a negative one. */
void wm_set_taskbar_progress(DosGuiWindow *win, int pct) {
    if (!win || !win->alive) return;
    if (pct < 0)   pct = 0;
    if (pct > 100) pct = 100;
    win->task_progress = pct;
}

/* Cycle focus through live windows in z-order. Wheel over the taskbar in Windows walks
 * the window list; we had no way to move focus without the mouse at all. */
void wm_wheel_cycle(int delta) {
    if (g_dwm.nz <= 1) return;
    int cur = 0;
    for (int j = 0; j < g_dwm.nz; j++)
        if (g_dwm.zorder[j] == g_dwm.focused_id) { cur = j; break; }
    int next = (cur + (delta >= 0 ? 1 : -1) + g_dwm.nz) % g_dwm.nz;
    int id = g_dwm.zorder[next];
    if (id >= 0 && id < DOSGUI_MAX_WINDOWS && g_dwm.windows[id].alive)
        wm_set_focus(&g_dwm.windows[id]);
}

void wm_move_focused_window(int delta) {
    if (g_dwm.focused_id < 0) return;
    DosGuiWindow *w = &g_dwm.windows[g_dwm.focused_id];
    if (!w->alive) return;
    int new_desktop = w->desktop + delta;
    if (new_desktop < 0) new_desktop = 0;
    if (new_desktop >= g_dwm.desktop_count) new_desktop = g_dwm.desktop_count - 1;
    if (new_desktop != w->desktop) {
        wm_move_window_to_desktop(w, new_desktop);
    }
}

DosGuiWindow *wm_spawn(int x, int y, int w, int h,
                               const char *title,
                               void (*on_draw)(DosGuiWindow *, uint32_t *, int, int)) {
    int i = spawn_window(x, y, w, h, title);
    if (i < 0) return NULL;
    g_dwm.windows[i].on_draw = on_draw;
    return &g_dwm.windows[i];
}

/* -- Icon persistence (Stream 2) & wallpaper reload (Stream 4) ---- */

bool wm_is_initialized(void) { return g_dwm.screen_w > 0; }

int wm_wallpaper_mode(void) { return g_dwm.wallpaper_mode; }
int wm_wallpaper_w(void)    { return g_dwm.wallpaper_w; }
int wm_wallpaper_h(void)    { return g_dwm.wallpaper_h; }

/* Re-decode the configured wallpaper from settings (Control Panel apply). */
void wm_reload_wallpaper(void) {
    if (g_dwm.wallpaper) { free(g_dwm.wallpaper); g_dwm.wallpaper = NULL; }
    load_default_wallpaper();
}
