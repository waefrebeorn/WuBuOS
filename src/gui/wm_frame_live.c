/* wm_frame_live.c -- binds the pure frame decision to the LIVE shell.
 *
 * Kept out of wm_render.c on purpose: rendering a frame does not imply linking every panel, dialog
 * and overlay the shell owns. When this binding lived in the renderer, 15 test targets that draw a
 * frame without the whole shell failed to link (add_to_library_is_open, open_with_is_open, ...).
 */
#include <string.h>

#include "wm.h"
#include "wm_internal.h"
#include "wm_frame_policy.h"
#include "buddy_sprite.h"
#include "shell/startmenu.h"
#include "shell/alt_tab_switcher.h"
#include "shell/win11_snap.h"
#include "shell/win11_widgets.h"
#include "shell/taskbar_overflow_menu.h"
#include "shell/projection_flyout.h"
#include "shell/open_with_dialog.h"
#include "shell/pin_confirm.h"
#include "shell/add_to_library_dialog.h"
#include "shell/wubu_notify.h"
#include "shell/wubu_osd.h"
#include "shell/wubu_screensaver.h"
#include "shell/wubu_lock_screen.h"

/* -- Frame policy: what the shell looks like RIGHT NOW --------------------------
 * Fills the pure decision in wm_frame_policy.h from live state. Everything here is a predicate the
 * shell already exposes, so there is no second copy of "is a menu open" to drift. */
static bool wm_any_overlay_open(void) {
    return startmenu_is_open() || quick_settings_is_open() || power_menu_is_open() ||
           run_dialog_is_open() || alt_tab_is_open() || win11_snap_is_open() ||
           win11_widgets_is_open() || taskbar_overflow_is_open() || projection_flyout_is_open() ||
           open_with_is_open() || pin_confirm_is_open() || add_to_library_is_open() ||
           wubu_notify_active_count() > 0;
}

void wm_frame_need(WmFrameNeed *out) {
    if (!out) return;
    memset(out, 0, sizeof *out);
    out->cursor_moving     = (g_dwm.cursor_x != g_dwm.mouse_x || g_dwm.cursor_y != g_dwm.mouse_y);
    out->buddy_animating   = wubu_bonzi_is_animating();
    out->overlay_open      = wm_any_overlay_open();
    out->osd_active        = wubu_osd_is_visible();
    out->screensaver_active = wubu_screensaver_active() || wubu_lock_screen_is_locked();
    /* A window is animating only while the animation is RUNNING: anim_t0 and close_t0 are start
     * stamps that are never cleared, so testing them for non-zero says "animating" forever and the
     * frame cache never engages (measured: reused=0 for 18 s with wanim=1). */
    out->window_animating = false;
    long long now = wm_clock_ms();
    for (int j = 0; j < g_dwm.nz; j++) {
        DosGuiWindow *w = &g_dwm.windows[g_dwm.zorder[j]];
        if (!w->alive) continue;
        if (w->anim_t0  && now - (long long)w->anim_t0  < WUBU_ANIM_OPEN_MS) { out->window_animating = true; break; }
        if (w->close_t0 && now - (long long)w->close_t0 < WUBU_ANIM_OPEN_MS) { out->window_animating = true; break; }
    }
}

