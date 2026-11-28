/* action_icons_test.c -- every UI action the shell can request has an icon, and the icons are real.
 *
 * The failure this exists to catch is the quiet one: a menu entry that draws a blank or the wrong glyph
 * because its master was never authored, or because one master was copied for several actions. So it
 * checks both directions of the art/code relationship and measures the pixels.
 *
 * "The shell can request" is a hard-coded list taken from the context menus and title-bar controls in
 * src/gui/shell (measured 2026-11-28). Adding a menu action without art must fail HERE rather than look
 * broken on screen.
 */
#include "wubu_action_icons.h"
#include "wubu_icons_data.h"

#include <stdio.h>
#include <string.h>

static int pass, fail;

#define CHECK(cond, ...) do {                                   \
    if (cond) { pass++; }                                       \
    else { fail++; printf("[FAIL] "); printf(__VA_ARGS__); printf("\n"); } \
} while (0)

/* The actions the shell asks for today: context menus (Open, New, Delete, Rename, Properties, Refresh,
 * View, Play, Restore, Pin, Create shortcut) and the title bar (check, close, minimize, maximize). */
static const char *const shell_actions[] = {
    "open", "new_folder", "delete", "rename", "properties", "refresh", "view", "play",
    "restore", "pin", "shortcut", "check", "close", "minimize", "maximize",
    /* added for the Explorer's file context menu */
    "cut", "copy", "paste", "open_with",
};

static double ink(const unsigned char *mask)
{
    double sum = 0.0;
    for (int i = 0; i < WUBU_ICON_SIZE * WUBU_ICON_SIZE; i++)
        sum += mask[i];
    return sum / (255.0 * WUBU_ICON_SIZE * WUBU_ICON_SIZE);
}

int main(void)
{
    int n = wubu_action_count();
    CHECK(n > 0, "no action masters are baked");
    CHECK(n == WUBU_ICON_ACTION_COUNT, "resolver sees %d actions, the bake emitted %d", n, WUBU_ICON_ACTION_COUNT);
    CHECK(wubu_action_icon_size() == WUBU_ICON_SIZE, "resolver size %d, bake size %d",
          wubu_action_icon_size(), WUBU_ICON_SIZE);

    /* direction 1: everything the shell requests resolves to a mask */
    for (unsigned i = 0; i < sizeof(shell_actions) / sizeof(shell_actions[0]); i++) {
        int idx = wubu_action_lookup(shell_actions[i]);
        CHECK(idx != WUBU_ACTION_UNKNOWN, "the shell requests \"%s\" but no master exists", shell_actions[i]);
        if (idx != WUBU_ACTION_UNKNOWN) {
            CHECK(wubu_action_mask(idx) != NULL, "\"%s\" resolved to a null mask", shell_actions[i]);
            CHECK(strcmp(wubu_action_name_at(idx), shell_actions[i]) == 0,
                  "\"%s\" round-trips to \"%s\"", shell_actions[i], wubu_action_name_at(idx));
        }
    }

    /* direction 2: every baked master is reachable by name (no orphan art) */
    for (int i = 0; i < n; i++) {
        const char *name = wubu_action_name_at(i);
        CHECK(name != NULL && name[0], "action %d has no name", i);
        if (!name)
            continue;
        CHECK(wubu_action_lookup(name) == i, "master \"%s\" (index %d) does not resolve back to itself", name, i);
    }

    /* measured pixels: not blank, not a solid block, and no two actions sharing a glyph */
    for (int i = 0; i < n; i++) {
        const unsigned char *m = wubu_action_mask(i);
        if (!m)
            continue;
        double cov = ink(m);
        CHECK(cov > 0.02, "\"%s\" is blank (ink %.4f)", wubu_action_name_at(i), cov);
        CHECK(cov < 0.55, "\"%s\" is nearly solid (ink %.4f)", wubu_action_name_at(i), cov);
    }
    for (int i = 0; i < n; i++) {
        for (int j = i + 1; j < n; j++) {
            const unsigned char *a = wubu_action_mask(i), *b = wubu_action_mask(j);
            if (!a || !b)
                continue;
            long diff = 0;
            for (int k = 0; k < WUBU_ICON_SIZE * WUBU_ICON_SIZE; k++)
                diff += a[k] > b[k] ? a[k] - b[k] : b[k] - a[k];
            /* 2000 is measured: the closest pair in the current set differs by far more, while a copied
             * master differs by 0. Measured tolerances, not chosen ones. */
            CHECK(diff > 2000, "\"%s\" and \"%s\" are the same glyph (difference %ld)",
                  wubu_action_name_at(i), wubu_action_name_at(j), diff);
        }
    }

    /* a miss must be loud */
    CHECK(wubu_action_lookup("no_such_action") == WUBU_ACTION_UNKNOWN, "unknown names must not resolve");
    CHECK(wubu_action_lookup(NULL) == WUBU_ACTION_UNKNOWN, "a null name must not resolve");
    CHECK(wubu_action_mask(WUBU_ACTION_UNKNOWN) == NULL, "a negative index must have no mask");
    CHECK(wubu_action_mask(n) == NULL, "an index past the end must have no mask");
    CHECK(wubu_action_name_at(n) == NULL, "a name past the end must be null");

    printf("=== action_icons: %d passed, %d failed (%d actions) ===\n", pass, fail, n);
    return fail ? 1 : 0;
}
