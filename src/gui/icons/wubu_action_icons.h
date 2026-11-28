/* wubu_action_icons.h -- a master icon per UI action, addressed by the action's NAME.
 *
 * Names, not enum ordinals, deliberately: an ordinal is a number that silently changes meaning when a
 * master is added or re-sorted, and the failure looks like "the Delete icon became the Rename icon" rather
 * than a build error. A string that does not resolve is a loud, testable miss.
 *
 * The masters are ours (assets/icons/action/<name>.svg, polygon art authored for this tree) and are baked by
 * tools/icon_bake.py into 24x24 8-bit coverage masks. There is no upstream icon set in the product.
 */
#ifndef WUBU_ACTION_ICONS_H
#define WUBU_ACTION_ICONS_H

#include <stddef.h>

enum { WUBU_ACTION_UNKNOWN = -1 };

/* Number of baked action masters. */
int wubu_action_count(void);

/* Index of the named action, or WUBU_ACTION_UNKNOWN. A miss is never silent. */
int wubu_action_lookup(const char *name);

/* 24x24 8-bit coverage mask for an index, or NULL when the index is out of range. */
const unsigned char *wubu_action_mask(int index);

/* Name at an index, or NULL. */
const char *wubu_action_name_at(int index);

/* Edge length of every action mask. */
int wubu_action_icon_size(void);

#endif /* WUBU_ACTION_ICONS_H */
