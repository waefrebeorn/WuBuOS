/* wm_damage.c -- what the scene changed since the last frame, and window geometry as a thing the
 * shell can drive directly.
 *
 * A window move or resize is expressible as ONE rectangle: the union of its old and new rect, padded
 * by the shadow's footprint (the rim and rounded corners are drawn outside the window box). Anything
 * else -- a window appearing, closing, or a change of stack order -- needs a full scene redraw, and
 * this unit says so instead of guessing. Split out of wm_render.c to keep both inside the budget and
 * because "which pixels changed" is not "how to draw them".
 */
#include <string.h>

#include "wm.h"
#include "wm_internal.h"
#include "vbe.h"

/* Move a window to an absolute position. The shell owns window geometry, so this lives here rather
 * than in a caller walking g_dwm; a test or a probe can drive a move without faking input. */
bool wm_move_window_to(int window_id, int x, int y) {
    for (int i = 0; i < DOSGUI_MAX_WINDOWS; i++) {
        DosGuiWindow *w = &g_dwm.windows[i];
        if (w->alive && w->id == window_id) {
            wm_move(w, x, y);
            return true;
        }
    }
    return false;
}

/* What changed in the scene since the last frame, as ONE rectangle? The shell knows the window
 * rects and the z-order, so it is the only place that can answer. Returns false when the change is
 * not expressible as a single rect (a window appeared, closed, or moved in the stack): the caller
 * must then redraw the whole scene. A move or resize of one window yields old-rect UNION new-rect,
 * which is exactly the damage a compositor reports for it -- the vacated part must be repainted
 * from what is underneath, the new part from the window. */
bool wm_scene_damage_rect(int rect[4]) {
    static int prev[DOSGUI_MAX_WINDOWS][5];   /* id, x, y, w, h; id 0 = empty slot */
    static int prev_z[DOSGUI_MAX_WINDOWS];
    static int prev_nz = -1;
    static bool primed;

    int cur[DOSGUI_MAX_WINDOWS][5];
    int n = 0;
    for (int i = 0; i < DOSGUI_MAX_WINDOWS; i++) {
        const DosGuiWindow *w = &g_dwm.windows[i];
        if (!w->alive || w->id <= 0) continue;
        cur[n][0] = w->id; cur[n][1] = w->x; cur[n][2] = w->y; cur[n][3] = w->w; cur[n][4] = w->h;
        n++;
    }
    bool z_same = (prev_nz == g_dwm.nz);
    for (int j = 0; z_same && j < g_dwm.nz; j++) if (prev_z[j] != g_dwm.zorder[j]) z_same = false;

    /* membership must be identical, and the stack must not have changed */
    int prev_n = 0;
    for (int i = 0; i < DOSGUI_MAX_WINDOWS; i++) if (prev[i][0] > 0) prev_n++;
    bool same_set = (prev_n == n);
    for (int i = 0; same_set && i < n; i++) {
        bool found = false;
        for (int k = 0; k < prev_n; k++) if (prev[k][0] == cur[i][0]) found = true;
        if (!found) same_set = false;
    }

    int x0 = 0, y0 = 0, x1 = 0, y1 = 0, moved = 0;
    if (primed && same_set && z_same) {
        for (int i = 0; i < n; i++) {
            for (int k = 0; k < prev_n; k++) {
                if (prev[k][0] != cur[i][0]) continue;
                if (prev[k][1] == cur[i][1] && prev[k][2] == cur[i][2] &&
                    prev[k][3] == cur[i][3] && prev[k][4] == cur[i][4]) break;
                int ax0 = prev[k][1] < cur[i][1] ? prev[k][1] : cur[i][1];
                int ay0 = prev[k][2] < cur[i][2] ? prev[k][2] : cur[i][2];
                int ax1 = (prev[k][1] + prev[k][3]) > (cur[i][1] + cur[i][3])
                              ? prev[k][1] + prev[k][3] : cur[i][1] + cur[i][3];
                int ay1 = (prev[k][2] + prev[k][4]) > (cur[i][2] + cur[i][4])
                              ? prev[k][2] + prev[k][4] : cur[i][2] + cur[i][4];
                if (!moved) { x0 = ax0; y0 = ay0; x1 = ax1; y1 = ay1; }
                else {
                    if (ax0 < x0) x0 = ax0;  if (ay0 < y0) y0 = ay0;
                    if (ax1 > x1) x1 = ax1;  if (ay1 > y1) y1 = ay1;
                }
                moved++;
                break;
            }
        }
    }

    /* remember this frame */
    for (int i = 0; i < DOSGUI_MAX_WINDOWS; i++) {
        prev[i][0] = 0;
        if (i < n) for (int k = 0; k < 5; k++) prev[i][k] = cur[i][k];
    }
    for (int j = 0; j < DOSGUI_MAX_WINDOWS; j++)
        prev_z[j] = (j < g_dwm.nz) ? g_dwm.zorder[j] : -1;
    prev_nz = g_dwm.nz;
    bool was_primed = primed;
    primed = true;

    if (!was_primed || !same_set || !z_same || moved == 0) return false;

    /* A window's damage extends beyond its rect by the elevation shadow: the rim and rounded
     * corners are drawn OUTSIDE the window box, so a move that damages only the box leaves the
     * old shadow's outline behind. */
    extern int wm_shadow_margin(void) __attribute__((weak));
    int pad = wm_shadow_margin ? wm_shadow_margin() : 0;
    x0 -= pad; y0 -= pad; x1 += pad; y1 += pad;

    /* A window dragged past the screen edge produces a damage rect with NEGATIVE origin. Passing
     * that straight to vbe_set_clip() made the clipped compose disagree with a full one in a band
     * inside the rect (measured: 2 of 899 drag frames, 1800 and 1899 px, only when the window was
     * partly off the top). Damage is a promise about the SCREEN, so clamp it to the screen here,
     * once, instead of leaving every consumer to re-derive the same intersection. */
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > vbe_width())  x1 = vbe_width();
    if (y1 > vbe_height()) y1 = vbe_height();
    rect[0] = x0; rect[1] = y0; rect[2] = x1 - x0; rect[3] = y1 - y0;
    return rect[2] > 0 && rect[3] > 0;
}


