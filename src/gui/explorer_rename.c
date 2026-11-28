/* explorer_rename.c -- the inline rename field, its keys, and its commit.
 *
 * Windows semantics, and the reason this file exists: F2 (or the context menu) opens an EDITABLE
 * field seeded with the current name; Enter applies exactly what was typed, Escape leaves the file
 * alone, and an invalid or duplicate name keeps the field open with a message instead of failing
 * silently. The previous implementation renamed to "name_renamed" on click, which is destructive:
 * the user asked for an edit and got a suffix.
 *
 * The state machine is pure: every function takes the explorer state, so a test drives it with no
 * window, no framebuffer and no X server.
 */
#include "explorer_internal.h"
#include "wubu_tokens.h"
#include "../apps/guest_file.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>

/* A name is usable when it is non-empty, has no path separator (which would move the file to
 * another directory -- a different operation with different rules), and is not a directory alias. */
static bool ex_rename_name_ok(const char *name) {
    if (!name || !name[0]) return false;
    if (strchr(name, '/') || strchr(name, '\\')) return false;
    if (strcmp(name, ".") == 0 || strcmp(name, "..") == 0) return false;
    return true;
}

static bool ex_rename_taken(ExExplorerState *ex, const char *name, int self) {
    for (int i = 0; i < ex->entry_count; i++) {
        if (i == self) continue;
        if (strcmp(ex->entries[i].name, name) == 0) return true;
    }
    return false;
}

static void ex_rename_status(ExExplorerState *ex, const char *fmt, const char *a) {
    snprintf(ex->status_text, sizeof ex->status_text, fmt, a);
}

void ex_rename_begin(ExExplorerState *ex, int idx) {
    if (!ex || idx < 0 || idx >= ex->entry_count) return;
    if (ex->in_zip_archive) {
        ex_rename_status(ex, "Rename is not available inside an archive: %s", ex->entries[idx].name);
        return;
    }
    ExEntry *e = &ex->entries[idx];
    ex->rename.active = true;
    ex->rename.entry = idx;
    ex->rename.select_all = true;          /* first keystroke replaces the seed, as Windows does */
    WUBU_STRCPY(ex->rename.buf, e->name, sizeof ex->rename.buf);
    ex->rename.cursor = (int)strlen(ex->rename.buf);
    ex_rename_status(ex, "Rename %s: type a name, Enter=rename, Esc=cancel", e->name);
}

void ex_rename_cancel(ExExplorerState *ex) {
    if (!ex || !ex->rename.active) return;
    ex->rename.active = false;
    ex->rename.entry = -1;
    ex->rename.select_all = false;
    ex_rename_status(ex, "Rename cancelled: %s", ex->entries[ex->focus_idx >= 0 ? ex->focus_idx : 0].name);
}

/* Returns true when the field is closed (commit or no-op); false keeps it open with a message. */
bool ex_rename_commit(ExExplorerState *ex) {
    if (!ex || !ex->rename.active) return true;
    int idx = ex->rename.entry;
    if (idx < 0 || idx >= ex->entry_count) { ex->rename.active = false; return true; }
    ExEntry *e = &ex->entries[idx];

    if (!ex_rename_name_ok(ex->rename.buf)) {
        snprintf(ex->status_text, sizeof ex->status_text,
                 "Rename: a name cannot be empty or contain a path separator");
        return false;
    }
    if (strcmp(ex->rename.buf, e->name) == 0) {   /* unchanged is not a failure */
        ex->rename.active = false;
        ex->rename.entry = -1;
        return true;
    }
    if (ex_rename_taken(ex, ex->rename.buf, idx)) {
        snprintf(ex->status_text, sizeof ex->status_text,
                 "Rename: \"%s\" already exists in this folder", ex->rename.buf);
        return false;
    }

    /* The explorer lists the GUEST store, so the rename goes through that store's own rename --
     * the same owner the copy/move operations use. A POSIX rename() here would silently fail on
     * every guest path, which is how the old code could claim success with no file moved. */
    char new_path[EX_MAX_PATH];
    if (strcmp(ex->current_path, "/") == 0)
        WUBU_SNPRINTF(new_path, sizeof new_path, "%s", ex->rename.buf);
    else
        WUBU_SNPRINTF(new_path, sizeof new_path, "%s/%s", ex->current_path, ex->rename.buf);
    if (!guest_file_rename(e->full_path, new_path)) {
        snprintf(ex->status_text, sizeof ex->status_text,
                 "Rename failed: the folder refused the new name");
        return false;
    }

    char old_name[256];
    WUBU_STRCPY(old_name, e->name, sizeof old_name);
    ex->rename.active = false;
    ex->rename.entry = -1;
    explorer_refresh();
    /* Keep the keyboard on the file the user just renamed, as Explorer does. */
    for (int i = 0; i < ex->entry_count; i++) {
        if (strcmp(ex->entries[i].name, ex->rename.buf) == 0) {
            ex->focus_idx = i;
            ex->selected_indices[0] = i;
            ex->selection_count = 1;
            break;
        }
    }
    snprintf(ex->status_text, sizeof ex->status_text, "Renamed %s to %s", old_name, ex->rename.buf);
    return true;
}

/* Backspace removes one whole UTF-8 sequence, not one byte: deleting a continuation byte would
 * leave invalid text that the next draw turns into a replacement glyph. */
static void ex_rename_backspace(ExExplorerState *ex) {
    if (ex->rename.select_all) {          /* backspace on a fully selected seed clears it, as Windows */
        ex->rename.buf[0] = '\0';
        ex->rename.cursor = 0;
        ex->rename.select_all = false;
        return;
    }
    if (ex->rename.cursor <= 0) return;
    int c = ex->rename.cursor;
    while (c > 0 && ((unsigned char)ex->rename.buf[c] & 0xC0) == 0x80) c--;
    if (c > 0) c--;
    memmove(ex->rename.buf + c, ex->rename.buf + ex->rename.cursor,
            strlen(ex->rename.buf + ex->rename.cursor) + 1);
    ex->rename.cursor = c;
}

static void ex_rename_insert(ExExplorerState *ex, int ch) {
    if (ex->rename.select_all) {          /* the seed is selected: the first character replaces it */
        ex->rename.buf[0] = '\0';
        ex->rename.cursor = 0;
        ex->rename.select_all = false;
    }
    size_t len = strlen(ex->rename.buf);
    if (len + 2 > sizeof ex->rename.buf) return;
    memmove(ex->rename.buf + ex->rename.cursor + 1, ex->rename.buf + ex->rename.cursor,
            len - (size_t)ex->rename.cursor + 1);
    ex->rename.buf[ex->rename.cursor] = (char)ch;
    ex->rename.cursor++;
}

/* Every key is consumed while the field is open: an arrow key must not move the list selection
 * out from under the name being edited, and Delete must not delete the file. */
bool ex_rename_key(ExExplorerState *ex, uint32_t key) {
    if (!ex || !ex->rename.active) return false;
    if (key == '\r' || key == '\n' || key == 0xE01C) { ex_rename_commit(ex); return true; }
    if (key == 27 || key == 0xE001) { ex_rename_cancel(ex); return true; }
    if (key == 8 || key == 0xE04800) { ex_rename_backspace(ex); return true; }
    if (key >= 32 && key < 127) { ex_rename_insert(ex, (int)key); return true; }
    return true;
}

/* -- rendering -------------------------------------------------------------
 * Drawn in place of the name cell, sized by the caller from the column it replaces, so the field
 * cannot be wider than the thing it edits. */
void ex_rename_render(ExExplorerState *ex, int x, int y, int w, int h) {
    if (!ex || !ex->rename.active) return;
    vbe_fill_rect_rounded(x, y, w, h, WUBU_METRIC_RADIUS_CONTROL, tc()->win_face);
    /* 1 px border in the accent colour: the field must read as editable, not as a selected row.
     * Four 1-px fills, because vbe has no outline primitive and inventing one here would be a
     * second owner for "draw a rectangle". */
    vbe_fill_rect(x, y, w, 1, tc()->select_bg);
    vbe_fill_rect(x, y + h - 1, w, 1, tc()->select_bg);
    vbe_fill_rect(x, y, 1, h, tc()->select_bg);
    vbe_fill_rect(x + w - 1, y, 1, h, tc()->select_bg);

    int tx = x + WUBU_SPACE_XS;
    int ty = y + (h - WUBU_FONT_INK_H) / 2;
    /* SEPARATE buffer: vbe_ellipsize() clears its output before it measures the input, so passing
     * one buffer as both erases the text and the field renders empty (which is exactly how this
     * shipped for an hour). */
    char text[256], shown[256];
    WUBU_STRCPY(text, ex->rename.buf, sizeof text);
    vbe_ellipsize(text, w - 2 * WUBU_SPACE_XS - 2, shown, sizeof shown);
    vbe_draw_text(tx, ty, shown, tc()->body_text, 1);

    int caret = tx + vbe_text_width(shown, 1);
    if (caret > x + w - WUBU_SPACE_XS) caret = x + w - WUBU_SPACE_XS;
    vbe_fill_rect(caret, ty - 1, 1, WUBU_FONT_INK_H, tc()->body_text);
}
