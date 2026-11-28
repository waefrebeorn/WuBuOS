/* hosted_buddy_layer.h -- the desktop companion as a save-under LAYER.
 *
 * The orb is a metaball field: it costs milliseconds to render and it animates continuously, so
 * leaving it inside the scene meant the mascot's animation forced a full scene repaint every frame
 * (measured: 35% of a core while merely typing into a window). Composing it the way the pointer is
 * composed -- save what is underneath, draw, restore next time -- removes it from the scene's
 * invalidation entirely.
 */
#ifndef HOSTED_BUDDY_LAYER_H
#define HOSTED_BUDDY_LAYER_H

#include <stdbool.h>
#include <stdint.h>

/* Restore what the last call covered, then (when due) save and draw the orb again. Writes the box
 * it touched into rect (x,y,w,h) and returns true when something was drawn, so the caller can
 * present just that rect. Redraws are throttled to WUBU_BUDDY_FPS (default 8): the orb's motion is
 * slow enough that 8 fps reads as animation while costing a fraction of a full repaint.
 * WUBU_NO_BUDDY_LAYER=1 leaves the orb to the scene instead. */
bool hosted_buddy_layer_compose(uint32_t *target, int tw, int th, int rect[4]);

/* Forget the saved pixels (the scene underneath changed, so a restore would resurrect stale
 * content). Called after every full scene redraw. */
void hosted_buddy_layer_invalidate(void);

#endif
