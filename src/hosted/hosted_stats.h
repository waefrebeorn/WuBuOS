/* hosted_stats.h -- frame-cost instrumentation and the [frame] statistics line.
 *
 * Both printers are OFF unless their env var is set (WUBU_FPS_REPORT / WUBU_FRAME_STATS). They live
 * here so the run loop stays a loop, and so the numbers quoted in a commit message come from one
 * place that can be read against the code that produced them.
 */
#ifndef HOSTED_STATS_H
#define HOSTED_STATS_H

#include "../gui/wm_frame_policy.h"   /* WmFrameNeed: why the last frame was reused */

/* Perf accumulator slots, in the order the [perf] line prints them. */
enum {
    HOSTED_PERF_RENDER = 0,
    HOSTED_PERF_PRESENT,
    HOSTED_PERF_EVDEV,
    HOSTED_PERF_X11,
    HOSTED_PERF_WL,
    HOSTED_PERF_INPUT,
    HOSTED_PERF_OTHER,
    HOSTED_PERF_SLOTS
};

/* The counters the [frame] line reports. Owned by the run loop; only printed here. */
typedef struct {
    long drawn;         /* full or scissored scene redraws */
    long reused;        /* frames taken from the cache */
    long cursor;        /* frames where only the pointer was recomposed */
    long scoped;        /* window-scoped repaints */
    long long scoped_ns;/* total time inside wm_render_window_layer */
    long region;        /* rect-scoped repaints */
    long escaped;       /* pixels those repaints painted outside their rect (verify mode) */
    long bad;           /* scoped frames that disagreed with a full compose (verify mode) */
    long since_input;   /* ms since the last input at the last frame */
} hosted_frame_stats_t;

/* Frame-cost instrumentation: begin/end brackets a section into one accumulator slot, and the tick
 * prints the [perf] line every 120 frames. Inert unless WUBU_FPS_REPORT is set. */
void hosted_perf_begin(void);
void hosted_perf_end(int slot);
void hosted_perf_frame_tick(void);
/* One present attempt, so the [perf] line can show calls per window: a cheap slot and a DEAD slot
 * look identical without this. */
void hosted_perf_count_present(void);

/* Print the [frame] line when WUBU_FRAME_STATS is set, every 150th frame. need is why the last
 * frame was (or was not) reused. */
void hosted_stats_frame(long frame_count, const hosted_frame_stats_t *s, const WmFrameNeed *need);

#endif /* HOSTED_STATS_H */
