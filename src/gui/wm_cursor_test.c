/* wm_cursor_test.c -- moving the cursor incrementally must be INDISTINGUISHABLE from recomposing.
 *
 * The oracle is not "the pixels look right": it is a second frame buffer built from scratch with
 * the scene painted and the arrow drawn at the new position. The incremental path (restore the
 * saved pixels, draw the arrow, save again) must match it byte for byte. A cursor trail, a hole
 * where the arrow used to be, or a stale widget restored from an old save all fail here.
 */
#include <stdio.h>
#include <string.h>

#include "wm_cursor.h"

static int g_pass, g_fail;
#define OK(cond, msg) do { \
    if (cond) { g_pass++; printf("  PASS  %s\n", msg); } \
    else { g_fail++; printf("  FAIL  %s\n", msg); } \
} while (0)

#define W 160
#define H 120

static uint32_t a[W * H];
static uint32_t b[W * H];

/* A scene with structure everywhere: a flat colour would hide a misplaced restore. */
static void paint_scene(uint32_t *fb) {
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++)
            fb[y * W + x] = 0x00203040u + (uint32_t)((x * 7 + y * 13) & 0xFF) * 0x00010101u;
}

/* A stand-in for vbe_draw_cursor with the SAME bounding box (12x18) and a pattern that varies per
 * pixel, clipped exactly like the real one. wm_cursor owns only save/restore pixels, so the shape
 * is irrelevant to what is being tested -- and linking the rasteriser (fonts, taskbar, stubs) to
 * test a 40-line pixel module would be a dependency the module does not have. The real arrow is
 * exercised on the desktop and by the X11 measurement. */
static void draw_arrow(uint32_t *fb, int x, int y) {
    for (int r = 0; r < 18; r++)
        for (int c = 0; c < 11; c++) {
            int px = x + c, py = y + r;
            if (px < 0 || py < 0 || px >= W || py >= H) continue;
            fb[py * W + px] = 0x00FFFFFFu ^ (uint32_t)(r * 0x00010101u + c * 0x00000101u);
        }
}

static int count_diff(const uint32_t *l, const uint32_t *r) {
    int n = 0;
    for (int i = 0; i < W * H; i++) if (l[i] != r[i]) n++;
    return n;
}

int main(void) {
    printf("=== wm_cursor: save-under must be pixel-exact ===\n");

    /* -- reference: scene + arrow at the destination -- */
    paint_scene(b);
    draw_arrow(b, 60, 40);

    /* -- the honest order: save the background, THEN draw the arrow -- */
    paint_scene(a);
    wm_cursor_save(a, W, H, 20, 15);
    draw_arrow(a, 20, 15);
    OK(wm_cursor_saved_rect(NULL, NULL, NULL, NULL), "the background under the arrow is saved");

    /* -- control: moving without a restore leaves the old arrow behind -- */
    draw_arrow(a, 60, 40);
    OK(count_diff(a, b) > 0, "control: WITHOUT the restore a trail is visible (the bug this prevents)");

    /* -- the real move: restore -> save the new spot -> draw -- */
    paint_scene(a);
    wm_cursor_save(a, W, H, 20, 15);
    draw_arrow(a, 20, 15);
    OK(wm_cursor_restore(a, W, H), "restore puts the background back");
    wm_cursor_save(a, W, H, 60, 40);
    draw_arrow(a, 60, 40);
    OK(count_diff(a, b) == 0, "restore + save + redraw at the new position equals the recomposed frame");

    /* -- a second move keeps matching -- */
    paint_scene(b);
    draw_arrow(b, 12, 100);
    OK(wm_cursor_restore(a, W, H), "the second restore succeeds");
    wm_cursor_save(a, W, H, 12, 100);
    draw_arrow(a, 12, 100);
    OK(count_diff(a, b) == 0, "a second move still matches (no accumulating error)");

    /* -- invalidate: after a scene redraw the saved pixels are stale and must not be restored -- */
    wm_cursor_invalidate();
    uint32_t before[W * H];
    memcpy(before, a, sizeof a);
    OK(!wm_cursor_restore(a, W, H), "after invalidate, restore refuses");
    OK(count_diff(a, before) == 0, "and leaves the frame buffer untouched");

    /* -- a scene change under the cursor: restore would resurrect the old content -- */
    wm_cursor_save(a, W, H, 12, 100);
    paint_scene(a);                          /* the window behind changed */
    wm_cursor_invalidate();                  /* the renderer must say so */
    OK(!wm_cursor_restore(a, W, H), "a scene change invalidates the save instead of restoring it");

    /* -- clipping at the right and bottom edges -- */
    int ex = W - 4, ey = H - 3;              /* the arrow is 12x18: mostly off-surface */
    paint_scene(a);
    wm_cursor_save(a, W, H, ex, ey);
    draw_arrow(a, ex, ey);
    int sx = 0, sy = 0, sw = 0, sh = 0;
    OK(wm_cursor_saved_rect(&sx, &sy, &sw, &sh), "an edge save still records a rect");
    OK(sw == 4 && sh == 3, "and it is clipped to what was on the surface");
    OK(wm_cursor_restore(a, W, H), "the clipped save restores");
    paint_scene(b);
    OK(count_diff(a, b) == 0, "and the restore is exact even at the edge");

    /* -- entirely off-screen: nothing saved, nothing restored -- */
    wm_cursor_invalidate();
    wm_cursor_save(a, W, H, W + 10, H + 10);
    OK(!wm_cursor_saved_rect(NULL, NULL, NULL, NULL), "off-screen save records nothing");

    printf("=== wm_cursor: %d passed, %d failed ===\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
