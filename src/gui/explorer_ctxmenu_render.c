/* explorer_ctxmenu_render.c -- the Explorer's file context menu: its items and their action icons.
 *
 * Split out of explorer_render.c when that file crossed the line budget; one concern per file. The item
 * list and the icon table live together so a row and its art cannot drift apart, and ex_ctx_icon_name()
 * is what the tests assert against.
 */
#include "wubu_gui_metrics.h"
#include "wubu_tokens.h"
#include "explorer_internal.h"
#include "icons/wubu_action_icons.h"
#include "shell/window_chrome.h"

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
            vbe_draw_text(text_x, iy + (item_h - WUBU_FONT_INK_H) / 2, items[i], tc()->startmenu_text, 1);
        }
    }
}
