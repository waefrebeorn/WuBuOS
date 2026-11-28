/* hosted_probe.c -- the env-gated debug probes: a scripted window move and a one-shot rect dump.
 *
 * Neither runs unless asked for by name (WUBU_MOVE_PROBE / WUBU_DUMP_RECTS), and both drive the
 * window manager through its public API, so what they measure is the same path a user gets.
 */
#include "hosted_probe.h"

#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>

#include "../gui/wm.h"   /* wm_window_rect / wm_move_window_to: the geometry, not a guess */

/* Declared for the run loop in hosted_internal.h; the probe needs only this one. */
void hosted_mark_scene_input(void);

/* WUBU_MOVE_PROBE=1 nudges a window every 100 frames, so the move path can be measured and
 * verified without a synthetic title-bar drag (which depends on chrome hit zones). */
void hosted_move_probe(void) {
    static long frame_no;
    static int dx = 40, dy = 25;
    const char *mp = getenv("WUBU_MOVE_PROBE");
    if (!mp || !*mp || mp[0] == '0') return;
    /* The value is the cadence in frames: 100 (the default) nudges once every 100 frames, which
     * exercises the move path; 1 moves on every frame, i.e. a drag. Without a knob a 50-move gate
     * takes eleven minutes at desktop frame rates, so nobody runs it. */
    /* WUBU_WINDOW_AT=x,y pins a window at an exact position, once. A defect that shows up in one
     * frame of fifteen hundred is not debuggable by waiting for it; it is debuggable when the state
     * that produces it can be asked for by name. */
    {
        static bool placed;
        const char *at = getenv("WUBU_WINDOW_AT");
        if (at && *at && !placed) {
            placed = true;
            int wx = 0, wy = 0;
            if (sscanf(at, "%d,%d", &wx, &wy) == 2) {
                wm_move_window_to(1, wx, wy);
                hosted_mark_scene_input();
            }
            return;
        }
    }
    long every = strtol(mp, NULL, 10);
    if (every < 1) every = 100;
    if (++frame_no % every) return;
    int x, y, w, h;
    if (!wm_window_rect(1, &x, &y, &w, &h)) return;
    int nx = x + dx, ny = y + dy;
    if (nx + w > 1900 || nx < 0) { dx = -dx; nx = x + dx; }
    if (ny + h > 1000 || ny < 0) { dy = -dy; ny = y + dy; }
    wm_move_window_to(1, nx, ny);
    hosted_mark_scene_input();   /* a move IS a scene change; the frame must not be reused */
}

/* WUBU_DUMP_RECTS=1 prints every window rect once: the geometry comes from the window manager, so a
 * test script never has to guess a crop rectangle from a screenshot. */
void hosted_dump_rects_once(void) {
    static bool done;
    if (done || !getenv("WUBU_DUMP_RECTS")) return;
    done = true;
    for (int id = 1; id <= 32; id++) {
        int x, y, w, h;
        if (wm_window_rect(id, &x, &y, &w, &h))
            fprintf(stderr, "[rects] window %d at %d,%d %dx%d\n", id, x, y, w, h);
    }
}
