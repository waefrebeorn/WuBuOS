/*
 * desktop.c  --  WuBuOS DosGui Desktop Implementation
 *
 * Cell 401: THEMED Win98/XP desktop with launchable app icons.
 * ZealOS kernel runs in-process, Fable sauce renders the desktop,
 * apps launch as in-process windows or host processes.
 * Full theme engine integration (Win98, XP Luna, XP Media, WuBu).
 */

#include "../../egojar.h"
#include "../../egojar_net.h"
#include <sys/socket.h>
#include "./shell_session.h"
#include "../wm.h"
#include "../wm_internal.h"
#include "wubu_mime.h"
#include "wubu_mime_internal.h"
#include "wubu_runline.h"
#include "../daemon_panel.h"
#include "../wubu_trash.h"
#include "../wubu_settings.h"
#include "./startmenu.h"
#include "../service_mgr.h"
#include "./wubu_notify.h"
#include "../../runtime/wubu_session_mgr.h"
#include "../../runtime/wubu_deskenv.h"
#include "../../runtime/wubu_ns_kernels.h"
#include "../../apps/apps.h"
#include "../era_apps.h"

/* L9: /n/guests publisher is optional at the GUI boundary -- weak no-op so
 * every desktop link line works; the product's RT_OBJS carries the real
 * wubu_ns_guests.o which overrides this at link time. */
__attribute__((weak)) int wubu_ns_guests_sync(void) { return -1; }
#include "../../kernel/vbe.h"
#include "../../gui/wubu_theme.h"
#include "../wm.h"
#include "../../hosted/hosted.h"
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

/* -- Theme Helpers --------------------------------------------------
 * tc() and theme() come from wm_internal.h; this file used to define its own
 * static copies, which now collide with those declarations.
 */

/* -- App Registry (single source of truth: apps.c) -------- */

/* Tracking launched app windows for re-focus */
typedef struct {
    int          app_idx;
    int          win_id;       /* wm window id */
    pid_t        pid;          /* host process pid, 0 = in-process */
    int          active;
} LaunchedApp;

static LaunchedApp g_launched[16];
static int g_launched_count = 0;

/* -- Setup Icons ---------------------------------------------------- */

int desktop_init(void) {
    /* The live hardware indicators (battery / network / heat). This module existed but was
     * in NO build list and called by nothing, so the tray never had them: a SteamOS-parity
     * surface that was written, compiled by hand and unreachable. Weak so a test graph that
     * never links it still boots. */
    extern void tray_world_wire(void) __attribute__((weak));
    if (tray_world_wire) tray_world_wire();

    /* DESKTOP = A FEW PINS, NOT THE WHOLE REGISTRY.
     * Every app used to land on the desktop (26 tiles of them), because until
     * the Start menu learned to read the registry the desktop was the only
     * complete launcher. It is not any more (startmenu_build_programs_db takes
     * g_app_defs, gated by startmenu_test), so the desktop can be what a
     * desktop is: a handful of things the user reaches for. Files and folders
     * still appear below from the live Desktop directory. */
    static const char *const pinned[] = {
        "My Computer", "File Manager", "Terminal", "Notes", "Getting Started",
    };
    {
        int slot = 0;
        for (size_t p = 0; p < sizeof pinned / sizeof pinned[0]; p++) {
            for (int i = 0; i < g_app_def_count; i++) {
                const DosGuiAppDef *d = &g_app_defs[i];
                if (!d->name || strcmp(d->name, pinned[p]) != 0) continue;
                icon_add_ex(d->name, DESK_ICON_APP, NULL, 0, slot++, d->icon_color, NULL);
                break;
            }
        }
    }

    /* A program is a file: still SCAN the .wet applet dirs, because the scan is
     * what registers those applets at runtime (an applet that is never scanned
     * cannot be launched at all). They no longer each get a desktop tile. */
    {
        char apdir[512];
        app_wet_dir(apdir, sizeof apdir);
        extern int app_scan_wet_all(void);
        (void)app_scan_wet_all();
    }

    /* ReactOS explorer/desktop.cpp lesson: the desktop is a LIVE namespace.
     * Enumerate ~/Desktop for .desktop shortcuts so they appear on boot,
     * not only after a manual Refresh. */
    /* A fresh desktop boots empty until the user hand-creates a shortcut, which
     * reads as "no desktop / no icons". Like Plasma/SteamOS, seed useful default
     * icons (Calculator, File Manager, Editor, Terminal) on first boot so a new
     * desktop is immediately see-touch-click -- then the live refresh surfaces
     * the real .desktop files next to the registry icons. Never clobbers a
     * desktop that already has shortcuts. */
    wm_seed_default_desktop_icons();
    wm_refresh_desktop();

    /* Re-apply any persisted icon layout (drag-end positions saved via
     * wm_save_icon_layout) so positions survive a real restart. */
    wm_restore_icon_layout();

    /* Restore the persisted View -> Auto-arrange toggle (ReactOS NTUSER).
     * Using the public setter also re-flows the icons live. */
    WubuSettings *s = wubu_settings_get();
    if (s) wm_set_auto_arrange(s->theme.auto_arrange);

    /* Control Panel: hide desktop icons on demand. */
    if (s && !s->theme.show_desktop_icons) wm_set_icons_visible(false);

    /* Initialize the trash/Recycle Bin so context-menu Delete moves files
     * there (ReactOS shell32 lesson) instead of just hiding the icon. */
    wubu_trash_init();

    /* E3 integration: wubu_archd (16/16) is the Desktop's service/autostart
     * manager. Initialize it and boot every registered autostart service.
     * N4: boot failures surface as desktop toasts, so the notification
     * daemon must be live first. */
    wubu_notify_init();
    if (service_mgr_init() == 0) {
        service_mgr_boot();
    }

    /* P3 /n/background: bring up the rich session-manager runtime and mount
     * its control surface. The desktop owns the /n root (a real directory
     * under ~/.wubu); boot the session manager (bus + logind + auth wired as
     * the power gate), publish the /n/background tree, and register WHO owns
     * the desktop + the tray slots so the owning process is visible through
     * /n regardless of who paints it. Guarded so a missing/raw home dir never
     * fails the desktop boot. */
    {
        const char *home = getenv("HOME");
        static char nsroot[512];
        if (home) {
            snprintf(nsroot, sizeof(nsroot), "%s/.wubu", home);
            mkdir(nsroot, 0755);
            snprintf(nsroot, sizeof(nsroot), "%s/.wubu/n", home);
            mkdir(nsroot, 0755);
        } else {
            snprintf(nsroot, sizeof(nsroot), "/tmp/wubu_n");
            mkdir(nsroot, 0755);
        }
        extern int wubu_ns_bridge_create(const char *);
        if (wubu_ns_bridge_create(nsroot) == 0) {
            /* L9 /n/guests: containers as first-class namespace citizens.
             * Weak no-op below so GUI link lines without the guests module
             * still link; the product (RT_OBJS) carries the real one. */
            extern int wubu_ns_guests_sync(void);
            wubu_ns_guests_sync();
            /* the autostart dir the session manager scans (XDG system dir) */
            char *const autodirs[2] = {
                (char*)"/etc/xdg/autostart", (char*)"$HOME"};
            /* the kernel interchange, published for the operator + the AGI */
            wubu_ns_publish_kernels();
            (void)autodirs[1];
            wubu_session_mgr_t *mgr = wubu_session_mgr_boot(autodirs, 1, NULL, NULL);
            if (mgr) {
                wubu_session_mgr_register_desktop(mgr, "dosgui-desktop");
                wubu_session_mgr_register_tray(mgr, "battery", "dosgui-tray");
                wubu_session_mgr_register_tray(mgr, "network", "dosgui-tray");
                wubu_session_mgr_register_tray(mgr, "heat", "dosgui-tray");
                wubu_session_daemon_publish(wubu_session_mgr_daemon(mgr));
                wubu_ns_publish_deskenv(wubu_session_mgr_deskenv(mgr));
                /* keep alive for the session: stash in a file-scope holder */
                static wubu_session_mgr_t *gbg = NULL;
                gbg = mgr;
                (void)gbg;
            }
        }
    }

    return 0;
}

void desktop_shutdown(void) {
    /* Kill any host processes */
    for (int i = 0; i < g_launched_count; i++) {
        if (g_launched[i].pid > 0) {
            kill(g_launched[i].pid, SIGTERM);
            waitpid(g_launched[i].pid, NULL, 0);
        }
    }
    g_launched_count = 0;

    /* Shutdown daemon panel */
    daemon_panel_shutdown();

    /* Tear down the archd service manager (stops booted services). */
    service_mgr_shutdown();

    /* Tear down the notification daemon. */
    wubu_notify_shutdown();
}

/* -- Launch ------------------------------------------------------ */

static void launch_host_app(const char *cmd) {
    pid_t pid = fork();
    if (pid == 0) {
        char *argv[] = {"/bin/sh", "-c", (char *)cmd, NULL};
        execv("/bin/sh", argv);
        _exit(1);
    } else if (pid > 0) {
        if (g_launched_count < 16) {
            g_launched[g_launched_count].app_idx = -1;
            g_launched[g_launched_count].win_id = -1;
            g_launched[g_launched_count].pid = pid;
            g_launched[g_launched_count].active = 1;
            g_launched_count++;
        }
    }
}

/* Public entry so the app registry can start a real program without duplicating the
 * fork/reap bookkeeping here: one launch path, one owner. */
void desktop_launch_program(const char *cmd) { launch_host_app(cmd); }

/* Resolve and start an Exec line that WE wrote. Every .desktop our seeder creates and
 * every taskbar pin stores "wubu-app <Name>" -- and no such program was ever built. The
 * shortcut therefore resolved to a shell lookup of a missing binary and the click did
 * nothing, which is exactly the "shortcuts on desktop have to function as shortcuts"
 * report. One resolver, so the prefix works for shortcuts, pins and anything else that
 * stores an Exec. The WHOLE remainder is the app name: "File Manager" has a space, so
 * taking the first token would look up "File". */
void desktop_launch_exec(const char *exec) {
    if (!exec || !*exec) return;
    char cmd[MAX_HANDLER_CMD_LEN];
    strip_field_codes(exec, cmd, sizeof(cmd));
    if (!cmd[0]) return;

    char app[128];
    if (desktop_exec_app_name(exec, app, sizeof app) == 0) { launch_app(app); return; }

    if (strncmp(cmd, "wubu-app ", 9) == 0) {
        const char *name = cmd + 9;
        while (*name == ' ') name++;
        if (*name) { launch_app(name); return; }
    }

    /* A bare application name still goes through the registry first, so "notepad"
     * launches the real Notepad rather than a shell search. */
    char first[MAX_HANDLER_CMD_LEN];
    snprintf(first, sizeof(first), "%s", cmd);
    char *sp = strchr(first, ' ');
    if (sp) *sp = '\0';
    if (app_find_by_name(first)) { launch_app(first); return; }

    wubu_runline_execute(cmd, "shortcut-output.txt");
}

void launch_app(const char *name) {
    startmenu_note_recent(name);   /* the Recommended list had no writer at all */
    /* Daemon panel windows */
    if (strcmp(name, "Container Manager") == 0) {
        archd_tray_click();
        return;
    }
    if (strcmp(name, "HolyC Sessions") == 0) {
        holyd_tray_click();
        return;
    }
    /* Builtin in-process apps. A registry entry IS the launch path: several
     * launchers spawn their window through wm_spawn_* and return NULL, so the
     * return value must not be read as "not found". */
    if (app_find_by_name(name) != NULL) {
        app_launch_by_name(name);
        return;
    }
    /* Fallback: era apps (one-per-era registry). These launch through their
     * VSL syscall personality's REAL exec backend (DOS->8086 shim, Win->Wine,
     * Linux->VSL ELF, HolyC->JIT). Gaps (CP/M, Classic Mac) report clearly. */
    if (era_apps_launch_by_name(name) == 0) return;
    fprintf(stderr, "wubu: no launch path for '%s'\n", name);
}

void desktop_launch(int icon_id) {
    if (icon_id < 0 || icon_id >= g_app_def_count) return;

    /* Re-focus an already-launched in-process window. */
    for (int i = 0; i < g_launched_count; i++) {
        if (g_launched[i].active && g_launched[i].app_idx == icon_id &&
            g_launched[i].win_id > 0) {
            DosGuiWindow *w = wm_find_by_id(g_launched[i].win_id);
            if (w) wm_set_focus(w);
            return;
        }
    }

    const DosGuiAppDef *d = &g_app_defs[icon_id];
    DosGuiWindow *win = d->launch();
    if (win && g_launched_count < 16) {
        g_launched[g_launched_count].app_idx = icon_id;
        g_launched[g_launched_count].win_id = win->id;
        g_launched[g_launched_count].pid = 0;
        g_launched[g_launched_count].active = 1;
        g_launched_count++;
    }
}

/* -- Render ------------------------------------------------------ */

void desktop_render(uint32_t *fb, int fb_w, int fb_h) {
    wm_render(fb, fb_w, fb_h);
}

/* -- Tick ------------------------------------------------------- */

void desktop_tick(void) {
    wm_tick();   /* the world's animation clocks: once per frame, out of the painter */
    tick();

    /* Process daemon events */
    daemon_panel_tick();

    /* Bounded scheduled revocation sync (OFF by default, one attempt/tick).
     * Weak so GUI test targets that omit the sync leaf still link. */
    extern int cp_pkg_sync_tick(void) __attribute__((weak));
    if (cp_pkg_sync_tick) cp_pkg_sync_tick();

    /* Reap zombie host processes */
    for (int i = 0; i < g_launched_count; i++) {
        if (g_launched[i].pid > 0) {
            int status;
            pid_t r = waitpid(g_launched[i].pid, &status, WNOHANG);
            if (r == g_launched[i].pid) {
                g_launched[i].active = 0;
                g_launched[i].pid = 0;
            }
        }
    }
}

/* -- Shutdown ------------------------------------------------------ */

void wubu_shutdown() {
    extern void platform_shutdown(void);
    platform_shutdown();
}

/* Strip .desktop field codes (%f %F %u %U %i %c %k ...) from an Exec value.
 * Shortcuts we write never use them, but a user-supplied .desktop may, and a
 * stray "%f" handed to a shell is just noise on the command line. */

void desktop_launch_icon(int icon_id)
{
    if (icon_id < 0 || icon_id >= g_dwm.icon_count) return;
    const DosGuiIcon *ic = &g_dwm.icons[icon_id];
    if (!ic->alive) return;

    switch (ic->type) {
    case DESK_ICON_SHORTCUT: {
        if (!ic->target[0]) break;
        DesktopEntry e;
        if (!parse_desktop_file(ic->target, &e) || !e.exec[0]) {
            fprintf(stderr, "wubu: shortcut '%s' has no usable Exec in %s\n",
                    ic->name, ic->target);
            break;
        }
        desktop_launch_exec(e.exec);
        break;
    }
    case DESK_ICON_FOLDER:
    case DESK_ICON_FILE:
        if (ic->target[0]) wubu_mime_launch(ic->target, NULL);
        break;
    default:
        launch_app(ic->name);
        break;
    }
}
