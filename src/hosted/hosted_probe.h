/* hosted_probe.h -- env-gated debug probes borrowed by the run loop.
 *
 * Both are no-ops unless their own variable is set. They exist so a measurement can be re-run
 * without a synthetic drag (which depends on chrome hit zones) or a crop rectangle guessed from a
 * screenshot; keeping them out of the run loop keeps the loop about frames.
 */
#ifndef HOSTED_PROBE_H
#define HOSTED_PROBE_H

/* WUBU_MOVE_PROBE=1: nudge window 1 every 100 frames so the move path can be measured. */
void hosted_move_probe(void);

/* WUBU_DUMP_RECTS=1: print every window rect once, from the window manager itself. */
void hosted_dump_rects_once(void);

#endif /* HOSTED_PROBE_H */
