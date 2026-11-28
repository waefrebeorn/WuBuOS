/* explorer_internal.h  --  Internal helpers shared by explorer sub-modules */

#ifndef WUBU_DOSGUI_EXPLORER_INTERNAL_H
#define WUBU_DOSGUI_EXPLORER_INTERNAL_H

#include "wubu_gui_metrics.h"
#include "../egojar.h"
#include "explorer.h"

/* The tab strip, drawn from explorer_render() and drivable by a test without a WM window. */
void ex_render_tabs(ExExplorerState *ex, int fb_w, int y, int h);
#include "wubu_theme.h"
#include <stdint.h>
#include <string.h>
#include <time.h>
#include <dirent.h>
#include <libgen.h>

/* -- Safe String Macros (shared across all explorer files) ---------- */

#ifndef WUBU_STRCPY
#define WUBU_STRCPY(dst, src, dst_size) \
    do { \
        if (dst_size > 0) { \
            strncpy((dst), (src), (dst_size) - 1); \
            (dst)[(dst_size) - 1] = '\0'; \
        } \
    } while (0)
#endif

#ifndef WUBU_SNPRINTF
#define WUBU_SNPRINTF(dst, dst_size, fmt, ...) \
    do { \
        if (dst_size > 0) { \
            snprintf((dst), (dst_size), (fmt), __VA_ARGS__); \
            (dst)[(dst_size) - 1] = '\0'; \
        } \
    } while (0)
#endif

#ifndef WUBU_STRLCAT
#define WUBU_STRLCAT(dst, src, dst_size) \
    do { \
        size_t _dst_len = strlen(dst); \
        size_t _src_len = strlen(src); \
        if (_dst_len + _src_len + 1 <= dst_size) { \
            memcpy((dst) + _dst_len, (src), _src_len + 1); \
        } else if (_dst_len < dst_size) { \
            size_t _avail = (dst_size) - _dst_len - 1; \
            memcpy((dst) + _dst_len, (src), _avail); \
            (dst)[(dst_size) - 1] = '\0'; \
        } \
    } while (0)
#endif

/* -- Internal helpers exposed for sub-modules ---------------------- */

/* -- Tree scan + breadcrumb + history + context-menu helpers -------- */
/* (extracted from explorer.c into explorer_tree.c) */
void ex_scan_directory(const char *path);
void ex_tree_scan(ExTreeNode *node);
void ex_add_to_history(ExExplorerState *ex, const char *path);
/* Context-menu geometry -- SHARED by the renderer and the hit-test so they cannot
 * drift apart (a drifted menu is unclickable, which is how it shipped broken).
 * Rows: 0..4 Open/Open With.../Cut/Copy/Paste, 5 separator, 6..8 Delete/Rename/Props. */
#define EX_CTX_ITEMS          8   /* item LABELS */
#define EX_CTX_ROWS           9   /* labels + one separator row before Delete */
#define EX_CTX_SEPARATOR_ROW  5   /* slot that is NOT an item */
#define EX_CTX_ITEM_H         24
#define EX_CTX_MENU_W         180

void ex_show_context_menu(ExExplorerState *ex, int mx, int my, int entry_idx);

/* Open a file with its associated program (W-CODE today). Implemented in apps.c.
 *
 * The POINTER ITSELF is weak, which is what makes an undefined reference resolve to
 * NULL instead of a link error -- declaring the function weak would not have done it,
 * because these call sites take the address and a weak function still needs a body at
 * link time in a non-PIE build. Same technique as desktop_stubs.c and the petdex hook. */
__attribute__((weak)) void (*const ex_launch_with_wcode)(const char *path);
void ex_hide_context_menu(ExExplorerState *ex);
void explorer_update_drive_list(void);

/* Update breadcrumbs (called by zip module after populating entries) */
void ex_update_breadcrumbs(ExExplorerState *ex);

/* explorer_library.c */
int  ex_load_library(ExExplorerState *ex, int lib_id);
int  ex_library_block_h(void);
void ex_library_status(ExExplorerState *ex, char *out, size_t cap);
void ex_render_library_shortcuts(ExExplorerState *ex, uint32_t *fb, int fb_w, int fb_h,
                                 int x, int y, int w, int *drawn_h);
int  ex_hit_library_shortcut(ExExplorerState *ex, int tree_y, int mx, int my);

/* -- Global state (defined in explorer.c) ------------------- */
extern ExExplorerState g_explorer;
extern ExExplorerState *g_sort_ctx;

/* -- Shared input/find state (defined in explorer.c, used by
 *     explorer_input.c) ------------------------------------- */
extern bool g_shift_pressed;
extern bool g_ctrl_pressed;

/* One implementation of "contains, ignoring case" -- shared by the search field and every other
 * matcher in the shell. Declared in explorer.h; the find-next modal that also used it is gone:
 * the toolbar field filters the list, which is what Windows does. */
int str_contains_nocase(const char *haystack, const char *needle);

/* -- 9P/Styx filesystem backend (implemented in explorer_fs.c) --
 * Thin shim mapping POSIX-style ops onto the Styx 9P filesystem (styxfs_*). */
int ex_9p_stat(const char *path, struct stat *st);
/* file metadata extraction (explorer_info.c) */
void ex_get_file_info(const char *path, ExEntry *entry);
int ex_9p_mkdir(const char *path, mode_t mode);
int ex_9p_unlink(const char *path);
int ex_9p_rename(const char *oldpath, const char *newpath);
int ex_9p_open(const char *path, int flags);
ssize_t ex_9p_read(int fd, void *buf, size_t count);
ssize_t ex_9p_write(int fd, const void *buf, size_t count);
int ex_9p_close(int fd);

/* whole-file read through the namespace (prefers the 9P callbacks' store) */
int ex_9p_read_file(const char *path, unsigned char **out, size_t *out_len);
int ex_9p_readdir(const char *path, struct dirent ***entries);
DIR *ex_9p_opendir(const char *path);

/* -- File-operation workers (implemented in explorer_fsops.c) -- */
void ex_handle_file_op(ExExplorerState *ex);

/* -- Tree subsystem + shared entry helpers (explorer_tree.c) ----
 * Declared non-static so every submodule links the SAME implementation
 * (no duplicated copies across fs/fsops/zip/render/drives). */
const char *ex_get_extension(const char *filename);
int  ex_strcasecmp(const char *a, const char *b);
void ex_sort_entries(ExExplorerState *ex);
int  ex_file_compare(const void *a, const void *b);
void ex_populate_tree(ExTreeNode *node, const char *path);
ExTreeNode *ex_tree_find(ExTreeNode *root, const char *path);
void ex_tree_free(ExTreeNode *node);

/* -- Theme helpers (static inline — zero overhead, no symbol clash) -- */
static inline const WubuThemeColors *tc(void) { return wubu_theme_colors(); }
static inline const WubuTheme *th(void) { return wubu_theme_get(); }
static inline int ex_row_h(void) { return WUBU_METRIC_ROW_H; }
static inline int ex_tree_indent(void) { return EX_TREE_INDENT; }

/* Tree row cells: expander, icon, label. The expander used to be drawn AT node_x with no reserved width,
 * so its glyph ran into the icon -- the overlap visible on screen. */
#define EX_TREE_ARROW_X   2
#define EX_TREE_ICON_X   18
#define EX_TREE_TEXT_X   42
static inline int ex_title_h(void) { return WUBU_METRIC_TITLEBAR_H; }
static inline int ex_toolbar_h(void) { return EX_TOOLBAR_H; }
static inline int ex_breadcrumb_h(void) { return EX_BREADCRUMB_H; }
static inline int ex_statusbar_h(void) { return EX_STATUSBAR_H; }
static inline int ex_border_w(void) { return th()->rounded_buttons ? 3 : 2; }

/* -- Safe dirname wrapper (shared) --------------------------------- */
static inline void ex_dirname_safe(const char *path, char *out, size_t out_size) {
    if (!path || !out || out_size == 0) return;
    char copy[EX_MAX_PATH];
    strncpy(copy, path, sizeof(copy) - 1);
    copy[sizeof(copy) - 1] = '\0';
    char *d = dirname(copy);
    WUBU_STRCPY(out, d, out_size);
}

/* -- Render layer (implemented in explorer_render.c) -------- */
void ex_render_tree(ExExplorerState *ex, uint32_t *fb, int fb_w, int fb_h, int x, int y, int w, int h);
void ex_render_breadcrumbs(ExExplorerState *ex, uint32_t *fb, int fb_w, int fb_h, int x, int y, int w, int h);
/* Segment geometry shared by that renderer and the click handler. */
bool ex_breadcrumb_segment_rect(const ExExplorerState *ex, int i,
                               int origin_x, int origin_y, int *out_x, int *out_y, int *out_w);
void ex_render_toolbar(ExExplorerState *ex, uint32_t *fb, int fb_w, int fb_h, int x, int y, int w, int h);
void ex_render_file_list(ExExplorerState *ex, uint32_t *fb, int fb_w, int fb_h, int x, int y, int w, int h);
void ex_render_preview(ExExplorerState *ex, uint32_t *fb, int fb_w, int fb_h, int x, int y, int w, int h);
void ex_render_statusbar(ExExplorerState *ex, uint32_t *fb, int fb_w, int fb_h, int x, int y, int w, int h);
void ex_render_context_menu(ExExplorerState *ex, uint32_t *fb, int fb_w, int fb_h);

/* Menu bar (File / Edit / View): text titles with dropdowns, dispatching to the existing explorer APIs. */
int  ex_menubar_count(void);
const char *ex_menubar_title(int i);
bool ex_menubar_title_rect(int i, int x, int y, int h, int *bx, int *by, int *bw, int *bh);
bool ex_menubar_item_rect(const ExExplorerState *ex, int menu, int item, int x, int y, int h,
                          int *bx, int *by, int *bw, int *bh);
void ex_render_menubar(ExExplorerState *ex, int x, int y, int w, int h);
int  ex_menubar_hit_title(int x, int y, int h, int mx, int my);
int  ex_menubar_hit_item(const ExExplorerState *ex, int x, int y, int h, int mx, int my);
void ex_menubar_dispatch(ExExplorerState *ex, int menu, int item);

/* Action-master name for a context-menu item, or NULL. One table serves render, input and test. */
const char *ex_ctx_icon_name(int item);

/* Pure layout: how many of the columns AFTER Name fit in `avail`, and how wide Name may be. */
int ex_fit_columns(int avail, int name_min, const int *others, int n_others, int *name_w_out);

/* Draw `text` inside `col_w`, with ".." when it does not fit: a label never bleeds past its column. */
void draw_in_column(int x, int y, const char *text, int col_w, uint32_t ink);

#endif /* WUBU_DOSGUI_EXPLORER_INTERNAL_H */