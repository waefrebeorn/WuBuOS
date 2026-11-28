/* wubu_keys.h -- the ONE place that says what a key event's value means.
 *
 * The shell does not deliver raw scancodes to applications. input_scancode_to_key() translates
 * before dispatch:
 *
 *   printable keys  -> ASCII ('a', 'Z', '7', ' ')
 *   Escape          -> 0x1B          Backspace -> 0x08      Tab   -> 0x09     Enter -> 0x0D
 *   function keys   -> their Set-1 scancode (0x3B..0x44)      arrows/Ins/Del/Home/End/PgUp/PgDn
 *                      -> the extended code (0xE0 << 8 | code), e.g. 0xE048 for Up
 *
 * Why this file exists: the explorer compared function keys against 0xE03B..0xE03E, which the
 * shell never produces, so F2 "rename" and F5 "refresh" were unreachable for as long as they had
 * been written -- the menu item and the toolbar button worked, the key did nothing. Two other
 * modules had invented their own values for the same keys. A literal in a case label is a claim
 * about the translator; it belongs in one header that the translator's own test pins.
 */
#ifndef WUBU_KEYS_H
#define WUBU_KEYS_H

/* Control keys, as delivered (ASCII control codes). */
#define WUBU_KEY_TAB        0x09
#define WUBU_KEY_ENTER      0x0D
#define WUBU_KEY_ESCAPE     0x1B
#define WUBU_KEY_BACKSPACE  0x08
#define WUBU_KEY_SPACE      0x20

/* Function keys: Set-1 scancodes, passed through unchanged. */
#define WUBU_KEY_F1         0x3B
#define WUBU_KEY_F2         0x3C
#define WUBU_KEY_F3         0x3D
#define WUBU_KEY_F4         0x3E
#define WUBU_KEY_F5         0x3F
#define WUBU_KEY_F6         0x40
#define WUBU_KEY_F7         0x41
#define WUBU_KEY_F8         0x42
#define WUBU_KEY_F9         0x43
#define WUBU_KEY_F10        0x44
#define WUBU_KEY_F11        0x57
#define WUBU_KEY_F12        0x58

/* Extended keys (0xE0 prefix). */
#define WUBU_KEY_UP         0xE048u
#define WUBU_KEY_DOWN       0xE050u
#define WUBU_KEY_LEFT       0xE04Bu
#define WUBU_KEY_RIGHT      0xE04Du
#define WUBU_KEY_HOME       0xE047u
#define WUBU_KEY_END        0xE04Fu
#define WUBU_KEY_PGUP       0xE049u
#define WUBU_KEY_PGDN       0xE051u
#define WUBU_KEY_INSERT     0xE052u
#define WUBU_KEY_DELETE     0xE053u

#endif /* WUBU_KEYS_H */
