/* hosted_x11_rects.c -- rect-scoped presentation of the frame buffer.
 *
 * Same protocol the full-frame path uses -- XShmPutImage takes a source and a destination rect --
 * but only for the rectangles that changed, so a frame that moved the pointer is two small blits
 * instead of an 8 MB copy plus a full-surface present. Split from the window unit so both stay
 * inside the line budget, and because "which pixels changed" is a different concern from "open a
 * window": the shared connection state lives in hosted_x11_private.h.
 */
#include <string.h>

#include "hosted_internal.h"
#include "hosted_x11_private.h"

/* Present only the rectangles that changed (the pointer, typically). Same protocol the full path
 * uses -- XShmPutImage takes a src and a dst rect -- so a frame that moved the cursor costs two
 * small blits instead of an 8 MB copy plus a full-surface present.
 *
 * Returns false when the rects cannot be presented (no display, or no rects), so the caller falls
 * back to a full frame rather than leaving the screen stale. */
bool hosted_x11_present_rects(const void *fb, const int *xywh, int nrects) {
    if (!g_xopen || !g_ximg || !fb || !xywh || nrects <= 0) return false;
    const uint32_t *px = (const uint32_t *)fb;

    for (int i = 0; i < nrects; i++) {
        int x = xywh[i * 4 + 0], y = xywh[i * 4 + 1];
        int w = xywh[i * 4 + 2], h = xywh[i * 4 + 3];
        if (x < 0) { w += x; x = 0; }
        if (y < 0) { h += y; y = 0; }
        if (x + w > g_xw) w = g_xw - x;
        if (y + h > g_xh) h = g_xh - y;
        if (w <= 0 || h <= 0) continue;

        if (g_shm_ok) {
            if (g_ximg->data != g_shm.shmaddr) g_ximg->data = g_shm.shmaddr;
            uint32_t *dst = (uint32_t *)g_shm.shmaddr;
            for (int row = 0; row < h; row++)
                memcpy(dst + (size_t)(y + row) * (size_t)g_xw + (size_t)x,
                       px + (size_t)(y + row) * (size_t)g_xw + (size_t)x,
                       (size_t)w * 4u);
            XShmPutImage(g_xdpy, g_xwin, g_xgc, g_ximg, x, y, x, y,
                         (unsigned)w, (unsigned)h, False);
        } else {
            if (g_ximg->data != (char *)fb) {
                if (g_ximg->data) g_ximg->data = NULL;
                g_ximg->data = (char *)fb;
            }
            XPutImage(g_xdpy, g_xwin, g_xgc, g_ximg, x, y, x, y, (unsigned)w, (unsigned)h);
        }
    }
    XFlush(g_xdpy);
    return true;
}

