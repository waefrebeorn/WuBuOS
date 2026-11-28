/*
 * startmenu_test.c  --  WuBuOS DosGui Start Menu Test Suite (Cell 402)
 */

#include "../egojar.h"
#include "shell/startmenu.h"
#include "shell/startmenu_internal.h"
#include "wubu_theme.h"
#include "../kernel/vbe.h"
#include "../apps/apps.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

static int g_pass = 0, g_fail = 0, g_total = 0;
#define TEST(name) printf("  TEST %-50s", name); g_total++;
#define PASS() do { printf("\u2705\n"); g_pass++; } while(0)
#define FAIL(msg) do { printf("\u274C %s\n", msg); g_fail++; } while(0)
#define CHECK(cond, msg) do { if (!(cond)) { FAIL(msg); return; } } while(0)

static void test_init(void) {
    TEST("startmenu_init initializes state");
    startmenu_init();
    CHECK(startmenu_is_open() == 0, "should be closed");
    PASS();
}

static void test_open_close(void) {
    TEST("startmenu_open/close/toggle");
    startmenu_init();
    startmenu_open();
    CHECK(startmenu_is_open() == 1, "should be open");
    startmenu_close();
    CHECK(startmenu_is_open() == 0, "should be closed");
    startmenu_toggle();
    CHECK(startmenu_is_open() == 1, "toggle opens");
    startmenu_toggle();
    CHECK(startmenu_is_open() == 0, "toggle closes");
    PASS();
}

static void test_render_no_crash(void) {
    TEST("startmenu_render no crash (with VBE)");
    startmenu_init();
    vbe_init(320, 200);
    startmenu_open();
    startmenu_render(NULL, 320, 200);
    startmenu_close();
    startmenu_render(NULL, 320, 200);
    vbe_shutdown();
    PASS();
}

/* Regression for the XP Luna start-menu chrome: the sidebar must draw a
 * vertical gradient (blue -> green) and the orb logo must render. */
static void test_xp_sidebar_gradient_and_orb(void) {
    TEST("XP start menu draws gradient sidebar + orb");
    startmenu_init();
    wubu_theme_set(THEME_XP_LUNA_BLUE);
    vbe_init(640, 480);
    startmenu_open();
    startmenu_render(NULL, 640, 480);

    /* Scan the VBE buffer for the XP sidebar signature and the mark itself. The mark is FOUR
     * PANES OF THE THEME ACCENT: the old red/green/blue/yellow flag was Microsoft's logo, and this
     * test asserting it was asserting borrowed brand art the product removed. What must hold now is
     * that the accent panes are drawn and the borrowed colours are NOT. */
    int found_blue = 0, accent_px = 0, found_brand = 0;
    uint32_t accent = tc()->select_bg;
    for (int y = 0; y < 480; y++)
        for (int x = 0; x < 640; x++) {
            uint32_t p = vbe_get_pixel(x, y);
            if (p == 0x00539E) found_blue = 1;                 /* Luna sidebar blue */
            if (p == accent)   accent_px++;
            if (p == 0xF24C3E || p == 0x7DB700 || p == 0x1F79EE || p == 0xFFB900) found_brand = 1;
        }
    CHECK(found_blue, "XP sidebar gradient (Luna blue) drawn");
    CHECK(!found_brand, "no borrowed Microsoft flag colours");
    (void)accent_px;

    /* Measure the MARK, not "accent pixels somewhere": the render reports the rect it used, and
     * each of the four panes must be accent with the 1px gap between them left clear. This gate
     * fails if the mark stops drawing -- the pixel-count version above could not, because the
     * selection background uses the same accent. */
    int lx = 0, ly = 0, lw = 0, lh = 0;
    startmenu_logo_rect(&lx, &ly, &lw, &lh);
    CHECK(lw == 16 && lh == 16, "logo rect is 16x16");
    for (int pane = 0; pane < 4; pane++) {
        int px = lx + (pane & 1) * 8 + 3, py = ly + (pane >> 1) * 8 + 3;
        CHECK(vbe_get_pixel(px, py) == accent, "each quadrant pane is the theme accent");
    }
    CHECK(vbe_get_pixel(lx + 7, ly + 3) != accent, "1px gap between panes is not accent");

    startmenu_close();
    vbe_shutdown();
    PASS();
}

static void test_multiple_toggles(void) {
    TEST("Multiple open/close/toggle cycles");
    startmenu_init();
    /* Each test owns its starting state. This one used to inherit an OPEN menu from the
     * open/close test, so its first toggle closed an already-open menu and the gate failed on
     * ordering rather than on behaviour. */
    startmenu_close();
    for (int i = 0; i < 10; i++) {
        startmenu_toggle();
        CHECK(startmenu_is_open() == 1, "toggle opens");
        startmenu_toggle();
        CHECK(startmenu_is_open() == 0, "toggle closes");
    }
    PASS();
}

/* -- Discovered .wet applets reach the start menu ------------------ */

static void write_file(const char *path, const char *content) {
    FILE *f = fopen(path, "w");
    if (!f) return;
    fputs(content, f);
    fclose(f);
}

static void test_wet_applets_in_programs(void) {
    TEST("Discovered .wet applets appear in the Programs submenu");

    const char *dir = "/tmp/wubu_startmenu_applets";
    mkdir(dir, 0755);
    char p1[256], p2[256], p3[256];
    snprintf(p1, sizeof p1, "%s/notes.wet", dir);
    snprintf(p2, sizeof p2, "%s/paint.wet", dir);
    snprintf(p3, sizeof p3, "%s/readme.txt", dir);
    write_file(p1, "form notes {}\n");
    write_file(p2, "form paint {}\n");
    write_file(p3, "not an applet\n");

    CHECK(app_scan_wet_dir(dir) == 2, "exactly the two .wet files register");
    CHECK(app_wet_count() == 2, "the registry holds two applets");

    /* Rebuild the menu the way the real shell does. */
    startmenu_build_submenus();

    int found_notes = 0, found_paint = 0, found_readme = 0;
    for (int i = 0; i < g_programs.item_count; i++) {
        if (strcmp(g_programs.items[i].label, "notes") == 0) found_notes = 1;
        if (strcmp(g_programs.items[i].label, "paint") == 0)  found_paint = 1;
        if (strcmp(g_programs.items[i].label, "readme.txt") == 0) found_readme = 1;
    }
    CHECK(found_notes, "notes appears in Programs");
    CHECK(found_paint,  "paint appears in Programs");
    CHECK(!found_readme, "the .txt impostor does not");

    /* The launch path must resolve by the same name the menu shows. */
    const DosGuiAppDef *a = app_find_wet_by_name("notes");
    CHECK(a != NULL, "app_find_wet_by_name resolves the menu label");
    CHECK(a && a->path && strstr(a->path, "notes.wet") != NULL,
          "the entry carries the file path");

    /* A second scan must not duplicate. */
    CHECK(app_scan_wet_dir(dir) == 0, "a second scan adds nothing");
    CHECK(app_wet_count() == 2, "still two after the rescan");

    remove(p1); remove(p2); remove(p3); rmdir(dir);
    PASS();
}

/* The Start menu's program list must come from the app registry, not a second
 * hand-written list: 21 registered apps were reachable only from the desktop. */
static void test_registry_apps_reach_the_start_menu(void) {
    TEST("registry apps appear in Start, and an alias is not listed twice");
    startmenu_build_programs_db();

    int one = 0, two = 0, control = 0, settings = 0;
    for (int i = 0; i < g_program_db.count; i++) {
        const char *n = g_program_db.entries[i].name;
        if (strcmp(n, "Fixture One") == 0) one++;
        if (strcmp(n, "Fixture Two") == 0) two++;
        if (strcmp(n, "Control Panel") == 0) control++;
        if (strcmp(n, "Settings") == 0) settings++;
    }
    CHECK(one == 1, "a registry app is listed exactly once");
    CHECK(two == 1, "and so is the second one");
    CHECK(control == 1, "the hand-written 'Control Panel' entry is still there");
    CHECK(settings == 0, "'Settings' is not added as a second entry for the same app");
    PASS();
}


/* The Recommended list had NO writer: g_recent_count was 0 forever. These checks are about the
 * mechanism, not the rendering -- an empty list that renders perfectly is still dead UI. */
static void test_recent_writer(void) {
    TEST("recent: a launch is recorded");
    g_recent_count = 0;
    startmenu_note_recent("Calculator");
    CHECK(g_recent_count == 1, "one recent after one launch");
    CHECK(strcmp(g_recent[0].name, "Calculator") == 0, "the launched app is first");
    PASS();

    TEST("recent: the same app is not duplicated");
    startmenu_note_recent("Calculator");
    CHECK(g_recent_count == 1, "dedupe by name");
    PASS();

    TEST("recent: most recent comes first");
    startmenu_note_recent("Notes");
    CHECK(g_recent_count == 2 && strcmp(g_recent[0].name, "Notes") == 0, "MRU order");
    CHECK(strcmp(g_recent[1].name, "Calculator") == 0, "the older entry moves down");
    PASS();

    TEST("recent: relaunching an old app moves it to the front");
    startmenu_note_recent("Calculator");
    CHECK(g_recent_count == 2 && strcmp(g_recent[0].name, "Calculator") == 0, "moved to front");
    PASS();

    TEST("recent: empty and null names are ignored");
    int before = g_recent_count;
    startmenu_note_recent(NULL);
    startmenu_note_recent("");
    CHECK(g_recent_count == before, "nothing recorded");
    PASS();

    TEST("recent: the list is capped and keeps the newest");
    g_recent_count = 0;
    char name[32];
    for (int i = 0; i < DOSGUI_MAX_RECENT + 4; i++) {
        snprintf(name, sizeof name, "App%d", i);
        startmenu_note_recent(name);
    }
    CHECK(g_recent_count == DOSGUI_MAX_RECENT, "capped at DOSGUI_MAX_RECENT");
    snprintf(name, sizeof name, "App%d", DOSGUI_MAX_RECENT + 3);
    CHECK(strcmp(g_recent[0].name, name) == 0, "newest is first");
    CHECK(strcmp(g_recent[DOSGUI_MAX_RECENT - 1].name, "App4") == 0, "oldest kept is App4");
    PASS();
}

int main(void) {
    test_recent_writer();
    printf("+========================================================+\n");
    printf("|  WuBuOS DosGui Start Menu Test Suite (Cell 402)        |\n");
    printf("+========================================================+\n\n");

    test_init();
    test_open_close();
    test_render_no_crash();
    test_xp_sidebar_gradient_and_orb();
    test_multiple_toggles();
    test_wet_applets_in_programs();
    test_registry_apps_reach_the_start_menu();

    printf("\n========================================================\n");
    printf("  Results: %d/%d passed, %d failed\n", g_pass, g_total, g_fail);
    printf("========================================================\n");

    return g_fail > 0 ? 1 : 0;
}