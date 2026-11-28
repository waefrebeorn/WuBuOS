/* hosted_input_map.c -- see the header. */
#include "hosted_input_map.h"

int hosted_held_button(int mask)
{
    if (mask & 2) return 3;   /* right  */
    if (mask & 4) return 2;   /* middle (a wheel notch is never held) */
    if (mask & 1) return 1;   /* left   */
    return 0;
}

/* X11 evdev keycode -> Set-1 scancode. Extended keys carry the 0xE0 prefix, which is how the
 * kernel's input_scancode_to_key tells Left from keypad 4. */
uint32_t hosted_x11_scancode(unsigned kc) {
    switch (kc) {                      /* extended (E0-prefixed) keys */
    case 111: return 0xE048u;          /* Up    */
    case 116: return 0xE050u;          /* Down  */
    case 113: return 0xE04Bu;          /* Left  */
    case 114: return 0xE04Du;          /* Right */
    case 110: return 0xE047u;          /* Home  */
    case 115: return 0xE04Fu;          /* End   */
    case 112: return 0xE049u;          /* PgUp  */
    case 117: return 0xE051u;          /* PgDn  */
    case 118: return 0xE052u;          /* Ins   */
    case 119: return 0xE053u;          /* Del   */
    case 105: return 0xE04Du;          /* keypad right (same arrow) */
    default: break;
    }
    if (kc >= 8) return kc - 8;        /* everything else is a plain Set-1 code */
    return 0;
}
