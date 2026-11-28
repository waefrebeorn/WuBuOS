/*
 * vbe_clip_test.c -- a scissor that only CLIPS the primitives that ask is not a scissor.
 *
 * A region redraw promises "I will only touch these pixels". Every primitive that writes memory
 * directly (glyph blends, shading) breaks that promise unless it consults the clip, and the damage
 * shows up far from the code that caused it: a window repainted into its own rectangle smears text
 * and shading across the desktop.
 *
 * So this gate asserts BOTH directions on a real hosted surface:
 *   1. outside the clip rectangle: not one pixel changed from the baseline;
 *   2. inside it: drawing still happened (a clip that blocks everything is not a pass).
 *
 * C11.
 */
#include "vbe.h"

#include <stdio.h>
#include <stdint.h>

static int g_pass, g_fail;
#define CHECK(cond, msg) do { \
    if (cond) { g_pass++; } \
    else { g_fail++; printf("  \u274c %s\n", msg); } \
} while (0)

static const uint32_t BASE = 0x00101010u;

int main(void) {
    printf("=== vbe: the clip is honoured by every primitive ===\n");

    vbe_init(200, 120);
    vbe_reset_clip();
    int stride = 0, height = 0;
    uint32_t *surf = vbe_draw_surface(&stride, &height);
    if (!surf || stride < 200 || height < 120) {
        printf("  \u274c no surface to test\n");
        printf("=== Results: 0 passed, 1 failed ===\n");
        return 1;
    }

    /* Baseline: a known colour everywhere. */
    vbe_fill_rect(0, 0, 200, 120, BASE);

    const int cx = 40, cy = 30, cw = 60, ch = 40;
    vbe_set_clip(cx, cy, cw, ch);
    CHECK(vbe_clip_contains(cx, cy), "the clip admits its own top-left corner");
    CHECK(!vbe_clip_contains(cx - 1, cy), "the clip rejects a pixel to the left");
    CHECK(!vbe_clip_contains(cx, cy + ch), "the clip rejects a pixel below");

    /* Every family of primitive that can write pixels, aimed deliberately ACROSS the edges so that
     * only clipping can keep them inside. */
    vbe_fill_rect(0, 0, 200, 120, 0x00FF0000u);                 /* spans the whole surface */
    vbe_set_pixel(5, 5, 0x0000FF00u);                            /* outside, must be dropped */
    vbe_shade_rect(0, 0, 200, 120);                              /* direct row writes */
    vbe_vgradient(0, 0, 200, 120, 0x00112233u, 0x00445566u);     /* per-row spans */
    vbe_draw_text(10, 10, "CLIPPED TEXT ACROSS THE EDGE", 0x00FFFFFFu, 2);
    /* the same, through the caller-surface glyph path (blend_on_surface), which writes memory
     * directly and therefore has to ask the scissor itself */
    vbe_draw_text_on(surf, stride, height, 10, 8, "SURFACE TEXT ACROSS THE EDGE", 0x00FFFF00u, 2, 0);

    /* 1. nothing outside */
    long outside = 0;
    for (int y = 0; y < 120; y++)
        for (int x = 0; x < 200; x++) {
            int inside = (x >= cx && x < cx + cw && y >= cy && y < cy + ch);
            if (!inside && surf[(size_t)y * (size_t)stride + (size_t)x] != BASE) outside++;
        }
    CHECK(outside == 0, "no primitive painted a single pixel outside the clip rectangle");
    if (outside) printf("      (%ld px escaped)\n", outside);

    /* 2. and drawing did happen inside */
    long inside_changed = 0;
    for (int y = cy; y < cy + ch; y++)
        for (int x = cx; x < cx + cw; x++)
            if (surf[(size_t)y * (size_t)stride + (size_t)x] != BASE) inside_changed++;
    CHECK(inside_changed > 0, "the clip did not block the drawing it was supposed to allow");

    /* 3. resetting the clip restores full-surface drawing */
    vbe_reset_clip();
    vbe_fill_rect(0, 0, 200, 120, 0x00000011u);
    CHECK(surf[0] == 0x00000011u && surf[(size_t)119 * (size_t)stride + 199] == 0x00000011u,
          "after vbe_reset_clip the whole surface is drawable again");

    printf("=== Results: %d passed, %d failed ===\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
