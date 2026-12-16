/* explorer_format.c -- Shared type/format helpers for the explorer.
 *
 * These are PUBLIC API (declared in explorer.h) and defined exactly
 * ONCE here, so every submodule (fs, fsops, zip, render, tree, drives) links
 * the same implementation — no duplicated copies, no double-coding.
 * Minimal includes.
 */

#include "wubu_gui_metrics.h"
#include "explorer.h"
#include <stdio.h>
#include <string.h>
#include <time.h>

const char *explorer_type_str(ExEntryType type) {
    static const char *names[] = {
        "Unknown", "File", "Folder", "Link", "Drive", "Archive", "Mount", "Special"
    };
    if (type >= 0 && type < 8) return names[type];
    return "Unknown";
}

const char *explorer_view_mode_name(ExViewMode mode) {
    static const char *names[] = {"Details", "Icons", "List", "Tiles"};
    if (mode >= 0 && mode < 4) return names[mode];
    return "Unknown";
}

uint32_t explorer_type_color(ExEntryType type) {
    static const uint32_t colors[] = {
        WUBU_COLOR_UNKNOWN_GRAY,    /* Unknown - gray */
        WUBU_COLOR_FILE_WHITE,      /* File - white */
        WUBU_COLOR_FOLDER_GOLD,     /* Folder - gold */
        WUBU_COLOR_LINK_CYAN,       /* Link - cyan */
        WUBU_COLOR_DRIVE_GREEN,     /* Drive - green */
        WUBU_COLOR_ZIP_ORANGE,      /* Zip - orange */
        WUBU_COLOR_MOUNT_PURPLE,    /* Mount - purple */
        WUBU_COLOR_SPECIAL_MAGENTA  /* Special - magenta */
    };
    if (type >= 0 && type < 8) return colors[type];
    return 0x808080;
}

void explorer_format_size(uint64_t bytes, char *buf, int buf_size) {
    const char *units[] = {"B", "KB", "MB", "GB", "TB"};
    int unit = 0;
    double size = (double)bytes;
    while (size >= 1024.0 && unit < 4) {
        size /= 1024.0;
        unit++;
    }
    if (unit == 0) {
        snprintf(buf, buf_size, "%.0f %s", size, units[unit]);
    } else {
        snprintf(buf, buf_size, "%.1f %s", size, units[unit]);
    }
}

void explorer_format_time(time_t t, char *buf, int buf_size) {
    /* Zero is not 1970: it means the entry never got a timestamp (a drive, a namespace node, a failed
     * stat). Rendering it as 1969-12-31 19:00 tells the user a file was modified before Unix existed. */
    if (t <= 0) {
        snprintf(buf, buf_size, "Unknown");
        return;
    }
    struct tm *tm = localtime(&t);
    if (tm) {
        strftime(buf, buf_size, "%Y-%m-%d %H:%M", tm);
    } else {
        snprintf(buf, buf_size, "Unknown");
    }
}
