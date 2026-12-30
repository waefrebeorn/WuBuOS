/*
 * wubu_compositor_a11y.c -- built-in accessibility tree root and announcements.
 */

#include "wubu_compositor_internal.h"
#include <stdio.h>
#include <string.h>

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
