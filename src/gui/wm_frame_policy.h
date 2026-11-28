/* wm_frame_policy.h -- "does this frame need drawing?" as one pure decision.
 *
 * Measured on the shipped desktop: an idle 1920x1080 session redrew every window every frame and
 * cost 28.8% of a core (15 fps: 12.9%; the stage probe put 5.34 ms of a 9 ms frame in window
 * content alone). Nothing on screen had changed -- the compositor simply had no way to say so.
 *
 * The decision lives here, without a framebuffer or a clock, so a test can walk the whole truth
 * table. Everything that animates or could animate must veto the cache: the desktop companion, an
 * open menu, the OSD fade, the screensaver, a cursor still easing toward the pointer, and any input
 * in the settle window. When in doubt the answer is REDRAW -- a frozen desktop is worse than a
 * warm CPU.
 */
#ifndef WUBU_WM_FRAME_POLICY_H
#define WUBU_WM_FRAME_POLICY_H

#include <stdbool.h>

typedef struct {
    bool input_recent;       /* a key or pointer event inside the settle window */
    bool cursor_moving;      /* the drawn cursor has not reached the pointer target */
    bool buddy_animating;    /* the desktop companion is bobbing, blinking or talking */
    bool overlay_open;       /* a menu, dialog, snap layout, alt-tab or widget panel */
    bool osd_active;         /* volume/brightness OSD, including its fade */
    bool screensaver_active; /* screensaver or lock screen */
    bool window_animating;   /* a window move/resize/minimise/restore in flight */
} WmFrameNeed;

/* True when the frame must be composed. False means the previous frame is still exactly what the
 * screen should show, so it can be re-presented instead of redrawn. */
bool wm_frame_needs_redraw(const WmFrameNeed *need);

/* The same question for the SCENE only: the pointer and the desktop companion are composed on top
 * of a cached scene with save-under (wm_cursor.h, wubu_bonzi_orb_rect), so their movement does not
 * require repainting the desktop. Every other reason still forces a full scene redraw. */
bool wm_frame_scene_needs_redraw(const WmFrameNeed *n);

/* Fills a WmFrameNeed from live shell state. Implemented in wm_render.c, where the state lives. */
void wm_frame_need(WmFrameNeed *out);

#endif /* WUBU_WM_FRAME_POLICY_H */
