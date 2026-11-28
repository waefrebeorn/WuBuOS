/*
 * explorer_test.c  --  Test suite for explorer
 */

#include "explorer.h"
#include "shell/file_type_icons.h"
#include "../kernel/vbe.h"      /* pixel gate for the tab strip */
#include "wubu_theme.h"         /* colours come from the theme, not from the test */

#include "explorer_internal.h"
#include "icons/wubu_action_icons.h"
#include "file_assoc.h"
int explorer_test_last_assoc(void);
void explorer_test_set_notepad(struct DosGuiWindow *(*fn)(const char *));
static int g_notepad_calls;
static struct DosGuiWindow *count_notepad(const char *p) { (void)p; g_notepad_calls++; return (struct DosGuiWindow *)1; }   /* shared context-menu geometry */
#include "../runtime/wubu_libraries.h"
#include <sys/stat.h>
#include <unistd.h>
#include <stdio.h>
#include <string.h>
#include <assert.h>
#include <stdint.h>
#include <stdlib.h>

/* -- Self-contained ZIP fixture builder ---------------------------- */
/* Builds a minimal but spec-valid uncompressed (STORE) ZIP at `path`
 * containing `nfiles` entries named data0.bin..dataN.bin, each with
 * repeating byte content.  Lets the zip-mount test run without any
 * external `zip` tool or pre-existing fixture file. */
static int make_real_zip(const char *path, int nfiles) {
    FILE *f = fopen(path, "wb");
    if (!f) return -1;
    uint32_t sig_lfh = 0x04034b50u, sig_cdh = 0x02014b50u, sig_eocd = 0x06054b50u;
    uint32_t cdir_off = 0, cdir_size = 0;
    uint16_t n = (uint16_t)nfiles;
    for (int i = 0; i < nfiles; i++) {
        char name[32];
        snprintf(name, sizeof(name), "data%d.bin", i);
        uint16_t nl = (uint16_t)strlen(name);
        size_t payload = 16 + (size_t)i;          /* distinct sizes */
        /* local file header */
        fwrite(&sig_lfh, 1, 4, f);
        uint16_t ver = 20, flags = 0, method = 0, mt = 0, md = 0;
        uint32_t crc = 0, csize = (uint32_t)payload, usize = (uint32_t)payload;
        uint16_t el = 0, cl = 0;
        fwrite(&ver, 1, 2, f); fwrite(&flags, 1, 2, f); fwrite(&method, 1, 2, f);
        fwrite(&mt, 1, 2, f);  fwrite(&md, 1, 2, f);
        fwrite(&crc, 1, 4, f); fwrite(&csize, 1, 4, f); fwrite(&usize, 1, 4, f);
        fwrite(&nl, 1, 2, f);  fwrite(&el, 1, 2, f);
        fwrite(name, 1, nl, f);
        for (size_t b = 0; b < payload; b++) fputc((int)(b & 0xff), f);
        cdir_off += (uint32_t)(30 + nl + payload);
    }
    for (int i = 0; i < nfiles; i++) {
        char name[32];
        snprintf(name, sizeof(name), "data%d.bin", i);
        uint16_t nl = (uint16_t)strlen(name);
        size_t payload = 16 + (size_t)i;
        fwrite(&sig_cdh, 1, 4, f);
        uint16_t vmb = 20, vnd = 20, flags = 0, method = 0, mt = 0, md = 0;
        uint32_t crc = 0, csize = (uint32_t)payload, usize = (uint32_t)payload;
        uint16_t el = 0, cl = 0, dns = 0, ia = 0; uint32_t ea = 0, lho = 0;
        uint16_t dc = 0;
        fwrite(&vmb, 1, 2, f); fwrite(&vnd, 1, 2, f); fwrite(&flags, 1, 2, f);
        fwrite(&method, 1, 2, f); fwrite(&mt, 1, 2, f); fwrite(&md, 1, 2, f);
        fwrite(&crc, 1, 4, f); fwrite(&csize, 1, 4, f); fwrite(&usize, 1, 4, f);
        fwrite(&nl, 1, 2, f);  fwrite(&el, 1, 2, f);  fwrite(&cl, 1, 2, f);
        fwrite(&dns, 1, 2, f); fwrite(&ia, 1, 2, f);  fwrite(&ea, 1, 4, f);
        fwrite(&lho, 1, 4, f); fwrite(name, 1, nl, f);
        cdir_size += (uint32_t)(46 + nl);
    }
    fwrite(&sig_eocd, 1, 4, f);
    uint16_t dsn = 0, ds = 0, tt = n, tt2 = n;
    uint32_t cds = cdir_size, cdo = cdir_off; uint16_t cl = 0;
    fwrite(&dsn, 1, 2, f); fwrite(&ds, 1, 2, f);
    fwrite(&tt, 1, 2, f);  fwrite(&tt2, 1, 2, f);
    fwrite(&cds, 1, 4, f); fwrite(&cdo, 1, 4, f); fwrite(&cl, 1, 2, f);
    fclose(f);
    return 0;
}

/* -- Test Helpers ------------------------------------------------- */

static int tests_passed = 0;
static int tests_failed = 0;

#define TEST_ASSERT(cond, msg) \
    do { \
        if (cond) { \
            printf("  ✅ %s\n", msg); \
            tests_passed++; \
        } else { \
            printf("  ❌ %s\n", msg); \
            tests_failed++; \
        } \
    } while (0)

#define TEST_ASSERT_STR_EQ(a, b, msg) \
    do { \
        if (strcmp((a), (b)) == 0) { \
            printf("  ✅ %s\n", msg); \
            tests_passed++; \
        } else { \
            printf("  ❌ %s: expected '%s', got '%s'\n", msg, (b), (a)); \
            tests_failed++; \
        } \
    } while (0)

/* -- External symbols for stub linking ----------------------------- */
/* VBE functions are provided by vbe.c (linked in test) */
void vbe_draw_text(int x, int y, const char *s, uint32_t color, int scale);
int vbe_text_width(const char *s, int scale);
void vbe_fill_rect(int x, int y, int w, int h, uint32_t color);
void vbe_3d_raised_colors(int x, int y, int w, int h,
                          uint32_t light, uint32_t face,
                          uint32_t dark, uint32_t darkest);
void vbe_3d_sunken_colors(int x, int y, int w, int h,
                          uint32_t light, uint32_t face,
                          uint32_t dark, uint32_t darkest);
void vbe_hline(int x1, int x2, int y, uint32_t color);
void vbe_vline(int x, int y1, int y2, uint32_t color);
void vbe_rect(int x, int y, int w, int h, uint32_t color);
void vbe_shade_rect(int x, int y, int w, int h);
void vbe_draw_char(int x, int y, char ch, uint32_t color, int scale);
int vbe_fill_rect_clip(int x, int y, int w, int h, uint32_t color);

/* -- Tests -------------------------------------------------------- */

static void test_init_shutdown(void) {
    printf("\n=== Test: Init/Shutdown ===\n");
    
    int ret = explorer_init();
    TEST_ASSERT(ret == 0, "explorer_init returns 0");
    
    ExExplorerState *ex = explorer_state();
    TEST_ASSERT(ex != NULL, "explorer_state returns valid pointer");
    TEST_ASSERT(ex->entry_count >= 0, "entry_count initialized");
    TEST_ASSERT(ex->view_mode == EX_VIEW_DETAILS, "default view mode is DETAILS");
    TEST_ASSERT(ex->sort_column == EX_SORT_NAME, "default sort is NAME");
    TEST_ASSERT(ex->sort_ascending == true, "default sort is ascending");
    TEST_ASSERT(ex->toolbar_visible == true, "toolbar visible by default");
    TEST_ASSERT(ex->preview_visible == true, "preview visible by default");

    /* File Manager must open on the GUEST namespace root, never on the host's
     * $HOME.  The old start path was getenv("HOME"), so Explorer opened showing
     * the Linux home directory -- the user complaint that the desktop is a window
     * onto the host OS rather than its own filesystem. */
    TEST_ASSERT(strcmp(ex->current_path, "/") == 0,
                "Explorer starts at the guest root, not $HOME");

    explorer_shutdown();
    TEST_ASSERT(!explorer_is_open(), "explorer not open after shutdown");
}

static void test_navigation(void) {
    printf("\n=== Test: Navigation ===\n");
    
    explorer_init();
    
    const char *initial = explorer_current_path();
    TEST_ASSERT(strlen(initial) > 0, "current path not empty");
    
    /* Test navigate to root */
    explorer_navigate("/");
    TEST_ASSERT(strcmp(explorer_current_path(), "/") == 0, "navigate to root");
    
    /* Test go_up from root stays at root */
    explorer_go_up();
    TEST_ASSERT(strcmp(explorer_current_path(), "/") == 0, "go_up from root stays at root");
    
    explorer_navigate("/tmp");
    const char *tmp_path = explorer_current_path();
    TEST_ASSERT(strcmp(tmp_path, "/tmp") == 0 || strcmp(tmp_path, "/private/tmp") == 0, "navigate to /tmp");
    
    explorer_go_up();
    TEST_ASSERT(strcmp(explorer_current_path(), "/") == 0, "go_up from /tmp goes to /");
    
    explorer_shutdown();
}

static void test_view_modes(void) {
    printf("\n=== Test: View Modes ===\n");
    
    explorer_init();
    
    explorer_set_view_mode(EX_VIEW_ICONS);
    ExExplorerState *ex = explorer_state();
    TEST_ASSERT(ex->view_mode == EX_VIEW_ICONS, "set view mode to ICONS");
    
    explorer_set_view_mode(EX_VIEW_LIST);
    TEST_ASSERT(ex->view_mode == EX_VIEW_LIST, "set view mode to LIST");
    
    explorer_set_view_mode(EX_VIEW_TILES);
    TEST_ASSERT(ex->view_mode == EX_VIEW_TILES, "set view mode to TILES");
    
    explorer_set_view_mode(EX_VIEW_DETAILS);
    TEST_ASSERT(ex->view_mode == EX_VIEW_DETAILS, "set view mode to DETAILS");
    
    /* Invalid mode should be ignored */
    explorer_set_view_mode(99);
    TEST_ASSERT(ex->view_mode == EX_VIEW_DETAILS, "invalid view mode ignored");
    
    explorer_shutdown();
}

static void test_sort(void) {
    printf("\n=== Test: Sort ===\n");
    
    explorer_init();
    
    explorer_set_sort(EX_SORT_SIZE, true);
    ExExplorerState *ex = explorer_state();
    TEST_ASSERT(ex->sort_column == EX_SORT_SIZE, "sort column SIZE");
    TEST_ASSERT(ex->sort_ascending == true, "sort ascending");
    
    explorer_set_sort(EX_SORT_DATE, false);
    TEST_ASSERT(ex->sort_column == EX_SORT_DATE, "sort column DATE");
    TEST_ASSERT(ex->sort_ascending == false, "sort descending");
    
    explorer_set_sort(EX_SORT_TYPE, true);
    TEST_ASSERT(ex->sort_column == EX_SORT_TYPE, "sort column TYPE");
    
    explorer_set_sort(EX_SORT_NAME, true);
    TEST_ASSERT(ex->sort_column == EX_SORT_NAME, "sort column NAME");
    
    explorer_shutdown();
}

static void test_toggles(void) {
    printf("\n=== Test: Toggles ===\n");
    
    explorer_init();
    
    ExExplorerState *ex = explorer_state();
    
    bool hidden_before = ex->show_hidden;
    explorer_toggle_hidden();
    TEST_ASSERT(ex->show_hidden != hidden_before, "toggle hidden works");
    
    bool ext_before = ex->show_extensions;
    explorer_toggle_extensions();
    TEST_ASSERT(ex->show_extensions != ext_before, "toggle extensions works");
    
    bool preview_before = ex->preview_visible;
    explorer_toggle_preview();
    TEST_ASSERT(ex->preview_visible != preview_before, "toggle preview works");
    
    bool toolbar_before = ex->toolbar_visible;
    explorer_toggle_toolbar();
    TEST_ASSERT(ex->toolbar_visible != toolbar_before, "toggle toolbar works");
    
    explorer_shutdown();
}

static void test_selection(void) {
    printf("\n=== Test: Selection ===\n");
    
    explorer_init();
    
    ExExplorerState *ex = explorer_state();
    
    /* Initially no selection */
    explorer_clear_selection();
    TEST_ASSERT(ex->selection_count == 0, "clear selection -> 0");
    
    /* Test toggle selection on invalid index */
    explorer_toggle_selection(-1);
    TEST_ASSERT(ex->selection_count == 0, "toggle invalid idx doesn't crash");
    explorer_toggle_selection(9999);
    TEST_ASSERT(ex->selection_count == 0, "toggle out of bounds doesn't crash");
    
    explorer_select_all();
    /* After select_all, depends on entry count */
    printf("  ℹ selection_count after select_all: %d\n", ex->selection_count);
    
    explorer_clear_selection();
    TEST_ASSERT(ex->selection_count == 0, "clear selection again -> 0");
    
    explorer_shutdown();
}

/* Scrolling: the list had a `list_scroll_y` field that NOTHING read, so a folder with more rows than the pane
 * could not be scrolled at all. Windows' rule is the one implemented: the wheel moves three rows, and the
 * KEYBOARD scrolls the list to wherever the focus went -- not on paint. */
static void test_standard_folders(void) {
    printf("\n=== Test: Standard folders ===\n");
    explorer_init();
    ExExplorerState *ex = explorer_state();
    /* the standard folders exist even when the store is empty: Windows' This PC tree, and what makes a fresh
     * system look like a system rather than a broken pane */
    {
        int std = 0;
        for (ExTreeNode *d = ex->tree_root ? ex->tree_root->first_child : NULL; d; d = d->next_sibling)
            for (ExTreeNode *f = d->first_child; f; f = f->next_sibling) {
                const char *names[] = { "Desktop", "Documents", "Downloads", "Music", "Pictures", "Videos" };
                for (int k = 0; k < 6; k++) if (strcmp(f->display_name, names[k]) == 0) std++;
            }
        TEST_ASSERT(std == 6, "the tree carries Desktop/Documents/Downloads/Music/Pictures/Videos");
    }
    explorer_shutdown();
}
static void test_list_scrolling(void) {
    printf("\n=== Test: List scrolling ===\n");
    explorer_init();
    ExExplorerState *ex = explorer_state();
    ex->list_view_h = 160;                       /* eight-ish rows visible */
    ex->list_scroll_y = 0;
    const int row = ex_row_h();

    /* this session's folder is empty, so build the list the scroll code actually reads */
    if (ex_view_count(ex) == 0) {
        for (int k = 0; k < 40 && k < EX_MAX_ENTRIES; k++) {
            snprintf(ex->entries[k].name, sizeof ex->entries[k].name, "file_%02d.txt", k);
            ex->entries[k].size = 1;
            ex->visible[k] = k;
        }
        ex->entry_count = 40;
        ex->visible_count = 40;
    }
    explorer_handle_mouse(10, 100, 5, 1);        /* wheel down */
    TEST_ASSERT(ex->list_scroll_y == 3 * row, "one wheel notch moves three rows (Windows default)");
    explorer_handle_mouse(10, 100, 4, 1);        /* wheel up */
    TEST_ASSERT(ex->list_scroll_y == 0, "wheel up returns to the top");
    explorer_handle_mouse(10, 100, 4, 1);        /* and cannot go past it */
    TEST_ASSERT(ex->list_scroll_y == 0, "the wheel cannot scroll above the first row");

    /* keyboard: move the focus to the last entry and the list must follow it */
    if (ex_view_count(ex) > 0) {
        int last = ex_view_count(ex) - 1;
        explorer_clear_selection();
        ex->focus_idx = ex_view_entry(ex, last);
        ex->list_scroll_y = 0;
        explorer_handle_key(0xE050, 0);          /* Down: re-asserts the focus, then ensures visible */
        int need_bottom = last * row + row;
        TEST_ASSERT(ex->list_scroll_y + ex->list_view_h >= need_bottom &&
                    ex->list_scroll_y <= last * row,
                    "the keyboard scrolls the focused row into view (and does not overshoot it)");
    } else {
        printf("  ℹ no entries to focus; skipping the keyboard check\n");
    }
    explorer_shutdown();
}

static void test_file_ops(void) {
    printf("\n=== Test: File Operations (Clipboard) ===\n");
    
    explorer_init();
    
    ExExplorerState *ex = explorer_state();
    
    /* Copy with no selection */
    ex->selection_count = 0;
    explorer_copy();
    TEST_ASSERT(ex->clipboard_count == 0, "copy with no selection -> empty clipboard");
    
    /* Cut with no selection */
    explorer_cut();
    TEST_ASSERT(ex->clipboard_count == 0, "cut with no selection -> empty clipboard");
    
    /* Paste with empty clipboard */
    explorer_paste();
    TEST_ASSERT(!ex->file_op.in_progress, "paste with empty clipboard -> no op");
    
    /* Delete with no selection */
    explorer_delete(false);
    TEST_ASSERT(!ex->file_op.in_progress, "delete with no selection -> no op");
    
    explorer_shutdown();
}

static void test_helpers(void) {
    printf("\n=== Test: Helper Functions ===\n");
    
    explorer_init();
    
    char buf[64];
    
    /* Test type strings */
    TEST_ASSERT_STR_EQ(explorer_type_str(EX_ENTRY_FILE), "File", "type_str FILE");
    TEST_ASSERT_STR_EQ(explorer_type_str(EX_ENTRY_DIR), "Folder", "type_str DIR");
    TEST_ASSERT_STR_EQ(explorer_type_str(EX_ENTRY_DRIVE), "Drive", "type_str DRIVE");
    TEST_ASSERT_STR_EQ(explorer_type_str(EX_ENTRY_ZIP), "Archive", "type_str ZIP");
    
    /* Test view mode names */
    TEST_ASSERT_STR_EQ(explorer_view_mode_name(EX_VIEW_DETAILS), "Details", "view_mode DETAILS");
    TEST_ASSERT_STR_EQ(explorer_view_mode_name(EX_VIEW_ICONS), "Icons", "view_mode ICONS");
    TEST_ASSERT_STR_EQ(explorer_view_mode_name(EX_VIEW_LIST), "List", "view_mode LIST");
    TEST_ASSERT_STR_EQ(explorer_view_mode_name(EX_VIEW_TILES), "Tiles", "view_mode TILES");
    
    /* Test type colors */
    uint32_t file_color = explorer_type_color(EX_ENTRY_FILE);
    uint32_t dir_color = explorer_type_color(EX_ENTRY_DIR);
    TEST_ASSERT(file_color == 0xFFFFFF, "file color white");
    TEST_ASSERT(dir_color == 0xFFD700, "dir color gold");
    
    /* Test format_size */
    explorer_format_size(512, buf, sizeof(buf));
    TEST_ASSERT_STR_EQ(buf, "512 B", "format_size 512");
    
    explorer_format_size(1024, buf, sizeof(buf));
    TEST_ASSERT_STR_EQ(buf, "1.0 KB", "format_size 1KB");
    
    explorer_format_size(1024 * 1024, buf, sizeof(buf));
    TEST_ASSERT_STR_EQ(buf, "1.0 MB", "format_size 1MB");
    
    explorer_format_size(1024 * 1024 * 1024, buf, sizeof(buf));
    TEST_ASSERT_STR_EQ(buf, "1.0 GB", "format_size 1GB");
    
    /* format_time: a real timestamp formats, and ZERO is "Unknown", never the epoch. The previous
     * check was only strlen(buf) > 0, which "1969-12-31 19:00" passes -- the details pane showed
     * exactly that for a drive. */
    explorer_format_time(time(NULL), buf, sizeof(buf));
    TEST_ASSERT(strlen(buf) > 0, "format_time produces output");
    {
        char zero[64];
        explorer_format_time(0, zero, sizeof(zero));
        TEST_ASSERT_STR_EQ(zero, "Unknown", "format_time(0) is Unknown, not the epoch");
        TEST_ASSERT(strstr(zero, "1969") == NULL && strstr(zero, "1970") == NULL,
                    "format_time(0) mentions no epoch year");
        char neg[64];
        explorer_format_time((time_t)-5, neg, sizeof(neg));
        TEST_ASSERT_STR_EQ(neg, "Unknown", "a negative timestamp is Unknown too");
        char fixed[64];
        explorer_format_time((time_t)1700000000, fixed, sizeof(fixed));
        TEST_ASSERT(strlen(fixed) == 16 && fixed[4] == '-', "a real timestamp formats as YYYY-MM-DD HH:MM");
    }
    
    explorer_shutdown();
}

static void test_drive_enumeration(void) {
    printf("\n=== Test: Drive Enumeration ===\n");
    
    explorer_init();
    
    char paths[16][EX_MAX_PATH];
    char labels[16][64];
    int count = explorer_enumerate_drives(paths, labels, 16);
    
    TEST_ASSERT(count > 0, "enumerate_drives returns at least one drive");
    TEST_ASSERT(strcmp(paths[0], "/") == 0, "first drive is root");
    TEST_ASSERT(strlen(labels[0]) > 0, "first drive has label");
    
    printf("  ℹ Found %d drives:\n", count);
    for (int i = 0; i < count; i++) {
        printf("    %d: %s -> %s\n", i, labels[i], paths[i]);
    }
    
    explorer_shutdown();
}

static void test_history(void) {
    printf("\n=== Test: Navigation History ===\n");
    
    explorer_init();
    
    ExExplorerState *ex = explorer_state();
    
    explorer_navigate("/tmp");
    const char *path1 = explorer_current_path();
    
    explorer_navigate("/home");
    const char *path2 = explorer_current_path();
    
    /* Go back */
    explorer_go_back();
    TEST_ASSERT(strcmp(explorer_current_path(), path1) == 0, "go_back works");
    
    /* Go forward */
    explorer_go_forward();
    TEST_ASSERT(strcmp(explorer_current_path(), path2) == 0, "go_forward works");
    
    explorer_shutdown();
}

static void test_zip(void) {
    printf("\n=== Test: Zip Archive (Stub) ===\n");
    
    explorer_init();
    
    ExExplorerState *ex = explorer_state();
    
    TEST_ASSERT(!explorer_is_in_zip(), "initially not in zip");

        /* Build a real, spec-valid ZIP fixture so the test is self-sufficient */
        TEST_ASSERT(make_real_zip("/tmp/test.zip", 5) == 0, "create zip fixture");
        /* Test with real zip file */
        bool ret = explorer_mount_zip("/tmp/test.zip");
        TEST_ASSERT(ret, "mount_zip returns true for real zip");
        TEST_ASSERT(explorer_is_in_zip(), "in_zip_archive is true after mount");
        TEST_ASSERT(ex->entry_count > 0, "entries populated from zip");

        explorer_unmount_zip();
        TEST_ASSERT(!ex->in_zip_archive, "unmount_zip clears flag");
    
        /* Test with non-existent file */
        ret = explorer_mount_zip("/fake/archive.zip");
        TEST_ASSERT(!ret, "mount_zip returns false for missing file");
    
    explorer_shutdown();
}

static void test_state_accessors(void) {
    printf("\n=== Test: State Accessors ===\n");
    
    explorer_init();
    
    ExExplorerState *s1 = explorer_state();
    ExExplorerState *s2 = explorer_state();
    TEST_ASSERT(s1 == s2, "explorer_state returns same pointer");
    
    const char *path = explorer_current_path();
    TEST_ASSERT(path != NULL, "explorer_current_path returns non-NULL");
    TEST_ASSERT(strlen(path) > 0, "current path not empty");
    
    explorer_shutdown();
}

/* -- New Feature Tests ------------------------------------------- */

static void test_search(void) {
    printf("\n=== Test: Search field (the Win11 toolbar box) ===\n");

    explorer_init();
    ExExplorerState *ex = explorer_state();

    /* A known list, not whatever the machine's root happens to hold: the search model is what is
     * under test, and a gate that depends on the host's files is a gate that fails on another box. */
    memset(ex->entries, 0, sizeof ex->entries);
    ex->entry_count = 3;
    snprintf(ex->entries[0].name, sizeof ex->entries[0].name, "report.png");
    snprintf(ex->entries[0].type_str, sizeof ex->entries[0].type_str, "PNG Image");
    snprintf(ex->entries[0].extension, sizeof ex->entries[0].extension, "png");
    snprintf(ex->entries[1].name, sizeof ex->entries[1].name, "notes.txt");
    snprintf(ex->entries[1].type_str, sizeof ex->entries[1].type_str, "Text Document");
    snprintf(ex->entries[1].extension, sizeof ex->entries[1].extension, "txt");
    snprintf(ex->entries[2].name, sizeof ex->entries[2].name, "Documents");
    snprintf(ex->entries[2].type_str, sizeof ex->entries[2].type_str, "Folder");
    ex->focus_idx = -1;
    ex_view_invalidate(ex);

    /* 1. No query: the view is the whole list. */
    ex_search_set(ex, "");
    ex_view_sync(ex);
    int total = ex_view_count(ex);
    TEST_ASSERT(total == ex->entry_count, "no query: every entry is visible");
    TEST_ASSERT(total == 3, "the test list is the three entries it was given");

    /* 2. Name, extension and type all match -- the three things a user types. */
    ex_search_set(ex, "repo");
    TEST_ASSERT(ex_view_count(ex) == 1 && ex_view_entry(ex, 0) == 0, "a name substring finds one entry");
    ex_search_set(ex, "png");
    TEST_ASSERT(ex_view_count(ex) == 1 && ex_view_entry(ex, 0) == 0, "an extension finds the image");
    ex_search_set(ex, "folder");
    TEST_ASSERT(ex_view_count(ex) == 1 && ex_view_entry(ex, 0) == 2, "a type string finds the folder");

    /* 3. Invariant: every visible row is an entry that MATCHES the query. This is the assertion that
     *    catches a filter applied to the drawing but not to the hit-test. */
    ex_search_set(ex, "o");
    int all_match = 1;
    for (int r = 0; r < ex_view_count(ex); r++) {
        int e = ex_view_entry(ex, r);
        if (e < 0 || !ex_entry_matches_search(&ex->entries[e], "o")) { all_match = 0; break; }
    }
    TEST_ASSERT(all_match, "every visible row matches the query");
    ex_search_set(ex, "p");     /* only report.png holds a p */
    TEST_ASSERT(ex_view_count(ex) < total, "a matching query hides the entries it does not match");

    /* 4. Case-insensitive: the same query shouted shows the same rows (Windows behaviour). */
    int before = ex_view_count(ex);      /* still the "p" view */
    ex_search_set(ex, "P");
    TEST_ASSERT(ex_view_count(ex) == before, "search ignores case");
    ex_search_set(ex, "repo");

    /* 4. A query matching nothing empties the list, and row 0 stops being an entry (a click on that
     *    row must find nothing rather than entry 0). */
    ex_search_set(ex, "zzzz-no-such-entry-xyz");
    TEST_ASSERT(ex_view_count(ex) == 0, "a query matching nothing shows nothing");
    TEST_ASSERT(ex_view_entry(ex, 0) == -1, "row 0 of an empty view is not an entry");

    /* 5. Focus is clamped: a selection past the new end is what makes Delete act on nothing. */
    ex_search_clear(ex);
    ex->focus_idx = ex->entry_count - 1;
    ex_search_set(ex, "zzzz-no-such-entry-xyz");
    TEST_ASSERT(ex->focus_idx < ex_view_count(ex), "focus is clamped into the filtered view");
    ex_search_clear(ex);
    TEST_ASSERT(ex_view_count(ex) == ex->entry_count, "clearing the query restores the list");

    /* 6. The field's box: absent when the toolbar is too narrow to hold it, and otherwise to the left
     *    of the view label -- the click handler asks the same function, so a field that was not drawn
     *    cannot be focused. */
    int fx, fy, fw, fh;
    TEST_ASSERT(!ex_search_rect(ex, 0, 0, 500, ex_toolbar_h(), &fx, &fy, &fw, &fh),
                "no search field when the toolbar has no room for one");
    TEST_ASSERT(ex_search_rect(ex, 0, 0, 1024, ex_toolbar_h(), &fx, &fy, &fw, &fh),
                "the field exists on a normal toolbar");
    TEST_ASSERT(fx > 390, "the field sits right of the buttons");
    TEST_ASSERT(fx + fw <= 1024 - 180, "the field does not run under the view label");
    TEST_ASSERT(fh > 0 && fy + fh <= ex_toolbar_h(), "the field fits inside the toolbar strip");

    /* 6b. It has to be VISIBLE, not just state: render the toolbar onto a real surface and count the
     *     pixels the field paints. A field that exists in a struct and never draws is the failure this
     *     tree keeps shipping (the tab strip had the same gate for the same reason). */
    vbe_init(1024, 768);
    vbe_reset_clip();
    wubu_theme_set(THEME_DARK);
    vbe_fill_rect(0, 0, 1024, ex_toolbar_h(), 0x000000);   /* a known background to measure against */
    ex_search_set(ex, "");
    ex_render_toolbar(ex, NULL, 1024, 768, 0, 0, 1024, ex_toolbar_h());
    fx = fy = fw = fh = 0;
    bool have_rect = ex_search_rect(ex, 0, 0, 1024, ex_toolbar_h(), &fx, &fy, &fw, &fh);
    TEST_ASSERT(have_rect, "the field has a rect to measure");
    if (!have_rect) {        /* nothing was drawn: measuring a rect that does not exist is how this
                              * assertion used to meet uninitialised values (the mutation run hung) */
        explorer_shutdown();
        return;
    }
    int placeholder_px = 0;
    unsigned long placeholder_sig = 0;
    for (int yy = fy; yy < fy + fh; yy++)
        for (int xx = fx; xx < fx + fw; xx++) {
            uint32_t p = vbe_get_pixel(xx, yy);
            if (p != 0) placeholder_px++;
            placeholder_sig = placeholder_sig * 31u + p;
        }
    TEST_ASSERT(placeholder_px > fw, "the search field is painted, not just state");

    /* The placeholder and a query must render DIFFERENTLY -- otherwise the box shows "Search" while
     * the list is filtered, and the user has no idea why most files vanished. */
    vbe_fill_rect(0, 0, 1024, ex_toolbar_h(), 0x000000);
    ex_search_set(ex, "report");
    ex_render_toolbar(ex, NULL, 1024, 768, 0, 0, 1024, ex_toolbar_h());
    int query_px = 0;
    unsigned long query_sig = 0;
    for (int yy = fy; yy < fy + fh; yy++)
        for (int xx = fx; xx < fx + fw; xx++) {
            uint32_t p = vbe_get_pixel(xx, yy);
            if (p != 0) query_px++;
            query_sig = query_sig * 31u + p;
        }
    TEST_ASSERT(query_px > 0, "the typed query paints inside the field");
    TEST_ASSERT(query_sig != placeholder_sig,
                "a typed query renders differently from the placeholder");
    ex_search_clear(ex);

    /* 7. Ctrl+F focuses the field (the find-next modal is gone). */
    explorer_handle_key('f', 0x02);          /* MOD_CTRL */
    TEST_ASSERT(ex->search_active, "Ctrl+F focuses the search field");
    explorer_handle_key('z', 0);             /* a text field eats the character */
    TEST_ASSERT(strcmp(ex->search, "z") == 0, "typing filters instead of running a shortcut");
    explorer_handle_key(0x01, 0);            /* Esc */
    TEST_ASSERT(!ex->search_active && ex->search[0] == '\0', "Esc clears and releases the field");

    /* Negative control: MOD_ALT is 0x04, the mask this test used to pass as Ctrl. It must not focus
     * the field, so a following character must not become the query. */
    explorer_handle_key('f', 0x04);
    explorer_handle_key('q', 0);
    TEST_ASSERT(!ex->search_active && ex->search[0] == '\0',
                "MOD_ALT is NOT read as Ctrl (the field did not open)");

    explorer_shutdown();
}


static void test_shift_select(void) {
    printf("\n=== Test: Shift-Select (Mouse) ===\n");

    explorer_init();

    /* Simulate shift key being pressed in key handler */
    explorer_handle_key(0xE048, 0x01); /* Up arrow + Shift modifier */
    /* The key handler sets g_shift_pressed = true when mods & 0x01 */
    /* The mouse handler then uses this state for shift-click selection */
    TEST_ASSERT(1, "shift key tracking compiles and runs without crash");

    /* Test shift-click via mouse handler */
    explorer_handle_mouse(300, 150, 1, 1);
    TEST_ASSERT(1, "mouse handler with shift pressed doesn't crash");

    explorer_shutdown();
}

static void test_image_preview(void) {
    printf("\n=== Test: Image Preview ===\n");

    explorer_init();
    ExExplorerState *ex = explorer_state();

    /* Test no-data preview (no pixels loaded) */
    ex->preview.type = EX_PREVIEW_IMAGE;
    ex->preview.img_w = 100;
    ex->preview.img_h = 100;
    ex->preview.img_pixels = NULL;
    /* Render should not crash */
    explorer_render(NULL, 1024, 768);
    TEST_ASSERT(1, "image preview with NULL pixels doesn't crash");

    /* Test with pixel data */
    uint32_t pixels[100 * 100];
    memset(pixels, 0xFF00FF00, sizeof(pixels)); /* Green */
    ex->preview.img_pixels = pixels;
    ex->preview.img_w = 100;
    ex->preview.img_h = 100;
    explorer_render(NULL, 1024, 768);
    TEST_ASSERT(1, "image preview with pixel data doesn't crash");

    /* Test with large image (needs downscaling) */
    uint32_t big_pixels[400 * 300];
    memset(big_pixels, 0x00FF0000, sizeof(big_pixels)); /* Blue */
    ex->preview.img_pixels = big_pixels;
    ex->preview.img_w = 400;
    ex->preview.img_h = 300;
    explorer_render(NULL, 1024, 768);
    TEST_ASSERT(1, "image preview with large image doesn't crash");

    /* Cleanup */
    ex->preview.img_pixels = NULL;
    ex->preview.type = EX_PREVIEW_NONE;
    explorer_shutdown();
}

/* -- Main --------------------------------------------------------- */

/* The unification property: whatever the guest STORE holds is what File Manager
 * lists -- same namespace Notepad writes into, folders included, and only direct
 * children at the requested depth. */
static void test_guest_store_visible(void) {
    printf("\n=== Test: guest store is what Explorer lists ===\n");
    extern int  fs_add_file(const char *, const uint8_t *, uint32_t);
    extern int  fs_add_dir(const char *);
    extern void fs_reset(void);

    fs_reset();
    fs_add_file("notes.txt", (const uint8_t *)"hello", 5);
    fs_add_dir("Documents");
    fs_add_file("Documents/report.txt", (const uint8_t *)"q", 1);

    explorer_init();
    ExExplorerState *ex = explorer_state();

    bool saw_notes = false, saw_documents = false;
    for (int i = 0; i < ex->entry_count; i++) {
        if (strcmp(ex->entries[i].name, "notes.txt") == 0) saw_notes = true;
        if (strcmp(ex->entries[i].name, "Documents") == 0) {
            saw_documents = true;
            TEST_ASSERT(ex->entries[i].type == EX_ENTRY_DIR,
                        "a folder appears as a folder, not a file");
        }
        /* Nested entries must NOT surface in the parent listing. */
        TEST_ASSERT(strcmp(ex->entries[i].name, "report.txt") != 0,
                    "nested entry stays out of the parent listing");
    }

    TEST_ASSERT(saw_notes, "a file saved through the guest store is visible");
    TEST_ASSERT(saw_documents, "a folder created in the guest store is visible");

    /* Descending works too -- this is what "File Manager" means. */
    ex_scan_directory("/Documents");
    bool saw_nested = false;
    for (int i = 0; i < ex->entry_count; i++)
        if (strcmp(ex->entries[i].name, "report.txt") == 0) saw_nested = true;
    TEST_ASSERT(saw_nested, "descending into the folder reveals its contents");

    fs_reset();
    explorer_shutdown();
}

/* File operations must act on the GUEST store.  Before this, Delete on a document
 * saved by Notepad either failed silently or removed an unrelated host file,
 * because the workers went straight to ex_9p_*() (host paths). */
static void test_guest_file_ops(void) {
    printf("\n=== Test: copy/move/delete act on guest files ===\n");
    extern int   fs_add_file(const char *, const uint8_t *, uint32_t);
    extern int   fs_add_dir(const char *);
    extern void  fs_reset(void);

    fs_reset();
    fs_add_file("a.txt", (const uint8_t *)"payload!", 8);
    fs_add_dir("Folder");
    fs_add_file("Folder/inner.txt", (const uint8_t *)"inside", 6);
    explorer_init();

    ExExplorerState *ex = explorer_state();

    /* -- COPY a file into another folder -- */
    memset(&ex->file_op, 0, sizeof(ex->file_op));
    ex->file_op.type = EX_OP_COPY;
    strncpy(ex->file_op.dest_path, "/Folder", sizeof(ex->file_op.dest_path) - 1);
    snprintf(ex->file_op.paths[0], sizeof(ex->file_op.paths[0]), "%s", "a.txt");
    ex->file_op.count = 1;
    ex_handle_file_op(ex);

    TEST_ASSERT(guest_file_exists("Folder/a.txt"),
                "copy creates the destination in the guest store");
    TEST_ASSERT(!guest_file_exists("a.txt") == false,
                "copy leaves the original in place");

    /* -- MOVE it back out -- */
    memset(&ex->file_op, 0, sizeof(ex->file_op));
    ex->file_op.type = EX_OP_MOVE;
    strncpy(ex->file_op.dest_path, "/", sizeof(ex->file_op.dest_path) - 1);
    snprintf(ex->file_op.paths[0], sizeof(ex->file_op.paths[0]),
             "%s", "Folder/a.txt");
    ex->file_op.count = 1;
    ex_handle_file_op(ex);

    TEST_ASSERT(guest_file_exists("a.txt"), "move relocates the entry");
    TEST_ASSERT(!guest_file_exists("Folder/a.txt"),
                "move removes the source (not a silent duplicate)");

    /* -- DELETE a folder recursively -- */
    memset(&ex->file_op, 0, sizeof(ex->file_op));
    ex->file_op.type = EX_OP_DELETE;
    snprintf(ex->file_op.paths[0], sizeof(ex->file_op.paths[0]), "%s", "Folder");
    ex->file_op.count = 1;
    ex_handle_file_op(ex);

    TEST_ASSERT(!guest_file_is_dir("Folder"),
                "delete removes the folder itself");
    TEST_ASSERT(!guest_file_exists("Folder/inner.txt"),
                "delete removes everything INSIDE it too");

    fs_reset();
    explorer_shutdown();
}

/* Context-menu row geometry -- the contract between the renderer and hit-testing.
 *
 * The menu was entirely unclickable before, and it becomes unclickable again the moment
 * these two disagree, so the mapping is pinned here instead of living only in a comment.
 * Rows MUST mirror ex_render_context_menu:
 *   0..4 Open/Open With.../Cut/Copy/Paste | 5 separator | 6..8 Delete/Rename/Properties
 */
static void test_ctx_menu_rows(void) {
    printf("\n=== Test: context menu row geometry ===\n");

    const int mx = 200, my = 200;         /* menu origin */

    /* THE ROUND TRIP IS THE CONTRACT. The renderer draws item `i` at
     * menu_y + 2 + ex_ctx_item_row(i) * EX_CTX_ITEM_H; the input path converts a click
     * to a row with ex_ctx_row_at() and then back to an item with ex_ctx_item_at_row().
     * If any of those three disagree, the menu becomes unclickable -- which is how it
     * shipped. So walk every item through all three and demand identity. */
    for (int i = 0; i < EX_CTX_ITEMS; i++) {
        int row = ex_ctx_item_row(i);
        TEST_ASSERT(row >= 0, "item has a display row");
        int y = my + 2 + row * EX_CTX_ITEM_H + 1;      /* 1px inside its own row */
        int clicked_row = ex_ctx_row_at(mx + 5, y, mx, my);
        int clicked_item = ex_ctx_item_at_row(clicked_row);
        if (row < 0 || clicked_item != i) {
            char msg[96];
            snprintf(msg, sizeof(msg),
                     "item %d: drawn at row %d, click resolves to item %d",
                     i, row, clicked_item);
            TEST_ASSERT(0, msg);
        } else {
            tests_passed++;          /* no tests_run counter in this harness */
        }
    }

    /* The separator occupies a row of its own and must never resolve to an item. */
    int sep_row = EX_CTX_SEPARATOR_ROW;
    TEST_ASSERT(ex_ctx_row_at(mx + 5, my + 2 + sep_row * EX_CTX_ITEM_H + 1, mx, my)
                    == sep_row,
                "the separator row is clickable as a row");
    TEST_ASSERT(ex_ctx_item_at_row(sep_row) == -1,
                "the separator row is not an item");
    TEST_ASSERT(ex_ctx_item_at_row(EX_CTX_ROWS) == -1, "a row past the last is refused");
    TEST_ASSERT(ex_ctx_item_row(-1) == -1, "a negative item is refused");
    TEST_ASSERT(ex_ctx_item_row(EX_CTX_ITEMS) == -1, "an item past the last is refused");

    /* Refusals that must stay refusals. The menu's top edge is menu_y+2, so a click at
     * exactly that y IS row 0; only ABOVE it is empty. All four arguments, always --
     * an earlier version of this test passed two, which is undefined behaviour. */
    TEST_ASSERT(ex_ctx_row_at(mx - 5,    my + 2, mx, my) == -1, "left of the menu refused");
    TEST_ASSERT(ex_ctx_row_at(mx + 1000, my + 2, mx, my) == -1, "right of the menu refused");
    TEST_ASSERT(ex_ctx_row_at(mx + 5,    my + 1, mx, my) == -1, "above the menu refused");
    TEST_ASSERT(ex_ctx_row_at(mx + 5,    my + 2, mx, my) == 0,  "menu top edge is row 0");
    TEST_ASSERT(ex_ctx_row_at(mx + 5,    my + 2, -1,  my) == -1,
                "closed menu refuses all clicks");
}


static void test_tabs(void) {
    printf("\n=== Test: Tabs (Win11) ===\n");

    explorer_init();
    TEST_ASSERT(explorer_tab_count() == 1, "one tab exists as soon as the explorer opens");

    explorer_navigate("/tmp");
    int t1 = explorer_tab_open("/home");
    TEST_ASSERT(t1 == 1, "a second tab was created");
    TEST_ASSERT(explorer_tab_count() == 2, "two tabs");
    TEST_ASSERT(strcmp(explorer_current_path(), "/home") == 0, "the new tab is active at /home");

    /* Switching saves the active tab and restores the target's path -- the whole point. */
    TEST_ASSERT(explorer_tab_switch(0), "switched to tab 0");
    TEST_ASSERT(strcmp(explorer_current_path(), "/tmp") == 0, "tab 0 restored /tmp");
    TEST_ASSERT(strcmp(explorer_tab_path(1), "/home") == 0, "tab 1 remembers /home");

    TEST_ASSERT(explorer_tab_close(1), "closed tab 1");
    TEST_ASSERT(explorer_tab_count() == 1, "one tab left");
    TEST_ASSERT(!explorer_tab_close(0), "the last tab is not closable");

    /* Geometry: the strip owns a band, and two cards do not overlap. */
    int w0 = 0, w1 = 0, x0 = 0, x1 = 0;
    explorer_tab_open("/tmp");
    TEST_ASSERT(explorer_tab_rect(0, 1024, &x0, &w0), "tab 0 has a rect");
    TEST_ASSERT(explorer_tab_rect(1, 1024, &x1, &w1), "tab 1 has a rect");
    TEST_ASSERT(x1 >= x0 + w0, "tab cards do not overlap");
    TEST_ASSERT(x1 + w1 <= 1024, "tab cards stay inside the width");
    int expect_top = ex_breadcrumb_h() +
                     (g_explorer.toolbar_visible ? ex_toolbar_h() : 0) + ex_tab_h();
    TEST_ASSERT(ex_content_top() == expect_top,
                "content starts below breadcrumbs + toolbar + strip");

    /* It has to be VISIBLE: render and count pixels the strip painted in its band.
     * explorer_render() returns early unless the explorer is OPEN -- every other render
     * assertion in this file only checks "doesn't crash", which is why none of them would
     * have noticed a surface that never painted. */
    /* A real surface, and the strip's own renderer: explorer_render() returns early unless
     * explorer_is_open(), and that asks the WM for a window this link graph does not carry.
     * Driving ex_render_tabs() directly measures the drawing rather than the window. */
    int strip_y = ex_breadcrumb_h() + (g_explorer.toolbar_visible ? ex_toolbar_h() : 0);
    vbe_init(1024, 768);
    vbe_reset_clip();     /* a clip left from an earlier test silently discards every fill */
    wubu_theme_set(THEME_DARK);
    ex_render_tabs(&g_explorer, 1024, strip_y, ex_tab_h());
    /* Count across BOTH cards: the active one paints accent, the inactive one paints the
     * window face, and "non-zero" alone assumed the face was non-black -- with no theme set
     * it is black, so the first version of this gate measured nothing. */
    int painted = 0;
    for (int y = strip_y; y < strip_y + ex_tab_h(); y++)
        for (int x = x0; x < x1 + w1; x++)
            if (vbe_get_pixel(x, y) != 0) painted++;
    TEST_ASSERT(painted > w0 * 2, "the tab strip is painted, not just state");

    explorer_shutdown();
}

/* -- Libraries: a merged list over several real folders -------------------------------- */
static void test_library(void) {
    printf("\n-- Libraries --\n");

    char root[] = "/tmp/extestXXXXXX";
    if (!mkdtemp(root)) { TEST_ASSERT(0, "temp dir for the library fixture"); return; }
    char home[300], conf[400], pics[400], albums[400], f1[500], f2[500];
    snprintf(home, sizeof home, "%s/home", root);
    snprintf(conf, sizeof conf, "%s/libraries.conf", root);
    snprintf(pics, sizeof pics, "%s/Pictures", home);
    snprintf(albums, sizeof albums, "%s/Albums", home);
    snprintf(f1, sizeof f1, "%s/one.txt", pics);
    snprintf(f2, sizeof f2, "%s/two.txt", albums);
    mkdir(home, 0755); mkdir(pics, 0755); mkdir(albums, 0755);
    FILE *g = fopen(f1, "w"); if (g) { fputs("one", g); fclose(g); }
    g = fopen(f2, "w"); if (g) { fputs("two", g); fclose(g); }
    setenv("HOME", home, 1);
    setenv("WUBU_LIBRARIES_CONF", conf, 1);

    explorer_init();
    TEST_ASSERT(!explorer_in_library(), "a fresh Explorer is not in a library");

    /* Put a second folder in Pictures so the view has to merge two directories. */
    {
        WubuLibraries libs;
        wubu_libraries_load(&libs);
        (void)wubu_library_add(&libs, WUBU_LIB_PICTURES, albums);
        (void)wubu_libraries_save(&libs);
    }

    TEST_ASSERT(explorer_open_library(WUBU_LIB_PICTURES), "the Pictures library opens");
    TEST_ASSERT(explorer_in_library(), "the Explorer knows it is in a library");
    TEST_ASSERT(explorer_library_id() == WUBU_LIB_PICTURES, "the open library is Pictures");

    ExExplorerState *ex = explorer_state();
    TEST_ASSERT(ex->entry_count >= 2, "the merged list holds the files from both folders");
    bool saw_one = false, saw_two = false;
    for (int i = 0; i < ex->entry_count; i++) {
        if (strcmp(ex->entries[i].name, "one.txt") == 0) saw_one = true;
        if (strcmp(ex->entries[i].name, "two.txt") == 0) saw_two = true;
        TEST_ASSERT(ex->entries[i].full_path[0] == '/', "every merged entry has an absolute path");
        TEST_ASSERT(ex->entries[i].type_str[0] != '\0', "every merged entry names its source folder");
    }
    TEST_ASSERT(saw_one && saw_two, "files from both library folders are listed");

    char status[160];
    ex_library_status(ex, status, sizeof status);
    TEST_ASSERT(strstr(status, "Pictures library") != NULL, "the status bar names the library");
    TEST_ASSERT(strstr(status, "2 folder") != NULL, "the status bar counts the library's folders");

    /* The nav-pane shortcuts: the hit-test must agree with the block the renderer draws. */
    int block = ex_library_block_h();
    int tree_y = ex_content_top();
    for (int i = 0; i < 4; i++) {
        int sy = tree_y + i * (block / 4);
        TEST_ASSERT(ex_hit_library_shortcut(ex, tree_y, 10, sy + 5) == i,
                    "each shortcut row hits its own library");
    }
    TEST_ASSERT(ex_hit_library_shortcut(ex, tree_y, 10, tree_y + block) == -1,
                "below the block is the tree, not a shortcut");

    /* Navigating to a real folder leaves library mode: a merged list that survives navigation would
     * show a folder's contents under another folder's name. */
    explorer_navigate(pics);
    TEST_ASSERT(!explorer_in_library(), "navigating to a real path leaves library mode");
    /* This graph scans through the stub filesystem, so the count is not asserted here -- what matters
     * is that the merged entries are GONE, not what a stubbed directory scan returns. */
    bool leaked = false;
    for (int i = 0; i < ex->entry_count; i++)
        if (strcmp(ex->entries[i].name, "two.txt") == 0) leaked = true;
    TEST_ASSERT(!leaked, "a real folder does not keep showing the library's other files");

    /* Refresh inside a library re-merges instead of scanning the anchor folder. */
    TEST_ASSERT(explorer_open_library(WUBU_LIB_PICTURES), "the library reopens");
    explorer_refresh();
    TEST_ASSERT(explorer_in_library(), "refresh keeps library mode");
    TEST_ASSERT(explorer_state()->entry_count >= 2, "refresh re-merges both folders");

    /* The pseudo-path is what the nav pane navigates to, so it must route to the library. */
    explorer_navigate("//lib:2");
    TEST_ASSERT(explorer_library_id() == WUBU_LIB_MUSIC, "the //lib:<id> path opens that library");

    explorer_shutdown();
    char rm[500];
    snprintf(rm, sizeof rm, "rm -rf '%s'", root);
    if (system(rm) != 0) { /* best effort */ }
}

/* -- Menu bar: the strip is File / Edit / View, and every title is a target ------------------ */
static void test_menubar(void) {
    printf("\n-- Menu bar --\n");
    explorer_init();
    ExExplorerState *ex = explorer_state();

    TEST_ASSERT(ex_menubar_count() == 3, "three menus: File, Edit, View");
    TEST_ASSERT(strcmp(ex_menubar_title(0), "File") == 0, "menu 0 is File");
    TEST_ASSERT(ex_menubar_title(3) == NULL, "there is no fourth menu");

    int last_r = -1;
    for (int i = 0; i < ex_menubar_count(); i++) {
        int bx, by, bw, bh;
        TEST_ASSERT(ex_menubar_title_rect(i, 0, 0, ex_toolbar_h(), &bx, &by, &bw, &bh),
                    "every title has a rect");
        TEST_ASSERT(by >= 0 && by + bh <= ex_toolbar_h(), "every title sits inside the strip");
        TEST_ASSERT(bx > last_r, "titles are laid out left to right without overlap");
        last_r = bx + bw;
        TEST_ASSERT(bw > vbe_text_width(ex_menubar_title(i), 1), "the cell is wider than its text");
    }

    /* Every menu item must be reachable by hit-test, and its row must lie below the title. */
    for (int m = 0; m < ex_menubar_count(); m++) {
        for (int i = 0; i < 8; i++) {
            int bx, by, bw, bh;
            if (!ex_menubar_item_rect(ex, m, i, 0, 0, ex_toolbar_h(), &bx, &by, &bw, &bh)) break;
            TEST_ASSERT(by >= ex_toolbar_h(), "dropdown rows hang below the bar");
            TEST_ASSERT(bw > 0 && bh > 0, "a menu row is a real target");
        }
    }

    /* Opening a menu, then choosing a view mode, must actually change the view. */
    ex->menubar_open = 2;                      /* View */
    int before = (int)ex->view_mode;
    ex_menubar_dispatch(ex, 2, 1);             /* Icons */
    TEST_ASSERT((int)ex->view_mode != before, "View -> Icons changes the view mode");
    TEST_ASSERT(ex->menubar_open == -1, "choosing an item closes the menu");
}


/* ------------------------------------------------------------------------------------------------
 * file_assoc: what opens a file. Explorer's old answer was an inline strcmp chain that knew only source
 * files, so double-clicking a .txt did NOTHING. These checks pin the table AND the dispatch.
 * ---------------------------------------------------------------------------------------------- */
static void test_file_association(void)
{
    TEST_ASSERT(file_assoc_kind("notes.txt")   == ASSOC_NOTEPAD, "a .txt opens in Notepad");
    TEST_ASSERT(file_assoc_kind("/a/b/LOG.TXT") == ASSOC_NOTEPAD, "extension matching is case-insensitive");
    TEST_ASSERT(file_assoc_kind("main.c")      == ASSOC_WCODE,   ".c goes to W-Code");
    TEST_ASSERT(file_assoc_kind("app.wet")     == ASSOC_WET,     "a .WET applet goes to the applet host");
    TEST_ASSERT(file_assoc_kind("photo.png")   == ASSOC_NONE,    "an image has NO handler rather than a guess");
    TEST_ASSERT(file_assoc_kind("README")      == ASSOC_NONE,    "no extension means no handler");
    TEST_ASSERT(file_assoc_kind("a/b.c/dump")  == ASSOC_NONE,    "a dot in a DIRECTORY is not an extension");
    TEST_ASSERT(strcmp(file_assoc_label(ASSOC_NOTEPAD), "Notepad") == 0, "the label names the app the user will see");

    /* The DISPATCH, not just the table: opening an entry must take the Notepad path. Before this, a .txt
     * double-click fell off the end of the strcmp chain and did nothing at all. */
    static ExExplorerState ex;
    memset(&ex, 0, sizeof ex);
    ex.entry_count = 1;
    snprintf(ex.entries[0].name, sizeof ex.entries[0].name, "notes.txt");
    snprintf(ex.entries[0].full_path, sizeof ex.entries[0].full_path, "/notes.txt");
    snprintf(ex.entries[0].extension, sizeof ex.entries[0].extension, "txt");
    ex.entries[0].type = EX_ENTRY_FILE;
    explorer_test_set_notepad(count_notepad);
    explorer_open_entry(&ex, 0);
    TEST_ASSERT(g_notepad_calls == 1, "opening a .txt CALLS the Notepad handler exactly once (not just decides)");
    TEST_ASSERT(explorer_test_last_assoc() == ASSOC_NOTEPAD,
                "and double-clicking that file really takes the Notepad path");
}

/* The list must not draw one tinted square for every entry: a .c file, a .png and
 * a folder are different THINGS, and at 16 px the icon is the only thing saying so. */
static void test_file_type_icons(void) {
    printf("\\n[file-type icons]\\n");

    TEST_ASSERT(wubu_file_type_for("main.c", 0) == WUBU_FT_CODE, "a .c file is CODE");
    TEST_ASSERT(wubu_file_type_for("shot.PNG", 0) == WUBU_FT_IMAGE, "extension match is case-insensitive");
    TEST_ASSERT(wubu_file_type_for("hello.wubu", 0) == WUBU_FT_ARCHIVE, ".wubu is an ARCHIVE");
    TEST_ASSERT(wubu_file_type_for("cons", 0) == WUBU_FT_GENERIC, "no extension is GENERIC");
    TEST_ASSERT(wubu_file_type_for("anything", 1) == WUBU_FT_FOLDER, "a directory is FOLDER");
    TEST_ASSERT(wubu_file_type_for(".bashrc", 0) == WUBU_FT_GENERIC, "a leading dot is a name, not an extension");
    TEST_ASSERT_STR_EQ(wubu_file_type_label(WUBU_FT_CODE), "Source File", "the Type column label is owned here");

    /* The GLYPHS themselves are pinned in test_wm, which links the chrome blit
     * this module draws through; the classification above is this gate's job. */
}

/* This graph links the file-type owner for its CLASSIFICATION. The glyph blit it
 * draws through belongs to the chrome (one rasteriser in the product build), so
 * stub it here -- the same pattern the other lean test graphs use. The glyphs
 * themselves are pinned in test_wm, which does link the chrome. */
void chrome_icon_draw_mask(const unsigned char *mask, int x, int y, int w, int h, uint32_t ink) {
    (void)mask; (void)x; (void)y; (void)w; (void)h; (void)ink;
}


/* RIGHT-CLICK REACHABILITY. The Explorer context menu was gated as a DATA STRUCTURE (row geometry,
 * item round-trip) while the interaction that OPENS it was never asserted -- and in the shipped tree it
 * could not open at all, because the host handed the guest a button MASK where a button NUMBER was
 * expected (right = mask 2 = "middle"). A menu nobody can open is not a feature. */
static void test_right_click_opens_menu(void) {
    printf("\n=== Test: right-click opens the context menu ===\n");
    explorer_init();
    ExExplorerState *ex = explorer_state();
    ex->context_menu_x = -1;

    int lx = ex->tree_w + 30;
    int ly = ex_content_top() + 20;
    explorer_handle_mouse(lx, ly, 3, 1);          /* btn 3 = right, kind 1 = down */
    TEST_ASSERT(ex->context_menu_x >= 0, "right-click inside the list opens a context menu");

    explorer_handle_mouse(5, ex_content_top() + 20, 1, 1);   /* left-click in the tree */
    TEST_ASSERT(ex->context_menu_x < 0, "a click elsewhere dismisses it");
    explorer_shutdown();
}


/* Every context-menu row must have a RESOLVING action master. The menu drew plain text while the icons
 * existed and were used elsewhere, so the art stopped at the layer boundary. This asserts the mapping the
 * renderer uses, by name -- an ordinal would silently bind the wrong glyph when art is added. */
static void test_ctx_menu_icons_resolve(void) {
    printf("\n=== Test: context-menu icons resolve ===\n");
    for (int i = 0; i < EX_CTX_ITEMS; i++) {
        const char *name = ex_ctx_icon_name(i);
        TEST_ASSERT(name != NULL, "every menu item names an icon");
        int idx = wubu_action_lookup(name);
        TEST_ASSERT(idx != WUBU_ACTION_UNKNOWN, "the named icon has a master");
        TEST_ASSERT(wubu_action_mask(idx) != NULL, "and a baked mask");
    }
}


/* Column fitting: the declared widths are wider than a narrow pane, and the overflow used to be painted
 * past the list edge -- "File Folder" rendered as "File". The layout is a contract, so it is tested as
 * one: a wide pane shows every column, a narrow one drops Date first and KEEPS Type readable. */
static void test_column_fit(void) {
    printf("\n=== Test: columns fit the pane ===\n");
    const int others[3] = { EX_COLUMN_SIZE_W, EX_COLUMN_TYPE_W, EX_COLUMN_DATE_W };
    int name_w = 0;

    int shown = ex_fit_columns(560, EX_COLUMN_NAME_MIN, others, 3, &name_w);
    TEST_ASSERT(shown == 3, "a wide pane shows Size, Type and Date");
    TEST_ASSERT(name_w + others[0] + others[1] + others[2] <= 560, "the total fits the pane");

    shown = ex_fit_columns(320, EX_COLUMN_NAME_MIN, others, 3, &name_w);
    TEST_ASSERT(shown == 2, "a narrow pane drops Date, not Type");
    TEST_ASSERT(name_w + others[0] + others[1] <= 320, "and the total still fits");
    TEST_ASSERT(name_w >= EX_COLUMN_NAME_MIN, "the name keeps its floor");

    shown = ex_fit_columns(200, EX_COLUMN_NAME_MIN, others, 3, &name_w);
    TEST_ASSERT(shown == 1, "a very narrow pane keeps Size only");
    TEST_ASSERT(name_w + others[0] <= 200, "and fits");

    shown = ex_fit_columns(100, EX_COLUMN_NAME_MIN, others, 3, &name_w);
    TEST_ASSERT(shown == 0, "below the floor no other column fits");
    TEST_ASSERT(name_w == 100, "the name takes what there is");
}

/* RESOLUTION MATRIX. "Supports all resolutions" is a claim about the layout owners, so this drives the
 * same functions the renderer uses -- panel arithmetic, the column fitter and the breadcrumb segment
 * geometry -- at the sizes real monitors run at. Fixed 1024x768 assumptions show up here as a list too
 * narrow for its columns or a chip painted past the right edge. */
static void test_resolution_matrix(void) {
    printf("\n=== Test: layout at every resolution ===\n");
    static const struct { int w, h; } modes[] = {
        {1024, 768}, {1280, 720}, {1366, 768}, {1600, 900}, {1920, 1080}, {2560, 1440},
    };
    for (size_t m = 0; m < sizeof modes / sizeof modes[0]; m++) {
        int fb_w = modes[m].w;
        int list_w = fb_w - EX_TREE_W - EX_PREVIEW_W;
        char msg[128];

        snprintf(msg, sizeof msg, "%dx%d: the list keeps room beside tree and preview", fb_w, modes[m].h);
        TEST_ASSERT(list_w >= 200, msg);

        const int others[3] = { EX_COLUMN_SIZE_W, EX_COLUMN_TYPE_W, EX_COLUMN_DATE_W };
        int name_w = 0;
        int shown = ex_fit_columns(list_w, EX_COLUMN_NAME_MIN, others, 3, &name_w);
        snprintf(msg, sizeof msg, "%dx%d: columns never exceed the list", fb_w, modes[m].h);
        int total = name_w;
        for (int i = 0; i < shown; i++) total += others[i];
        TEST_ASSERT(total <= list_w, msg);

        snprintf(msg, sizeof msg, "%dx%d: a desktop-sized list shows every column", fb_w, modes[m].h);
        TEST_ASSERT(shown == 3, msg);

        /* Breadcrumb: the last chip's right edge must stay inside the window. */
        explorer_init();
        strcpy(g_explorer.current_path, "/usr/share/applications");
        ex_update_breadcrumbs(&g_explorer);
        int last = g_explorer.breadcrumb_count - 1;
        int sx = 0, sy = 0, sw = 0;
        bool got = ex_breadcrumb_segment_rect(&g_explorer, last, 0, 0, &sx, &sy, &sw);
        snprintf(msg, sizeof msg, "%dx%d: the deepest breadcrumb chip fits the window", fb_w, modes[m].h);
        TEST_ASSERT(got && sx + sw <= fb_w, msg);
    }
}

#include "explorer_rename_props_test.c"

int main(void) {
    printf("╔══════════════════════════════════════════════════════════╗\n");
    printf("║  explorer Test Suite                              ║\n");
    printf("╚══════════════════════════════════════════════════════════╝\n");

    test_file_type_icons();
    test_init_shutdown();
    test_guest_store_visible();
    test_guest_file_ops();
    test_tabs();
    test_navigation();
    test_view_modes();
    test_sort();
    test_toggles();
    test_selection();
    test_list_scrolling();
    test_right_click_opens_menu();
    test_ctx_menu_icons_resolve();
    test_column_fit();
    test_resolution_matrix();
    test_standard_folders();
    test_file_association();
    test_file_ops();
    test_helpers();
    test_drive_enumeration();
    test_history();
    test_zip();
    test_state_accessors();
    test_search();
    test_shift_select();
    test_image_preview();
    test_ctx_menu_rows();
    test_library();
    test_menubar();
    test_inline_rename();
    test_properties_dialog();
    test_modal_key_dispatch();

    printf("\n╔══════════════════════════════════════════════════════════╗\n");
    printf("║  Results: %d passed, %d failed                          ║\n", tests_passed, tests_failed);
    printf("╚══════════════════════════════════════════════════════════╝\n");

    return tests_failed > 0 ? 1 : 0;
}
