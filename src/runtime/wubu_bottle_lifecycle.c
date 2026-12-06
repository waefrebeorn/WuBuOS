/*
 * wubu_bottle_lifecycle.c -- WuBuOS Bottles/Lutris: Bottle lifecycle + install/run.
 *
 * Split from wubu_bottles.c (Cell 480 monolith mixing 4 concerns).
 * Self-contained: real Wine/Proton/Bottles/Lutris/Flatpak work; shares the
 * wubu_bottles.h public API + wubu_bottles_internal.h (json/fs) surface.
 * C11, opaque structs, minimal includes -- no god headers.
 */

/*
 * wubu_bottles.c  --  WuBuOS Bottles/Lutris Integration Implementation
 *
 * Cell 480: Implementation for .wubu container format.
 *
 * This provides the API structure for Bottles/Lutris integration.
 * Full implementation would handle:
 *   - tar.zst / squashfs extraction
 *   - JSON serialization
 *   - Wine prefix operations
 *   - Dependency installation via winetricks
 *   - Flatpak manifest generation
 */


#include "../egojar.h"
#include "wubu_bottles.h"
#include "wubu_bottles_internal.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <time.h>
#include <dirent.h>
#include <ctype.h>
#include <errno.h>
#include <ftw.h>

/* -- Recursive directory removal (replaces system("rm -rf")) -------- */

/* ==================================================================
 * Bottle Management
 * ================================================================== */

/* ==================================================================
 * Bottle lifecycle + install/run
 * ================================================================== */

WubuBottle *wubu_bottle_create(const char *name, WubuBottleType type) {
    if (!name) return NULL;
    WubuBottle *b = (WubuBottle*)calloc(1, sizeof(WubuBottle));
    if (!b) return NULL;

    strncpy(b->name, name, WUBU_BOTTLE_MAX_NAME - 1);
    b->type = type;
    strncpy(b->arch, "win64", sizeof(b->arch) - 1);
    b->created = time(NULL);
    b->last_run = 0;
    b->install_size = 0;
    b->installed = false;
    b->verified = false;

    switch (type) {
        case BOTTLE_TYPE_PROTON:
            b->runner = RUNNER_PROTON_GE;
            strncpy(b->runner_version, "GE-Proton9-20", sizeof(b->runner_version) - 1);
            break;
        case BOTTLE_TYPE_LUTRIS:
            b->runner = RUNNER_LUTRIS_WINE;
            strncpy(b->runner_version, "wine-ge-9-20", sizeof(b->runner_version) - 1);
            break;
        case BOTTLE_TYPE_BOTTLES:
            b->runner = RUNNER_WINE_GE;
            strncpy(b->runner_version, "wine-ge-9-20", sizeof(b->runner_version) - 1);
            break;
        default:
            b->runner = RUNNER_WINE_GE;
            strncpy(b->runner_version, "wine-ge-9-20", sizeof(b->runner_version) - 1);
            break;
    }

    b->dxvk.enabled = true;
    b->dxvk.async = true;
    strncpy(b->dxvk.hud, "off", sizeof(b->dxvk.hud) - 1);
    b->dxvk.frame_rate_limit = 0;
    b->dxvk.nvapi_hack = false;
    b->dxvk.present_mode_mailbox = false;

    b->gamescope.mode = 0;
    b->gamescope.fsr = false;
    b->gamescope.width = 0;
    b->gamescope.height = 0;
    strncpy(b->gamescope.filter, "fsr", sizeof(b->gamescope.filter) - 1);
    b->gamescope.refresh = 0;
    b->gamescope.hdr = false;
    b->gamescope.fullscreen = false;

    b->gpu_passthrough = true;
    b->hid_passthrough = true;
    b->audio_passthrough = true;
    b->network_isolated = false;

    return b;
}

void wubu_bottle_destroy(WubuBottle *bottle) {
    if (!bottle) return;
    free(bottle);
}

/* ==================================================================
 * Dependency Management
 * ================================================================== */

int wubu_bottle_add_dep(WubuBottle *bottle, WubuDependencyType type, const char *version) {
    if (!bottle || bottle->dep_count >= WUBU_BOTTLE_MAX_DEPS) return -1;
    WubuBottleDependency *dep = &bottle->deps[bottle->dep_count++];
    dep->type = type;
    dep->installed = false;

    switch (type) {
        case DEP_DXVK: strncpy(dep->name, "dxvk", sizeof(dep->name) - 1); break;
        case DEP_VKD3D: strncpy(dep->name, "vkd3d", sizeof(dep->name) - 1); break;
        case DEP_VCRUN:
            if (version) snprintf(dep->name, sizeof(dep->name), "vcrun%s", version);
            else strncpy(dep->name, "vcrun2019", sizeof(dep->name) - 1);
            break;
        case DEP_DOTNET:
            if (version) snprintf(dep->name, sizeof(dep->name), "dotnet%s", version);
            else strncpy(dep->name, "dotnet48", sizeof(dep->name) - 1);
            break;
        case DEP_CORE_FONTS: strncpy(dep->name, "corefonts", sizeof(dep->name) - 1); break;
        case DEP_D3DCOMPILER: strncpy(dep->name, "d3dcompiler_47", sizeof(dep->name) - 1); break;
        case DEP_DXVK_NVAPI: strncpy(dep->name, "dxvk_nvapi", sizeof(dep->name) - 1); break;
        case DEP_GAMEMODE: strncpy(dep->name, "gamemode", sizeof(dep->name) - 1); break;
        case DEP_MANGOHUD: strncpy(dep->name, "mangohud", sizeof(dep->name) - 1); break;
        case DEP_PROTONTRICKS: strncpy(dep->name, "protontricks", sizeof(dep->name) - 1); break;
        default: strncpy(dep->name, "custom", sizeof(dep->name) - 1); break;
    }
    if (version) strncpy(dep->version, version, sizeof(dep->version) - 1);
    return 0;
}

int wubu_bottle_remove_dep(WubuBottle *bottle, WubuDependencyType type) {
    if (!bottle) return -1;
    for (int i = 0; i < bottle->dep_count; i++) {
        if (bottle->deps[i].type == type) {
            for (int j = i; j < bottle->dep_count - 1; j++) {
                bottle->deps[j] = bottle->deps[j + 1];
            }
            bottle->dep_count--;
            return 0;
        }
    }
    return -1;
}

/* The winetricks verb for a dependency, or NULL when the dep is not a
 * wineprefix install (gamemode/mangohud/protontricks are host tools,
 * custom has no verb). Names come from wubu_bottle_add_dep, which
 * stores the verb itself (dxvk, vkd3d, vcrun<ver>, dotnet<ver>,
 * corefonts, d3dcompiler_47, dxvk_nvapi). */
static const char *bottle_dep_verb(const WubuBottleDependency *dep) {
    switch (dep->type) {
        case DEP_DXVK: case DEP_VKD3D: case DEP_VCRUN: case DEP_DOTNET:
        case DEP_CORE_FONTS: case DEP_D3DCOMPILER: case DEP_DXVK_NVAPI:
            return dep->name;
        default:
            return NULL;
    }
}

/* Run one winetricks verb into prefix via fork+execvp (NO shell).
 * The child gets WINEPREFIX=<prefix> (winetricks' documented selector)
 * and -q (unattended). Returns 0 iff the child ran and exited 0;
 * a missing winetricks binary surfaces as exit 127 -> -1. */
static int bottle_run_winetricks_verb(const char *prefix, const char *verb) {
    pid_t pid = fork();
    if (pid < 0) return -1;
    if (pid == 0) {
        setenv("WINEPREFIX", prefix, 1);
        execlp("winetricks", "winetricks", "-q", verb, (char *)NULL);
        _exit(127);
    }
    int status = 0;
    pid_t w;
    do { w = waitpid(pid, &status, 0); } while (w < 0 && errno == EINTR);
    return (w > 0 && WIFEXITED(status) && WEXITSTATUS(status) == 0) ? 0 : -1;
}

int wubu_bottle_install_deps(WubuBottle *bottle, const char *prefix_path) {
    if (!bottle) return -1;
    if (prefix_path && prefix_path[0]) {
        /* The prefix (WINEPREFIX dir) must exist before deps can be
         * applied to it. */
        struct stat st;
        if (stat(prefix_path, &st) != 0 || !S_ISDIR(st.st_mode))
            return -1;
        strncpy(bottle->prefix_path, prefix_path, sizeof(bottle->prefix_path) - 1);
    } else if (bottle->prefix_path[0]) {
        struct stat st;
        if (stat(bottle->prefix_path, &st) != 0 || !S_ISDIR(st.st_mode))
            return -1;
    } else {
        return -1;  /* no prefix to install deps into */
    }
    /* REAL installs: run winetricks per dep and mark ONLY the deps
     * whose verb exited 0. A dep with no verb (host tool / custom) or
     * a failed/missing winetricks leaves its dep unmarked and fails
     * the call -- bookkeeping never claims work that did not run. */
    int failed = 0;
    for (int i = 0; i < bottle->dep_count; i++) {
        const char *verb = bottle_dep_verb(&bottle->deps[i]);
        if (!verb || !verb[0] ||
            bottle_run_winetricks_verb(bottle->prefix_path, verb) != 0) {
            failed = 1;
            continue;
        }
        bottle->deps[i].installed = true;
    }
    if (!failed) bottle->installed = true;
    return failed ? -1 : 0;
}

bool wubu_bottle_dep_available(WubuRunnerType runner, WubuDependencyType type) {
    switch (type) {
        case DEP_DXVK:
        case DEP_VKD3D:
        case DEP_CORE_FONTS:
        case DEP_D3DCOMPILER:
        case DEP_MANGOHUD:
        case DEP_GAMEMODE:
            return (runner == RUNNER_WINE_GE || runner == RUNNER_PROTON_GE ||
                    runner == RUNNER_PROTON_STEAM || runner == RUNNER_LUTRIS_WINE ||
                    runner == RUNNER_WINE_STAGING);
        case DEP_VCRUN:
        case DEP_DOTNET:
        case DEP_DXVK_NVAPI:
        case DEP_PROTONTRICKS:
            return (runner == RUNNER_WINE_GE || runner == RUNNER_PROTON_GE ||
                    runner == RUNNER_PROTON_STEAM || runner == RUNNER_LUTRIS_WINE);
        default:
            return false;
    }
}

/* ==================================================================
 * Mount Management
 * ================================================================== */

int wubu_bottle_add_mount(WubuBottle *bottle, const char *host, const char *guest, bool readonly) {
    if (!bottle || !host || !guest || bottle->mount_count >= WUBU_BOTTLE_MAX_MOUNTS) return -1;
    WubuBottleMount *m = &bottle->mounts[bottle->mount_count++];
    strncpy(m->host_path, host, sizeof(m->host_path) - 1);
    strncpy(m->guest_path, guest, sizeof(m->guest_path) - 1);
    m->readonly = readonly;
    m->required = false;
    return 0;
}

int wubu_bottle_remove_mount(WubuBottle *bottle, const char *guest_path) {
    if (!bottle || !guest_path) return -1;
    for (int i = 0; i < bottle->mount_count; i++) {
        if (strcmp(bottle->mounts[i].guest_path, guest_path) == 0) {
            for (int j = i; j < bottle->mount_count - 1; j++) {
                bottle->mounts[j] = bottle->mounts[j + 1];
            }
            bottle->mount_count--;
            return 0;
        }
    }
    return -1;
}

/* ==================================================================
 * Environment
 * ================================================================== */

int wubu_bottle_set_env(WubuBottle *bottle, const char *key, const char *value) {
    if (!bottle || !key || bottle->env_count >= WUBU_BOTTLE_MAX_ENV) return -1;
    WubuBottleEnv *e = &bottle->env[bottle->env_count++];
    strncpy(e->key, key, sizeof(e->key) - 1);
    if (value) strncpy(e->value, value, sizeof(e->value) - 1);
    return 0;
}

const char *wubu_bottle_get_env(WubuBottle *bottle, const char *key) {
    if (!bottle || !key) return NULL;
    for (int i = 0; i < bottle->env_count; i++) {
        if (strcmp(bottle->env[i].key, key) == 0) {
            return bottle->env[i].value;
        }
    }
    return NULL;
}

/* ==================================================================
 * Bottle Install / Uninstall / Run
 * ================================================================== */

int wubu_bottle_install(WubuBottle *bottle, const char *install_dir) {
    if (!bottle || !install_dir) return -1;
    mkdir(install_dir, 0755);
    char prefix_dir[512];
    snprintf(prefix_dir, sizeof(prefix_dir), "%s/prefix", install_dir);
    mkdir(prefix_dir, 0755);
    char drive_c[512];
    snprintf(drive_c, sizeof(drive_c), "%s/drive_c", prefix_dir);
    mkdir(drive_c, 0755);

    char meta_path[512];
    snprintf(meta_path, sizeof(meta_path), "%s/bottle.json", install_dir);
    WubuBottle tmp = *bottle;
    snprintf(tmp.prefix_path, sizeof(tmp.prefix_path), "%s", prefix_dir);
    snprintf(tmp.rootfs_path, sizeof(tmp.rootfs_path), "%s/rootfs", install_dir);
    mkdir(tmp.rootfs_path, 0755);

    int ret = wubu_bottle_save(&tmp, meta_path);
    if (ret < 0) return ret;

    bottle->installed = true;
    strncpy(bottle->prefix_path, prefix_dir, sizeof(bottle->prefix_path) - 1);
    strncpy(bottle->rootfs_path, tmp.rootfs_path, sizeof(bottle->rootfs_path) - 1);
    return 0;
}

int wubu_bottle_uninstall(WubuBottle *bottle) {
    if (!bottle) return -1;
    if (bottle->prefix_path[0]) {
        bottles_rm_rf(bottle->prefix_path);
    }
    if (bottle->rootfs_path[0]) {
        bottles_rm_rf(bottle->rootfs_path);
    }
    bottle->installed = false;
    bottle->prefix_path[0] = '\0';
    bottle->rootfs_path[0] = '\0';
    return 0;
}

int wubu_bottle_run(WubuBottle *bottle) {
    if (!bottle) return -1;
    char cmd[2048];
    const char *launcher = NULL;
    if (bottle->type == BOTTLE_TYPE_PROTON && bottle->prefix_path[0]) {
        snprintf(cmd, sizeof(cmd), "%s/proton launch -- \"%s\" %s 2>/dev/null",
            bottle->prefix_path, bottle->exe_path[0] ? bottle->exe_path : "wine", bottle->args);
        /* Resolve the real proton launcher; refuse to fork a missing binary. */
        static char proton_bin[2048];
        snprintf(proton_bin, sizeof(proton_bin), "%s/proton", bottle->prefix_path);
        launcher = proton_bin;
    } else {
        snprintf(cmd, sizeof(cmd), "wine \"%s\" %s 2>/dev/null",
            bottle->exe_path[0] ? bottle->exe_path : "explorer.exe", bottle->args);
        /* wine must be resolvable on PATH; refuse to fork a missing binary. */
        launcher = "wine";
    }
    /* Fail fast instead of hanging on a nonexistent launcher (angel-coder:
     * a run that launches a missing binary must error, not block). For an
     * absolute path we test the file directly; for a bare name we test the
     * usual PATH locations. */
    int launcher_ok;
    if (strchr(launcher, '/') != NULL) {
        launcher_ok = (access(launcher, X_OK) == 0);
    } else {
        char probe[2048];
        launcher_ok = (snprintf(probe, sizeof(probe), "/usr/bin/%s", launcher) && access(probe, X_OK) == 0)
                   || (snprintf(probe, sizeof(probe), "/bin/%s", launcher) && access(probe, X_OK) == 0);
    }
    if (!launcher_ok) return -1;
    pid_t pid = fork();
    if (pid < 0) return -1;
    if (pid == 0) {
        execl("/bin/sh", "sh", "-c", cmd, (char*)NULL);
        _exit(1);
    }
    int ret;
    waitpid(pid, &ret, 0);
    bottle->last_run = time(NULL);
    if (WIFEXITED(ret) && WEXITSTATUS(ret) == 0) return 0;
    return -1;
}

/* ==================================================================
 * Bottles Import/Export
 * ================================================================== */
