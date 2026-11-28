/* wm_frame_policy.c -- the decision, with no clock and no framebuffer.
 *
 * Kept apart from the compositor on purpose: the rule "when may the frame be reused" is the part
 * that can be wrong in a way nobody sees (a stale frame) or in a way everybody sees (a frozen
 * desktop), so it has to be testable without booting a desktop.
 */
#include "wm_frame_policy.h"

bool wm_frame_needs_redraw(const WmFrameNeed *n) {
    if (!n) return true;                       /* no information: draw */
    if (n->input_recent) return true;          /* the user is here: never show a stale frame */
    if (n->cursor_moving) return true;         /* the cursor eases; its old position must be erased */
    if (n->buddy_animating) return true;       /* the companion bobs continuously when awake */
    if (n->overlay_open) return true;          /* menus and dialogs animate their own opening */
    if (n->osd_active) return true;            /* the OSD fades */
    if (n->screensaver_active) return true;    /* the screensaver IS an animation */
    if (n->window_animating) return true;      /* a moving window leaves a trail otherwise */
    return false;
}

bool wm_frame_scene_needs_redraw(const WmFrameNeed *n) {
    if (!n) return true;
    WmFrameNeed scene = *n;
    scene.cursor_moving = false;    /* composed on top of the scene, not part of it */
    scene.buddy_animating = false;  /* likewise: the companion is a save-under layer */
    return wm_frame_needs_redraw(&scene);
}
