/*
 * explorer.h  --  WuBuOS File Manager (Win98/XP Explorer Shell)
 *
 * Phase 5: Full-featured file manager with:
 *   - Tree view sidebar (folder hierarchy, expand/collapse)
 *   - Breadcrumbs address bar (clickable path segments)
 *   - File list view (Details, Icons, List, Tiles)
 *   - Preview pane (text, images, metadata)
 *   - File operations (Copy, Move, Delete, Rename, New Folder)
 *   - Context menus (Open, Properties, Cut, Copy, Paste, Delete, New)
 *   - Zip archive mount/browse (via libzip integration)
 *   - Multi-select (Shift/Ctrl click, rubber band)
 *   - Keyboard shortcuts (F2 rename, Delete, Ctrl+C/V/X, Enter open)
 *   - Column sorting (Name, Size, Type, Date Modified)
 *   - Drive/Volume list (from Styx/9P namespace)
 */

#ifndef WUBU_DOSGUI_EXPLORER_H
#define WUBU_DOSGUI_EXPLORER_H

#include "wubu_gui_metrics.h"

#include "../egojar.h"
#include <stdint.h>
#include <stdbool.h>
#include <time.h>

/* -- Limits ------------------------------------------------------- */

#define EX_MAX_PATH           4096
#define EX_MAX_ENTRIES        4096
#define EX_MAX_TREE_NODES     512
#define EX_MAX_COLUMNS        8
#define EX_MAX_SELECTION      256
#define EX_MAX_ZIP_ENTRIES    2048
#define EX_COLUMN_NAME_W      220
#define EX_COLUMN_NAME_MIN   120   /* below this the name is useless; other columns drop instead */
#define EX_COLUMN_SIZE_W      80
#define EX_COLUMN_TYPE_W      120
#define EX_COLUMN_DATE_W      140
#define EX_ICON_SIZE          WUBU_METRIC_CONTROL_H
#define EX_SMALL_ICON         16
#define EX_ROW_H              WUBU_METRIC_ROW_H /* was 22: off the 4px grid */
#define EX_TREE_INDENT        WUBU_METRIC_MARGIN_MD
#define EX_TREE_W             180   /* sidebar: content needs ~150; 220 left a 70 px dead gutter */
#define EX_PREVIEW_W          220   /* preview: "Type: File Folder" needs ~110; 280 was half empty */
#define EX_BREADCRUMB_H       28
#define EX_MAX_TABS           8
#define EX_TAB_H              30      /* the strip itself, always shown (Win11 has no tabless view) */
#define EX_TOOLBAR_H          36
#define EX_STATUSBAR_H        22

/* Include for pid_t */

/* -- View Modes --------------------------------------------------- */

typedef enum {
    EX_VIEW_DETAILS   = 0,  /* Columns: Name, Size, Type, Date */
    EX_VIEW_ICONS     = 1,  /* Large icons, grid layout */
    EX_VIEW_LIST      = 2,  /* Small icons, single column */
    EX_VIEW_TILES     = 3,  /* Medium icons with metadata below */
} ExViewMode;

/* -- Sort Columns ------------------------------------------------- */

typedef enum {
    EX_SORT_NAME      = 0,
    EX_SORT_SIZE      = 1,
    EX_SORT_TYPE      = 2,
    EX_SORT_DATE      = 3,
    EX_SORT_COUNT     = 4,
} ExSortColumn;

/* -- File Entry Types -------------------------------------------- */

typedef enum {
    EX_ENTRY_UNKNOWN  = 0,
    EX_ENTRY_FILE     = 1,
    EX_ENTRY_DIR      = 2,
    EX_ENTRY_SYMLINK  = 3,
    EX_ENTRY_DRIVE    = 4,     /* Root volume/mount point */
    EX_ENTRY_ZIP      = 5,     /* Zip archive (mountable) */
    EX_ENTRY_MOUNT    = 6,     /* Mounted network/device */
    EX_ENTRY_SPECIAL  = 7,     /* /dev, /proc, /sys, etc. */
} ExEntryType;

/* -- Tree Node (Sidebar Folder Hierarchy) ------------------------ */

typedef struct ExTreeNode ExTreeNode;

struct ExTreeNode {
    char            path[EX_MAX_PATH];
    char            display_name[256];
    ExTreeNode     *parent;
    ExTreeNode     *children;
    ExTreeNode     *next_sibling;
    ExTreeNode     *first_child;
    int             child_count;
    bool            expanded;
    bool            is_drive;        /* Root volume */
    bool            is_zip;          /* Zip archive root */
    bool            scanned;         /* Children populated */
    uint32_t        icon_color;      /* Fallback color */
};

/* -- File Entry (Main List View) --------------------------------- */

typedef struct {
    char            name[256];
    char            full_path[EX_MAX_PATH];
    ExEntryType     type;
    uint64_t        size;            /* Bytes (for files) */
    time_t          modified;        /* Last modified time */
    time_t          created;         /* Creation time */
    char            type_str[64];    /* "Text Document", "Folder", etc. */
    char            extension[16];   /* Lowercase, no dot */
    bool            hidden;
    bool            readonly;
    bool            is_selected;
    uint32_t        icon_color;      /* Fallback color */
    /* For zip entries */
    struct {
        int         zip_index;       /* Index in zip central directory */
        char        zip_path[EX_MAX_PATH]; /* Path to zip file */
    } zip_info;
} ExEntry;

/* -- Column Definition ------------------------------------------- */

typedef struct {
    char            name[32];
    int             width;
    int             min_width;
    ExSortColumn    sort_id;
    bool            visible;
    bool            resizable;
} ExColumn;

/* -- Preview Pane State ------------------------------------------ */

typedef enum {
    EX_PREVIEW_NONE      = 0,
    EX_PREVIEW_TEXT      = 1,
    EX_PREVIEW_IMAGE     = 2,
    EX_PREVIEW_METADATA  = 3,
    EX_PREVIEW_BINARY    = 4,
} ExPreviewType;

typedef struct {
    ExPreviewType   type;
    char            path[EX_MAX_PATH];
    char            text_buffer[8192];    /* For text preview */
    char            audio_info[64];       /* one line from wubu_preview_mp3_summary, or empty */
    int             text_lines;
    /* For image preview (stub - would use stb_image or similar) */
    int             img_w, img_h;
    uint32_t       *img_pixels;
    /* Metadata */
    uint64_t        file_size;
    time_t          modified;
    char            mime_type[64];
} ExPreviewState;

/* -- Selection Rubber Band --------------------------------------- */

typedef struct {
    bool    active;
    int     start_x, start_y;
    int     end_x, end_y;
} ExSelectionBand;

/* -- File Operation State ---------------------------------------- */

typedef enum {
    EX_OP_NONE    = 0,
    EX_OP_COPY    = 1,
    EX_OP_MOVE    = 2,
    EX_OP_DELETE  = 3,
} ExOpType;

typedef struct {
    ExOpType        type;
    int             count;
    char            paths[EX_MAX_SELECTION][EX_MAX_PATH];
    char            dest_path[EX_MAX_PATH];
    int             current_idx;
    uint64_t        total_bytes;
    uint64_t        copied_bytes;
    bool            in_progress;
    bool            error;
    char            error_msg[256];
    /* For async operation */
    pid_t           worker_pid;
    int             pipe_fd[2];
} ExFileOperation;

/* -- Main Explorer State ----------------------------------------- */

/* One tab's saved view. The ACTIVE tab is the live state in this struct; a tab is only
 * serialised here when you switch away from it. */
typedef struct {
    char                path[EX_MAX_PATH];
    ExViewMode          view_mode;
    ExSortColumn        sort_column;
    bool                sort_ascending;
    bool                used;
} ExTab;

/* -- Inline rename + properties dialog (explorer_rename.c, explorer_props.c) -----
 * Both are modal state machines owned by the explorer, not by the renderer: a test drives them
 * with no window, and the renderer only reads what they hold. */
typedef struct {
    bool                active;        /* the name field is open */
    int                 entry;         /* index into entries[] being renamed */
    char                buf[256];      /* the name being typed */
    int                 cursor;        /* byte offset, always on a UTF-8 boundary */
    bool                select_all;    /* the seed is selected: first keystroke replaces it */
} ExRenameState;

typedef struct {
    bool                active;        /* the dialog is open; it swallows every key */
    int                 entry;         /* index into entries[] */
} ExPropsState;

typedef struct {
    /* Tabs (Win11 explorer). tab 0..tab_count-1; tab_active is the live one. */
    ExTab               tabs[EX_MAX_TABS];
    int                 tab_count;
    int                 tab_active;

    /* Current directory */
    char                current_path[EX_MAX_PATH];
    char                previous_path[EX_MAX_PATH];  /* For Back button */
    char                next_path[EX_MAX_PATH];      /* For Forward button */
    int                 history_pos;                 /* Browser-style history */
    char                history[32][EX_MAX_PATH];

    /* Tree view (sidebar) */
    ExTreeNode         *tree_root;
    ExTreeNode         *tree_selected;
    int                 tree_scroll_y;    /* pixels, wired to wubu_scroll */
    int                 tree_view_h;      /* viewport height, recorded by the renderer */
    int                 tree_content_h;   /* what the renderer actually drew, so the wheel cannot scroll into
                                           * blank space (a guessed node count would) */
    int                 tree_w;                      /* Sidebar width */

    /* Breadcrumbs */
    char                breadcrumb_segments[32][256];
    int                 breadcrumb_count;
    int                 breadcrumb_scroll_x;

    /* File list */
    ExEntry             entries[EX_MAX_ENTRIES];
    int                 entry_count;
    int                 list_scroll_y;    /* pixels, shared by both views (see wubu_scroll) */
    int                 list_view_h;      /* viewport height, recorded by the renderer */
    int                 selected_indices[EX_MAX_SELECTION];
    int                 selection_count;
    int                 focus_idx;                   /* Keyboard focus (single) */
    int                 anchor_idx;                  /* Shift-select anchor */
    ExViewMode          view_mode;
    ExSortColumn        sort_column;
    bool                sort_ascending;
    ExColumn            columns[EX_MAX_COLUMNS];
    int                 column_count;

    /* Preview pane */
    ExPreviewState      preview;
    bool                preview_visible;
    int                 preview_w;

    /* UI State */
    ExSelectionBand     rubber_band;
    bool                show_hidden;
    bool                show_extensions;
    bool                single_click_open;

    /* Toolbar */
    bool                toolbar_visible;
    int                 toolbar_mode;    /* 0=standard, 1=compact */

    /* Status bar */
    char                status_text[256];
    int                 status_file_count;
    uint64_t            status_total_size;

    /* File operations */
    ExFileOperation     file_op;

    /* Inline rename field and properties dialog (modal, see explorer_rename.c) */
    ExRenameState       rename;
    ExPropsState        props;

    /* Context menu */
    int                 menubar_open;   /* index of the open menu bar title, or -1 */
    int                 context_menu_x, context_menu_y;
    int                 context_menu_entry;  /* -1 = background */

    /* Clipboard */
    char                clipboard_paths[EX_MAX_SELECTION][EX_MAX_PATH];
    int                 clipboard_count;
    ExOpType            clipboard_op;    /* COPY or MOVE (for cut) */

    /* Zip archive state */
    char                current_zip_path[EX_MAX_PATH];
    bool                in_zip_archive;

    /* Window ID (for WM integration) */
    int                 win_id;
    
    /* Focus pane for Tab navigation: 0=tree, 1=breadcrumbs, 2=list, 3=preview */
    int                 focus_pane;

    /* Search (the Win11 field in the toolbar: type and the list filters as you go).
     * The filtered view lives in visible[] and is built by ex_view_sync(); the renderer and the
     * hit-test both read it, so a click can never land on a different entry than the drawn one. */
    char                search[64];
    bool                search_active;
    int                 toolbar_w;       /* content width the toolbar was last drawn at: input needs it */
    int                 visible[EX_MAX_ENTRIES];
    int                 visible_count;
    bool                visible_dirty;
    int                 visible_stamp;   /* entry_count the view was built from: catches a missed invalidate */
    int                 library;          /* -1 = a plain folder; else the library whose folders are merged */
} ExExplorerState;

/* -- Search / filtered view (explorer_search.c) ------------------- */

/* One row of the list -> one entry. ex_view_entry() is the ONLY mapping; nothing else may compute
 * "which entry is row N" from entry_count. */
void ex_view_invalidate(ExExplorerState *ex);
void ex_view_sync(ExExplorerState *ex);
int  ex_view_count(const ExExplorerState *ex);
int  ex_view_entry(const ExExplorerState *ex, int row);
/* Does this entry match the query? Empty query matches everything. Case-insensitive; matches the
 * name, the type string and the extension, which is what a user types ("png", "folder", "report"). */
bool ex_entry_matches_search(const ExEntry *e, const char *query);
void ex_search_set(ExExplorerState *ex, const char *query);
void ex_search_clear(ExExplorerState *ex);

/* Where the search field is drawn, in toolbar coordinates. FALSE when the toolbar is too narrow for
 * it -- the renderer and the click handler both ask, so clicking a field that was not drawn cannot
 * activate it. */
bool ex_search_rect(const ExExplorerState *ex, int x, int y, int w, int toolbar_h,
                    int *out_x, int *out_y, int *out_w, int *out_h);
void ex_render_search(ExExplorerState *ex, int x, int y, int w, int toolbar_h);

/* Shared by the search and the legacy find: one implementation of "contains, ignoring case". */
int str_contains_nocase(const char *haystack, const char *needle);

/* -- Global Instance ---------------------------------------------- */

extern ExExplorerState g_explorer;

/* -- Tabs -----------------------------------------------------------
 * Win11's explorer is tabbed. The strip is always present; the active tab's path and view
 * live in the explorer state, and switching saves them back into the tab first. */
int  ex_tab_h(void);
int  ex_content_top(void);        /* breadcrumb + toolbar + strip: the ONE owner of that sum */
int  explorer_tab_count(void);
int  explorer_tab_active(void);
const char *explorer_tab_path(int i);
int  explorer_tab_open(const char *path);       /* new tab at path, becomes active */
/* Card i's rect: ONE owner for drawing and hit-testing, so a tab is never drawn in one
 * place and clicked in another. */
bool explorer_tab_rect(int i, int fb_w, int *x, int *w);
bool explorer_tab_switch(int i);                /* save current, load tab i */
bool explorer_tab_close(int i);                 /* never leaves zero tabs */

/* -- Public API --------------------------------------------------- */

/* Lifecycle */
int  explorer_init(void);
void explorer_shutdown(void);

/* Window management */
void explorer_show(void);
void explorer_hide(void);
bool explorer_is_open(void);
/* The File Manager window the engine owns (NULL when closed). */
struct DosGuiWindow;
struct DosGuiWindow *explorer_window(void);
void explorer_toggle(void);

/* Navigation */
void explorer_navigate(const char *path);
void explorer_go_up(void);
void explorer_go_back(void);
void explorer_go_forward(void);
void explorer_refresh(void);

/* Tree view */
void explorer_tree_expand(ExTreeNode *node);
void explorer_tree_collapse(ExTreeNode *node);
void explorer_tree_select(ExTreeNode *node);
ExTreeNode *explorer_tree_find(const char *path);
void explorer_tree_scan(ExTreeNode *node);

/* Selection */
void explorer_select_all(void);
void explorer_clear_selection(void);
void explorer_toggle_selection(int idx);
void explorer_select_range(int start, int end);
bool explorer_is_selected(int idx);

/* View */
void explorer_set_view_mode(ExViewMode mode);
void explorer_set_sort(ExSortColumn col, bool ascending);
void explorer_toggle_hidden(void);
void explorer_toggle_extensions(void);
void explorer_toggle_preview(void);
void explorer_toggle_toolbar(void);

/* File Operations */
void explorer_copy(void);
void explorer_cut(void);
void explorer_paste(void);
void explorer_delete(bool permanent);
void explorer_rename(int idx);

/* -- explorer_rename.c: the inline rename field ---------------------------- */
void ex_rename_begin(ExExplorerState *ex, int idx);
void ex_rename_cancel(ExExplorerState *ex);
bool ex_rename_commit(ExExplorerState *ex);
bool ex_rename_key(ExExplorerState *ex, uint32_t key);
void ex_rename_render(ExExplorerState *ex, int x, int y, int w, int h);

/* -- explorer_props.c: the properties dialog ------------------------------- */
void ex_props_rect(int fb_w, int fb_h, int *x, int *y, int *w, int *h);
void ex_props_open(ExExplorerState *ex, int idx);
void ex_props_close(ExExplorerState *ex);
bool ex_props_key(ExExplorerState *ex, uint32_t key);
bool ex_props_hit(ExExplorerState *ex, int fb_w, int fb_h, int mx, int my);
void ex_props_render(ExExplorerState *ex, int ox, int oy, int area_w, int area_h);

void explorer_new_folder(void);
void explorer_new_file(const char *template_name);

/* Zip Archives */
bool explorer_mount_zip(const char *zip_path);
void explorer_unmount_zip(void);
bool explorer_is_in_zip(void);

/* Properties */
void explorer_show_properties(int idx);

/* Input handling */
void explorer_handle_key(uint32_t key, uint32_t mods);
void explorer_handle_mouse(int x, int y, int btn, int kind);

/* Rendering (called from WM) */
void explorer_render(uint32_t *fb, int fb_w, int fb_h);

/* State accessors */
ExExplorerState *explorer_state(void);

/* Libraries (src/gui/explorer_library.c): Documents/Pictures/Music/Videos as one merged list over
 * every folder the library holds. Opening one anchors the breadcrumb on the library's first existing
 * folder, so Up and the address bar stay real paths. */
bool explorer_open_library(int lib_id);
bool explorer_in_library(void);
int  explorer_library_id(void);
const char *explorer_current_path(void);
const char *explorer_selected_path(void);

/* -- Pick mode: Explorer AS the Open/Save dialog ---------------------------
 * The OS must not carry a second file list. Callers put the real Explorer into pick mode and
 * get the chosen absolute path back through the callback; a folder navigates, a file completes,
 * Cancel (Esc) reports nothing. */
int  explorer_open_pick(const char *start_dir, int save_mode,
                        void (*cb)(const char *path, void *user), void *user);
int  explorer_pick_active(void);
int  explorer_pick_save_mode(void);
int  explorer_pick_accept(void);
void explorer_pick_cancel(void);
const char *explorer_pick_typed(void);
void explorer_pick_typed_char(char c);
void explorer_pick_typed_backspace(void);

/* Helpers */
const char *explorer_type_str(ExEntryType type);
const char *explorer_view_mode_name(ExViewMode mode);
uint32_t explorer_type_color(ExEntryType type);
void explorer_format_size(uint64_t bytes, char *buf, int buf_size);
void explorer_format_time(time_t t, char *buf, int buf_size);

/* Drive/Volume enumeration (from Styx/9P) */
int  explorer_enumerate_drives(char paths[][EX_MAX_PATH], char labels[][64], int max);
void explorer_update_drive_list(void);

#endif /* WUBU_DOSGUI_EXPLORER_H */