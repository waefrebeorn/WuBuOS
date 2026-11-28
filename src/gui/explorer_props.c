/* explorer_props.c -- the properties dialog the menu item promised.
 *
 * The old button wrote "Properties: name (size)" into the STATUS BAR and ended with the comment
 * "In real implementation: show modal dialog". A status line is not a dialog: it cannot be read
 * while doing anything else and it disappears on the next click. This file is that dialog --
 * a real panel with the entry's name, type, size, timestamps and full path, dismissed by Esc,
 * Enter or a click.
 *
 * The rows are derived from the SAME formatting owners the list uses (explorer_format_size,
 * explorer_format_time), so the dialog and the column cannot disagree about a file's size.
 */
#include "explorer_internal.h"
#include "wubu_tokens.h"

#include <stdio.h>
#include <string.h>

#define EX_PROPS_W      460
#define EX_PROPS_H      268
#define EX_PROPS_PAD    WUBU_SPACE_MD
#define EX_PROPS_ROW_H  24

/* Geometry is a pure function of the screen so a test can pin it at every resolution: a dialog
 * sized in absolute pixels ends up off-screen on a small display. */
void ex_props_rect(int fb_w, int fb_h, int *x, int *y, int *w, int *h) {
    int dw = EX_PROPS_W, dh = EX_PROPS_H;
    if (dw > fb_w - 2 * EX_PROPS_PAD) dw = fb_w - 2 * EX_PROPS_PAD;
    if (dh > fb_h - 2 * EX_PROPS_PAD) dh = fb_h - 2 * EX_PROPS_PAD;
    if (dw < 200) dw = fb_w;                     /* a window smaller than the minimum: use it all */
    if (dh < 120) dh = fb_h;
    int dx = (fb_w - dw) / 2, dy = (fb_h - dh) / 2;
    if (dx < 0) dx = 0;
    if (dy < 0) dy = 0;
    if (x) *x = dx;
    if (y) *y = dy;
    if (w) *w = dw;
    if (h) *h = dh;
}

void ex_props_open(ExExplorerState *ex, int idx) {
    if (!ex || idx < 0 || idx >= ex->entry_count) return;
    ex->props.active = true;
    ex->props.entry = idx;
    snprintf(ex->status_text, sizeof ex->status_text, "%s properties", ex->entries[idx].name);
}

void ex_props_close(ExExplorerState *ex) {
    if (!ex) return;
    ex->props.active = false;
    ex->props.entry = -1;
}

bool ex_props_key(ExExplorerState *ex, uint32_t key) {
    if (!ex || !ex->props.active) return false;
    if (key == 27 || key == 0xE001 || key == '\r' || key == '\n' || key == 0xE01C ||
        key == ' ' || key == 0xE00D) {
        ex_props_close(ex);
    }
    return true;   /* modal: no key reaches the list while it is open */
}

/* The dialog's own hit area, so a click anywhere else closes it and a click on it does not fall
 * through to the list underneath. */
bool ex_props_hit(ExExplorerState *ex, int fb_w, int fb_h, int mx, int my) {
    if (!ex || !ex->props.active) return false;
    int x, y, w, h;
    ex_props_rect(fb_w, fb_h, &x, &y, &w, &h);
    return mx >= x && mx < x + w && my >= y && my < y + h;
}

static void ex_props_row(int x, int y, int w, const char *label, const char *value) {
    vbe_draw_text(x, y, label, tc()->body_text_ina, 1);
    char fitted[320];
    WUBU_STRCPY(fitted, value ? value : "", sizeof fitted);
    vbe_ellipsize(fitted, w - vbe_text_width(label, 1) - WUBU_SPACE_MD - WUBU_SPACE_SM,
                  fitted, sizeof fitted);
    vbe_draw_text(x + vbe_text_width(label, 1) + WUBU_SPACE_MD, y, fitted, tc()->body_text, 1);
}

void ex_props_render(ExExplorerState *ex, int ox, int oy, int area_w, int area_h) {
    if (!ex || !ex->props.active) return;
    int idx = ex->props.entry;
    if (idx < 0 || idx >= ex->entry_count) { ex->props.active = false; return; }
    ExEntry *e = &ex->entries[idx];

    /* Centred in the AREA it belongs to: the whole screen for the standalone renderer, the
     * window's content rect for the product's draw callback. A dialog centred on the desktop while
     * its owner window sits in a corner reads as a different window's dialog. */
    int x, y, w, h;
    ex_props_rect(area_w, area_h, &x, &y, &w, &h);
    x += ox;
    y += oy;

    /* Scrim: the dialog is modal, and a modal that does not dim what it covers reads as a panel. */
    vbe_fill_rect(x, y, w, h, tc()->win_face);
    vbe_fill_rect(x, y, w, 1, tc()->border_light);
    vbe_fill_rect(x, y + h - 1, w, 1, tc()->border_dark);
    vbe_fill_rect(x, y, 1, h, tc()->border_light);
    vbe_fill_rect(x + w - 1, y, 1, h, tc()->border_dark);

    char title[320];
    snprintf(title, sizeof title, "%s Properties", e->name);
    vbe_ellipsize(title, w - 2 * EX_PROPS_PAD, title, sizeof title);
    vbe_draw_text(x + EX_PROPS_PAD, y + EX_PROPS_PAD, title, tc()->body_text, 1);
    vbe_fill_rect(x + EX_PROPS_PAD, y + EX_PROPS_PAD + WUBU_FONT_INK_H + WUBU_SPACE_XS,
                  w - 2 * EX_PROPS_PAD, 1, tc()->border_dark);

    char size_str[32], created[32], modified[32];
    explorer_format_size(e->size, size_str, sizeof size_str);
    explorer_format_time(e->created, created, sizeof created);
    explorer_format_time(e->modified, modified, sizeof modified);

    int ry = y + EX_PROPS_PAD + WUBU_FONT_INK_H + WUBU_SPACE_SM + WUBU_SPACE_XS;
    int rw = w - 2 * EX_PROPS_PAD;
    ex_props_row(x + EX_PROPS_PAD, ry, rw, "Type:", e->type_str[0] ? e->type_str : "File");
    ry += EX_PROPS_ROW_H;
    ex_props_row(x + EX_PROPS_PAD, ry, rw, "Size:",
                 e->type == EX_ENTRY_DIR ? "(folder)" : size_str);
    ry += EX_PROPS_ROW_H;
    ex_props_row(x + EX_PROPS_PAD, ry, rw, "Modified:", modified);
    ry += EX_PROPS_ROW_H;
    ex_props_row(x + EX_PROPS_PAD, ry, rw, "Created:", created);
    ry += EX_PROPS_ROW_H;
    ex_props_row(x + EX_PROPS_PAD, ry, rw, "Path:", e->full_path);

    /* OK, sized by the shell's own button metric so it matches every other button. */
    int bw = 84, bh = 28;
    int bx = x + w - EX_PROPS_PAD - bw, by = y + h - EX_PROPS_PAD - bh;
    if (by > ry + EX_PROPS_ROW_H) {
        vbe_fill_rect_rounded(bx, by, bw, bh, WUBU_METRIC_RADIUS_CONTROL, tc()->btn_face);
        /* Outlined with the shell's own rect primitive: a flat fill with no edge reads as a label,
         * and it is what the flat-control audit exists to find. */
        vbe_rect(bx, by, bw, bh, tc()->border_dark);
        wubu_label_fit_centered(bx, by + (bh - WUBU_FONT_INK_H) / 2, bw, "OK", tc()->btn_text);
    }
}
