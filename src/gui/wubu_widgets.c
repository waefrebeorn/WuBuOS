/* wubu_widgets.c -- see the header. */
#include "wubu_widgets.h"

#include "../kernel/vbe.h"
#include <stdio.h>

int wubu_label_fit(int x, int y, int w, const char *text, uint32_t ink)
{
    if (!text) return 0;
    if (w <= 0) return 0;

    /* Measure with the SAME routine the draw uses (vbe_text_width -> the AA face), then shorten. The old
     * call sites measured nothing at all and hoped. */
    if (vbe_text_width(text, 1) <= w) {
        vbe_draw_text(x, y, text, ink, 1);
        return vbe_text_width(text, 1);
    }

    char buf[160];
    vbe_ellipsize(text, w, buf, sizeof buf);
    vbe_draw_text(x, y, buf, ink, 1);
    return vbe_text_width(buf, 1);
}

int wubu_label_fit_centered(int x, int y, int w, const char *text, uint32_t ink)
{
    if (!text || w <= 0) return 0;
    int tw = vbe_text_width(text, 1);
    if (tw <= w) {
        vbe_draw_text(x + (w - tw) / 2, y, text, ink, 1);
        return tw;
    }
    char buf[160];
    vbe_ellipsize(text, w, buf, sizeof buf);
    tw = vbe_text_width(buf, 1);
    vbe_draw_text(x + (w - tw) / 2, y, buf, ink, 1);
    return tw;
}
