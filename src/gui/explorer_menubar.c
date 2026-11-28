/* explorer_menubar.c -- a real menu bar for the Explorer (File / Edit / View), not a row of buttons.
 *
 * Reported from the screen: "the file bar menu is a bunch of big dumb buttons not a menu bar". The old
 * strip drew five 76-px cells with vbe_3d_raised_colors, so every command looked like a bevelled block.
 * A menu bar is text, a hover wash, and a dropdown -- and the dropdown reuses the SAME icon masters and
 * quiet panel style as the file context menu, so the two menus read as one application.
 *
 * Every item dispatches to an API that already exists (explorer_new_folder, explorer_cut, ...): this is a
 * second way IN, never a second implementation.
 */
#include "wubu_gui_metrics.h"
#include "wubu_tokens.h"
#include "explorer_internal.h"
#include "icons/wubu_action_icons.h"
#include "shell/window_chrome.h"
#include <string.h>

enum {
    MB_FILE = 0, MB_EDIT, MB_VIEW, MB_COUNT
};

static const char *const MB_TITLES[MB_COUNT] = { "File", "Edit", "View" };

/* Menu commands. The action ids are what input dispatches on, so an item cannot be drawn without a
 * behaviour behind it. */
enum {
    MB_ACT_NONE = 0,
    MB_ACT_NEW_FOLDER, MB_ACT_OPEN, MB_ACT_RENAME, MB_ACT_DELETE, MB_ACT_PROPERTIES,
    MB_ACT_CUT, MB_ACT_COPY, MB_ACT_PASTE,
    MB_ACT_VIEW_DETAILS, MB_ACT_VIEW_ICONS, MB_ACT_VIEW_LIST, MB_ACT_VIEW_TILES,
    MB_ACT_PREVIEW, MB_ACT_REFRESH
};

typedef struct { const char *label; int action; const char *icon; } MbItem;

static const MbItem MB_FILE_ITEMS[] = {
    { "New folder", MB_ACT_NEW_FOLDER, "new_folder" },
    { "Open",       MB_ACT_OPEN,       "open" },
    { "Rename",     MB_ACT_RENAME,     "rename" },
    { "Delete",     MB_ACT_DELETE,     "delete" },
    { "Properties", MB_ACT_PROPERTIES, "properties" },
};
static const MbItem MB_EDIT_ITEMS[] = {
    { "Cut",   MB_ACT_CUT,   "cut" },
    { "Copy",  MB_ACT_COPY,  "copy" },
    { "Paste", MB_ACT_PASTE, "paste" },
};
static const MbItem MB_VIEW_ITEMS[] = {
    { "Details",      MB_ACT_VIEW_DETAILS, "view" },
    { "Icons",        MB_ACT_VIEW_ICONS,   "view" },
    { "List",         MB_ACT_VIEW_LIST,    "view" },
    { "Tiles",        MB_ACT_VIEW_TILES,   "view" },
    { "Preview pane", MB_ACT_PREVIEW,      NULL },
    { "Refresh",      MB_ACT_REFRESH,      "refresh" },
};

static const MbItem *mb_items(int menu, int *n)
{
    switch (menu) {
    case MB_FILE: *n = (int)(sizeof MB_FILE_ITEMS / sizeof MB_FILE_ITEMS[0]); return MB_FILE_ITEMS;
    case MB_EDIT: *n = (int)(sizeof MB_EDIT_ITEMS / sizeof MB_EDIT_ITEMS[0]); return MB_EDIT_ITEMS;
    case MB_VIEW: *n = (int)(sizeof MB_VIEW_ITEMS / sizeof MB_VIEW_ITEMS[0]); return MB_VIEW_ITEMS;
    default:      *n = 0; return NULL;
    }
}

int ex_menubar_count(void) { return MB_COUNT; }

const char *ex_menubar_title(int i)
{
    if (i < 0 || i >= MB_COUNT) return NULL;
    return MB_TITLES[i];
}

/* Title cells: text plus padding. No fixed pitch -- "File" and "Properties" are different words, and a
 * fixed pitch is what made the old strip look like a row of identical blocks. */
bool ex_menubar_title_rect(int i, int x, int y, int h, int *bx, int *by, int *bw, int *bh)
{
    if (i < 0 || i >= MB_COUNT) return false;
    /* A gap BETWEEN titles: cells that abut exactly read as one continuous strip, which is half of why
     * the old row of blocks looked like a single object. */
    int cx = x + WUBU_SPACE_SM;
    for (int k = 0; k < i; k++)
        cx += vbe_text_width(MB_TITLES[k], 1) + 2 * WUBU_SPACE_SM + WUBU_SPACE_2XS;
    if (bx) *bx = cx;
    if (by) *by = y + WUBU_SPACE_2XS;
    if (bw) *bw = vbe_text_width(MB_TITLES[i], 1) + 2 * WUBU_SPACE_SM;
    if (bh) *bh = h - 2 * WUBU_SPACE_2XS;
    return true;
}

static int mb_dropdown_w(int menu)
{
    int n = 0, widest = 0;
    const MbItem *it = mb_items(menu, &n);
    for (int i = 0; i < n; i++) {
        int w = vbe_text_width(it[i].label, 1) + WUBU_ICON_SM + 3 * WUBU_SPACE_SM;
        if (w > widest) widest = w;
    }
    return widest;
}

bool ex_menubar_item_rect(const ExExplorerState *ex, int menu, int item, int x, int y, int h,
                          int *bx, int *by, int *bw, int *bh)
{
    int n = 0;
    mb_items(menu, &n);
    if (item < 0 || item >= n) return false;
    int tx, ty, tw, th;
    if (!ex_menubar_title_rect(menu, x, y, h, &tx, &ty, &tw, &th)) return false;
    int row_h = WUBU_METRIC_ROW_H;
    if (bx) *bx = tx;
    if (by) *by = y + h + (item * row_h);
    if (bw) *bw = mb_dropdown_w(menu);
    if (bh) *bh = row_h;
    (void)ex;
    return true;
}

void ex_render_menubar(ExExplorerState *ex, int x, int y, int w, int h)
{
    for (int i = 0; i < MB_COUNT; i++) {
        int bx, by, bw, bh;
        if (!ex_menubar_title_rect(i, x, y, h, &bx, &by, &bw, &bh)) continue;
        bool open = (ex->menubar_open == i);
        if (open) {
            vbe_fill_rect_rounded(bx, by, bw, bh, WUBU_METRIC_RADIUS_CONTROL, tc()->startmenu_hover);
        }
        vbe_draw_text(bx + WUBU_SPACE_SM, by + (bh - WUBU_FONT_INK_H) / 2, MB_TITLES[i],
                      open ? tc()->select_text : tc()->btn_text, 1);
    }

    /* The open dropdown. Same quiet panel as the context menu: a border, a background, icons by name. */
    if (ex->menubar_open >= 0) {
        int menu = ex->menubar_open, n = 0;
        const MbItem *it = mb_items(menu, &n);
        int tx, ty, tw, th;
        ex_menubar_title_rect(menu, x, y, h, &tx, &ty, &tw, &th);
        int dw = mb_dropdown_w(menu);
        int dh = n * WUBU_METRIC_ROW_H + WUBU_SPACE_2XS;
        int dx = tx, dy = y + h;

        vbe_shade_rect(dx + 2, dy + 2, dw, dh);
        vbe_fill_rect_rounded(dx, dy, dw, dh, WUBU_METRIC_RADIUS_CONTROL, tc()->startmenu_bg);
        vbe_rect_rounded(dx, dy, dw, dh, WUBU_METRIC_RADIUS_CONTROL, tc()->border_face);

        int isz = wubu_action_icon_size();
        for (int i = 0; i < n; i++) {
            int iy = dy + WUBU_SPACE_2XS + i * WUBU_METRIC_ROW_H;
            const unsigned char *mask = NULL;
            if (it[i].icon) {
                int ai = wubu_action_lookup(it[i].icon);
                if (ai != WUBU_ACTION_UNKNOWN) mask = wubu_action_mask(ai);
            }
            int text_x = dx + WUBU_SPACE_SM;
            if (mask) {
                chrome_icon_draw_mask(mask, dx + WUBU_SPACE_XS, iy + (WUBU_METRIC_ROW_H - isz) / 2,
                                      isz, isz, tc()->startmenu_text);
                text_x = dx + WUBU_SPACE_XS + isz + WUBU_SPACE_SM;
            }
            vbe_draw_text(text_x, iy + (WUBU_METRIC_ROW_H - WUBU_FONT_INK_H) / 2, it[i].label,
                          tc()->startmenu_text, 1);
        }
    }
    (void)w;
}

/* Which menu title is under the pointer, or -1. */
int ex_menubar_hit_title(int x, int y, int h, int mx, int my)
{
    for (int i = 0; i < MB_COUNT; i++) {
        int bx, by, bw, bh;
        if (!ex_menubar_title_rect(i, x, y, h, &bx, &by, &bw, &bh)) continue;
        if (mx >= bx && mx < bx + bw && my >= by && my < by + bh) return i;
    }
    return -1;
}

/* Which item of the OPEN dropdown is under the pointer, or -1. */
int ex_menubar_hit_item(const ExExplorerState *ex, int x, int y, int h, int mx, int my)
{
    if (ex->menubar_open < 0) return -1;
    int n = 0;
    mb_items(ex->menubar_open, &n);
    for (int i = 0; i < n; i++) {
        int bx, by, bw, bh;
        if (!ex_menubar_item_rect(ex, ex->menubar_open, i, x, y, h, &bx, &by, &bw, &bh)) continue;
        if (mx >= bx && mx < bx + bw && my >= by && my < by + bh) return i;
    }
    return -1;
}

void ex_menubar_dispatch(ExExplorerState *ex, int menu, int item)
{
    int n = 0;
    const MbItem *it = mb_items(menu, &n);
    if (item < 0 || item >= n) return;
    int idx = ex->focus_idx;
    switch (it[item].action) {
    case MB_ACT_NEW_FOLDER: explorer_new_folder(); break;
    case MB_ACT_OPEN:       if (idx >= 0) explorer_open_entry(ex, idx); break;
    case MB_ACT_RENAME:     if (idx >= 0) explorer_rename(idx); break;
    case MB_ACT_DELETE:     if (idx >= 0) explorer_delete(false); break;
    case MB_ACT_PROPERTIES: if (idx >= 0) explorer_show_properties(idx); break;
    case MB_ACT_CUT:        explorer_cut(); break;
    case MB_ACT_COPY:       explorer_copy(); break;
    case MB_ACT_PASTE:      explorer_paste(); break;
    case MB_ACT_VIEW_DETAILS: explorer_set_view_mode(EX_VIEW_DETAILS); break;
    case MB_ACT_VIEW_ICONS:   explorer_set_view_mode(EX_VIEW_ICONS); break;
    case MB_ACT_VIEW_LIST:    explorer_set_view_mode(EX_VIEW_LIST); break;
    case MB_ACT_VIEW_TILES:   explorer_set_view_mode(EX_VIEW_TILES); break;
    case MB_ACT_PREVIEW:      ex->preview_visible = !ex->preview_visible; break;
    case MB_ACT_REFRESH:      explorer_refresh(); break;
    default: break;
    }
    ex->menubar_open = -1;
}
