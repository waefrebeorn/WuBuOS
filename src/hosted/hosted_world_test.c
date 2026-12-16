/*
 * hosted_world_test.c -- the hosted world provider gate.
 *
 * Defect #1 (docs/compendium/04-roadmap/open-defects-display.md): a hosted
 * session populated no world snapshot, so the Control Panel's Display page
 * had nothing true to show -- and before the plausibility checks it printed
 * uninitialised memory as a display (51325x35144). The old gate injected a
 * FAKE snapshot, so it tested data a real session never produces.
 *
 * This gate drives the REAL path -- the provider the session installs at
 * startup (hosted_world_install), the world bridge (wubu_world.c), the VBE
 * surface (vbe.c), the hosted driver backend (wubu_hosted_hw.c) and the
 * Display page itself -- and asserts:
 *
 *   1. with no surface, the snapshot reports the X11/desktop size when the
 *      host exposes one, else 0x0 -- it never invents a mode;
 *   2. the snapshot reports the REAL draw surface (the stride + height from
 *      vbe_draw_surface), cross-checked against the surface, not a constant;
 *   3. the snapshot FOLLOWS the surface when it changes (resize/retarget);
 *   4. anything the host does not expose (connector, VRAM) is 0 = "not
 *      reported" -- never a junk number;
 *   5. the Display page DRAWS the real surface and says "not reported" for
 *      the unknown fields (no uninitialized values, no invented refresh).
 *
 * C11.
 */
#include "hosted_world.h"
#include "hosted_internal.h"   /* hosted_x11_screen_size: cross-check the X11 path */
#include "../kernel/wubu_world.h"
#include "../kernel/vbe.h"
#include "../gui/control_panel.h"
#include "../gui/wubu_theme.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

/* Test-graph stand-in: controlpanel_init() registers the Sound applet, which
 * references the audio sink -- a subsystem unrelated to the display path this
 * gate measures. test_cp_applets.c provides the identical no-op so the REAL
 * display code links without pulling the whole audio backend. */
void wubu_audio_sink_int16(const int16_t *pcm, int n) { (void)pcm; (void)n; }

static int failures, checks;
#define CHECK(c, m) do { \
    checks++; \
    printf("  %s %s\n", (c) ? "ok  " : "FAIL", (m)); \
    if (!(c)) failures++; \
} while (0)

/* The page render buffer (big enough for the sidebar + four body rows). */
#define PW 800
#define PH 600

int main(void)
{
    printf("\n=== hosted world provider ===\n");

    /* ---- 1. no surface yet: the X11/desktop size, else 0x0 ------------- */
    /* Before vbe_init there is no draw surface. The provider must fall back
     * to the X11/desktop size when the host exposes one, else report 0x0
     * ("not reported") -- never a fabricated mode. */
    hosted_world_install();
    const wubu_world_t *w = wubu_world_snapshot();
    CHECK(w != NULL, "the world snapshot is non-NULL after install");
    if (w) {
        int xw = 0, xh = 0;
        int have_x11 = (hosted_x11_screen_size(&xw, &xh) == 0 && xw > 0 && xh > 0);
        if (have_x11) {
            char m[128];
            snprintf(m, sizeof m, "no surface: the snapshot reports the X11/desktop size %dx%d", xw, xh);
            CHECK(w->screen_w == (uint16_t)xw && w->screen_h == (uint16_t)xh, m);
        } else {
            CHECK(w->screen_w == 0 && w->screen_h == 0,
                  "no surface, no X11: the snapshot reports 0x0 (not reported), not a fabricated mode");
        }
        CHECK(w->vram_mb == 0 && w->gpu_connector == 0,
              "the unknown fields are not reported (0) with no surface");
    }

    /* ---- 2. the provider reports the REAL surface ---------------------- */
    vbe_init(1280, 720);
    hosted_world_install();
    /* Cross-check against the surface itself: the snapshot must equal what
     * vbe_draw_surface reports, whatever that is on this machine. */
    int stride = 0, height = 0;
    uint32_t *surf = vbe_draw_surface(&stride, &height);
    CHECK(surf != NULL && stride > 0 && height > 0, "the VBE surface exists");
    if (w && surf) {
        char m[128];
        snprintf(m, sizeof m, "the snapshot reports the real surface %dx%d (stride %d)",
                 stride, height, stride);
        CHECK(w->screen_w == (uint16_t)stride && w->screen_h == (uint16_t)height, m);
        CHECK(w->vram_mb == 0, "VRAM is not reported (0), not a junk number");
        CHECK(w->gpu_connector == 0, "the connector is not reported (0)");
    }

    /* The AGI loop re-samples the world periodically (wubu_agi_play_tick). The
     * published surface must SURVIVE re-sampling: a hardware probe that reports
     * the PANEL's mode (here /sys/class/drm says 1920x1080) must not clobber
     * what the session actually presents (the 1280x720 surface above). */
    wubu_world_sample();
    if (w) {
        int s3 = 0, h3 = 0;
        vbe_draw_surface(&s3, &h3);
        char m[140];
        snprintf(m, sizeof m,
                 "the snapshot survives a re-sample (still the surface %dx%d, not the panel mode)",
                 s3, h3);
        CHECK(w->screen_w == (uint16_t)s3 && w->screen_h == (uint16_t)h3, m);
    }

    /* ---- 3. the snapshot FOLLOWS the surface when it changes ----------- */
    /* The run loop retargets the render surface every frame (the SHM buffer);
     * a resize re-inits VBE. Either way the snapshot must track the surface.
     * The retargeted buffer is borrowed (vbe_set_render_target does not own
     * it), so it is never handed to vbe_shutdown -- only freed once VBE has
     * moved on to a surface it allocated itself. */
    uint32_t *rt = malloc(sizeof(uint32_t) * (size_t)1024 * 600);
    CHECK(rt != NULL, "the retarget buffer allocates");
    if (rt) {
        vbe_set_render_target(rt, 1024, 600);
        hosted_world_refresh();
        int s2 = 0, h2 = 0;
        vbe_draw_surface(&s2, &h2);
        char m[128];
        snprintf(m, sizeof m, "the snapshot follows the retargeted surface %dx%d", s2, h2);
        CHECK(w->screen_w == (uint16_t)s2 && w->screen_h == (uint16_t)h2, m);
    }

    /* ---- 4. the Display page draws the real surface + "not reported" --- */
    /* Re-init VBE at a known size (VBE now owns these buffers; the borrowed
     * retarget buffer is no longer referenced and is freed here), then render
     * the page with NO injected provider: it must resolve the LIVE world
     * (the weak wubu_world_snapshot) exactly as a product session does. */
    vbe_init(1280, 720);
    free(rt);
    hosted_world_install();
    wubu_theme_init();
    controlpanel_init();   /* registers the applets; Display is page 0 (active) */
    CpApplet *a = controlpanel_get_applet(CP_APPLET_DISPLAY);
    CHECK(a != NULL, "the Display applet is registered");

    uint32_t *fb = calloc((size_t)PW * PH, sizeof(uint32_t));
    CHECK(fb != NULL, "the page render buffer allocates");
    if (fb && a) {
        controlpanel_render(fb, PW, PH);
        const char *drawn = cp_display_last_drawn();
        CHECK(drawn && drawn[0] != '\0', "the Display page draws a body line");
        if (drawn && drawn[0]) {
            char m[160];
            snprintf(m, sizeof m, "the page shows the real surface 1280x720 (drew: '%s')", drawn);
            CHECK(strstr(drawn, "1280x720") != NULL, m);
            CHECK(strstr(drawn, "not reported") != NULL,
                  "the page says 'not reported' for the fields the host does not expose");
            /* The defect's garbage, and an invented refresh, must never appear. */
            CHECK(strstr(drawn, "51325") == NULL && strstr(drawn, "35144") == NULL,
                  "no uninitialized values on the page");
            CHECK(strstr(drawn, "Hz") == NULL && strstr(drawn, "@60") == NULL,
                  "no invented refresh rate on the page");
        }
        free(fb);
    }

    printf("%s: %d checks, %d failures\n", failures ? "FAIL" : "PASS", checks, failures);
    return failures ? 1 : 0;
}