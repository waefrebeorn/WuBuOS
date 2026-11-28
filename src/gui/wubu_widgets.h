/* wubu_widgets.h -- label fitting for controls, so text is never cut off at a button's edge.
 *
 * The defect this centralises: controls computed their box from one width and drew the raw string, so a
 * label longer than the box was clipped mid-glyph ("Computer" losing its C and its r, file types reading
 * "File" instead of "File Folder"). Two measures and a guess; now every such control asks one function
 * that MEASURES and ellipsizes with the same routine the drawing uses.
 */
#ifndef WUBU_WIDGETS_H
#define WUBU_WIDGETS_H

#include <stdint.h>

/* Draw `text` inside a box of width `w` starting at `x`. Shortened with ".." when it does not fit.
 * Returns the width actually used. */
int wubu_label_fit(int x, int y, int w, const char *text, uint32_t ink);

/* Same, horizontally centred in [x, x+w). */
int wubu_label_fit_centered(int x, int y, int w, const char *text, uint32_t ink);

#endif
