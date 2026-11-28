/*
 * explorer_render.c  --  Win98 Explorer render layer
 *
 * Extracted from explorer.c — all drawing/rendering functions:
 *   - Tree view sidebar render (ex_draw_tree_node, ex_render_tree)
 *   - Breadcrumbs, toolbar, file list, preview, statusbar, context menu
 *   - Main render entry point (explorer_render)
 *
 * Uses theme helpers + VBE framebuffer API.
 */

#include "wubu_gui_metrics.h"   /* layout comes from one owner */
#include "wubu_tokens.h"
#include "explorer_internal.h"
#include "icons/wubu_action_icons.h"
#include "shell/window_chrome.h"
#include "shell/file_type_icons.h"
#include "gfx/wubu_scroll.h"
#include "wm.h"
#include "../kernel/vbe.h"
#include <stdio.h>
#include <string.h>
#include <stdint.h>

/* -- Tree node draw (recursive, local to this module) -------------- */


/* ONE owner for segment geometry: the renderer paints with it and the click handler hit-tests with
 * it. They disagreed before -- the bar is drawn BELOW the toolbar (y = toolbar height) while the
 * hit-test tested y < breadcrumb height, i.e. the top 28px of the window, so a click on "Computer"
 * went to the file list and the address bar looked decorative. */
bool ex_breadcrumb_segment_rect(const ExExplorerState *ex, int i,
                               int origin_x, int origin_y, int *out_x, int *out_y, int *out_w) {
    if (!ex || i < 0 || i >= ex->breadcrumb_count) return false;
    int seg_x = origin_x + 10;
    for (int k = 0; k < ex->breadcrumb_count; k++) {
        int seg_w = vbe_text_width(ex->breadcrumb_segments[k], 1) + 12;
        if (k == i) {
            if (out_x) *out_x = seg_x;
            if (out_y) *out_y = origin_y + 2;
            if (out_w) *out_w = seg_w;
            return true;
        }
        seg_x += seg_w + 4;
        if (k < ex->breadcrumb_count - 1) seg_x += WUBU_METRIC_MARGIN_MD;   /* the ">" separator */
    }
    return false;
}

void ex_render_breadcrumbs(ExExplorerState *ex, uint32_t *fb, int fb_w, int fb_h, int x, int y, int w, int h) {
    (void)fb; (void)fb_w; (void)fb_h; (void)h;

    if (getenv("WUBU_EX_PROBE")) {
        static int once;
        if (!once++) fprintf(stderr, "[ex] breadcrumb at %d,%d %dx%d count=%d path='%s'\n",
                             x, y, w, ex_breadcrumb_h(), ex->breadcrumb_count, ex->current_path);
    }
    vbe_fill_rect(x, y, w, ex_breadcrumb_h(), tc()->win_face);
    vbe_hline(x, x + w, y + ex_breadcrumb_h() - 1, tc()->border_dark);

    int seg_x = x + 10;
    for (int i = 0; i < ex->breadcrumb_count; i++) {
        int seg_w = vbe_text_width(ex->breadcrumb_segments[i], 1) + 12;
        bool is_last = (i == ex->breadcrumb_count - 1);

        vbe_fill_rect(seg_x, y + 2, seg_w, ex_breadcrumb_h() - 4, is_last ? tc()->select_bg : tc()->btn_face);
        vbe_rect_rounded(seg_x, y + 2, seg_w, ex_breadcrumb_h() - 4, 3, is_last ? tc()->border_dark : tc()->border_light);
        vbe_draw_text(seg_x + 6, y + (ex_breadcrumb_h() - 8) / 2, ex->breadcrumb_segments[i], tc()->body_text, 1);

        seg_x += seg_w + 4;

        /* Separator */
        if (i < ex->breadcrumb_count - 1) {
            vbe_draw_text(seg_x, y + (ex_breadcrumb_h() - 8) / 2, ">", tc()->icon_text, 1);
            seg_x += WUBU_METRIC_MARGIN_MD;
        }
    }
}


void ex_render_preview(ExExplorerState *ex, uint32_t *fb, int fb_w, int fb_h, int x, int y, int w, int h) {
    (void)fb; (void)fb_w; (void)fb_h;

    if (!ex->preview_visible) return;

    vbe_fill_rect(x, y, w, h, tc()->win_face);
    vbe_vline(x, y, y + h, tc()->border_dark);

    /* Preview header */
    vbe_fill_rect(x, y, w, ex_title_h(), tc()->win_title_inactive);
    vbe_draw_text(x + 8, y + (ex_title_h() - 8) / 2, "Preview", tc()->body_text, 1);

    int content_y = y + ex_title_h() + 4;
    int content_h = h - ex_title_h() - 4;

    if (ex->preview.type == EX_PREVIEW_NONE) {
        vbe_draw_text(x + 10, content_y + 10, "Select a file to preview", tc()->body_text_ina, 1);
    } else if (ex->preview.type == EX_PREVIEW_TEXT) {
        int line_h = WUBU_METRIC_GAP_MD;
        int lines = content_h / line_h;
        for (int i = 0; i < ex->preview.text_lines && i < lines; i++) {
            char *line = ex->preview.text_buffer;
            for (int j = 0; j < i; j++) {
                line = strchr(line, '\n');
                if (!line) break;
                line++;
                if (!*line) break;
            }
            if (line) {
                char *end = strchr(line, '\n');
                int len = end ? (end - line) : strlen(line);
                if (len > 80) len = 80;
                char buf[128];
                strncpy(buf, line, len);
                buf[len] = '\0';
                vbe_draw_text(x + 10, content_y + i * line_h, buf, tc()->body_text, 1);
            }
        }
    } else if (ex->preview.type == EX_PREVIEW_IMAGE) {
        /* Render image pixels with nearest-neighbor scaling to fit preview area */
        if (ex->preview.img_pixels && ex->preview.img_w > 0 && ex->preview.img_h > 0) {
            int avail_w = w - 20;
            int avail_h = content_h - 40;
            if (avail_w < 1) avail_w = 1;
            if (avail_h < 1) avail_h = 1;

            /* Compute scale to fit while preserving aspect ratio */
            int out_w, out_h;
            int scale_w = ex->preview.img_w / avail_w;
            int scale_h = ex->preview.img_h / avail_h;
            int scale_n = scale_w > scale_h ? scale_w : scale_h;
            if (scale_n < 1) scale_n = 1;
            out_w = ex->preview.img_w / scale_n;
            out_h = ex->preview.img_h / scale_n;
            if (out_w > avail_w) out_w = avail_w;
            if (out_h > avail_h) out_h = avail_h;
            if (out_w < 1) out_w = 1;
            if (out_h < 1) out_h = 1;

            /* Center in preview area */
            int ox = x + 10 + (avail_w - out_w) / 2;
            int oy = content_y + 10 + (avail_h - out_h) / 2;

            /* Nearest-neighbor blit */
            uint32_t *src = ex->preview.img_pixels;
            for (int py = 0; py < out_h; py++) {
                int src_y = (py * ex->preview.img_h) / out_h;
                if (src_y >= ex->preview.img_h) src_y = ex->preview.img_h - 1;
                for (int px = 0; px < out_w; px++) {
                    int src_x = (px * ex->preview.img_w) / out_w;
                    if (src_x >= ex->preview.img_w) src_x = ex->preview.img_w - 1;
                    uint32_t pixel = src[src_y * ex->preview.img_w + src_x];
                    uint32_t rgb = pixel & 0x00FFFFFF;
                    vbe_set_pixel(ox + px, oy + py, rgb);
                }
            }

            /* Draw border around image */
            vbe_rect(ox - 1, oy - 1, out_w + 2, out_h + 2, tc()->border_dark);

            char dims[64];
            snprintf(dims, sizeof(dims), "%dx%d (shown %dx%d)", ex->preview.img_w, ex->preview.img_h, out_w, out_h);
            vbe_draw_text(x + 10, content_y + content_h - 14, dims, tc()->body_text_ina, 1);
        } else {
            vbe_draw_text(x + 10, content_y + 10, "[Image Preview - No Data]", tc()->body_text_ina, 1);
            char dims[64];
            snprintf(dims, sizeof(dims), "%dx%d pixels", ex->preview.img_w, ex->preview.img_h);
            vbe_draw_text(x + 10, content_y + 30, dims, tc()->body_text_ina, 1);
        }
    } else if (ex->preview.type == EX_PREVIEW_METADATA) {
        char size_str[32];
        explorer_format_size(ex->preview.file_size, size_str, sizeof(size_str));

        vbe_draw_text(x + 10, content_y + 10, "File Size:", tc()->body_text_ina, 1);
        vbe_draw_text(x + 100, content_y + 10, size_str, tc()->body_text, 1);

        char date_str[64];
        if (ex->preview.audio_info[0]) {
            vbe_draw_text(x + 10, content_y + 70, "Audio:", tc()->body_text_ina, 1);
            vbe_draw_text(x + 100, content_y + 70, ex->preview.audio_info, tc()->body_text, 1);
        }
        explorer_format_time(ex->preview.modified, date_str, sizeof(date_str));
        vbe_draw_text(x + 10, content_y + 30, "Modified:", tc()->body_text_ina, 1);
        vbe_draw_text(x + 100, content_y + 30, date_str, tc()->body_text, 1);

        vbe_draw_text(x + 10, content_y + 50, "Type:", tc()->body_text_ina, 1);
        vbe_draw_text(x + 100, content_y + 50, ex->preview.mime_type, tc()->body_text, 1);
    } else if (ex->preview.type == EX_PREVIEW_BINARY) {
        vbe_draw_text(x + 10, content_y + 10, "[Binary File - No Preview]", tc()->body_text_ina, 1);
    }
}

void ex_render_statusbar(ExExplorerState *ex, uint32_t *fb, int fb_w, int fb_h, int x, int y, int w, int h) {
    /* PICK MODE: Explorer is doubling as the Open/Save dialog, and the bar says so -- Enter
     * accepts, Esc cancels, and the typed name is visible. A picker that looks identical to the
     * file manager with no visible contract is how users get stuck. */
    if (explorer_pick_active()) {
        /* Draw at the WINDOW's y, not at fb_h - sb: explorer_render is called with window-relative
         * coordinates, so "fb_h - sb" put this bar behind the taskbar at the bottom of the SCREEN
         * and the picker looked like it had no contract at all. */
        int sb = h > 0 ? h : ex_statusbar_h();
        int sy = y;
        vbe_fill_rect(x, sy, w, sb, tc()->select_bg);
        char line[320];
        snprintf(line, sizeof line, "%s  %s  ·  Enter accepts  ·  Esc cancels%s%s",
                 explorer_pick_save_mode() ? "Save As" : "Open",
                 ex->current_path,
                 explorer_pick_typed()[0] ? "  ·  name: " : "",
                 explorer_pick_typed());
        vbe_draw_text(x + 10, sy + (sb - WUBU_FONT_INK_H) / 2, line, tc()->select_text, 1);
        return;
    }
    (void)fb; (void)fb_w; (void)fb_h; (void)x; (void)h;

    int sb_y = fb_h - ex_statusbar_h();

    vbe_fill_rect(0, sb_y, fb_w, ex_statusbar_h(), tc()->taskbar_bg);
    vbe_hline(0, fb_w, sb_y, tc()->taskbar_border);

    /* Left: status text */
    vbe_draw_text(10, sb_y + (ex_statusbar_h() - 8) / 2, ex->status_text[0] ? ex->status_text : "Ready", tc()->body_text, 1);

    /* In a library the count is a MERGED count, so the bar names the library: a merged list that looks
     * like one folder is the lie this whole feature exists to avoid. */
    char lib_line[160];
    ex_library_status(ex, lib_line, sizeof lib_line);
    if (lib_line[0])
        vbe_draw_text(10 + 120, sb_y + (ex_statusbar_h() - 8) / 2, lib_line, tc()->select_bg, 1);

    /* Center: item count and total size */
    char count_str[128];
    if (ex->selection_count > 0) {
        snprintf(count_str, sizeof(count_str), "%d of %d items selected, %lu bytes",
                 ex->selection_count, ex->status_file_count, (unsigned long)ex->status_total_size);
    } else {
        snprintf(count_str, sizeof(count_str), "%d items, %lu bytes", ex->status_file_count, (unsigned long)ex->status_total_size);
    }
    int count_x = (fb_w - vbe_text_width(count_str, 1)) / 2;
    vbe_draw_text(count_x, sb_y + (ex_statusbar_h() - 8) / 2, count_str, tc()->body_text, 1);

    /* Right: view mode */
    const char *view_names[] = {"Details", "Icons", "List", "Tiles"};
    char view_str[64];
    snprintf(view_str, sizeof(view_str), "%s View", view_names[ex->view_mode]);
    vbe_draw_text(fb_w - 10 - vbe_text_width(view_str, 1), sb_y + (ex_statusbar_h() - 8) / 2, view_str, tc()->body_text, 1);
}

/* Item -> action master, by NAME. Kept at file scope so the input/render split and the test all read
 * ONE table: a menu row and its art cannot drift apart. */
static const char *const EX_CTX_ICONS[EX_CTX_ITEMS] = {
    "open", "open_with", "cut", "copy", "paste", "delete", "rename", "properties"
};

const char *ex_ctx_icon_name(int item) {
    if (item < 0 || item >= EX_CTX_ITEMS) return NULL;
    return EX_CTX_ICONS[item];
}

void ex_render_context_menu(ExExplorerState *ex, uint32_t *fb, int fb_w, int fb_h) {
    (void)fb; (void)fb_w; (void)fb_h;

    if (ex->context_menu_x < 0) return;

    const char *items[] = {"Open", "Open With...", "Cut", "Copy", "Paste", "Delete", "Rename", "Properties"};

    const int n_items = EX_CTX_ITEMS;
    int item_h = WUBU_METRIC_ROW_H;
    /* Width covers icon + gap + the longest label ("Properties", "Open With..."): at 180 the labels
     * were clipped once the icons went in. Measured on screen, not guessed. */
    int menu_w = 216;
    /* 8 items PLUS one separator row inserted before Delete. */
    int menu_h = (n_items + 1) * item_h + 4;
    int menu_x = ex->context_menu_x;
    int menu_y = ex->context_menu_y;

    /* Ensure on screen */
    if (menu_x + menu_w > fb_w) menu_x = fb_w - menu_w;
    if (menu_y + menu_h > fb_h - ex_statusbar_h()) menu_y = fb_h - ex_statusbar_h() - menu_h;

    /* Shadow */
    vbe_shade_rect(menu_x + 2, menu_y + 2, menu_w, menu_h);

    /* Background */
    if (th()->rounded_buttons) {
        vbe_fill_rect_rounded(menu_x, menu_y, menu_w, menu_h, 4, tc()->startmenu_bg);
        vbe_rect_rounded(menu_x, menu_y, menu_w, menu_h, 4, tc()->border_dark);
    } else {
        vbe_fill_rect(menu_x, menu_y, menu_w, menu_h, tc()->startmenu_bg);
        vbe_3d_raised_colors(menu_x, menu_y, menu_w, menu_h,
                            tc()->border_light, tc()->border_face, tc()->border_dark, tc()->border_darkest);
    }

    for (int i = 0; i < n_items; i++) {
        int iy = menu_y + 2 + i * item_h;
        /* Separator after Paste */
        /* Separator BEFORE Delete. Its row comes from the SAME function the hit-test
         * inverts (ex_ctx_item_row), so drawing and clicking cannot drift apart --
         * previously this offset was computed here and separately in the input path,
         * which is exactly how the menu shipped unclickable. */
        if (i == EX_CTX_SEPARATOR_ROW) {
            int sep_iy = menu_y + 2 + EX_CTX_SEPARATOR_ROW * item_h;
            vbe_hline(menu_x + 8, menu_x + menu_w - 8, sep_iy + item_h / 2, tc()->border_dark);
        }
        int row = ex_ctx_item_row(i);
        if (row >= 0) {
            int iy = menu_y + 2 + row * item_h;
            /* The action masters are addressed by NAME (an ordinal silently changes meaning when art is
             * added). A miss draws nothing rather than the wrong glyph, and the icon gate covers the
             * names, so a menu row cannot quietly lose its art. */
            int isz = wubu_action_icon_size();
            const unsigned char *mask = NULL;
            if (i < EX_CTX_ITEMS) {
                int ai = wubu_action_lookup(EX_CTX_ICONS[i]);
                if (ai != WUBU_ACTION_UNKNOWN) mask = wubu_action_mask(ai);
            }
            int text_x = menu_x + 12;
            if (mask) {
                chrome_icon_draw_mask(mask, menu_x + 8, iy + (item_h - isz) / 2, isz, isz,
                                      tc()->startmenu_text);
                text_x = menu_x + 8 + isz + 6;
            }
            vbe_draw_text(text_x, iy + (item_h - 8) / 2, items[i], tc()->startmenu_text, 1);
        }
    }
}

/* -- Main render entry point --------------------------------------- */

/* The tab strip. Extraction, not decoration: this is the seam a test can drive without a
 * WM window (explorer_render returns early unless the explorer is open), and it keeps the
 * drawing next to the explorer_tab_rect() it hit-tests against. */
void ex_render_tabs(ExExplorerState *ex, int fb_w, int y, int h) {
    if (!ex || ex->tab_count <= 0) return;
    for (int i = 0; i < ex->tab_count; i++) {
        int tx, tw;
        if (!explorer_tab_rect(i, fb_w, &tx, &tw)) continue;
        bool active = (i == ex->tab_active);
        vbe_fill_rect(tx, y, tw - 2, h, active ? tc()->select_bg : tc()->win_face);
        vbe_hline(tx, tx + tw - 3, y + h - 1,
                  active ? tc()->select_bg : tc()->border_dark);
        const char *p = ex->tabs[i].path;
        const char *base = strrchr(p, '/');
        base = (base && base[1]) ? base + 1 : p;
        vbe_draw_text(tx + 6, y + 8, base, active ? tc()->select_text : tc()->icon_text, 1);
    }
}

void explorer_render(uint32_t *fb, int fb_w, int fb_h) {
    ExExplorerState *ex = &g_explorer;
    if (!explorer_is_open()) return;

    int tree_x = 0;
    int tab_y = ex_breadcrumb_h() + (ex->toolbar_visible ? ex_toolbar_h() : 0);
    int tree_y = ex_content_top();          /* breadcrumb + toolbar + tab strip, one owner */
    int tree_w = ex->tree_w;
    int list_x = tree_x + tree_w;
    int list_y = tree_y;
    int list_w = ex->preview_visible ? (fb_w - tree_w - ex->preview_w) : (fb_w - tree_w);
    int list_h = fb_h - tree_y - ex_statusbar_h();
    int preview_x = list_x + list_w;

    ex_render_breadcrumbs(ex, fb, fb_w, fb_h, tree_x, 0, fb_w, ex_breadcrumb_h());

    if (ex->toolbar_visible) {
        ex_render_toolbar(ex, fb, fb_w, fb_h, tree_x, ex_breadcrumb_h(), fb_w, ex_toolbar_h());
    }

    ex_render_tabs(ex, fb_w, tab_y, ex_tab_h());

    /* The library shortcuts sit at the top of the nav pane, where Windows puts them, and the folder
     * tree starts below them -- same block height in the renderer and the hit-test. */
    int lib_h = ex_library_block_h();
    ex_render_library_shortcuts(ex, fb, fb_w, fb_h, tree_x, tree_y, tree_w, &lib_h);
    ex_render_tree(ex, fb, fb_w, fb_h, tree_x, tree_y + lib_h, tree_w, list_h - lib_h);
    ex_render_file_list(ex, fb, fb_w, fb_h, list_x, list_y, list_w, list_h);

    if (ex->preview_visible) {
        ex_render_preview(ex, fb, fb_w, fb_h, preview_x, list_y, ex->preview_w, list_h);
    }

    ex_render_statusbar(ex, fb, fb_w, fb_h, 0, fb_h - ex_statusbar_h(), fb_w, ex_statusbar_h());
    ex_render_context_menu(ex, fb, fb_w, fb_h);
}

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
static void draw_in_column(int x, int y, const char *text, int col_w, uint32_t ink)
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

void ex_render_file_list(ExExplorerState *ex, uint32_t *fb, int fb_w, int fb_h, int x, int y, int w, int h) {
    /* One sync per frame: the list below is drawn from the filtered view, and the search field's
     * keystroke only marks it dirty. */
    ex_view_sync(ex);
    (void)fb; (void)fb_w; (void)fb_h;

    vbe_fill_rect(x, y, w, h, tc()->win_face);

    if (ex->view_mode == EX_VIEW_DETAILS) {
        /* Column headers */
        /* The columns that fit, decided once: header and rows read the same list, so a column cannot
         * be labelled in one place and drawn in another. */
        int disp_idx[8], disp_w[8], ndisp = 0;
        {
            int others[8], other_idx[8], n_others = 0;
            for (int i = 1; i < ex->column_count && i < 8; i++) {
                if (!ex->columns[i].visible) continue;
                others[n_others] = ex->columns[i].width;
                other_idx[n_others] = i;
                n_others++;
            }
            int name_w = ex->columns[0].width;
            int shown = ex_fit_columns(w, EX_COLUMN_NAME_MIN, others, n_others, &name_w);
            ex->columns[0].width = name_w;
            disp_idx[ndisp] = 0; disp_w[ndisp] = name_w; ndisp++;
            for (int k = 0; k < shown; k++) { disp_idx[ndisp] = other_idx[k]; disp_w[ndisp] = others[k]; ndisp++; }
        }

        int col_x = x;
        for (int d = 0; d < ndisp; d++) {
            int i = disp_idx[d];
            vbe_fill_rect(col_x, y, disp_w[d], ex_title_h(), tc()->win_title_inactive);
            vbe_3d_raised_colors(col_x, y, disp_w[d], ex_title_h(),
                                tc()->border_light, tc()->border_face, tc()->border_dark, tc()->border_darkest);
            draw_in_column(col_x + 6, y + (ex_title_h() - 8) / 2, ex->columns[i].name, disp_w[d], tc()->body_text);
            col_x += disp_w[d];
            vbe_vline(col_x - 1, y, y + h, tc()->border_dark);
        }

        /* Entries */
        int row_h = ex_row_h();
        /* SCROLL: the list offset is in pixels (Microsoft's ScrollViewer model, same as the Control Panel's
         * sidebar), and rows are painted from the first one that is at least partly visible. Before this the
         * list was always drawn from entry 0, so anything past the pane simply did not exist. */
        ex->list_view_h = h - ex_title_h();
        int max_rows = (h - ex_title_h()) / row_h + 1;
        int skip = row_h > 0 ? ex->list_scroll_y / row_h : 0;
        int row_y = y + ex_title_h() - (row_h > 0 ? ex->list_scroll_y % row_h : 0);

        /* Rows come from the filtered view: the search field decides what the list SHOWS, and the
         * hit-test reads the same array, so a click cannot land on an undrawn entry. */
        for (int r = skip; r < ex_view_count(ex) && r < skip + max_rows; r++) {
            int i = ex_view_entry(ex, r);
            if (i < 0) break;
            ExEntry *entry = &ex->entries[i];
            if (entry->hidden && !ex->show_hidden) continue;

            int col_x2 = x;
            for (int d = 0; d < ndisp; d++) {
                int c = disp_idx[d];
                int col_w = disp_w[d];

                if (entry->is_selected || i == ex->focus_idx) {
                    vbe_fill_rect(col_x2, row_y, col_w, row_h, tc()->select_bg);
                }

                if (c == 0) { /* Name with the TYPE's icon */
                    /* A glyph per file type, not a tinted square: every row used to be
                     * the same 16 px block in the entry's colour, so a .c file, a .png
                     * and a folder were one icon in three tints. One owner decides the
                     * glyph (file_type_icons.c); it draws with the chrome's own blit. */
                    int ix = col_x2 + 4, iy = row_y + (row_h - 16) / 2;
                    wubu_file_icon_draw(entry->name, entry->type == EX_ENTRY_DIR || entry->type == EX_ENTRY_DRIVE,
                                        ix, iy, 16, 16,
                                        entry->is_selected ? tc()->select_text : tc()->icon_text);
                    vbe_draw_text(col_x2 + 24, row_y + (row_h - 8) / 2, entry->name, entry->is_selected ? tc()->select_text : tc()->icon_text, 1);
                } else if (c == 1) { /* Size */
                    char size_str[32];
                    explorer_format_size(entry->size, size_str, sizeof(size_str));
                    draw_in_column(col_x2 + 6, row_y + (row_h - 8) / 2, size_str, col_w,
                                   entry->is_selected ? tc()->select_text : tc()->icon_text);
                } else if (c == 2) { /* Type */
                    draw_in_column(col_x2 + 6, row_y + (row_h - 8) / 2, entry->type_str, col_w,
                                   entry->is_selected ? tc()->select_text : tc()->icon_text);
                } else if (c == 3) { /* Date */
                    char date_str[64];
                    explorer_format_time(entry->modified, date_str, sizeof(date_str));
                    draw_in_column(col_x2 + 6, row_y + (row_h - 8) / 2, date_str, col_w,
                                   entry->is_selected ? tc()->select_text : tc()->icon_text);
                }

                col_x2 += col_w;
            }
            row_y += row_h;
        }
        /* Windows says so out loud: an unlabelled blank pane looks like a failure to load. */
        if (ex_view_count(ex) == 0) {
            const char *msg = "This folder is empty";
            int tw = vbe_text_width(msg, 1);
            int view_mid = (ex->list_view_h > 0 ? ex->list_view_h : ex_row_h() * 2) / 2;   /* no bare 40 */
            vbe_draw_text(x + (w - tw) / 2, y + ex_title_h() + view_mid, msg, tc()->body_text, 1);
        }

        /* list scrollbar thumb, over the right edge of the list pane */
        {
            WubuScroll s = { .content = ex_view_count(ex) * row_h, .view = ex->list_view_h,
                             .offset = ex->list_scroll_y };
            if (wubu_scroll_max(&s) > 0) {
                int tl = 0, tp = 0;
                wubu_scroll_thumb(&s, ex->list_view_h, &tl, &tp);
                vbe_fill_rect(x + w - WUBU_SCROLL_THUMB_W - 2, y + ex_title_h() + tp,
                              WUBU_SCROLL_THUMB_W, tl, tc()->scroll_thumb);
            }
        }
    } else if (ex->view_mode == EX_VIEW_ICONS) {
        /* Large icons grid */
        int icon_w = EX_ICON_SIZE;
        int icon_h = EX_ICON_SIZE;
        int cell_w = icon_w + 16;
        int cell_h = icon_h + 24;
        int cols = w / cell_w;
        if (cols < 1) cols = 1;
        int start_x = x + (w - cols * cell_w) / 2;
        int cur_x = start_x;
        int cur_y = y + 10 - ex->list_scroll_y;   /* the icon grid scrolls with the same offset */

        for (int r = 0; r < ex_view_count(ex); r++) {
            int i = ex_view_entry(ex, r);
            if (i < 0) break;
            ExEntry *entry = &ex->entries[i];
            if (entry->hidden && !ex->show_hidden) continue;

            bool selected = entry->is_selected || i == ex->focus_idx;
            if (selected) {
                vbe_fill_rect(cur_x, cur_y, cell_w, cell_h, tc()->select_bg);
            }

            /* Icon */
            vbe_fill_rect(cur_x + 8, cur_y + 4, icon_w, icon_h, entry->icon_color);
            vbe_rect(cur_x + 8, cur_y + 4, icon_w, icon_h, tc()->icon_border);

            /* Name */
            vbe_draw_text(cur_x + (cell_w - vbe_text_width(entry->name, 1)) / 2,
                         cur_y + icon_h + 8, entry->name,
                         selected ? tc()->select_text : tc()->icon_text, 1);

            cur_x += cell_w;
            if (cur_x + cell_w > x + w - 10) {
                cur_x = start_x;
                cur_y += cell_h;
            }
        }
    } else if (ex->view_mode == EX_VIEW_LIST) {
        /* Small icons, single column */
        int row_h = WUBU_METRIC_ROW_H;
        int row_y = y + 4;

        for (int r = 0; r < ex_view_count(ex); r++) {
            int i = ex_view_entry(ex, r);
            if (i < 0) break;
            ExEntry *entry = &ex->entries[i];
            if (entry->hidden && !ex->show_hidden) continue;

            bool selected = entry->is_selected || i == ex->focus_idx;
            if (selected) {
                vbe_fill_rect(x + 2, row_y, w - 4, row_h, tc()->select_bg);
            }

            vbe_fill_rect(x + 4, row_y + (row_h - 16) / 2, 16, 16, entry->icon_color);
            vbe_rect(x + 4, row_y + (row_h - 16) / 2, 16, 16, tc()->icon_border);
            vbe_draw_text(x + 24, row_y + (row_h - 8) / 2, entry->name, selected ? tc()->select_text : tc()->icon_text, 1);

            row_y += row_h;
            if (row_y + row_h > y + h) break;
        }
    } else if (ex->view_mode == EX_VIEW_TILES) {
        /* Medium icons with metadata */
        int tile_w = 180;
        int tile_h = 90;
        int cols = w / tile_w;
        if (cols < 1) cols = 1;
        int cur_x = x + 10;
        int cur_y = y + 10;

        for (int r = 0; r < ex_view_count(ex); r++) {
            int i = ex_view_entry(ex, r);
            if (i < 0) break;
            ExEntry *entry = &ex->entries[i];
            if (entry->hidden && !ex->show_hidden) continue;

            bool selected = entry->is_selected || i == ex->focus_idx;
            if (selected) {
                vbe_fill_rect(cur_x, cur_y, tile_w, tile_h, tc()->select_bg);
            }

            vbe_3d_raised_colors(cur_x, cur_y, tile_w, tile_h,
                                tc()->border_light, tc()->border_face, tc()->border_dark, tc()->border_darkest);

            vbe_fill_rect(cur_x + 8, cur_y + 8, 48, 48, entry->icon_color);
            vbe_rect(cur_x + 8, cur_y + 8, 48, 48, tc()->icon_border);

            vbe_draw_text(cur_x + 60, cur_y + 10, entry->name, selected ? tc()->select_text : tc()->icon_text, 1);

            char size_str[32];
            explorer_format_size(entry->size, size_str, sizeof(size_str));
            vbe_draw_text(cur_x + 60, cur_y + 26, size_str, selected ? tc()->select_text : tc()->body_text_ina, 1);

            char date_str[64];
            explorer_format_time(entry->modified, date_str, sizeof(date_str));
            vbe_draw_text(cur_x + 60, cur_y + 38, date_str, selected ? tc()->select_text : tc()->body_text_ina, 1);

            vbe_draw_text(cur_x + 60, cur_y + 50, entry->type_str, selected ? tc()->select_text : tc()->body_text_ina, 1);

            cur_x += tile_w + 10;
            if (cur_x + tile_w > x + w - 10) {
                cur_x = x + 10;
                cur_y += tile_h + 10;
            }
        }
    }
}
