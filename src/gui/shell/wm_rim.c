/*
 * wm_rim.c -- see wm_rim.h.
 *
 * The rim wraps the FOCUSED window: every tick the rim rect is re-bound to
 * that window's frame, so a window that moves or resizes carries its islands
 * with it and their t (0..1 around the loop) stays valid.  With no focused
 * window the rim falls back to the screen rect, which is what lets the
 * taskbar's mirrored pins stay visible on the desktop.
 */
#include "wm_rim.h"

#include "../wm_internal.h"
#include "taskbar_tasks.h"
#include "../../runtime/wubu_rim.h"
#include "../../runtime/wubu_spring.h"

#include <string.h>

/* The app registry lives in src/apps; a test or minimal build may not link
 * it.  Weak, exactly as the taskbar's pinned buttons do it. */
__attribute__((weak)) void launch_app(const char *name);

#define WM_RIM_CAP       8
#define WM_RIM_EXEC_LEN  160
#define WM_RIM_CLICK_SLOP 4      /* px of movement still counted as a click */

typedef struct {
    uint32_t color;
    char     exec[WM_RIM_EXEC_LEN];
} WmRimMeta;

static WubuRim   g_rim;
static WmRimMeta g_meta[WM_RIM_CAP];
static bool      g_ready;
static int       g_screen_w, g_screen_h;

/* The island under the pointer, or -1. */
static int g_drag;
static int g_down_x, g_down_y;

/* -- geometry ------------------------------------------------------ */

void wm_rim_init(int screen_w, int screen_h) {
    /* Idempotent: a second init without a shutdown must not leave g_ready false -- that made
     * wm_rim_add() refuse every island with no explanation, in any test that re-inited. */
    if (g_ready) { wubu_rim_free(&g_rim); g_ready = false; }
    g_screen_w = screen_w;
    g_screen_h = screen_h;
    memset(g_meta, 0, sizeof g_meta);
    g_drag = -1;
    g_ready = wubu_rim_init(&g_rim, WM_RIM_CAP, 0.0f, 0.0f,
                            (float)screen_w, (float)screen_h);
}

void wm_rim_shutdown(void) {
    if (!g_ready) return;
    wubu_rim_free(&g_rim);
    g_ready = false;
}

/* Re-bind the rim to the focused window (or the screen when there is none). */
static void bind_focused(void) {
    DosGuiWindow *w = wm_get_focused();
    if (w && w->alive && !(w->flags & DOSGUI_WIN_MINIMIZED))
        wubu_rim_set_rect(&g_rim, (float)w->x, (float)w->y,
                          (float)w->w, (float)w->h);
    else
        wubu_rim_set_rect(&g_rim, 0.0f, 0.0f,
                          (float)g_screen_w, (float)g_screen_h);
}

void wm_rim_rect(int *x, int *y, int *w, int *h) {
    if (x) *x = (int)g_rim.x;
    if (y) *y = (int)g_rim.y;
    if (w) *w = (int)g_rim.w;
    if (h) *h = (int)g_rim.h;
}

/* -- editing ------------------------------------------------------- */

int wm_rim_add(float t, float radius, uint32_t color, const char *exec) {
    if (!g_ready) return -1;
    int i = wubu_rim_add(&g_rim, t, radius);
    if (i < 0) return -1;
    g_meta[i].color = color;
    g_meta[i].exec[0] = '\0';
    if (exec) {
        strncpy(g_meta[i].exec, exec, sizeof g_meta[i].exec - 1);
        g_meta[i].exec[sizeof g_meta[i].exec - 1] = '\0';
    }
    bind_focused();
    return i;
}

void wm_rim_clear(void) {
    if (!g_ready) return;
    wubu_rim_free(&g_rim);
    memset(g_meta, 0, sizeof g_meta);
    g_drag = -1;
    wubu_rim_init(&g_rim, WM_RIM_CAP, 0.0f, 0.0f,
                  (float)g_screen_w, (float)g_screen_h);
}

int wm_rim_count(void) {
    return g_ready ? g_rim.field.n : 0;
}

/*
 * The real caller: mirror the taskbar's pinned tasks onto the rim.  A pinned
 * app is then reachable from the window you are working in, not only from
 * the taskbar -- the "island" half of the feature.  Spread evenly around the
 * loop so they do not pile up on one corner.
 */
void wm_rim_mirror_pins(void) {
    if (!g_ready) return;
    int n = wubu_taskbar_count();
    int shown = 0;
    for (int i = 0; i < n; i++) {
        const WubuTask *t = wubu_taskbar_get(i);
        if (!t || !t->pinned) continue;
        float slot = (float)(shown + 1) / (float)(n + 1);
        wm_rim_add(slot, 9.0f, 0x0080FF, t->exec[0] ? t->exec : t->title);
        shown++;
    }
}

/* -- per-frame ----------------------------------------------------- */

void wm_rim_tick(void) {
    if (!g_ready || g_rim.field.n == 0) return;
    bind_focused();
    WubuSpringWorld w = wubu_spring_ooze();
    wubu_rim_step(&g_rim, &w);
}

/* OFF by default. The islands are app-coloured beads that orbit the focused window's frame;
 * with more than two pins they overlap into a scribble of red/green loops hanging off the
 * window's bottom edge -- noise on the desktop, and the thing the user kept calling "the blob
 * in the way". Windows 11 marks focus with a hairline accent, not with beads. The model, its
 * physics and its tests stay; the DECORATION is opt-in, so it can be evaluated instead of
 * endured. */
static bool g_enabled = false;
void wm_rim_set_enabled(bool on) { g_enabled = on; }
bool wm_rim_enabled(void)        { return g_enabled; }

void wm_rim_render(uint32_t *fb, int fb_w, int fb_h) {
    (void)fb;
    if (!g_enabled || !g_ready || g_rim.field.n == 0) return;

    /* Islands live on a window frame; never paint them over the taskbar. The clip is INTERSECTED
     * with whatever the caller had, not replaced: a composite inside a region repaint that installs
     * its own full-screen clip and then CLEARS it paints outside the damage rect and leaves the
     * following painters unclipped too (measured: 5.3k px escaping one window-move repaint, and it
     * cost nothing to find once the offenders were bisected by stage instead of guessed). */
    int task_h = taskbar_height_dynamic();
    int ox = 0, oy = 0, ow = 0, oh = 0;
    vbe_get_clip(&ox, &oy, &ow, &oh);
    int cx = 0, cy = 0, cw = fb_w, chh = fb_h - task_h;
    if (ow > 0 && oh > 0) {
        int x1 = ox + ow < cw ? ox + ow : cw;
        int y1 = oy + oh < chh ? oy + oh : chh;
        cx = ox > cx ? ox : cx;
        cy = oy > cy ? oy : cy;
        cw = x1 - cx;
        chh = y1 - cy;
        if (cw <= 0 || chh <= 0) return;      /* nothing of the rim is inside the damage */
    }
    vbe_set_clip(cx, cy, cw, chh);
    int saved[4] = { ox, oy, ow, oh };

    for (int i = 0; i < g_rim.field.n; i++) {
        const WubuRimIsland *is = &g_rim.islands[i];
        if (!is->visible) continue;
        int x = (int)is->blob.x;
        int y = (int)is->blob.y;
        int r = (int)is->blob.radius;
        if (r < 3) r = 3;

        uint32_t face = g_meta[i].color ? g_meta[i].color
                                        : tc()->win_title_active;
        vbe_fill_circle(x, y, r, face);
        vbe_ellipse(x, y, r, r, tc()->border_darkest);
        /* A small highlight so the blob reads as a raised bead, not a dot. */
        vbe_fill_circle(x - r / 3, y - r / 3, (r - 1) / 2, tc()->border_light);
    }

    if (saved[2] > 0 && saved[3] > 0) vbe_set_clip(saved[0], saved[1], saved[2], saved[3]);
    else                               vbe_reset_clip();
}

/* -- pointer ------------------------------------------------------- */

bool wm_rim_handle_pointer(int x, int y, int btn, int kind) {
    (void)btn;
    /* Not painted means not clickable: an invisible bead that swallows a click would be
     * worse than the decoration it replaced. */
    if (!g_enabled || !g_ready || g_rim.field.n == 0) return false;

    if (kind == 1) {
        int i = wubu_rim_hit(&g_rim, (float)x, (float)y);
        if (i < 0) return false;
        g_drag = i;
        g_down_x = x;
        g_down_y = y;
        wubu_rim_drag(&g_rim, i, (float)x, (float)y);
        return true;
    }

    if (kind == 0 && g_drag >= 0) {
        wubu_rim_drag(&g_rim, g_drag, (float)x, (float)y);
        return true;
    }

    if (kind == 2 && g_drag >= 0) {
        int i = g_drag;
        g_drag = -1;
        wubu_rim_drop(&g_rim, i);
        /* A press-release that did not travel is a click: launch. */
        int dx = x - g_down_x;
        int dy = y - g_down_y;
        if (dx * dx + dy * dy <= WM_RIM_CLICK_SLOP * WM_RIM_CLICK_SLOP &&
            g_meta[i].exec[0] && launch_app) {
            launch_app(g_meta[i].exec);
        }
        return true;
    }

    return false;
}

bool wm_rim_island_pos(int i, int *x, int *y, int *r) {
    if (!g_ready || i < 0 || i >= g_rim.field.n) return false;
    const WubuBlob *b = &g_rim.islands[i].blob;
    if (x) *x = (int)b->x;
    if (y) *y = (int)b->y;
    if (r) *r = (int)b->radius;
    return true;
}
