/*
 * buddy_sprite.h -- WuBuOS WuBu Buddy desktop mascot (AGI gateway).
 *
 * A WuBu-style purple companion that sits on the desktop as the friendly face of
 * the AGI. Clicking the buddy opens the HolyC/AGI terminal (the "Live
 * Colonel" ring-0 REPL where the Brain is hosted in the Body). It bobs
 * gently (idle animation), blinks, and shows a speech bubble greeting.
 *
 * Rendered as a chrome-less DESKTOP ELEMENT (like the a11y cluster) — the
 * WM render loop draws it above windows, the input loop hit-tests it. No
 * DosGuiWindow chrome, no taskbar entry.
 *
 * Self-contained: pixel-art drawn through vbe_* primitives only (no image
 * assets), following the house glyph discipline. Opaque API — no god headers.
 */

#ifndef WUBU_GUI_BONZI_H
#define WUBU_GUI_BONZI_H

#include <stdbool.h>
#include <stdint.h>

/* The buddy's mood, from the clipart state sheet. The buddy shows the
 * pose that matches what the machine is doing, not one fixed face. */
enum {
    WUBU_BUDDY_STATE_DEFAULT = 0,  /* the standing pose            */
    WUBU_BUDDY_STATE_WORK,         /* typing furiously             */
    WUBU_BUDDY_STATE_ERROR,        /* something broke              */
    WUBU_BUDDY_STATE_SUCCESS,      /* it worked                    */
    WUBU_BUDDY_STATE_IDLE,         /* asleep on the loading icon   */
    WUBU_BUDDY_STATE_OVERHEAT,     /* fire extinguisher, the box is on fire */
    WUBU_BUDDY_STATE_BUSY,         /* 99+ notifications, running   */
    WUBU_BUDDY_STATE_RELAXED,      /* asleep on the rubber duck   */
    WUBU_BUDDY_STATE_SURF,         /* surfing the web             */
    WUBU_BUDDY_STATE_RACE,         /* driving flat out            */
    WUBU_BUDDY_STATE_READ,         /* reading, learning           */
    WUBU_BUDDY_STATE_RUN,          /* sprinting with intent       */
    WUBU_BUDDY_STATE_CLIMB,        /* ladder: progress/upgrade    */
    WUBU_BUDDY_STATE_BLOCKED,      /* pushing against a wall      */
    WUBU_BUDDY_STATE_CRY,          /* something went wrong        */
    WUBU_BUDDY_STATE_DESPAIR,      /* down, needs attention       */
    WUBU_BUDDY_STATE_NEUTRAL,      /* standing, no strong mood    */
    WUBU_BUDDY_STATE_GAME,         /* playing                     */
    WUBU_BUDDY_STATE_COIN,         /* celebrating a win           */
    WUBU_BUDDY_STATE_FLAG,         /* done / deployed             */
    WUBU_BUDDY_STATE_CAMPFIRE,     /* the original desktop pose   */
    WUBU_BUDDY_STATE_STUDY,        /* puzzled at the desk         */
    WUBU_BUDDY_STATE_COOK,         /* building something          */
    WUBU_BUDDY_STATE_LOUNGE,       /* armchair, reading           */
    WUBU_BUDDY_STATE_HERO,         /* shipped it                  */
    WUBU_BUDDY_STATE_COLD,         /* cold box, idle too long     */
    WUBU_BUDDY_STATE_TRAVEL,       /* portable / backed up        */
    WUBU_BUDDY_STATE_BANANA,       /* slipped: comical failure    */
    WUBU_BUDDY_STATE_EXCITED,      /* jumping for joy             */
    WUBU_BUDDY_STATE_BOW,          /* thanks / done politely      */
    WUBU_BUDDY_STATE_SIGN,         /* carrying a message          */
    WUBU_BUDDY_STATE_KEY,          /* auth / signing / admin      */
    WUBU_BUDDY_STATE_STAR,         /* important / favourite       */
    WUBU_BUDDY_STATE_POINT,        /* paying attention            */
    WUBU_BUDDY_STATE_SEARCH,       /* looking for something       */
    WUBU_BUDDY_STATE_EXPLORE,      /* navigating / browsing        */
    WUBU_BUDDY_STATE_COUNT
};

/* Set the buddy's mood. Out-of-range values fall back to DEFAULT. */
void wubu_bonzi_set_state(int state);
int  wubu_bonzi_state(void);

/* Report activity: the buddy shows the busy pose while things are happening
 * and the sleeping pose once the machine has been quiet for a while. */
void wubu_bonzi_activity(void);

/* An explicit, timed mood (SUCCESS or ERROR) -- the agent sets these when a
 * workflow lands. Holds for a few seconds, then activity takes over again. */
void wubu_bonzi_mood(int state);

/* Enable/disable the desktop mascot. Default: enabled after wubu_bonzi_init. */
void wubu_bonzi_set_enabled(bool on);
bool wubu_bonzi_is_enabled(void);

/* True while the companion is animating (bobbing, blinking, talking or holding a mood). False once
 * it has settled after BONZI_REST_MS without interaction -- the frame policy reads this to decide
 * whether an idle desktop may present a cached frame. */
bool wubu_bonzi_is_animating(void);

/* Place the mascot at desktop coordinates (x,y). Idempotent; re-arms the
 * animation clock. Returns true on success. */
bool wubu_bonzi_init(int x, int y);
/* Choose a sensible position on the current screen: bottom-right, above the
 * taskbar, clear of the desktop icon column and of the tray. Returns false when
 * the geometry makes no sense (uninitialised WM). */
bool wubu_bonzi_place(int screen_w, int screen_h, int taskbar_h);

/* Mascot screen position (set by init). */
int  wubu_bonzi_x(void);
int  wubu_bonzi_y(void);
int  wubu_bonzi_w(void);
int  wubu_bonzi_h(void);

/* Advance the mascot animation clock (call each WM tick). dt_ms is
 * milliseconds since the last call. */
void wubu_bonzi_tick(int dt_ms);

/* The companion's animation clock, in ms since start. It exists so the property "a compose must not
 * advance the world" can be OBSERVED: the clock moves on every tick and on nothing else, so a test can
 * snapshot it around a compose. Without a getter the state is invisible and every gate written for
 * this property was vacuous (positions never move -- the animation lives in sprite frames). */
int  wubu_bonzi_clock_ms(void);

/* Draw the mascot over the desktop. Called by wm_render AFTER the
 * window loop and BEFORE the taskbar, like the a11y cluster. */
void wubu_bonzi_draw(uint32_t *fb, int fb_w, int fb_h);

/* Route a mouse event to the mascot. Returns true if consumed (clicked the
 * buddy or its speech bubble). */
bool wubu_bonzi_mouse(int x, int y, int btn, int kind);

/* The buddy's click action: launch the AGI HolyC terminal near the buddy. */
void wubu_bonzi_open_agi(void);

/* Balloon Help (System 7 lesson): retarget the speech-bubble text.
 * Callers pass short strings (<= 39 chars); they are copied, never aliased.
 * Pass NULL for either line to leave it unchanged. */
void wubu_bonzi_set_bubble(const char *line1, const char *line2);

#endif /* WUBU_GUI_BONZI_H */
