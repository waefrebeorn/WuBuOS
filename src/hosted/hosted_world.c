/*
 * hosted_world.c -- the HOSTED world provider (defect #1 in
 * docs/compendium/04-roadmap/open-defects-display.md).
 *
 * A hosted session populated no world snapshot the Control Panel could read:
 * the Display page printed "not reported" on a machine whose compositor was
 * presenting a real surface -- and before the plausibility checks it printed
 * uninitialised memory formatted as a display (51325x35144). The page was
 * already able to show the truth; there was simply no provider.
 *
 * This module IS that provider. It answers with what the hosted session
 * ACTUALLY knows, and nothing more:
 *
 *   - the draw surface: vbe_draw_surface() returns the buffer the vbe_*
 *     primitives write, with its row stride in pixels (pitch/4 -- which is
 *     NOT always the width: a padded surface reports its real stride) and
 *     the surface height. That is the geometry the compositor sees.
 *   - the X11/desktop size: the host screen's geometry, when the host says
 *     so. It fills the gap only when there is no surface yet.
 *   - everything else -- connector, VRAM, refresh rate -- is NOT exposed by
 *     a hosted session and stays 0, which the Display page renders as
 *     "not reported". The provider never fabricates a value to make the
 *     page look full.
 *
 * C11.
 */
#include "hosted_world.h"
#include "hosted_internal.h"   /* hosted_x11_screen_size: the real X11 presenter */
#include "../kernel/wubu_world.h"
#include "../kernel/vbe.h"

void hosted_world_refresh(void)
{
    /* 1. The surface the session actually draws into. stride_px is pitch/4
     *    and is NOT always the width, so this is the real geometry, not an
     *    assumption about it. NULL/zero = no surface yet. */
    int stride = 0, height = 0;
    uint32_t *surf = vbe_draw_surface(&stride, &height);
    int w = 0, h = 0;
    if (surf && stride > 0 && height > 0) { w = stride; h = height; }

    /* 2. The X11/desktop size: what the host screen is, when the host says
     *    so. Only fills a gap the surface cannot answer (before vbe_init, or
     *    a session that has no surface). No X display = no answer = 0. */
    if (w <= 0 || h <= 0) {
        int xw = 0, xh = 0;
        if (hosted_x11_screen_size(&xw, &xh) == 0 && xw > 0 && xh > 0) {
            w = xw; h = xh;
        }
    }

    /* 3. Publish. A hosted session exposes no connector, no VRAM budget and
     *    no refresh rate: those stay 0 and the page says "not reported".
     *    wubu_world_set_display keeps the published size across re-samples,
     *    so a GPU probe with no answer cannot zero it back out. */
    wubu_world_set_display((uint16_t)w, (uint16_t)h, 0, 0);
}

void hosted_world_install(void)
{
    wubu_world_init();
    /* Publish the display BEFORE sampling. The provider's publication is the
     * truth for what the session presents; wubu_world_sample() must not clobber
     * it with a hardware probe. Publishing first marks the display published, so
     * sample() assembles the rest of the snapshot (storage/net/power/thermal)
     * and keeps this publication. It also makes the "no surface yet" case honest:
     * a publish of 0x0 stays 0x0 ("not reported") instead of being backfilled
     * with the panel's mode. */
    hosted_world_refresh();
    wubu_world_sample();
}