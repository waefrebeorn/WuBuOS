/* hosted_stats.c -- frame-cost accumulators and the two gated statistics printers.
 *
 * A number nobody can reproduce is how "it feels laggy" becomes an argument instead of a fix, so
 * both printers stay in the product. They are gated (WUBU_FPS_REPORT, WUBU_FRAME_STATS) and cost one
 * cached getenv when off.
 */
#include "hosted_stats.h"
#include "../../gui/buddy_sprite.h"

#include <stdio.h>
#include <stdlib.h>
#include <time.h>

static const char *perf_on(void) { static int v = -1; if (v < 0) v = getenv("WUBU_FPS_REPORT") ? 1 : 0; return v ? "" : NULL; }
static struct timespec g_perf_t0;
static double g_perf_acc[HOSTED_PERF_SLOTS];   /* 0 render 1 present 2 evdev 3 x11 pump 4 wl dispatch 5 input 6 other */

static long g_present_calls;   /* a cheap slot and a DEAD slot look identical without this */
static long g_present_calls_shown;
static int g_perf_n;
static struct timespec g_perf_start;
static int g_perf_frames;

void hosted_perf_begin(void) { if (perf_on()) clock_gettime(CLOCK_MONOTONIC, &g_perf_t0); }

void hosted_perf_end(int slot) {
    if (!perf_on()) return;
    struct timespec b; clock_gettime(CLOCK_MONOTONIC, &b);
    g_perf_acc[slot] += (b.tv_sec - g_perf_t0.tv_sec) * 1e3 + (b.tv_nsec - g_perf_t0.tv_nsec) / 1e6;
}

void hosted_perf_count_present(void) { g_present_calls++; }

void hosted_perf_frame_tick(void) {
    if (!perf_on()) return;
    if (g_perf_frames++ == 0) clock_gettime(CLOCK_MONOTONIC, &g_perf_start);
    if (++g_perf_n % 120) return;
    struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t);
    double secs = (t.tv_sec - g_perf_start.tv_sec) + (t.tv_nsec - g_perf_start.tv_nsec) / 1e9;
    fprintf(stderr, "[perf] %.1f fps | render %.2f | present %.2f (%ld calls) | evdev %.2f | pump %.2f | wl %.2f | input %.2f | agi %.2f ms\n",
            g_perf_frames / secs, g_perf_acc[HOSTED_PERF_RENDER] / g_perf_n,
            g_perf_acc[HOSTED_PERF_PRESENT] / g_perf_n,
            g_present_calls - g_present_calls_shown,
            g_perf_acc[HOSTED_PERF_EVDEV] / g_perf_n, g_perf_acc[HOSTED_PERF_X11] / g_perf_n,
            g_perf_acc[HOSTED_PERF_WL] / g_perf_n,
            g_perf_acc[HOSTED_PERF_INPUT] / g_perf_n, g_perf_acc[HOSTED_PERF_OTHER] / g_perf_n);
    g_present_calls_shown = g_present_calls;   /* per-window, not cumulative: a growing total hides a dead slot */
    for (int k = 0; k < HOSTED_PERF_SLOTS; k++) g_perf_acc[k] = 0;
    g_perf_n = 0; g_perf_frames = 0;
}

void hosted_stats_frame(long frame_count, const hosted_frame_stats_t *s, const WmFrameNeed *need) {
    if (!getenv("WUBU_FRAME_STATS") || (frame_count % 150) != 0) return;
    fprintf(stderr, "[frame] drawn=%ld reused=%ld cursor=%ld scoped=%ld (%.2fms each) region=%ld esc=%ld bad=%ld need{in=%ld cursor=%d buddy=%d "
            "overlay=%d osd=%d saver=%d wanim=%d} clock=%dms\n",
            s->drawn, s->reused, s->cursor, s->scoped,
            s->scoped ? (double)s->scoped_ns / 1e6 / (double)s->scoped : 0.0,
            s->region, s->escaped, s->bad, s->since_input,
            (int)need->cursor_moving, (int)need->buddy_animating,
            (int)need->overlay_open, (int)need->osd_active,
            (int)need->screensaver_active, (int)need->window_animating,
            /* The companion's animation clock must ADVANCE frame over frame: the ticks moved out of
             * the painter into wm_tick()/desktop_tick(), and a frozen clock here would mean the
             * extraction dropped the animation instead of relocating it. */
            wubu_bonzi_clock_ms());
}
