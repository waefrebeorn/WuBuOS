/* explorer_rename_props_test.c -- the two actions that used to pretend.
 *
 * Included by explorer_test.c (one binary, one report). The oracle is the FILESYSTEM, not the
 * status line: a rename is proven by the old path being gone and the new one existing, and a cancel
 * is proven by the old path still existing. The stub's styxfs_rename is a real rename() for exactly
 * this reason.
 */
#include "wm.h"
#include <sys/stat.h>
#include <unistd.h>

extern int      fs_add_file(const char *, const uint8_t *, uint32_t);
extern int      fs_add_dir(const char *);
extern void     fs_reset(void);

static int rp_find(ExExplorerState *ex, const char *name) {
    for (int i = 0; i < ex->entry_count; i++)
        if (strcmp(ex->entries[i].name, name) == 0) return i;
    return -1;
}

static void rp_type(ExExplorerState *ex, const char *text) {
    for (const char *c = text; *c; c++) ex_rename_key(ex, (uint32_t)(unsigned char)*c);
}
static void test_inline_rename(void) {
    printf("\n-- Inline rename: the field, its keys, its commit --\n");

    /* The explorer lists the GUEST store, so the fixture lives there and the oracle is that store:
     * a rename is proven by the old entry being gone and the new one present. */
    fs_reset();
    fs_add_file("one.txt", (const uint8_t *)"one", 3);
    fs_add_file("two.txt", (const uint8_t *)"two", 3);
    explorer_init();
    ExExplorerState *ex = explorer_state();
    int idx = rp_find(ex, "one.txt");
    TEST_ASSERT(idx >= 0, "the fixture file is in the list");

    ex_rename_begin(ex, idx);
    TEST_ASSERT(ex->rename.active, "F2/menu opens a field instead of renaming behind your back");

    /* PAINT, not just state: the field must show the name it was seeded with. This caught an
     * aliasing bug -- vbe_ellipsize(text, w, text, cap) clears its output before measuring its
     * input, so the field drew an empty box while every state assertion passed. */
    {
        int x = 20, y = 20, w = 300, h = 24;
        vbe_init(1024, 768);
        vbe_fill_rect(x, y, w, h, 0x000000);
        ex_rename_render(ex, x, y, w, h);
        /* Ink is ANTIALIASED, so counting exact-colour pixels measures the caret, not the text.
         * Measure how far the inner area departs from the field's own face instead. */
        long with_seed = 0;
        const uint32_t face = tc()->win_face;
        for (int px = x + 3; px < x + w - 3; px++)
            for (int py = y + 3; py < y + h - 3; py++) {
                uint32_t d = vbe_get_pixel(px, py) ^ face;
                with_seed += (d & 0xFF) + ((d >> 8) & 0xFF) + ((d >> 16) & 0xFF);
            }

        ex_rename_key(ex, 8);            /* clear the selection -> empty buffer */
        vbe_fill_rect(x, y, w, h, 0x000000);
        ex_rename_render(ex, x, y, w, h);
        long empty = 0;
        for (int px = x + 3; px < x + w - 3; px++)
            for (int py = y + 3; py < y + h - 3; py++) {
                uint32_t d = vbe_get_pixel(px, py) ^ face;
                empty += (d & 0xFF) + ((d >> 8) & 0xFF) + ((d >> 16) & 0xFF);
            }

        char msg[160];
        snprintf(msg, sizeof msg, "the field paints the seeded name (ink %ld vs empty %ld)",
                 with_seed, empty);
        TEST_ASSERT(with_seed > empty * 2 && with_seed > 5000, msg);
        ex_rename_cancel(ex);
        ex_rename_begin(ex, idx);
    }
    TEST_ASSERT(strcmp(ex->rename.buf, "one.txt") == 0, "the field is seeded with the current name");
    TEST_ASSERT(ex->rename.cursor == (int)strlen("one.txt"), "the caret sits at the end");
    TEST_ASSERT(ex->rename.select_all, "the seed is selected, so the first keystroke replaces it");

    ex_rename_key(ex, 'z');
    TEST_ASSERT(strcmp(ex->rename.buf, "z") == 0, "typing replaces the selected seed");
    TEST_ASSERT(guest_file_exists("one.txt"), "nothing has changed while typing");

    ex_rename_key(ex, 27);
    TEST_ASSERT(!ex->rename.active, "Esc closes the field");
    TEST_ASSERT(guest_file_exists("one.txt"), "Esc leaves the file under its old name");
    TEST_ASSERT(!guest_file_exists("z"), "Esc does not create the typed name");

    ex_rename_begin(ex, idx);
    ex_rename_key(ex, 8);
    TEST_ASSERT(strcmp(ex->rename.buf, "") == 0, "Backspace on the selected seed clears it");
    ex_rename_key(ex, 'a');
    ex_rename_key(ex, 'b');
    ex_rename_key(ex, 8);
    TEST_ASSERT(strcmp(ex->rename.buf, "a") == 0, "Backspace removes the character before the caret");

    ex_rename_key(ex, 8);
    ex_rename_key(ex, '\r');
    TEST_ASSERT(ex->rename.active, "an empty name keeps the field open");
    TEST_ASSERT(strstr(ex->status_text, "cannot be empty") != NULL, "and says why, on the status bar");
    ex_rename_key(ex, 27);

    ex_rename_begin(ex, idx);
    rp_type(ex, "two.txt");
    ex_rename_key(ex, '\r');
    TEST_ASSERT(ex->rename.active, "a name already in the folder keeps the field open");
    TEST_ASSERT(strstr(ex->status_text, "already exists") != NULL, "and says so");
    TEST_ASSERT(guest_file_exists("two.txt") && guest_file_exists("one.txt"),
                "neither file is touched by the refusal");
    ex_rename_key(ex, 27);

    ex_rename_begin(ex, idx);
    rp_type(ex, "sub/one.txt");
    ex_rename_key(ex, '\r');
    TEST_ASSERT(ex->rename.active, "a name with a path separator keeps the field open");
    ex_rename_key(ex, 27);

    ex_rename_begin(ex, idx);
    rp_type(ex, "renamed.txt");
    ex_rename_key(ex, '\r');
    TEST_ASSERT(!ex->rename.active, "Enter closes the field");
    TEST_ASSERT(guest_file_exists("renamed.txt"), "the entry exists under the typed name");
    TEST_ASSERT(!guest_file_exists("one.txt"), "and no longer under the old one");
    TEST_ASSERT(rp_find(ex, "renamed.txt") >= 0, "the list was refreshed and shows the new name");
    TEST_ASSERT(ex->selection_count == 1 && ex->focus_idx >= 0 &&
                strcmp(ex->entries[ex->focus_idx].name, "renamed.txt") == 0,
                "the keyboard focus follows the file it renamed");

    idx = rp_find(ex, "renamed.txt");
    ex_rename_begin(ex, idx);
    ex_rename_key(ex, '\r');
    TEST_ASSERT(!ex->rename.active && guest_file_exists("renamed.txt"),
                "an unchanged name is a no-op, not an error");

    idx = rp_find(ex, "renamed.txt");
    ex_rename_begin(ex, idx);
    explorer_handle_key(0xE053, 0);
    TEST_ASSERT(guest_file_exists("renamed.txt"), "Delete cannot reach the list while renaming");
    ex_rename_key(ex, 27);

    explorer_shutdown();
}

static void test_properties_dialog(void) {
    printf("\n-- Properties: a dialog, not a status line --\n");

    fs_reset();
    fs_add_file("sample.txt", (const uint8_t *)"hello", 5);
    explorer_init();
    ExExplorerState *ex = explorer_state();
    int idx = rp_find(ex, "sample.txt");
    TEST_ASSERT(idx >= 0, "the fixture file is in the list");

    explorer_show_properties(idx);
    TEST_ASSERT(ex->props.active, "Properties opens a dialog");
    TEST_ASSERT(ex->props.entry == idx, "the dialog is about the selected entry");

    const int modes[6][2] = {{1024,768},{1280,720},{1366,768},{1600,900},{1920,1080},{2560,1440}};
    for (int m = 0; m < 6; m++) {
        int x, y, w, h;
        ex_props_rect(modes[m][0], modes[m][1], &x, &y, &w, &h);
        char msg[160];
        snprintf(msg, sizeof msg, "%dx%d: the dialog fits inside the screen", modes[m][0], modes[m][1]);
        TEST_ASSERT(x >= 0 && y >= 0 && x + w <= modes[m][0] && y + h <= modes[m][1], msg);
        snprintf(msg, sizeof msg, "%dx%d: the dialog keeps a readable minimum", modes[m][0], modes[m][1]);
        TEST_ASSERT(w >= 200 && h >= 120, msg);
    }

    int dx, dy, dw, dh;
    ex_props_rect(1024, 768, &dx, &dy, &dw, &dh);
    TEST_ASSERT(ex_props_hit(ex, 1024, 768, dx + dw / 2, dy + dh / 2), "a click inside hits the dialog");
    TEST_ASSERT(!ex_props_hit(ex, 1024, 768, 2, 2), "a click in the corner does not");

    ex_props_key(ex, 'q');
    TEST_ASSERT(ex->props.active, "an ordinary key does not dismiss the dialog");
    ex_props_key(ex, '\r');
    TEST_ASSERT(!ex->props.active, "Enter dismisses it");

    explorer_show_properties(idx);
    ex_props_key(ex, 27);
    TEST_ASSERT(!ex->props.active, "Esc dismisses it");

    /* The dialog must be PAINTED, not just state. explorer_render() returns early unless the
     * explorer window is open, so the dialog's own renderer is driven against a real surface --
     * the same call explorer_render() makes for it. */
    explorer_show_properties(idx);
    vbe_init(1024, 768);
    ex_props_render(ex, 0, 0, 1024, 768);
    ex_props_rect(1024, 768, &dx, &dy, &dw, &dh);
    int painted = 0;
    for (int x = dx + 4; x < dx + dw - 4; x += 4)
        for (int y = dy + 4; y < dy + dh - 4; y += 4)
            if (vbe_get_pixel(x, y) != 0) painted++;
    char msg[128];
    snprintf(msg, sizeof msg, "the dialog body is painted (%d samples)", painted);
    TEST_ASSERT(painted > 100, msg);
    ex_props_close(ex);
    TEST_ASSERT(!ex->props.active, "close leaves no modal behind");

    /* THE PRODUCT PATH. app_explorer_draw() is what the shipped window calls; explorer_render() is
     * the standalone renderer the tests drive. The dialog was wired into the latter only, so it
     * existed for the test and was invisible in the app -- the exact reachability mistake this
     * assertion is here to prevent. */
    {
        extern void app_explorer_draw(DosGuiWindow *, uint32_t *, int, int);
        DosGuiWindow win;
        memset(&win, 0, sizeof win);
        win.x = 100; win.y = 100; win.w = 1000; win.h = 700;
        win.content_x = 100; win.content_y = 120; win.content_w = 1000; win.content_h = 680;

        /* DIFFERENTIAL: "non-zero pixels" proved nothing -- the window's own face is non-zero, so
         * the check passed with the dialog removed entirely. Compare the SAME frame with the dialog
         * closed and open, and require the dialog's area to change. */
        /* Prime the PRODUCT's init: app_explorer_draw() calls app_explorer_init() on its first
         * paint, which re-initialises the explorer -- opening a dialog before that paint would be
         * wiped by the very call under test. */
        {
            extern void app_explorer_init(void);
            app_explorer_init();
            idx = rp_find(ex, "sample.txt");
            TEST_ASSERT(idx >= 0, "the product init keeps the fixture in the list");
        }
        vbe_init(1024, 768);

        /* Sample the DIALOG'S OWN RECT: its body is the window face, so only the border, the title
         * and the row text differ -- a coarse whole-window grid saw 7 pixels and called that a
         * dialog. Step 2 px inside the rect. */
        int qx, qy, qw, qh;
        ex_props_rect(win.content_w, win.content_h, &qx, &qy, &qw, &qh);
        qx += win.content_x; qy += win.content_y;

        ex_props_close(ex);
        app_explorer_draw(&win, NULL, 1024, 768);
        static uint32_t before[256 * 160];
        int bw2 = qw / 2, bh2 = qh / 2;
        if (bw2 > 256) bw2 = 256;
        if (bh2 > 160) bh2 = 160;
        for (int gy = 0; gy < bh2; gy++)
            for (int gx = 0; gx < bw2; gx++)
                before[gy * 256 + gx] = vbe_get_pixel(qx + gx * 2, qy + gy * 2);

        explorer_show_properties(idx);
        TEST_ASSERT(ex->props.active, "the dialog is open before the product paint");
        app_explorer_draw(&win, NULL, 1024, 768);
        TEST_ASSERT(ex->props.active, "the product paint does not close the dialog");

        int changed = 0;
        for (int gy = 0; gy < bh2; gy++)
            for (int gx = 0; gx < bw2; gx++)
                if (vbe_get_pixel(qx + gx * 2, qy + gy * 2) != before[gy * 256 + gx]) changed++;

        char msg2[144];
        snprintf(msg2, sizeof msg2,
                 "the product draw path changes the dialog rect when it opens (%d/%d samples)",
                 changed, bw2 * bh2);
        TEST_ASSERT(changed > 400, msg2);
        ex_props_close(ex);
    }

    explorer_shutdown();
}

static void test_modal_key_dispatch(void) {
    printf("\n-- Modal dispatch: the field owns the keyboard --\n");
    fs_reset();
    fs_add_file("keep.txt", (const uint8_t *)"x", 1);
    explorer_init();
    ExExplorerState *ex = explorer_state();
    int idx = rp_find(ex, "keep.txt");
    TEST_ASSERT(idx >= 0, "fixture present");

    explorer_rename(idx);
    TEST_ASSERT(ex->rename.active, "the public rename entry opens the field");
    explorer_handle_key('q', 0);
    TEST_ASSERT(strcmp(ex->rename.buf, "q") == 0, "typing goes into the field, not to the list");
    explorer_handle_key(0xE053, 0);
    TEST_ASSERT(guest_file_exists("keep.txt"), "Delete does not delete while the field is open");
    explorer_handle_key(27, 0);
    TEST_ASSERT(!ex->rename.active, "Esc through the public handler closes it");

    explorer_shutdown();
}
