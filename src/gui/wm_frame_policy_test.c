/* wm_frame_policy_test.c -- the truth table of "may the composed frame be reused".
 *
 * Each field is a promise: while it is true, the pixels on screen can still change, so presenting
 * the previous frame would show a lie. A policy that is too eager is a frozen desktop; one that is
 * too timid is the 28.8%-idle-CPU bug this replaces. Both directions are checked here, and the
 * measurement on the real desktop (drawn=63 reused=237, 2.9% idle) is what says the timid side of
 * the truth table is actually reachable.
 */
#include <stddef.h>
#include <stdio.h>
#include <string.h>

#include "wm_frame_policy.h"

static int g_pass, g_fail;
#define OK(cond, msg) do { \
    if (cond) { g_pass++; printf("  PASS  %s\n", msg); } \
    else { g_fail++; printf("  FAIL  %s\n", msg); } \
} while (0)

int main(void) {
    printf("=== wm_frame_policy: when may a frame be reused ===\n");

    WmFrameNeed n;
    memset(&n, 0, sizeof n);
    OK(!wm_frame_needs_redraw(&n), "a still desktop with nothing open may reuse its frame");

    struct { const char *name; size_t off; } fields[] = {
        { "input in the settle window", offsetof(WmFrameNeed, input_recent) },
        { "cursor still easing",        offsetof(WmFrameNeed, cursor_moving) },
        { "companion animating",        offsetof(WmFrameNeed, buddy_animating) },
        { "a menu or dialog open",      offsetof(WmFrameNeed, overlay_open) },
        { "the OSD fading",             offsetof(WmFrameNeed, osd_active) },
        { "screensaver or lock",        offsetof(WmFrameNeed, screensaver_active) },
        { "a window mid-animation",     offsetof(WmFrameNeed, window_animating) },
    };
    for (size_t i = 0; i < sizeof fields / sizeof fields[0]; i++) {
        memset(&n, 0, sizeof n);
        *(bool *)((char *)&n + fields[i].off) = true;
        char msg[128];
        snprintf(msg, sizeof msg, "%s alone forces a redraw", fields[i].name);
        OK(wm_frame_needs_redraw(&n), msg);
    }

    memset(&n, 0, sizeof n);
    n.overlay_open = true; n.osd_active = true; n.buddy_animating = true;
    OK(wm_frame_needs_redraw(&n), "several true at once still forces a redraw");

    n.overlay_open = n.osd_active = n.buddy_animating = false;
    n.input_recent = true;
    OK(wm_frame_needs_redraw(&n), "and one true among false ones is enough");

    OK(wm_frame_needs_redraw(NULL), "no information means draw, never reuse");

    /* The scene may be reused while only the cursor moves -- that is what save-under buys. */
    memset(&n, 0, sizeof n);
    n.cursor_moving = true;
    OK(!wm_frame_scene_needs_redraw(&n), "a moving cursor alone does NOT require a scene redraw");
    OK(wm_frame_needs_redraw(&n), "but it does require the cursor to be recomposed");
    n.overlay_open = true;
    OK(wm_frame_scene_needs_redraw(&n), "an open menu still requires a scene redraw with the cursor moving");
    n.overlay_open = false; n.buddy_animating = true;
    OK(!wm_frame_scene_needs_redraw(&n),
       "an animating companion does NOT force a scene redraw (it is its own save-under layer)");
    OK(wm_frame_needs_redraw(&n), "but the frame is still composed, so the companion keeps moving");
    OK(wm_frame_scene_needs_redraw(NULL), "no information still means draw the scene");

    printf("=== wm_frame_policy: %d passed, %d failed ===\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
