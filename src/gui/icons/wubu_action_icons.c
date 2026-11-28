/* wubu_action_icons.c -- resolve a UI action name to its baked master.
 *
 * Thin by design: the data header is generated from the SVG masters, so this file holds no icon knowledge
 * of its own. Anything that must know about a specific icon belongs in the master or in the gate.
 */
#include "wubu_action_icons.h"

#include <string.h>

#include "wubu_icons_data.h"

int wubu_action_count(void)
{
    return WUBU_ICON_ACTION_COUNT;
}

int wubu_action_icon_size(void)
{
    return WUBU_ICON_SIZE;
}

int wubu_action_lookup(const char *name)
{
    if (!name)
        return WUBU_ACTION_UNKNOWN;
    for (int i = 0; i < WUBU_ICON_ACTION_COUNT; i++) {
        if (wubu_icon_action_names[i] && strcmp(wubu_icon_action_names[i], name) == 0)
            return i;
    }
    return WUBU_ACTION_UNKNOWN;
}

const unsigned char *wubu_action_mask(int index)
{
    if (index < 0 || index >= WUBU_ICON_ACTION_COUNT)
        return NULL;
    return wubu_icon_action_masks[index];
}

const char *wubu_action_name_at(int index)
{
    if (index < 0 || index >= WUBU_ICON_ACTION_COUNT)
        return NULL;
    return wubu_icon_action_names[index];
}
