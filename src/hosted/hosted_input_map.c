/* hosted_input_map.c -- see the header. */
#include "hosted_input_map.h"

int hosted_held_button(int mask)
{
    if (mask & 2) return 3;   /* right  */
    if (mask & 4) return 2;   /* middle (a wheel notch is never held) */
    if (mask & 1) return 1;   /* left   */
    return 0;
}
