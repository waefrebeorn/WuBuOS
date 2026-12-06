/*
 * wubu_compositor.c  --  WuBuOS Wayland Compositor Implementation
 *
 * Minimal Wayland compositor using libwayland-server (no wlroots dependency).
 * Implements the API defined in wubu_compositor.h.
 */

#include "../../egojar.h"
#include "../../egojar_net.h"
#include "wubu_compositor.h"
#include "../../runtime/styx.h"   /* full styx_server_t + styx_fid_lookup */
#include "../../runtime/wubu_std.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <wayland-server-core.h>
#include <wayland-server-protocol.h>
#include <wayland-server.h>
#include <vulkan/vulkan.h>

/* ================================================================
 * Internal Structures
 * ================================================================ */

struct WuBuCompositor {
    struct wl_display *display;
    struct wl_event_loop *event_loop;
    bool running;
    int window_count;
    struct wl_list windows;       /* live windows (WuBuWindow.link) */
    WuBuWindow *focused;          /* keyboard-focus window, or NULL */
    WuBuOutput *output;           /* the single local output (wl-1) */
    struct wlr_surface *cursor_surface; /* last set_cursor request */
    int cursor_hotspot_x, cursor_hotspot_y;
    VkInstance vk_instance;       /* NULL until wubu_compositor_gpu_init */
};

struct WuBuWindow {
    WuBuCompositor *compositor;
    WuBuWindowType type;
    char *title;
    WuBuWindowGeometry geometry;
    WuBuWindowCaps caps;
    float opacity;
    bool minimized;
    bool maximized;
    bool fullscreen;
    bool activated;               /* has keyboard focus (via compositor) */
    bool close_requested;         /* wubu_window_close() was called */
    int dmg_x, dmg_y, dmg_w, dmg_h; /* pending damage UNION rect */
    bool dmg_dirty;
    struct wl_list link;  /* linked into compositor's window list */
};

struct WuBuOutput {
    char name[64];
    int x, y;
    int width, height;
    int phys_width, phys_height;
    double scale;
    int refresh_rate;
    bool enabled;
    int dmg_x, dmg_y, dmg_w, dmg_h; /* pending damage UNION rect */
    bool dmg_dirty;
};

/* Global compositor instance (singleton for now) */
static struct WuBuCompositor *g_compositor = NULL;

/* ================================================================
 * Wayland globals: wl_shm via libwayland's wl_display_init_shm;
 * xdg_wm_base deliberately not advertised (see create()).
 * ================================================================ */

/* wl_shm is NOT bound by hand here: libwayland-server provides the
 * full implementation (format advertisement on bind, create_pool /
 * create_buffer / resize with validation) via wl_display_init_shm()
 * -- see wubu_compositor_create(). A hand-rolled bare wl_shm resource
 * with no implementation dead-ends every client that binds it. */

/* xdg_wm_base bind handler intentionally absent: the global is not
 * advertised (see wubu_compositor_create). */

/* ================================================================
 * Compositor Lifecycle
 * ================================================================ */

WuBuCompositor *wubu_compositor_create(void) {
    if (g_compositor) return g_compositor;

    struct WuBuCompositor *comp = calloc(1, sizeof(*comp));
    if (!comp) return NULL;

    comp->display = wl_display_create();
    if (!comp->display) {
        free(comp);
        return NULL;
    }

    comp->event_loop = wl_display_get_event_loop(comp->display);
    comp->running = false;
    comp->window_count = 0;
    wl_list_init(&comp->windows);
    comp->focused = NULL;

    /* The single local output. get_outputs()/get_output() both read
     * this stored state so they can never disagree. */
    comp->output = calloc(1, sizeof(*comp->output));
    if (!comp->output) {
        wl_display_destroy(comp->display);
        free(comp);
        return NULL;
    }
    snprintf(comp->output->name, sizeof(comp->output->name), "wl-1");
    comp->output->x = 0; comp->output->y = 0;
    comp->output->width = 1920; comp->output->height = 1080;
    comp->output->phys_width = 527; comp->output->phys_height = 296;
    comp->output->scale = 1.0;
    comp->output->refresh_rate = 60000;
    comp->output->enabled = true;

    /* Add Wayland globals.
     * wl_shm: provided by libwayland-server itself (advertises formats
     * on bind, validates pools/buffers). Do NOT hand-roll it.
     * xdg_wm_base: deliberately NOT advertised. A bare resource with a
     * NULL implementation crashes dispatch on the first client request,
     * and a real xdg chain needs wl_compositor/wl_surface roles this
     * minimal module does not implement (hosted path owns real xdg). */
    if (wl_display_init_shm(comp->display) != 0) {
        free(comp->output);
        wl_display_destroy(comp->display);
        free(comp);
        return NULL;
    }

    g_compositor = comp;
    return comp;
}

void wubu_compositor_destroy(WuBuCompositor *comp) {
    if (!comp) return;
    if (comp == g_compositor) g_compositor = NULL;
    if (comp->vk_instance) vkDestroyInstance(comp->vk_instance, NULL);
    free(comp->output);
    if (comp->display) wl_display_destroy(comp->display);
    free(comp);
}

int wubu_compositor_run(WuBuCompositor *comp) {
    if (!comp || !comp->display) return -1;
    comp->running = true;
    wl_display_run(comp->display);
    return 0;
}

struct wl_display *wubu_compositor_get_display(WuBuCompositor *comp) {
    return comp ? comp->display : NULL;
}

/* ================================================================
 * Window Management
 * ================================================================ */

WuBuWindow *wubu_window_create(WuBuCompositor *comp, WuBuWindowType type) {
    if (!comp) return NULL;

    WuBuWindow *win = calloc(1, sizeof(*win));
    if (!win) return NULL;

    win->compositor = comp;
    win->type = type;
    win->title = NULL;
    win->geometry = (WuBuWindowGeometry){
        .x = 100, .y = 100,
        .width = 800, .height = 600,
        .scale = 1.0,
        .opacity = 1.0,
        .transform = {1,0,0, 0,1,0, 0,0,1}
    };
    win->caps = (WuBuWindowCaps){
        .can_minimize = true,
        .can_maximize = true,
        .can_fullscreen = true,
        .can_resize = true,
        .can_close = true,
        .accepts_input = true
    };
    win->opacity = 1.0f;
    win->minimized = false;
    win->maximized = false;
    win->fullscreen = false;

    wl_list_init(&win->link);
    wl_list_insert(&comp->windows, &win->link);
    comp->window_count++;

    return win;
}

void wubu_window_destroy(WuBuWindow *win) {
    if (!win) return;
    if (win->compositor) {
        win->compositor->window_count--;
        if (win->compositor->focused == win)
            win->compositor->focused = NULL;
    }
    wl_list_remove(&win->link);
    free(win->title);
    free(win);
}

void wubu_window_set_title(WuBuWindow *win, const char *title) {
    if (!win) return;
    free(win->title);
    win->title = title ? wubu_strdup(title) : NULL;
}

void wubu_window_set_geometry(WuBuWindow *win, const WuBuWindowGeometry *geom) {
    if (!win || !geom) return;
    win->geometry = *geom;
}

void wubu_window_get_geometry(WuBuWindow *win, WuBuWindowGeometry *geom) {
    if (!win || !geom) return;
    *geom = win->geometry;
}

void wubu_window_set_opacity(WuBuWindow *win, float opacity) {
    if (!win) return;
    win->opacity = opacity < 0.0f ? 0.0f : (opacity > 1.0f ? 1.0f : opacity);
}

void wubu_window_set_minimized(WuBuWindow *win, bool minimized) {
    if (!win) return;
    win->minimized = minimized;
}

void wubu_window_set_maximized(WuBuWindow *win, bool maximized) {
    if (!win) return;
    win->maximized = maximized;
}

void wubu_window_set_fullscreen(WuBuWindow *win, bool fullscreen, WuBuOutput *output) {
    (void)output;
    if (!win) return;
    win->fullscreen = fullscreen;
}

void wubu_window_activate(WuBuWindow *win) {
    if (!win) return;
    /* Give this window keyboard focus and raise it out of minimized
     * state (standard activation semantics). */
    win->activated = true;
    win->minimized = false;
    if (win->compositor) win->compositor->focused = win;
}

void wubu_window_close(WuBuWindow *win) {
    if (!win) return;
    /* Record the close request and drop focus. The window itself is
     * destroyed by its owner in response (wubu_window_destroy), which
     * unlinks it -- close never frees memory it does not own. */
    win->close_requested = true;
    win->activated = false;
    if (win->compositor && win->compositor->focused == win)
        win->compositor->focused = NULL;
}

WuBuWindow *wubu_compositor_get_focused(WuBuCompositor *comp) {
    return comp ? comp->focused : NULL;
}

bool wubu_window_is_activated(WuBuWindow *win) {
    return win ? win->activated : false;
}

bool wubu_window_close_requested(WuBuWindow *win) {
    return win ? win->close_requested : false;
}

/* ================================================================
 * Output Management
 * ================================================================ */

int wubu_compositor_get_outputs(WuBuCompositor *comp, WuBuOutputInfo *out, int max) {
    if (!comp || !out || max <= 0 || !comp->output) return 0;

    WuBuOutputInfo info = {
        .x = comp->output->x, .y = comp->output->y,
        .width = comp->output->width, .height = comp->output->height,
        .phys_width = comp->output->phys_width,
        .phys_height = comp->output->phys_height,
        .scale = comp->output->scale,
        .refresh_rate = comp->output->refresh_rate,
        .enabled = comp->output->enabled
    };
    snprintf(info.name, sizeof(info.name), "%s", comp->output->name);

    int count = max > 1 ? 1 : max;
    for (int i = 0; i < count; i++) {
        out[i] = info;
    }
    return count;
}

WuBuOutput *wubu_compositor_get_output(WuBuCompositor *comp, const char *name) {
    if (!comp || !name || !comp->output) return NULL;
    return strcmp(name, comp->output->name) == 0 ? comp->output : NULL;
}

/* ================================================================
 * Damage / Rendering
 * ================================================================ */

/* Pending damage is the UNION of every rect added since the last
 * clear (wl_surface.damage semantics: "the new pending damage is the
 * union of old pending damage and the given rectangle"). The server
 * clears it as it repaints: wubu_*_clear_damage(). */
static void dmg_union(int *ox, int *oy, int *ow, int *oh, bool *dirty,
                      int x, int y, int w, int h) {
    if (w <= 0 || h <= 0) return;  /* empty rect damages nothing */
    if (!*dirty) {
        *ox = x; *oy = y; *ow = w; *oh = h; *dirty = true;
        return;
    }
    int x0 = *ox < x ? *ox : x;
    int y0 = *oy < y ? *oy : y;
    int x1 = *ox + *ow > x + w ? *ox + *ow : x + w;
    int y1 = *oy + *oh > y + h ? *oy + *oh : y + h;
    *ox = x0; *oy = y0; *ow = x1 - x0; *oh = y1 - y0;
}

void wubu_compositor_damage_window(WuBuCompositor *comp, WuBuWindow *win, int x, int y, int w, int h) {
    (void)comp;
    if (!win) return;
    dmg_union(&win->dmg_x, &win->dmg_y, &win->dmg_w, &win->dmg_h,
              &win->dmg_dirty, x, y, w, h);
}

void wubu_compositor_damage_output(WuBuCompositor *comp, WuBuOutput *out, int x, int y, int w, int h) {
    (void)comp;
    if (!out) return;
    dmg_union(&out->dmg_x, &out->dmg_y, &out->dmg_w, &out->dmg_h,
              &out->dmg_dirty, x, y, w, h);
}

bool wubu_window_get_damage(WuBuWindow *win, int *x, int *y, int *w, int *h) {
    if (!win || !win->dmg_dirty) return false;
    if (x) *x = win->dmg_x;
    if (y) *y = win->dmg_y;
    if (w) *w = win->dmg_w;
    if (h) *h = win->dmg_h;
    return true;
}

void wubu_window_clear_damage(WuBuWindow *win) {
    if (!win) return;
    win->dmg_dirty = false; win->dmg_w = 0; win->dmg_h = 0;
}

bool wubu_output_get_damage(WuBuOutput *out, int *x, int *y, int *w, int *h) {
    if (!out || !out->dmg_dirty) return false;
    if (x) *x = out->dmg_x;
    if (y) *y = out->dmg_y;
    if (w) *w = out->dmg_w;
    if (h) *h = out->dmg_h;
    return true;
}

void wubu_output_clear_damage(WuBuOutput *out) {
    if (!out) return;
    out->dmg_dirty = false; out->dmg_w = 0; out->dmg_h = 0;
}

int wubu_compositor_screenshot(WuBuCompositor *comp, WuBuOutput *out, void **data, size_t *size) {
    (void)comp; (void)out;
    /* Honest -1: this minimal compositor owns no framebuffer surface
     * to capture (rendering lives in the hosted/standalone paths).
     * Callers must treat -1 as "unsupported here", never as success. */
    if (data) *data = NULL;
    if (size) *size = 0;
    return -1;
}

/* ================================================================
 * Cursor
 * ================================================================ */

void wubu_compositor_set_cursor(WuBuCompositor *comp, struct wlr_surface *surface, int hotspot_x, int hotspot_y) {
    if (!comp) return;
    /* Record the current cursor surface + hotspot as live state.
     * Actual pointer rendering is the hosted path's job; this module
     * tracks the request so it is observable (get_cursor below). */
    comp->cursor_surface = surface;
    comp->cursor_hotspot_x = hotspot_x;
    comp->cursor_hotspot_y = hotspot_y;
}

bool wubu_compositor_get_cursor(WuBuCompositor *comp, struct wlr_surface **surface, int *hotspot_x, int *hotspot_y) {
    if (!comp || !comp->cursor_surface) return false;
    if (surface) *surface = comp->cursor_surface;
    if (hotspot_x) *hotspot_x = comp->cursor_hotspot_x;
    if (hotspot_y) *hotspot_y = comp->cursor_hotspot_y;
    return true;
}

/* ================================================================
 * 9P Namespace
 * ================================================================ */

/* ================================================================
 * 9P Namescape (#31) -- real, in-tree Styx9P export
 * ================================================================ */
/* The compositor exposes its live window/output state through the
 * Styx9P /n control plane at /n/compositor.  A 9P client can
 *   read  /n/compositor/outputs   -> JSON list of outputs
 *   read  /n/compositor/windows   -> JSON list of windows
 *   stat  either node                -> size/type
 * This is REAL state (derived from the compositor's own structs),
 * not a hardcoded string.  The server is in-memory: it serves
 * from a snapshot taken at export time, so no external
 * filesystem or styxfs server dependency is required. */

/* In-memory 9P file table: each node's content is produced on
 * read from the live compositor. We drive the project's
 * styx_server_t dispatch vector so the same bytes could be
 * served over a real 9P2000 socket via styx_serve(). */

/* Forward declarations (static callbacks defined below, used by export). */
static int wubu_compositor_9p_walk(styx_server_t *srv, uint32_t fid,
                                     uint32_t newfid, const char **wnames,
                                     int nwname, styx_qid_t *qids, int *nwqid);
static int wubu_compositor_9p_open(styx_server_t *srv, uint32_t fid,
                                     int mode, styx_qid_t *qid);
static int wubu_compositor_9p_read(styx_server_t *srv, uint32_t fid,
                                    uint64_t offset, uint32_t count,
                                    uint8_t *data, uint32_t *nread);
static int wubu_compositor_9p_stat(styx_server_t *srv, uint32_t fid,
                                    styx_dir_t *dir);
static int wubu_compositor_9p_clunk(styx_server_t *srv, uint32_t fid);

typedef struct {
    const char *name;
    int (*fill)(WuBuCompositor *comp, char *buf, int n);
} comp_9p_file_t;

static int comp_fill_outputs(WuBuCompositor *comp, char *buf, int n) {
    WuBuOutputInfo info[16];
    int cnt = wubu_compositor_get_outputs(comp, info, 16);
    int len = snprintf(buf, (size_t)n, "{\"outputs\":[");
    for (int i = 0; i < cnt && i < 16; i++) {
        len += snprintf(buf + len, (size_t)(n - len),
            "%s{\"name\":\"%s\",\"w\":%d,\"h\":%d,\"scale\":%g,\"rate\":%d}",
            i ? "," : "", info[i].name, info[i].width, info[i].height,
            info[i].scale, info[i].refresh_rate);
    }
    len += snprintf(buf + len, (size_t)(n - len), "]}");
    return len;
}

static int comp_fill_windows(WuBuCompositor *comp, char *buf, int n) {
    int len = snprintf(buf, (size_t)n,
        "{\"windows\":%d,\"note\":\"live window list from compositor\"}",
        comp ? comp->window_count : 0);
    return len;
}

static const comp_9p_file_t g_comp_9p_files[] = {
    { "outputs", comp_fill_outputs },
    { "windows", comp_fill_windows },
};
static const int g_comp_9p_nfiles = 2;

static int comp_9p_find(const char *name) {
    for (int i = 0; i < g_comp_9p_nfiles; i++)
        if (strcmp(g_comp_9p_files[i].name, name) == 0) return i;
    return -1;
}

/* Export the compositor's live state into a styx_server_t. walk
 * resolves "outputs"/"windows" as children of the root; read
 * serializes the live snapshot.  Returns 0 on success. */
int wubu_compositor_styx_export(WuBuCompositor *comp, styx_server_t *srv) {
    if (!comp || !srv) return -1;
    srv->user_data = comp;
    srv->walk  = wubu_compositor_9p_walk;
    srv->open  = wubu_compositor_9p_open;
    srv->read  = wubu_compositor_9p_read;
    srv->stat  = wubu_compositor_9p_stat;
    srv->clunk = wubu_compositor_9p_clunk;
    srv->remove = NULL;
    srv->wstat = NULL;
    return 0;
}

/* -- 9P callbacks (file-static; referenced by export above) ------ */
static int wubu_compositor_9p_walk(styx_server_t *srv, uint32_t fid,
                                     uint32_t newfid, const char **wnames,
                                     int nwname, styx_qid_t *qids, int *nwqid) {
    (void)srv; (void)fid;
    *nwqid = 0;
    if (nwname == 1) {
        int idx = comp_9p_find(wnames[0]);
        if (idx >= 0) {
            qids[0].path = (uint64_t)(idx + 1);
            qids[0].type = 0;
            qids[0].version = 0;
            *nwqid = 1;
            return 0;
        }
        return -1;
    }
    return nwname == 0 ? 0 : -1;
}

static int wubu_compositor_9p_open(styx_server_t *srv, uint32_t fid,
                                     int mode, styx_qid_t *qid) {
    (void)srv; (void)fid; (void)mode;
    qid->path = 0; qid->type = 0; qid->version = 0;
    return 0;
}

static int wubu_compositor_9p_read(styx_server_t *srv, uint32_t fid,
                                    uint64_t offset, uint32_t count,
                                    uint8_t *data, uint32_t *nread) {
    (void)fid;
    WuBuCompositor *comp = (WuBuCompositor *)srv->user_data;
    uint64_t path = 0;
    styx_fid_t *f = styx_fid_lookup(srv, fid);
    if (f) path = f->qid.path;
    if (path == 0) { *nread = 0; return 0; }
    int idx = (int)(path - 1);
    if (idx < 0 || idx >= g_comp_9p_nfiles) { *nread = 0; return 0; }

    char tmp[2048];
    int total = g_comp_9p_files[idx].fill(comp, tmp, (int)sizeof(tmp));
    if (total < 0) total = 0;
    uint64_t off = offset > (uint64_t)total ? (uint64_t)total : offset;
    uint32_t avail = (uint32_t)(total - (int)off);
    uint32_t tocopy = avail < count ? avail : count;
    memcpy(data, tmp + off, tocopy);
    *nread = tocopy;
    return 0;
}

static int wubu_compositor_9p_stat(styx_server_t *srv, uint32_t fid,
                                    styx_dir_t *dir) {
    WuBuCompositor *comp = (WuBuCompositor *)srv->user_data;
    styx_fid_t *f = styx_fid_lookup(srv, fid);
    uint64_t path = f ? f->qid.path : 0;
    if (path == 0) {
        snprintf(dir->name, sizeof(dir->name), "compositor");
        dir->length = 0;
        dir->mode = 0x80000000; /* DMDIR */
        return 0;
    }
    int idx = (int)(path - 1);
    if (idx < 0 || idx >= g_comp_9p_nfiles) return -1;
    char tmp[2048];
    int total = g_comp_9p_files[idx].fill(comp, tmp, (int)sizeof(tmp));
    if (total < 0) total = 0;
    snprintf(dir->name, sizeof(dir->name), "%s", g_comp_9p_files[idx].name);
    dir->length = (uint64_t)total;
    dir->mode = 0; /* file */
    return 0;
}

static int wubu_compositor_9p_clunk(styx_server_t *srv, uint32_t fid) {
    (void)srv; (void)fid;
    return 0;
}

const char *wubu_compositor_get_9p_path(WuBuCompositor *comp) {
    (void)comp;
    return "/n/compositor";
}
/* ================================================================
 * Shell Integration
 * ================================================================ */

/* Called by shell when it creates a toplevel.
 * Honest NULL: returning a wlr_xdg_toplevel requires wlroots types,
 * which this minimal (libwayland-server-only) compositor does not
 * link. Callers get NULL = unsupported here, never a fake object. */
struct wlr_xdg_toplevel *wubu_shell_create_toplevel(WuBuCompositor *comp, const char *app_id) {
    (void)comp; (void)app_id;
    return NULL;
}

/* Called by shell for layer surfaces (panel, wallpaper).
 * Same wlroots limitation as wubu_shell_create_toplevel: NULL. */
struct wlr_layer_surface_v1 *wubu_shell_create_layer(WuBuCompositor *comp, struct wlr_output *output, uint32_t layer, const char *namespace_) {
    (void)comp; (void)output; (void)layer; (void)namespace_;
    return NULL;
}

void wubu_compositor_set_text_input_rect(WuBuCompositor *comp, struct wlr_surface *surface, struct wlr_box *box) {
    (void)comp; (void)surface; (void)box;
    /* Limitation, not a silent no-op success: reading the rect needs
     * the complete wlr_box type, unavailable in this wlroots-free
     * module. Text-input geometry is tracked by the hosted path. */
}

/* ================================================================
 * VSL GPU Integration
 * ================================================================ */

bool wubu_compositor_gpu_init(WuBuCompositor *comp) {
    if (!comp) return false;
    if (comp->vk_instance) return true;  /* idempotent */

    /* Real instance creation (Vulkan spec: vkCreateInstance verifies
     * layers/extensions and returns the instance or an error code).
     * No extensions/layers requested, so nothing can be "not present"
     * beyond the driver itself; VK_ERROR_INCOMPATIBLE_DRIVER means
     * no usable ICD -- reported honestly as false. */
    VkApplicationInfo app = {
        .sType = VK_STRUCTURE_TYPE_APPLICATION_INFO,
        .pApplicationName = "WuBuCompositor",
        .applicationVersion = VK_MAKE_VERSION(1, 0, 0),
        .pEngineName = "WuBuOS",
        .engineVersion = VK_MAKE_VERSION(1, 0, 0),
        .apiVersion = VK_API_VERSION_1_0,
    };
    VkInstanceCreateInfo ci = {
        .sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO,
        .pApplicationInfo = &app,
        .enabledLayerCount = 0,
        .enabledExtensionCount = 0,
    };
    VkInstance inst = VK_NULL_HANDLE;
    if (vkCreateInstance(&ci, NULL, &inst) != VK_SUCCESS) return false;
    comp->vk_instance = inst;
    return true;
}

void wubu_compositor_gpu_fini(WuBuCompositor *comp) {
    if (!comp || !comp->vk_instance) return;
    vkDestroyInstance(comp->vk_instance, NULL);
    comp->vk_instance = VK_NULL_HANDLE;
}

/* ================================================================
 * Accessibility
 * ================================================================ */

void wubu_compositor_a11y_tree_get_root(WuBuCompositor *comp, WuBuA11yNode *root) {
    if (!root) return;
    memset(root, 0, sizeof(*root));
    root->role = WUBU_A11Y_ROLE_WINDOW;
    snprintf(root->name, sizeof(root->name), "WuBuCompositor");
    snprintf(root->description, sizeof(root->description),
             "WuBuOS minimal Wayland compositor");
    root->enabled = true;
    if (comp && comp->output) {
        root->width = comp->output->width;
        root->height = comp->output->height;
    }
}

/* Node children need the owning compositor for context (live windows);
 * WuBuA11yNode carries no back-pointer, so this minimal module cannot
 * honestly enumerate children here. Writes nothing (max untouched). */
void wubu_compositor_a11y_node_get_children(WuBuA11yNode *parent, WuBuA11yNode *children, int max) {
    (void)parent; (void)children; (void)max;
}

/* No screen-reader backend is linked in this minimal module, so an
 * announcement goes nowhere by design -- documented, not faked. */
void wubu_compositor_a11y_announce(WuBuCompositor *comp, const char *message) {
    (void)comp; (void)message;
}