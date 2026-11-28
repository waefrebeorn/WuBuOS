/* hosted_verify.h -- differential oracle for the incremental repaint path.
 *
 * Every entry point here is inert unless WUBU_INCREMENTAL_VERIFY is set (and the PGM mask needs
 * WUBU_VERIFY_DUMP as well), so the shipping run loop pays one getenv per drawn frame and nothing
 * else. They live in their own unit because the run loop should read as a loop: the oracle is a
 * measurement, not a frame decision.
 */
#ifndef HOSTED_VERIFY_H
#define HOSTED_VERIFY_H

#include <stdint.h>

/* Snapshot the frame BEFORE a scissored repaint. The honest question is "did this repaint touch
 * anything outside its rect", so the reference is the frame as it was a moment ago, not a cached
 * scene that may legitimately differ. */
void hosted_verify_snapshot(const uint32_t *target, int tw, int th);

/* Count the pixels a scissored repaint changed OUTSIDE its damage rect, and report them: one
 * [verify] line with the escaped bbox, plus -- once -- a one-channel PGM mask at $WUBU_VERIFY_DUMP
 * (escaped pixels in white). Naming the element from a screenshot crop is guessing; this is the
 * measurement. `cursor_x`/`cursor_y` are where the pointer was composed, whose rect (and the
 * companion's) legitimately differ from the scene snapshot. No-op without a snapshot. */
void hosted_verify_region(uint32_t *after, int tw, int th, const int rect[4],
                          int cursor_x, int cursor_y);

/* The oracle for the OTHER direction: a scissored repaint must not merely avoid touching pixels
 * outside its rect, it must also leave the pixels INSIDE it identical to a full compose. "Nothing
 * escaped" plus a stale ring on screen is exactly this failure -- painting less than you damaged.
 * Paints a full scene into scratch and compares the damage rect. */
void hosted_verify_region_inside(uint32_t *target, int tw, int th, const int rect[4],
                                 void (*render_scene)(void *ctx), void *ctx);

/* The oracle for a window-scoped frame: a full compose must agree inside the window rect. Any
 * mismatch means the scoped repaint is not equivalent to a full one -- the failure that would
 * otherwise show up as a half-updated window. render_scene() paints the whole scene into the
 * current VBE render target (the caller's hosted_render_desktop + state). */
void hosted_verify_scoped(uint32_t *target, int tw, int th, const int rect[4], int window_id,
                          void (*render_scene)(void *ctx), void *ctx);

/* Totals for the [frame] statistics line. */
long hosted_verify_escaped(void);      /* pixels painted outside a damage rect, cumulative */
long hosted_verify_mismatches(void);   /* scoped/region frames that disagreed with a full compose */

#endif /* HOSTED_VERIFY_H */
