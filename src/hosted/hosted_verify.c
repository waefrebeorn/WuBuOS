/* hosted_verify.c -- the optional differential oracle for the incremental repaint path.
 *
 * Two questions, both answered by comparison against a real frame rather than against a cache:
 *   (a) did a scissored scene repaint paint anything outside its damage rect? (hosted_verify_region)
 *   (b) does a window-scoped repaint agree with a full compose inside the window? (hosted_verify_scoped)
 * Everything is gated on WUBU_INCREMENTAL_VERIFY; nothing here runs in a normal session.
 */
#include "hosted_verify.h"

#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../gui/wm.h"
#include "../gui/wm_frame_policy.h"           /* wm_render_set_cursor_draw / wm_render_set_buddy_draw */
#include "../gui/wm_cursor.h"    /* WMB_CURSOR_W / WMB_CURSOR_H: the pointer's composed rect */
#include "../kernel/vbe.h"       /* vbe_set_render_target: where the full compose is pointed */

static long g_region_escaped;
static long g_scoped_mismatches;
static bool g_verify_dumped;
static uint32_t *g_region_before;
   /* pre-repaint snapshot, verify mode only */

static bool verify_on(void) { return getenv("WUBU_INCREMENTAL_VERIFY") != NULL; }

void hosted_verify_snapshot(const uint32_t *target, int tw, int th) {
    if (!verify_on()) return;
    size_t bytes = (size_t)tw * (size_t)th * 4u;
    if (!g_region_before) g_region_before = malloc(bytes);
    if (g_region_before) memcpy(g_region_before, target, bytes);
}

void hosted_verify_region(uint32_t *after, int tw, int th, const int rect[4],
                          int cursor_x, int cursor_y) {
    if (!verify_on() || !g_region_before) return;

    /* (a) nothing outside the damaged rect may have changed: the scissor is only honest if every
     *     primitive honours it. */
    long escaped = 0;
    int ex0 = tw, ey0 = th, ex1 = -1, ey1 = -1;
    for (int row = 0; row < th; row++)
        for (int col = 0; col < tw; col++) {
            int inside = (col >= rect[0] && col < rect[0] + rect[2] &&
                          row >= rect[1] && row < rect[1] + rect[3]);
            /* the pointer and the companion are composed AFTER the scene,
             * so their rects legitimately differ from the scene cache */
            int layer = (col >= cursor_x - WMB_CURSOR_W &&
                         col < cursor_x + 2 * WMB_CURSOR_W &&
                         row >= cursor_y - WMB_CURSOR_H &&
                         row < cursor_y + 2 * WMB_CURSOR_H) ||
                        (col >= tw - 200 && row >= th - 200);
            if (!inside && !layer &&
                after[(size_t)row * (size_t)tw + (size_t)col] !=
                g_region_before[(size_t)row * (size_t)tw + (size_t)col]) {
                escaped++;
                if (col < ex0) ex0 = col;
                if (row < ey0) ey0 = row;
                if (col > ex1) ex1 = col;
                if (row > ey1) ey1 = row;
            }
        }
    g_region_escaped += escaped;
    if (escaped && getenv("WUBU_VERIFY_DUMP") && !g_verify_dumped) {
        /* One mask image: the escaped pixels in white. Naming the element
         * from a screenshot crop is guessing; this is the measurement. */
        g_verify_dumped = true;
        FILE *f = fopen(getenv("WUBU_VERIFY_DUMP"), "wb");
        if (f) {
            fprintf(f, "P5\n%d %d\n255\n", tw, th);
            for (int row = 0; row < th; row++)
                for (int col = 0; col < tw; col++) {
                    int inside = (col >= rect[0] && col < rect[0] + rect[2] &&
                                  row >= rect[1] && row < rect[1] + rect[3]);
                    int layer = (col >= tw - 200 && row >= th - 200);
                    unsigned char v = (!inside && !layer &&
                        after[(size_t)row * (size_t)tw + (size_t)col] !=
                        g_region_before[(size_t)row * (size_t)tw + (size_t)col]) ? 255 : 0;
                    fwrite(&v, 1, 1, f);
                }
            fclose(f);
        }
    }
    if (escaped)
        fprintf(stderr, "[verify] %ld px painted outside damage %d,%d %dx%d "
                "-> escaped bbox %d,%d..%d,%d\n", escaped, rect[0], rect[1],
                rect[2], rect[3], ex0, ey0, ex1, ey1);
}

void hosted_verify_scoped(uint32_t *target, int tw, int th, const int rect[4], int window_id,
                          void (*render_scene)(void *ctx), void *ctx) {
    if (!verify_on()) return;
    static uint32_t *scratch;
    if (!scratch) scratch = malloc((size_t)tw * (size_t)th * 4u);
    if (!scratch) return;
    int wx = rect[0], wy = rect[1], ww = rect[2], wh = rect[3];
    memcpy(scratch, target, (size_t)tw * (size_t)th * 4u);
    wm_render_set_cursor_draw(false);
    wm_render_set_buddy_draw(false);
    vbe_set_render_target(scratch, tw, th);
    render_scene(ctx);
    vbe_set_render_target(target, tw, th);
    long bad = 0;
    for (int row = 0; row < wh; row++)
        for (int col = 0; col < ww; col++) {
            size_t o = (size_t)(wy + row) * (size_t)tw + (size_t)(wx + col);
            if (scratch[o] != target[o]) bad++;
        }
    if (bad) {
        g_scoped_mismatches++;
        fprintf(stderr, "[verify] window %d rect differs from a full compose: "
                "%ld px\n", window_id, bad);
    }
}

void hosted_verify_region_inside(uint32_t *target, int tw, int th, const int rect[4],
                                 void (*render_scene)(void *ctx), void *ctx) {
    if (!verify_on() || !render_scene) return;
    static uint32_t *inside_scratch;
    if (!inside_scratch) inside_scratch = malloc((size_t)tw * (size_t)th * 4u);
    if (!inside_scratch) return;
    /* The reference must start from the SAME base the repaint started from, not from the repainted
     * result: translucent paint (the elevation shadow) composites differently over a frame that
     * already contains it, so a full compose on top of the finished repaint double-blends and the
     * oracle reports the shadow as a defect (measured: greys differing by 0x10 -- 0x191919 vs
     * 0x292929 -- over a band below the window, 1 frame in 1499). */
    if (!g_region_before) return;   /* no pre-repaint base means no honest reference; do not guess */
    /* A window in its open/close animation is DRAWN at an interpolated height that is recomputed from
     * the wall clock on every compose (wm_window_render_h, called from draw_window), so the two
     * composes cannot agree and the disagreement is not a rendering defect. No snapshot, no verdict --
     * same rule, different moving part. $WUBU_VERIFY_ANIM_NOTE=1 says when this fires. */
    {
        WmFrameNeed na;
        wm_frame_need(&na);
        if (na.window_animating) {
            static long skipped;
            skipped++;
            /* Rate-limited, but repeated: a guard that prints once could be hiding that it refuses every
             * frame, which would make "0 mismatches" vacuous. */
            if (getenv("WUBU_VERIFY_ANIM_NOTE") && (skipped % 100) == 1)
                fprintf(stderr, "[verify] no verdict (window animating): skipped %ld frames so far\n", skipped);
            return;
        }
    }
    const uint32_t *base = g_region_before;
    memcpy(inside_scratch, base, (size_t)tw * (size_t)th * 4u);
    wm_render_set_cursor_draw(false);
    wm_render_set_buddy_draw(false);
    /* No freeze: the clocks are out of the painter now (wm_tick), and gating them made no measurable
     * difference to this oracle (1-2 disagreements either way), so a switch that switches nothing was
     * removed rather than carried. */
    /* Compose TWICE: the first compose warms lazily-built state (measured: two composes of the same
     * state disagree over a thin rounded outline at the window perimeter, 2472-4282 px), so the first
     * one is not a reproducible reference and must not be treated as one. Only the settle compose is
     * compared. */
    for (int pass = 0; pass < 2; pass++) {
        memcpy(inside_scratch, base, (size_t)tw * (size_t)th * 4u);
        vbe_set_render_target(inside_scratch, tw, th);
        render_scene(ctx);
    }
    /* DIAGNOSTIC (WUBU_VERIFY_DRIFT=1): compose the SAME state a second time and diff the two
     * references. Compose-vs-compose drift cannot be blamed on the repaint, so a non-zero drift proves
     * that "the repaint disagrees with a full compose" is partly the oracle measuring its own moving
     * state. */
    long drift = -1, dbx0 = 0, dby0 = 0, dbx1 = 0, dby1 = 0;
    static uint32_t *ref2;
    if (getenv("WUBU_VERIFY_DRIFT")) {
        if (!ref2) ref2 = malloc((size_t)tw * (size_t)th * 4u);
        if (ref2) {
            memcpy(ref2, base, (size_t)tw * (size_t)th * 4u);
            vbe_set_render_target(ref2, tw, th);
            render_scene(ctx);
            drift = 0;
            dbx0 = tw; dby0 = th; dbx1 = -1; dby1 = -1;
            for (int y = 0; y < th; y++)
                for (int x = 0; x < tw; x++) {
                    size_t o = (size_t)y * (size_t)tw + (size_t)x;
                    if (ref2[o] != inside_scratch[o]) {
                        drift++;
                        if (x < dbx0) dbx0 = x;
                        if (y < dby0) dby0 = y;
                        if (x > dbx1) dbx1 = x;
                        if (y > dby1) dby1 = y;
                    }
                }
        }
    }
    vbe_set_render_target(target, tw, th);
    int x0 = rect[0] < 0 ? 0 : rect[0];
    int y0 = rect[1] < 0 ? 0 : rect[1];
    int x1 = rect[0] + rect[2]; if (x1 > tw) x1 = tw;
    int y1 = rect[1] + rect[3]; if (y1 > th) y1 = th;
    if (drift > 0) {
        fprintf(stderr, "[verify] compose-vs-compose drift: %ld px -> bbox %d,%d..%d,%d\n",
                drift, dbx0, dby0, dbx1, dby1);
        const char *dp = getenv("WUBU_VERIFY_DUMP_DRIFT");
        if (dp) {
            static int dumped;
            if (!dumped) {
                dumped = 1;
                char name[512];
                snprintf(name, sizeof name, "%s-1.ppm", dp);
                FILE *f1 = fopen(name, "wb");
                if (f1) {
                    fprintf(f1, "P6\n%d %d\n255\n", tw, th);
                    for (int y = 0; y < th; y++) for (int x = 0; x < tw; x++) {
                        uint32_t c = inside_scratch[(size_t)y * (size_t)tw + (size_t)x];
                        fputc((int)((c >> 16) & 0xFF), f1); fputc((int)((c >> 8) & 0xFF), f1); fputc((int)(c & 0xFF), f1);
                    }
                    fclose(f1);
                }
                snprintf(name, sizeof name, "%s-2.ppm", dp);
                FILE *f2 = fopen(name, "wb");
                if (f2) {
                    fprintf(f2, "P6\n%d %d\n255\n", tw, th);
                    for (int y = 0; y < th; y++) for (int x = 0; x < tw; x++) {
                        uint32_t c = ref2[(size_t)y * (size_t)tw + (size_t)x];
                        fputc((int)((c >> 16) & 0xFF), f2); fputc((int)((c >> 8) & 0xFF), f2); fputc((int)(c & 0xFF), f2);
                    }
                    fclose(f2);
                }
            }
        }
    }
    long bad = 0;
    int bx0 = tw, by0 = th, bx1 = -1, by1 = -1;
    for (int y = y0; y < y1; y++)
        for (int x = x0; x < x1; x++) {
            size_t o = (size_t)y * (size_t)tw + (size_t)x;
            if (inside_scratch[o] != target[o]) {
                bad++;
                if (x < bx0) bx0 = x;
                if (y < by0) by0 = y;
                if (x > bx1) bx1 = x;
                if (y > by1) by1 = y;
            }
        }
    if (bad) {
        g_scoped_mismatches++;
        fprintf(stderr, "[verify] damage rect %d,%d %dx%d differs from a full compose: %ld px"
                " -> bbox %d,%d..%d,%d\n", rect[0], rect[1], rect[2], rect[3], bad,
                bx0, by0, bx1, by1);
        /* Dump the two crops so the difference can be SEEN, not inferred: $WUBU_VERIFY_DUMP_PAIR=prefix
         * writes <prefix>-repaint.ppm and <prefix>-full.ppm, both cropped to the bbox plus a margin. */
        {
            const char *pair = getenv("WUBU_VERIFY_DUMP_PAIR");
            static int paired;
            if (pair && !paired) {
                paired = 1;
                int mg = 12;
                int px0 = bx0 - mg < 0 ? 0 : bx0 - mg, py0 = by0 - mg < 0 ? 0 : by0 - mg;
                int px1 = bx1 + mg >= tw ? tw : bx1 + mg, py1 = by1 + mg >= th ? th : by1 + mg;
                const uint32_t *srcs[2] = { target, inside_scratch };
                const char *sufs[2] = { "-repaint.ppm", "-full.ppm" };
                for (int k = 0; k < 2; k++) {
                    char name[512];
                    snprintf(name, sizeof name, "%s%s", pair, sufs[k]);
                    FILE *f = fopen(name, "wb");
                    if (!f) continue;
                    fprintf(f, "P6\n%d %d\n255\n", px1 - px0, py1 - py0);
                    for (int y = py0; y < py1; y++)
                        for (int x = px0; x < px1; x++) {
                            uint32_t c = srcs[k][(size_t)y * (size_t)tw + (size_t)x];
                            fputc((int)((c >> 16) & 0xFF), f);
                            fputc((int)((c >> 8) & 0xFF), f);
                            fputc((int)(c & 0xFF), f);
                        }
                    fclose(f);
                }
            }
        }
        /* The COLOURS name the painter faster than a mask does: one number per pixel says whether
         * the missing thing is the wallpaper, the shadow (dark, translucent) or chrome. */
        int shown = 0;
        for (int y = y0; y < y1 && shown < 6; y++)
            for (int x = x0; x < x1 && shown < 6; x++) {
                size_t o = (size_t)y * (size_t)tw + (size_t)x;
                if (inside_scratch[o] == target[o]) continue;
                fprintf(stderr, "[verify]   px %d,%d: repaint=%06x full=%06x\n", x, y,
                        target[o] & 0xFFFFFFu, inside_scratch[o] & 0xFFFFFFu);
                shown++;
            }
        /* The same mask trick as the escape oracle: WHITE = pixels a full compose paints but the
         * scissored repaint did not (or painted differently). Naming the band from a screenshot is
         * guessing; this is the measurement. Dump once, into WUBU_VERIFY_DUMP_INSIDE. */
        const char *dump = getenv("WUBU_VERIFY_DUMP_INSIDE");
        static int dumped;
        if (dump && !dumped) {
            dumped = 1;
            FILE *f = fopen(dump, "wb");
            if (f) {
                fprintf(f, "P5\n%d %d\n255\n", tw, th);
                for (int y = 0; y < th; y++)
                    for (int x = 0; x < tw; x++) {
                        size_t o = (size_t)y * (size_t)tw + (size_t)x;
                        unsigned char v = (inside_scratch[o] != target[o]) ? 255 : 0;
                        fwrite(&v, 1, 1, f);
                    }
                fclose(f);
            }
        }
    }
}

long hosted_verify_escaped(void) { return g_region_escaped; }
long hosted_verify_mismatches(void) { return g_scoped_mismatches; }
