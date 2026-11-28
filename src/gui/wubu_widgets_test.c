/* wubu_widgets_test.c -- the label fitter, against a deterministic metric.
 *
 * The defect this guards: controls centred a label on a hardcoded 8 px cell while the face is 13 px,
 * so text sat low and the control cut its descenders. The fitter is the one owner that measures with
 * the drawing routine's own metric and shortens what does not fit. The metric here is a stub (8 px
 * per character) so the arithmetic is exact and the test does not depend on the baked face.
 */
#include <stdio.h>
#include <string.h>
#include <stdint.h>

#include "wubu_widgets.h"

static int g_fail, g_pass;

#define OK(cond, msg) do { \
    if (cond) { g_pass++; printf("  PASS  %s\n", msg); } \
    else { g_fail++; printf("  FAIL  %s\n", msg); } \
} while (0)

/* -- fake metric: 8 px per character, matching the old cell width -- */
int vbe_text_width(const char *s, int scale) { (void)scale; return (int)strlen(s) * 8; }

static char g_drawn[256];
static int  g_draw_x, g_draw_count;
void vbe_draw_text(int x, int y, const char *s, uint32_t color, int scale) {
    (void)y; (void)color; (void)scale;
    g_draw_x = x; g_draw_count++;
    snprintf(g_drawn, sizeof g_drawn, "%s", s);
}

void vbe_ellipsize(const char *s, int max_w, char *out, size_t cap) {
    int fit = max_w / 8;
    if (fit >= (int)strlen(s)) { snprintf(out, cap, "%s", s); return; }
    if (fit <= 2) { snprintf(out, cap, "%.*s", fit, s); return; }
    snprintf(out, cap, "%.*s..", fit - 2, s);
}

int main(void) {
    printf("=== wubu_widgets: label fitting ===\n");

    g_drawn[0] = 0;
    int used = wubu_label_fit(10, 5, 200, "Computer", 0xFFFFFF);
    OK(strcmp(g_drawn, "Computer") == 0, "a label that fits is drawn whole");
    OK(used == 64, "the width reported is the measured width (8 chars x 8 px)");
    OK(g_draw_x == 10, "it is drawn at the x it was given");

    g_drawn[0] = 0;
    used = wubu_label_fit(10, 5, 40, "Computer", 0xFFFFFF);
    OK(strcmp(g_drawn, "Computer") != 0, "a label wider than its box is shortened");
    OK(used <= 40, "the shortened label fits the box");
    OK(strlen(g_drawn) > 0 && strcmp(g_drawn + strlen(g_drawn) - 2, "..") == 0,
       "it ends in .. so the truncation is visible");

    g_drawn[0] = 0;
    OK(wubu_label_fit(10, 5, 0, "Computer", 0xFFFFFF) == 0 && g_drawn[0] == 0,
       "a zero-width box draws nothing rather than painting outside it");
    OK(wubu_label_fit(10, 5, 100, NULL, 0xFFFFFF) == 0, "a NULL label is refused");

    g_drawn[0] = 0; g_draw_x = -1;
    used = wubu_label_fit_centered(100, 5, 200, "abc", 0xFFFFFF);
    OK(used == 24 && g_draw_x == 100 + (200 - 24) / 2, "centred: the label sits in the middle");

    g_drawn[0] = 0;
    used = wubu_label_fit_centered(100, 5, 40, "abcdefghij", 0xFFFFFF);
    OK(used <= 40 && g_draw_x >= 100 && g_draw_x + used <= 140,
       "centred: a long label is shortened and stays inside the box");

    printf("=== wubu_widgets: %d passed, %d failed ===\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
