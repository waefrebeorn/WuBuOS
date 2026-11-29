/*
 * wm.h  --  WuBuOS DosGui Window Manager
 *
 * Cell 400: Fable Windowing Agent — ports ZealOS/WuBuDos bare-metal
 * window management into the hosted Arch desktop.
 *
 * This IS the "TempleOS on a RamDisk" windowing system, running as
 * a subsystem inside WuBuOS on Wayland. Fable's kernel (Mythos Fable)
 * provided the sauce: window chrome, drag/z-order/focus, taskbar,
 * cursor, close boxes. This module adapts that sauce to use WuBuOS's
 * VBE renderer, theme engine, GAAD snap, and virtual desktops.
 *
 * Architecture:
 *   WuBuOS hosted (Wayland) → VBE backbuffer → wm render
 *   Desktop icons → launch apps → windows managed by this WM
 *   Fable apps (Notepad, Palette, Bounce, Welcome) run as window content
 */

#ifndef WUBU_WM_H
#define WUBU_WM_H

#include "wubu_gui_metrics.h"   /* one owner for chrome heights */

#include <stdint.h>
#include <stdbool.h>
#include <time.h>

#include "shell/wm_rim.h"   /* islands on the focused window's rim */
#include "shell/wm_slime.h"  /* the screen-edge slime seam */

#define DOSGUI_MAX_WINDOWS    32
#define DOSGUI_MAX_DESKTOPS    9
#define DOSGUI_TITLE_H        WUBU_METRIC_TITLEBAR_H
#define DOSGUI_TASK_H         WUBU_METRIC_TASKBAR_H
#define DOSGUI_BORDER          WUBU_METRIC_BORDER_W
#define DOSGUI_ICON_LABEL_H   16  /* Height reserved for icon label text */

typedef enum {
    DOSGUI_WIN_UNUSED   = 0,
    DOSGUI_WIN_NORMAL   = 1,
    DOSGUI_WIN_FOCUSED  = 2,
    DOSGUI_WIN_MINIMIZED = 4,
    DOSGUI_WIN_MAXIMIZED = 8,
} DosGuiWinFlags;

typedef struct DosGuiWindow DosGuiWindow;
typedef struct DosGuiWindow {
    int            id;
    DosGuiWinFlags flags;
    int            x, y, w, h;
    int            min_x, min_y, min_w, min_h; /* Saved before maximize */
    int            desktop;                    /* Virtual desktop index (0..8) */
    char           title[64];
    bool           alive;
    bool           is_modal;                   /* Modal dialog flag */
    DosGuiWindow  *parent;                     /* Parent window for modal dialogs */
    /* Content render callback */
    void         (*on_draw)(DosGuiWindow *win, uint32_t *fb,
                            int fb_w, int fb_h);
    /* Content input callbacks (optional) */
    void         (*on_key)(DosGuiWindow *win, uint32_t key, uint32_t mods);
    void         (*on_mouse)(DosGuiWindow *win, int x, int y, int btn, int kind);
    /* Resize callback */
    void         (*on_resize)(DosGuiWindow *win, int w, int h);
    void          *user_data;
    uint32_t      icon_color;   /* Fallback colored box for title bar icon */
    /* Taskbar progress badge (Win11): 0 = none, 1..100 = percent complete. Windows shows
     * a green sliver on the button; a copy, a download or an install reports here. */
    int           task_progress;
    /* Window open animation (Win11): the tick the window was created on, so the renderer can
     * grow it into place instead of popping. 0 = settled (no animation). */
    uint32_t      anim_t0;
    /* Close animation stamp (0 = not closing). A closing window is still DRAWN for the
     * transition but is no longer hit-testable, focused or listed -- it is on its way out. */
    uint32_t      close_t0;
    /* Content rect the chrome actually clipped to, in SCREEN coordinates, written by
     * chrome_draw_window(). An app's on_draw must paint inside this; recomputing it from a guessed
     * caption height is how Explorer's toolbar and address bar ended up underneath the title bar. */
    int           content_x, content_y, content_w, content_h;
} DosGuiWindow;

/* Where this window's app may paint, in SCREEN coordinates -- the rect the chrome clipped to.
 * Never recompute this from a caption height; ask. */
void wm_content_rect(const DosGuiWindow *w, int *x, int *y, int *w_out, int *h);


/* -- Lifecycle ---------------------------------------------------- */

int  wm_init(int screen_w, int screen_h);
/* Resize the screen without wiping window/icon state (hosted configure). */
void wm_set_screen_size(int screen_w, int screen_h);
/* Re-layout open windows after a resize (cascade around the new centre). */
void wm_relayout_windows(void);
void wm_shutdown(void);

/* Human typing (human-lag input): "type" text into a window with human
 * rhythm — 28-51ms per key with jitter, an occasional ~240ms thinking pause,
 * and a 120-220ms reaction delay before the first key.  Driven by the WM
 * frame tick (wm_typer_tick is called every render). */
void wm_typer_start(DosGuiWindow *win, const char *text);
void wm_typer_tick(int dt_ms);
int  wm_typer_busy(void);   /* 1 while a typing session is active */
int  wm_typer_pos(void);    /* chars delivered so far */

/* The eased (human-lag) cursor render position, for verification. */
void wm_cursor_pos(int *x, int *y);

/* -- Window Management ------------------------------------------- */

DosGuiWindow *wm_create(int x, int y, int w, int h,
                                const char *title);
void wm_destroy(DosGuiWindow *win);
/* Interactive close (X button / Alt+F4): animates, then destroys. wm_destroy is immediate. */
void wm_request_close(int idx);
/* Alt+F4 semantics for a caller outside the WM (the hosted shell's close-protocol handler):
 * 1 = a focused window was told to close, 0 = nothing was focused, nothing happened. */
int wm_close_focused(void);
/* Desktop icons currently registered (0 means the desktop is empty). */
int wm_icon_count(void);
void           wm_set_focus(DosGuiWindow *win);
DosGuiWindow  *wm_get_focused(void);
DosGuiWindow  *wm_find_by_id(int id);
int            wm_window_count(void);
/* Live-window list accessors (index over the ALIVE windows, in creation
 * order). Used by Task Manager to show the real window set -- there is no
 * fabricated process table. All return NULL/0/-1 for an out-of-range index. */
const char    *wm_window_title_at(int i);
int            wm_window_id_at(int i);
bool           wm_window_minimized_at(int i);

/* Window resize and state management */
void           wm_resize(DosGuiWindow *win, int w, int h);
void           wm_move(DosGuiWindow *win, int x, int y);
void           wm_maximize(DosGuiWindow *win);
void           wm_minimize(DosGuiWindow *win);
void           wm_show_desktop(void);   /* Win+D: minimize all / restore */
/* The rim's app-coloured beads on the focused window frame. OFF by default: overlapping
 * beads read as a scribble, not as chrome. Opt in to evaluate, not to endure. */
void wm_rim_set_enabled(bool on);
bool wm_rim_enabled(void);
/* The seam's beads (app-coloured blobs on the screen edge). OFF by default, same reason. */
void wm_slime_set_enabled(bool on);
bool wm_slime_enabled(void);
/* Aero edge snap on title-drag release: pointer at a side = half, at the top = maximize.
 * Returns false when the pointer was not near an edge. */
bool           wm_snap_on_drag_release(DosGuiWindow *win, int px, int py);
/* Report task progress on a window's taskbar button: pct 0..100 (0 clears), clamped. */
void           wm_set_taskbar_progress(DosGuiWindow *win, int pct);
void           wm_restore(DosGuiWindow *win);
bool           wm_is_maximized(DosGuiWindow *win);
/* Win+Left / Win+Right: snap to the left (side<0) or right half of the work
 * area. Win+Up is wm_maximize(), Win+Down is wm_restore()/wm_minimize(). */
void           wm_snap_half(DosGuiWindow *win, int side);
bool           wm_is_minimized(DosGuiWindow *win);

/* Modal dialog support */
DosGuiWindow *wm_create_modal(int x, int y, int w, int h,
                                      const char *title,
                                      DosGuiWindow *parent);
bool           wm_is_modal(DosGuiWindow *win);

/* -- Virtual Desktop Migration ------------------------------------- */

void wm_move_window_to_desktop(DosGuiWindow *win, int desktop);
int  wm_get_current_desktop(void);
void wm_set_current_desktop(int desktop);
void wm_add_desktop(void);   /* Win+Ctrl+D: create a desktop */
/* Win+Tab desktop overview grid. */
void wm_overview_toggle(void);
bool wm_overview_is_open(void);
void wm_overview_render(uint32_t *fb, int fb_w, int fb_h);
bool wm_overview_handle_click(int mx, int my, int fb_w, int fb_h);

/* Touchpad gesture dispatch (called from the render loop). */
void wm_gesture_poll(void);
void wm_gesture_dispatch(void);

/* Win+A quick settings panel. */
void quick_settings_toggle(void);
bool quick_settings_is_open(void);
void quick_settings_render(uint32_t *fb, int fb_w, int fb_h);
bool quick_settings_handle_click(int mx, int my, int fb_w, int fb_h);
void quick_settings_rect(int fb_w, int fb_h, int *x, int *y, int *w, int *h);
/* Tile geometry for the overview grid (shared by the renderer and hit-test). */
void wm_overview_tile_rect(int fb_w, int fb_h, int desktop,
                                  int *x, int *y, int *w, int *h);
void wm_move_focused_window(int delta);

/* -- Input ------------------------------------------------------- */

void wm_handle_key(uint32_t key, uint32_t mods);
/* Key release. Only the Alt+Tab switcher consumes these; the WM stays press-driven. */
void wm_handle_key_up(uint32_t key, uint32_t mods);
void wm_handle_mouse(int x, int y, int btn, int kind);
/* Current rendered cursor position (set by the input path; used by the AGI
 * automation layer to press/release buttons at the live cursor). */
void wm_get_mouse(int *x, int *y);
/* kind: 0=move, 1=down, 2=up */

/* -- Rendering --------------------------------------------------- */

void wm_render(uint32_t *fb, int fb_w, int fb_h);

/* Measurement only: a compose must not advance the animation clocks, or comparing two consecutive
 * composes of the same state shows a one-tick shift that is not a renderer defect. */
void wm_tick(void);

void wm_render_set_frozen(bool on);
bool wm_render_frozen(void);

/* Redraw a single window over an already-composed frame (window-scoped damage). False when the
 * window is not on screen: the caller must then redraw the whole scene. */
bool wm_render_window_layer(uint32_t *fb, int fb_w, int fb_h, int window_id);
bool wm_window_rect(int window_id, int *x, int *y, int *w, int *h);

/* The scene change since the last frame as a single rect (a window moved or resized). False when
 * the change needs a full scene redraw: membership or stack order changed. */
bool wm_scene_damage_rect(int rect[4]);

/* Move a window to an absolute position (the shell owns geometry; probes and tests use this). */
bool wm_move_window_to(int window_id, int x, int y);

/* When false, wm_render composes the scene WITHOUT the pointer; the caller draws it with
 * save-under (wm_cursor.h), so a frame that only moves the mouse need not redraw the desktop. */
void wm_render_set_cursor_draw(bool on);

/* The companion is composed as its own layer (save-under, wubu_bonzi_orb_rect), so its animation
 * does not force a scene repaint. */
void wm_render_set_buddy_draw(bool on);
void wm_render_desktop(uint32_t *fb, int fb_w, int fb_h);

/* -- Taskbar / Desktop ------------------------------------------- */
/* Chrome heights live once: DOSGUI_TASK_H / DOSGUI_TITLE_H. The WM_* and
 * duplicate TASKBAR_H copies were dead and disagreed, so they are gone. */

#define DOSGUI_SYSTRAY_SIZE     24
#define DOSGUI_CLOCK_W          80

int  taskbar_height(void);
void taskbar_render(uint32_t *fb, int fb_w, int fb_h);

/* -- System Tray / Notification Area ------------------------------ */

#define DOSGUI_MAX_SYSTRAY_ICONS 16

typedef struct {
    char name[32];
    uint32_t icon_color;    /* Simple colored box for now */
    bool visible;
    void (*on_click)(void);
    void (*on_right_click)(void);
    int notification_count;  /* Badge count */
} DosGuiSysTrayIcon;

int  systray_add(const char *name, uint32_t color,
                        void (*on_click)(void),
                        void (*on_right_click)(void));
void systray_remove(const char *name);
int systray_update_color(const char *name, uint32_t color);
uint32_t systray_color(const char *name);
/* Paint an indicator's shape (battery / network / heat) in its status colour. */
void systray_draw_glyph(const char *name, int x, int y, int size, uint32_t color);
/* Tray hit-test against the well the taskbar renderer publishes; returns
 * the icon's array index at (px, py), or -1. One layout owner. */
int  systray_icon_at(int px, int py);
void systray_set_notification_count(const char *name, int count);

/* -- Notification Center ------------------------------------------ */

#define DOSGUI_NOTIF_CENTER_MAX 32

typedef struct {
    uint32_t id;
    char app_name[64];
    char summary[128];
    char body[256];
    uint32_t timestamp;     /* Unix time */
    int urgency;            /* 0=low, 1=normal, 2=critical */
    bool read;
    bool expanded;
} DosGuiNotification;

int  notif_center_add(const char *app_name, const char *summary,
                               const char *body, int urgency);
void notif_center_mark_read(uint32_t id);
void notif_center_clear(void);
void notif_center_render(uint32_t *fb, int fb_w, int fb_h);

/* Transient toast cards (the reference desktop shows the notification, not just its centre). */
void wm_toast_render(uint32_t *fb, int fb_w, int fb_h);
void wm_toast_rect(int index, int fb_w, int fb_h, int *x, int *y, int *w, int *h);
int  wm_toast_at(int mx, int my, int fb_w, int fb_h);
bool notif_center_is_open(void);
void notif_center_toggle(void);

/* -- Clock -------------------------------------------------------- */

void taskbar_update_clock(time_t now);

/* -- Desktop Icons ----------------------------------------------- */

/* Desktop icon grid: a UNIFORM Breeze/Plasma lattice (the SteamOS judge).
 * The label renders BELOW the glyph, not beside it, so the same 48px tile
 * works for both axes. The old 88px column / 48px row L-shape made the
 * desktop read as "the grid isn't a grid": columns sat nearly twice as far
 * apart as rows, so dropped icons never formed a clean lattice. Every
 * grid<->pixel computation must use these two, now equal. */
/* Grid<->pixel spacing standard: the shared scale lives in
 * wubu_tokens.h (WUBU_SPACE_XS..2XL); the desktop inset is its 4u step. */
#include "wubu_tokens.h"
#define DOSGUI_ICON_MARGIN    WUBU_SPACE_LG   /* 4u == 16px desktop inset  */
/* Win11's desktop cells are far wider than a Win98 tile: the label needs a whole cell, not
 * the 36px sliver that forced "My Computer" into "My..." and "Terminal" into "Tem...". */
/* 84: wide enough that "Calculator" (the longest default name) fits on ONE line, so the
 * two-line wrap is only ever needed for genuinely two-word names. */
#define DOSGUI_ICON_TILE      (DOSGUI_ICON_SIZE + DOSGUI_ICON_GAP + 44) /* 84 */
#define DOSGUI_ICON_COL_PITCH DOSGUI_ICON_TILE

/* The desktop cell is sized from the TEXT (line height at the current scale), not the constant above: at a
 * 2x accessibility scale labels outgrew a fixed 84-px cell. Every layout and hit-test asks these. */
int desktop_cell_w(void);
int desktop_cell_h(void);
#define DOSGUI_ICON_ROW_PITCH DOSGUI_ICON_TILE

typedef enum {
    DESK_ICON_APP       = 0,  /* Launches an app */
    DESK_ICON_SHORTCUT  = 1,  /* Points to executable/file */
    DESK_ICON_FOLDER    = 2,  /* Opens folder in file manager */
    DESK_ICON_DRIVE     = 3,  /* Mounted drive/volume */
    DESK_ICON_FILE      = 4,  /* Opens with default app */
    DESK_ICON_URL       = 5,  /* Opens URL in browser */
} DeskIconType;

typedef struct {
    char name[32];
    int  x, y;          /* Grid position in pixels */
    int  grid_x, grid_y;
    bool alive;
    DeskIconType type;      /* Type of icon */
    char target[256];      /* Executable path, file path, URL, etc. */
    char icon_path[256];   /* Optional custom icon image */
    uint32_t icon_color;   /* Fallback colored box */
    bool selected;          /* For multi-select/drag */
    void (*on_click)(void); /* Legacy click handler */
    void (*on_execute)(void); /* Execute action */
} DosGuiIcon;

#define DOSGUI_MAX_ICONS 64
#define DOSGUI_ICON_SIZE 32
#define DOSGUI_ICON_GAP  8

/* -- Context Menu ------------------------------------------------- */

#define DOSGUI_MAX_CTX_ITEMS 16

typedef enum {
    CTX_ITEM_ACTION = 0,    /* Regular action */
    CTX_ITEM_SEPARATOR = 1,
    CTX_ITEM_SUBMENU = 2,
} DosGuiCtxItemType;

typedef struct {
    DosGuiCtxItemType type;
    char label[32];
    /* Action-icon NAME (assets/icons/action/<name>.svg). Empty means "no icon", which is a visible
     * choice; a name that does not resolve is a defect the wiring gate catches, not a silent blank. */
    char icon[24];
    void (*action)(void);
    struct DosGuiContextMenu *submenu;  /* If type == SUBMENU */
    bool disabled;
    bool checked;
} DosGuiCtxItem;

typedef struct DosGuiContextMenu {
    DosGuiCtxItem items[DOSGUI_MAX_CTX_ITEMS];
    int item_count;
    int x, y;                /* Position */
    bool visible;
    int selected_item;       /* Highlighted item */
    struct DosGuiContextMenu *parent;
} DosGuiContextMenu;

/* Global context menu stack */
extern DosGuiContextMenu *g_ctx_stack;

int icon_add(const char *name, int gx, int gy,
                     void (*on_click)(void));

/* New enhanced API */
int icon_add_ex(const char *name, DeskIconType type,
                        const char *target, int gx, int gy,
                        uint32_t icon_color, void (*on_execute)(void));

void icon_remove(int grid_x, int grid_y);
int icon_find_at(int grid_x, int grid_y);
void icon_set_position(int grid_x, int grid_y, int new_gx, int new_gy);

/* Context Menu API */
DosGuiContextMenu *ctx_menu_create(int x, int y);

/* True when a context menu is on screen (used by gates that prove a right-click did
 * something rather than silently nothing). */
bool ctx_menu_visible(void);
void ctx_menu_hide_all(void);
/* Same as ctx_menu_add_item, plus a master icon name resolved by wubu_action_lookup at DRAW time. */
void ctx_menu_add_item_icon(DosGuiContextMenu *menu, const char *label,
                            void (*action)(void), const char *icon_name);

void ctx_menu_add_item(DosGuiContextMenu *menu, const char *label,
                               void (*action)(void));
void ctx_menu_add_separator(DosGuiContextMenu *menu);
DosGuiContextMenu *ctx_menu_add_submenu(DosGuiContextMenu *menu, const char *label);
void ctx_menu_show(DosGuiContextMenu *menu, int x, int y);
void ctx_menu_hide(DosGuiContextMenu *menu);
void ctx_menu_handle_mouse(int x, int y, int btn, int kind);
void ctx_menu_render(uint32_t *fb, int fb_w, int fb_h);

/* Shortcut Creation */
int shortcut_create(const char *name, const char *target,
                            const char *description, int grid_x, int grid_y);
int shortcut_create_url(const char *name, const char *url, int grid_x, int grid_y);

/* Default context menus */
void icon_show_context_menu(int icon_idx, int mx, int my);
void desktop_show_context_menu(int mx, int my);

/* -- Desktop Icons ----------------------------------------------- */

void icon_render(uint32_t *fb, int fb_w, int fb_h);
int  icon_hit_test(int mx, int my);

/* Tick */
void tick(void);

/* -- Query ------------------------------------------------------- */

int wm_screen_w(void);
int wm_screen_h(void);

/* Accessor for WM state fields */
int wm_get_icon_count(void);

/* -- Icon persistence & wallpaper reload (Desktop fixup Stream 2/4) - */
DosGuiIcon *icon_get(int idx);
/* Compact dead (alive==false) icons out of the array, keeping icon_count dense. */
void wm_compact_icons(void);
void wm_save_icon_layout(void);      /* Persist live icon grid into settings */
void wm_restore_icon_layout(void);   /* Restore live icon grid from settings */
void wm_reload_wallpaper(void);      /* Re-decode wallpaper from settings path */
bool wm_is_initialized(void);
int  wm_wallpaper_mode(void);
int  wm_wallpaper_w(void);
int  wm_wallpaper_h(void);
/* Desktop view options (ReactOS explorer/desktop.cpp lesson). */
void wm_refresh_desktop(void);       /* Re-scan ~/Desktop for live icons */
void wm_set_auto_arrange(bool on);   /* Toggle + persist auto-arrange */
bool wm_get_auto_arrange(void);
void wm_set_icons_visible(bool show);/* Live show/hide all desktop icons */

/* -- Invalidation tracking (legacy wm_invalidate compat) --------- */
void wm_invalidate(DosGuiWindow *win);
void wm_invalidate_all(void);
bool wm_poll_dirty(int *out_id);   /* drain; -1 = redraw all */
int  wm_dirty_count(void);         /* -1 if full-redraw pending */

/* -- Window Chrome (standardized window decorations) ------------- */

/* Content rect returned for app to draw within */
typedef struct {
    int x, y, w, h;
} ChromeContentRect;

/* Button hit-test result. Numbering IS the chrome_hit_test_button /
 * chrome_handle_button_click convention (min=1, max=2, close=3); the old
 * order (close=1, min=3) contradicted the live pair and was unused — a trap
 * for the first caller that trusted it. */
typedef enum {
    CHROME_BTN_NONE = 0,
    CHROME_BTN_MINIMIZE,
    CHROME_BTN_MAXIMIZE,
    CHROME_BTN_CLOSE,
} ChromeButton;

/* Draw complete window chrome (frame, title bar, buttons).
 * Returns content rect for app to draw within. */
ChromeContentRect chrome_draw_window(DosGuiWindow *win,
                                            uint32_t *fb, int fb_w, int fb_h);

/* Hit-test title bar buttons: returns which button (if any) contains point.
 * Coordinates are window-relative (0,0 = window top-left). */
int chrome_hit_test_button(DosGuiWindow *win, int mx, int my);

/* Handle title bar button click (close/maximize/minimize) */
void chrome_handle_button_click(DosGuiWindow *win, int button);

/* -- HolyC Terminal ---------------------------------------------- */

DosGuiWindow *wm_spawn_holyc_term(int x, int y, int w, int h);

/* -- Legacy "My Seed" WM aliases ---------------------------------
 *
 * Several apps still carry the old NanoShell `WmWindow` / `wm_*` API.  The
 * live window manager is this header; these aliases keep that code building
 * against the real implementation rather than a deleted one.
 */
typedef DosGuiWindow   WmWindow;
typedef DosGuiWinFlags WinFlags;


#define WIN_UNUSED    DOSGUI_WIN_UNUSED
#define WIN_VISIBLE   DOSGUI_WIN_NORMAL
#define WIN_MINIMIZED DOSGUI_WIN_MINIMIZED
#define WIN_MAXIMIZED DOSGUI_WIN_MAXIMIZED
#define WIN_FOCUSED   DOSGUI_WIN_FOCUSED
#define WIN_NOCLOSE   DOSGUI_WIN_UNUSED

/* The old names for create/destroy differ from the live ones. */
#define wm_create_window   wm_create
#define wm_destroy_window  wm_destroy

#endif /* WUBU_WM_H */
