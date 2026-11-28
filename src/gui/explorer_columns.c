/* explorer_columns.c -- column layout for the Explorer's details view.
 *
 * Split out of explorer_render.c when that file crossed the line budget: this is one concern (how wide
 * each column may be, and how a label is clipped inside it), and it is the concern that was WRONG on
 * screen -- the declared widths are wider than a narrow pane, and the overflow used to be painted past
 * the list edge, so "File Folder" read as "File".
 */
#include "wubu_gui_metrics.h"
#include "wubu_tokens.h"
#include "explorer_internal.h"
#include <string.h>

/* COLUMN FITTING. The declared widths (Name 220 + Size 80 + Type 120 + Date 140) are wider than a
 * narrow pane, and the overflow used to be painted straight past the list edge -- on screen "File Folder"
 * read as "File" and "Document" as "Do", which looks like missing DATA and is a layout bug. Name is the
 * flexible column; the others are kept in priority order (Size, Type, Date) and the last ones are dropped
 * rather than clipped. Pure function so a test can hold the contract without a framebuffer. */
int ex_fit_columns(int avail, int name_min, const int *others, int n_others, int *name_w_out)
{
    if (name_w_out) *name_w_out = name_min;
    if (avail <= 0 || n_others < 0) return 0;
    int used = 0, fit = 0;
    for (int i = 0; i < n_others; i++) {
        if (used + others[i] + name_min <= avail) { used += others[i]; fit++; }
        else break;
    }
    /* The floor is a BUDGET test, never a forced minimum: when the pane is smaller than name_min the
     * honest answer is what the pane actually is. Clamping up here is exactly the overflow this
     * function exists to prevent (the first version of it did that, and the test caught it). */
    int name_w = avail - used;
    if (name_w < 0) name_w = 0;
    if (name_w_out) *name_w_out = name_w;
    return fit;
}

/* Draw a string inside `col_w`, with ".." when it does not fit: text must never bleed into the next
 * column or off the pane. The font is a fixed 8 px cell, so the character budget is arithmetic. */
void draw_in_column(int x, int y, const char *text, int col_w, uint32_t ink)
{
    if (!text) return;
    int max_chars = (col_w - 12) / 8;
    if (max_chars < 1) return;
    int len = (int)strlen(text);
    if (len <= max_chars) { vbe_draw_text(x, y, text, ink, 1); return; }
    char buf[128];
    int keep = max_chars > 2 ? max_chars - 2 : max_chars;
    if (keep > (int)sizeof buf - 3) keep = (int)sizeof buf - 3;
    memcpy(buf, text, (size_t)keep);
    buf[keep] = '.'; buf[keep + 1] = '.'; buf[keep + 2] = 0;
    vbe_draw_text(x, y, buf, ink, 1);
}
