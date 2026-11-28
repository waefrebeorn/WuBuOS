/* hosted_input_map.h -- held-button mask -> guest button number.
 *
 * The defect this exists for: wm_handle_mouse(x, y, btn, kind) takes a BUTTON NUMBER (Explorer compares
 * btn == 3 to open its context menu), but the host was handing it the X BUTTON MASK, whose bit 2 is the
 * RIGHT button. Right-click therefore arrived as "middle button" and the file list's context menu could
 * never open. Left-click survived only because mask 1 and button 1 coincide.
 *
 * Presses and releases now carry X's own button NUMBER (1 left, 2 middle, 3 right, 4/5 wheel), so the
 * only value that still needs translating is the mask of buttons HELD while the pointer moves. A wheel
 * notch is never held, which is what makes 4 unambiguous here (middle) rather than colliding with
 * wheel-up.
 */
#ifndef HOSTED_INPUT_MAP_H
#define HOSTED_INPUT_MAP_H

int hosted_held_button(int mask);

#endif
