/* wm_cursor.h -- save-under for the pointer, so moving the mouse does not redraw the desktop.
 *
 * Moving the pointer changed two small rectangles on screen; the shell repainted 1920x1080 for it,
 * because the cursor was baked into the composed frame. The X.Org sprite model (mi/misprite.c) is
 * the one that works: save the pixels under the cursor, restore them before moving it, draw again --
 * and if something else paints over the cursor, forget the saved pixels instead of restoring stale
 * ones. This module owns only the pixels; the arrow itself is still drawn by vbe_draw_cursor, so
 * there is one bitmap, not two.
 *
 * INVARIANT: the frame cache holds the scene WITHOUT the cursor. Every presented frame is
 * (scene from the cache or a fresh render) + (cursor drawn on top), so the saved pixels under the
 * cursor always describe the current scene and a restore can never resurrect a stale widget.
 */
#ifndef WUBU_WM_CURSOR_H
#define WUBU_WM_CURSOR_H

#include <stdbool.h>
#include <stdint.h>

#define WMB_CURSOR_W 12   /* the arrow is 11 px wide and 18 rows tall (vbe_draw_cursor) */
#define WMB_CURSOR_H 20

/* Forget the saved pixels. Call after a scene redraw or a resolution change: whatever was under
 * the cursor is gone. */
void wm_cursor_invalidate(void);

/* The rect currently saved, if any. */
bool wm_cursor_saved_rect(int *x, int *y, int *w, int *h);

/* Copy the frame buffer pixels under (x,y) into the save buffer, clipped to the surface.
 * CONTRACT: save BEFORE drawing the arrow, and on a move do restore -> save(new) -> draw(new).
 * Saving after drawing saves the arrow itself, so the restore puts the arrow back -- the very
 * trail this module exists to prevent. */
void wm_cursor_save(const uint32_t *fb, int fb_w, int fb_h, int x, int y);

/* Put the saved pixels back. Returns false when nothing was saved (or after invalidate), in which
 * case the frame buffer is untouched. */
bool wm_cursor_restore(uint32_t *fb, int fb_w, int fb_h);

#endif /* WUBU_WM_CURSOR_H */
