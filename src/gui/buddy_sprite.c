/*
 * buddy_sprite.c -- WuBuOS WuBu Buddy desktop mascot (AGI gateway).
 *
 * WuBu-style: a purple companion that sits on the desktop as a chrome-less
 * desktop element (drawn by the WM render loop above windows, like the a11y
 * cluster). Drawn entirely with vbe_* pixel primitives (house discipline,
 * no image assets):
 *   - rounded purple body with lighter belly + squash/stretch on idle bob
 *   - white eyes that blink with Anticipation -> Close -> Open -> Relax stages
 *   - smile arc that lifts when alert, flattens when blinking
 *   - arms at the sides
 *   - a speech bubble greeting that fades in/out
 *   - idle bob animation (vertical cosine oscillation) + soft drop shadow
 *
 * Animation follows Disney's 12 principles:
 *   1. Squash & stretch      -- body squashes at bob extremes
 *   2. Anticipation          -- eyes squeeze before closing
 *   3. Slow in / slow out    -- smoothstep + cosine easing everywhere
 *   4. Stretch & squash      -- vertical scale tracks the bob
 *   5. Exaggeration          -- 3px bob (not 1px) for visibility
 *   6. Follow-through        -- 20ms post-blink relaxation
 *
 * Clicking the buddy (or its bubble) opens the AGI HolyC terminal near it --
 * the GUI is the gateway to the AGI.
 *
 * C11, opaque API (buddy_sprite.h), no god headers. Self-contained drawing.
 */

#include "wubu_gui_metrics.h"
#include "buddy_sprite.h"
#include "wubu_tokens.h"      /* spacing comes from the one scale */
#include "wubu_mascot.h"
#include "wubu_buddy_sprite.h"
#include "wubu_buddy_states.h"   /* one generated header, all moods */
#include "../kernel/vbe.h"
#ifdef WUBU_NO_LIBM
#  include "../kernel/wubu_math.h"  /* provides M_PI, fabsf, cosf, etc. */
#else
#  include <math.h>                 /* provides fabsf, cosf, etc. */
   /* M_PI is a GNU extension; define fallback if unavailable. */
#  ifndef M_PI
#    define M_PI 3.14159265358979323846
#  endif
#endif
#include "../gui/wm.h"
#include "shell/holyc_repl.h"

#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <time.h>



/* -- Palette (fixed; the buddy is a brand element, not theme-churnable) -- */
#define BONZI_BODY        0xFF7B3FA0  /* friendly purple */
#define BONZI_BODY_DARK   0xFF5E2E7C  /* shading */
#define BONZI_OUTLINE     0xFF3D1F52  /* crisp silhouette rim */
#define BONZI_BELLY       0xFFC9A6E8  /* lighter belly */
#define BONZI_EYE_WHITE   0xFFFFFFFF
#define BONZI_EYE         0xFF1A1A1A
#define BONZI_BLUSH       0xFFE8A0B8  /* cute cheeks */
#define BONZI_MOUTH       0xFF3B1E54
#define BONZI_BUBBLE      0xFFFFFDE7  /* speech bubble cream */
#define BONZI_BUBBLE_EDGE WUBU_COLOR_BONZI_EDGE
#define BONZI_TEXT        WUBU_COLOR_BONZI_TEXT
#define BONZI_SHADOW      WUBU_COLOR_BONZI_SHADOW

/* -- Geometry --------------------------------------------------------- */
#define BONZI_W     WUBU_BUDDY_SPRITE_SIZE
#define BONZI_H     WUBU_BUDDY_SPRITE_SIZE
#define BONZI_R     22            /* body radius */
#define BONZI_CX    32            /* body center x in window */
#define BONZI_CY    36            /* body center y in window */
#define BONZI_BUB_W 180
#define BONZI_BUB_H 34
/* Bubble sits ABOVE the buddy (the default buddy spot is the bottom-left
 * corner; a left-side bubble would run off-screen).  Centered horizontally
 * over the buddy, clamped into view in draw().  180px fits 20 glyphs so
 * the greeting is never truncated ("Hi! I'm WuBu Buddy!" = 19 chars). */
#define BONZI_BUB_X ((BONZI_W - BONZI_BUB_W) / 2)
#define BONZI_BUB_Y (-BONZI_H - BONZI_BUB_H - 6)

/* -- Animation timing (theatrical: slow-in/slow-out, natural rhythms) --
   Classic Disney-style timing ratios (12-field @ 24fps reference):
     - Blink: 100ms total, with 20ms anticipation (pre-squeeze) +
       60ms close/open (split 50/50) + 20ms follow-through (post-relaxation)
     - Idle bob: 1.6s period (resting breathing rate for a living creature)
     - Speech bubble: fades in/out with the bob cycle */

#define BONZI_BLINK_CYCLE_MS  2600  /* idle between blinks (~2.6s) */
#define BONZI_BLINK_PRE_MS     20   /* anticipation: eyes squeeze before closing */
#define BONZI_BLINK_CLOSE_MS   60   /* eyes close+open (split 50/50) */
#define BONZI_BLINK_POST_MS    20   /* follow-through: post-blink relaxation */
#define BONZI_BLINK_TOTAL_MS  (BONZI_BLINK_PRE_MS + BONZI_BLINK_CLOSE_MS + BONZI_BLINK_POST_MS)  /* 100ms */

/* Idle bob: cosine-wave vertical oscillation with squash/stretch. */
#define BONZI_BOB_PERIOD_MS   1600
#define BONZI_BOB_AMPLITUDE     3    /* pixels of vertical travel */
#define BONZI_BOB_SQUASH     0.88f  /* body height scale at bob extremes */

/* Speech bubble: fades in ONCE over the first ~500ms after init, then
 * holds.  (Do NOT tie bubble alpha to the bob cycle — that made the
 * bubble strobe out and back in every bob period.)
 * Alpha is ~94% (240/255): a speech bubble is a SOLID comic-style balloon,
 * not a translucent panel — a 70-alpha blend over the dark wallpaper was
 * nearly invisible. */
#define BONZI_BUBBLE_FADE_MS  500
#define BONZI_BUBBLE_ALPHA    240.0f

/* -- Easing helpers (canonical Disney slow-in/slow-out) -- */

/* Smoothstep: classic cubic Hermite interpolation [0,1] -> [0,1]. */
static inline float smoothstep(float t) {
    if (t <= 0.f) return 0.f;
    if (t >= 1.f) return 1.f;
    return t * t * (3.f - 2.f * t);
}

/* Ease-out-cubic: fast start, slow finish (gravity-like). */
static inline float ease_out_cubic(float t) {
    if (t <= 0.f) return 0.f;
    if (t >= 1.f) return 1.f;
    float f = 1.f - t;
    return 1.f - f * f * f;
}

/* Cosine ping-pong oscillator in [0,1]. */
static inline float bob_wave(float phase) {
    return (1.f - cosf(phase * 2.f * (float)M_PI)) * 0.5f;
}

/* -- Sprite geometry helpers ------------------------------------------ */

static bool in_body(int dx, int dy) {
    /* Body: a squashed circle (ellipse) + two ear circles. */
    int ex = (dx * 8) / 10;   /* squash x to 80% -> wide body */
    if (ex * ex + dy * dy <= BONZI_R * BONZI_R) return true;
    /* ears: circles at top-left and top-right */
    int e1x = -BONZI_R + 4, e1y = -BONZI_R + 4;
    if ((dx - e1x) * (dx - e1x) + (dy - e1y) * (dy - e1y) <= 8 * 8) return true;
    int e2x = BONZI_R - 4,  e2y = -BONZI_R + 4;
    if ((dx - e2x) * (dx - e2x) + (dy - e2y) * (dy - e2y) <= 8 * 8) return true;
    return false;
}

static bool in_belly(int dx, int dy) {
    int ex = (dx * 8) / 10;
    return ex * ex + (dy + 4) * (dy + 4) <= (BONZI_R - 8) * (BONZI_R - 8);
}


/* -- State ------------------------------------------------------------ */

static bool g_bonzi_enabled = false;
static int  g_clock_ms = 0;       /* animation clock (ms) */
static int  g_bx = 0, g_by = 0;   /* mascot top-left on desktop */
static int  g_state = WUBU_BUDDY_STATE_DEFAULT;

void wubu_bonzi_set_state(int state) {
    if (state < 0 || state >= WUBU_BUDDY_STATE_COUNT) state = WUBU_BUDDY_STATE_DEFAULT;
    g_state = state;
}
int wubu_bonzi_state(void) { return g_state; }

static const unsigned char *buddy_state_rgba(void) {
    switch (g_state) {
    case WUBU_BUDDY_STATE_WORK:    return BUDDY_STATE_WORK;
    case WUBU_BUDDY_STATE_ERROR:   return BUDDY_STATE_ERROR;
    case WUBU_BUDDY_STATE_SUCCESS: return BUDDY_STATE_SUCCESS;
    case WUBU_BUDDY_STATE_IDLE:    return BUDDY_STATE_IDLE;
    case WUBU_BUDDY_STATE_OVERHEAT: return BUDDY_STATE_OVERHEAT;
    case WUBU_BUDDY_STATE_BUSY:    return BUDDY_STATE_BUSY;
    case WUBU_BUDDY_STATE_RELAXED: return BUDDY_STATE_RELAXED;
    case WUBU_BUDDY_STATE_SURF:    return BUDDY_STATE_SURF;
    case WUBU_BUDDY_STATE_RACE:    return BUDDY_STATE_RACE;
    case WUBU_BUDDY_STATE_READ:    return BUDDY_STATE_READ;
    case WUBU_BUDDY_STATE_RUN:     return BUDDY_STATE_RUN;
    case WUBU_BUDDY_STATE_CLIMB:   return BUDDY_STATE_CLIMB;
    case WUBU_BUDDY_STATE_BLOCKED: return BUDDY_STATE_BLOCKED;
    case WUBU_BUDDY_STATE_CRY:     return BUDDY_STATE_CRY;
    case WUBU_BUDDY_STATE_DESPAIR: return BUDDY_STATE_DESPAIR;
    /* NEUTRAL is an alias for DEFAULT: both are the same standing pose.
     * It is deliberately NOT baked twice -- one table, one owner. */
    case WUBU_BUDDY_STATE_NEUTRAL: return BUDDY_STATE_DEFAULT;
    case WUBU_BUDDY_STATE_GAME:    return BUDDY_STATE_GAME;
    case WUBU_BUDDY_STATE_COIN:    return BUDDY_STATE_COIN;
    case WUBU_BUDDY_STATE_FLAG:    return BUDDY_STATE_FLAG;
    case WUBU_BUDDY_STATE_CAMPFIRE: return BUDDY_STATE_CAMPFIRE;
    case WUBU_BUDDY_STATE_STUDY:   return BUDDY_STATE_STUDY;
    case WUBU_BUDDY_STATE_COOK:    return BUDDY_STATE_COOK;
    case WUBU_BUDDY_STATE_LOUNGE:  return BUDDY_STATE_LOUNGE;
    case WUBU_BUDDY_STATE_HERO:    return BUDDY_STATE_HERO;
    case WUBU_BUDDY_STATE_COLD:    return BUDDY_STATE_COLD;
    case WUBU_BUDDY_STATE_TRAVEL:  return BUDDY_STATE_TRAVEL;
    case WUBU_BUDDY_STATE_BANANA:  return BUDDY_STATE_BANANA;
    case WUBU_BUDDY_STATE_EXCITED: return BUDDY_STATE_EXCITED;
    case WUBU_BUDDY_STATE_BOW:     return BUDDY_STATE_BOW;
    case WUBU_BUDDY_STATE_SIGN:    return BUDDY_STATE_SIGN;
    case WUBU_BUDDY_STATE_KEY:     return BUDDY_STATE_KEY;
    case WUBU_BUDDY_STATE_STAR:    return BUDDY_STATE_STAR;
    case WUBU_BUDDY_STATE_POINT:   return BUDDY_STATE_POINT;
    case WUBU_BUDDY_STATE_SEARCH:  return BUDDY_STATE_SEARCH;
    case WUBU_BUDDY_STATE_EXPLORE: return BUDDY_STATE_EXPLORE;
    default:                       return BUDDY_STATE_DEFAULT;
    }
}
static bool g_grab = false;       /* mouse press landed on the buddy */

/* Bubble text lives in fixed buffers so wubu_bonzi_set_bubble (Balloon
 * Help / context tips) can retarget it without dangling pointers. */
static char g_bubble_line1[40];
static char g_bubble_line2[40];

/* -- Animation computation --------------------------------------------
 * Single-source-of-truth: all frame parameters computed from g_clock_ms.
 * This makes the animation deterministic and stateless (no hidden state
 * between frames), which is critical for testability. */

typedef struct {
    float bob_y;        /* vertical offset from rest, in pixels */
    float bob_squash;   /* vertical scale factor (1.0 = neutral) */
    float bubble_alpha; /* 0.0 = invisible, 70 = fully faded in */
} BonziAnim;

static BonziAnim compute_animation(int clock_ms) {
    BonziAnim a = {0.0f, 1.0f, 0.0f};

    /* --- Idle bob: cosine-wave vertical oscillation with squash/stretch --
     * Bob rises at the top of the cycle (inhale), reaches peak, then
     * descends (exhale). Slow-in/slow-out via cosine easing. */
    float bob_phase = fmodf((float)clock_ms / (float)BONZI_BOB_PERIOD_MS, 1.0f);
    float bob = bob_wave(bob_phase);  /* 0 at bottom, 1 at top */
    a.bob_y = -smoothstep(bob) * (float)BONZI_BOB_AMPLITUDE;
    /* Squash at extremes (top/bottom of bob), stretch at midpoint. */
    float squash_factor = 1.0f - fabsf(0.5f - bob) * 2.0f;
    a.bob_squash = 1.0f - (1.0f - BONZI_BOB_SQUASH) * squash_factor;

    /* --- Blink: 4-Stage with anticipation + follow-through ---
     * Stage 0 (PRE, 20ms): eyes squeeze to 70% (anticipation)
     * Stage 1 (CLOSE 30ms): eyes close 1->0 (ease-out)
     * Stage 2 (OPEN 30ms):  eyes open 0->1 (ease-in)
     * Stage 3 (POST, 20ms): full relaxation (follow-through) */
    /* --- Speech bubble: one-time fade-in, then hold ---
     * Fades in once over the first BONZI_BUBBLE_FADE_MS after init and
     * stays (a bob-tied alpha strobes every bob period — wrong). */
    if (clock_ms < BONZI_BUBBLE_FADE_MS)
        a.bubble_alpha = smoothstep((float)clock_ms / (float)BONZI_BUBBLE_FADE_MS)
                         * BONZI_BUBBLE_ALPHA;
    else
        a.bubble_alpha = BONZI_BUBBLE_ALPHA;

    return a;
}

/* -- Drawing ---------------------------------------------------------- */


void wubu_bonzi_draw(uint32_t *fb, int fb_w, int fb_h) {
    (void)fb;
    if (!g_bonzi_enabled) return;

    /* Resting: hold the rest pose instead of freezing mid-bob, which would look like a bug. */
    int anim_clock = wubu_bonzi_is_animating() ? g_clock_ms : 0;
    BonziAnim a = compute_animation(anim_clock);
    int ox = g_bx;
    int oy = g_by + (int)a.bob_y;  /* smooth vertical bob */

    /* Only the baked pose is drawn.  It used to be layered over a hand-drawn
     * vector rabbit (buddy_draw_body) that existed to hide the old ghosting;
     * with the sprite baked correctly that double-drew limbs at hardcoded
     * positions on top of every pose -- sitting ones, driving ones, sign-
     * carrying ones -- so the vector parts stuck out in the wrong places. */
    wubu_mascot_blit_rgba(ox, oy, buddy_state_rgba(), BUDDY_STATE_SIZE);

    /* Speech bubble: above the buddy, clamped on-screen, tail pointing
     * DOWN toward the buddy's head (real alpha blend). */
    if (a.bubble_alpha > 5.0f) {
        int bx = ox + BONZI_BUB_X, by = oy + BONZI_BUB_Y;
        if (bx < 4) bx = 4;                        /* keep on-screen */
        if (bx + BONZI_BUB_W > fb_w - 4) bx = fb_w - 4 - BONZI_BUB_W;
        int alpha = (int)a.bubble_alpha;
        vbe_blend_rect(bx, by, BONZI_BUB_W, BONZI_BUB_H, BONZI_BUBBLE, alpha);
        vbe_rect_rounded(bx, by, BONZI_BUB_W, BONZI_BUB_H, 6, BONZI_BUBBLE_EDGE);
        /* Tail: small downward triangle from the bubble's bottom center
         * toward the buddy's head. */
        int tail_cx = bx + BONZI_BUB_W / 2;
        vbe_blend_rect(tail_cx - 4, by + BONZI_BUB_H - 1, 8, 2, BONZI_BUBBLE, alpha);
        vbe_blend_rect(tail_cx - 2, by + BONZI_BUB_H + 1, 4, 2, BONZI_BUBBLE, alpha);
        /* Bubble text (truncate to the 180px bubble: ~20 glyphs/line).
         * Truncate into LOCAL copies — never mutate the stored strings. */
        char t1[24], t2[24];
        strncpy(t1, g_bubble_line1, 20); t1[20] = '\0';
        strncpy(t2, g_bubble_line2, 20); t2[20] = '\0';
        vbe_draw_text(bx + 8, by + 5, t1, BONZI_TEXT, 1);
        vbe_draw_text(bx + 8, by + 17, t2, BONZI_TEXT, 1);
    }
}

/* -- Mouse ------------------------------------------------------------ */

bool wubu_bonzi_mouse(int x, int y, int btn, int kind) {
    (void)btn;
    if (!g_bonzi_enabled) return false;
    int in_body_box = (x >= g_bx && x < g_bx + BONZI_W &&
                       y >= g_by && y < g_by + BONZI_H);
    int in_bubble = (x >= g_bx + BONZI_BUB_X && x < g_bx + BONZI_BUB_X + BONZI_BUB_W &&
                     y >= g_by + BONZI_BUB_Y && y < g_by + BONZI_BUB_Y + BONZI_BUB_H);
    bool over = in_body_box || in_bubble;

    if (kind == 1) {
        /* Press: grab only if it lands on the buddy.  A press elsewhere
         * must NOT be claimed (an icon drag crossing the buddy's box on a
         * later move would otherwise be swallowed). */
        if (!over) return false;
        g_grab = true;
        return true;
    }
    if (kind == 2) {
        bool was_grab = g_grab;
        g_grab = false;
        if (over && was_grab) wubu_bonzi_open_agi();   /* click */
        return over && was_grab;
    }
    /* Move: consume only while a grab started on the buddy. */
    return g_grab;
}

/* -- Balloon Help (System 7 lesson): retarget the bubble text ---------- */

void wubu_bonzi_set_bubble(const char *l1, const char *l2) {
    if (l1) { strncpy(g_bubble_line1, l1, sizeof(g_bubble_line1) - 1);
              g_bubble_line1[sizeof(g_bubble_line1) - 1] = '\0'; }
    if (l2) { strncpy(g_bubble_line2, l2, sizeof(g_bubble_line2) - 1);
              g_bubble_line2[sizeof(g_bubble_line2) - 1] = '\0'; }
}

/* -- AGI gateway ------------------------------------------------------ */

void wubu_bonzi_open_agi(void) {
    DosGuiWindow *w = wm_spawn_holyc_term(280, 180, 520, 380);
    if (w) wm_set_focus(w);
}

/* -- Lifecycle -------------------------------------------------------- */

void wubu_bonzi_set_enabled(bool on) {
    g_bonzi_enabled = on;
    if (!on) g_grab = false;
}
bool wubu_bonzi_is_enabled(void)     { return g_bonzi_enabled; }

/* Activity feed: the caller (the frame loop) reports input and work so the
 * buddy shows the pose that matches the machine -- busy while things are
 * happening, asleep once it has been quiet a while. Explicit moods set by
 * the agent (SUCCESS/ERROR) hold until the next activity. */
static unsigned long long g_last_activity_ms;
static unsigned long long g_last_mood_ms;
static int g_mood_override;          /* WORK/SUCCESS/ERROR, -1 = none */

/* Wall clock, because the animation clock is tick-driven and runs slow under a throttled frame
 * loop: 24 s of real idle advanced g_clock_ms by 2.9 s, so a "12 s" rest measured on it never
 * arrived and the compositor never saw an idle buddy. Same guarded pattern as the input path
 * (strict -std=c11 has no clock_gettime; bare metal has only the WM tick). */
#if defined(_POSIX_C_SOURCE) || defined(WUBU_HOSTED) || defined(__USE_POSIX199309)
static long long bonzi_wall_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (long long)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}
#else
/* No POSIX clock: fall back to the animation clock. Resting simply takes longer there; bare metal
 * repaints on demand anyway, so it costs nothing. */
static long long bonzi_wall_ms(void) { return (long long)g_clock_ms; }
#endif

static long long g_last_activity_wall;

/* A companion that bobs forever keeps the whole compositor awake: an animation nobody asked for is
 * a frame cost paid at every idle tick. After BONZI_REST_MS without interaction the buddy settles
 * into its rest pose and this goes false, so the frame policy may reuse the composed frame. */
#define BONZI_REST_MS 12000

bool wubu_bonzi_is_animating(void) {
    static int dbg_in;
    if (getenv("WUBU_BONZI_DEBUG") && (dbg_in++ % 60) == 0)
        fprintf(stderr, "[bonzi-in] clock=%llu act=%llu age=%llu mood=%d alpha=%.2f\n",
                (unsigned long long)g_clock_ms, (unsigned long long)g_last_activity_ms,
                (unsigned long long)(g_clock_ms - g_last_activity_ms), g_mood_override,
                compute_animation(g_clock_ms).bubble_alpha);
    if (!g_bonzi_enabled) return false;
    if (bonzi_wall_ms() - g_last_activity_wall < BONZI_REST_MS) return true;
    /* A mood is animation only at the TRANSITION. The desktop agent re-moods the buddy every
     * second or so while it plays, so treating a held SUCCESS/ERROR face as animation kept the
     * frame cache off forever -- the face is static, the change is not. */
    static int last_mood_seen = -99;
    if (g_mood_override != last_mood_seen) {
        last_mood_seen = g_mood_override;
        return true;
    }
    /* A bubble that is FADING changes its alpha every tick; one that has settled does not. The old
     * test compared alpha against a guessed range and reported "animating" for a settled bubble,
     * which alone kept the frame cache off. */
    static float last_alpha = -1.0f;
    float alpha = compute_animation(g_clock_ms).bubble_alpha;
    bool changing = (alpha != last_alpha);
    last_alpha = alpha;
    static int dbg;
    if (getenv("WUBU_BONZI_DEBUG") && (dbg++ % 60) == 0)
        fprintf(stderr, "[bonzi] clock=%llu last_act=%llu age=%llu alpha=%.2f changing=%d mood=%d\n",
                (unsigned long long)g_clock_ms, (unsigned long long)g_last_activity_ms,
                (unsigned long long)(g_clock_ms - g_last_activity_ms), alpha, (int)changing,
                g_mood_override);
    return changing;
}

void wubu_bonzi_activity(void) {
    g_last_activity_ms = g_clock_ms;
    g_last_activity_wall = bonzi_wall_ms();
    if (g_mood_override == WUBU_BUDDY_STATE_WORK) return;
    g_state = WUBU_BUDDY_STATE_WORK;
    g_last_mood_ms = g_clock_ms;
    g_mood_override = WUBU_BUDDY_STATE_WORK;
}

void wubu_bonzi_mood(int state) {
    if (state != WUBU_BUDDY_STATE_SUCCESS && state != WUBU_BUDDY_STATE_ERROR)
        return;
    g_state = state;
    g_mood_override = state;
    g_last_mood_ms = g_clock_ms;
}

#define BUDDY_IDLE_AFTER_MS 6000

int wubu_bonzi_clock_ms(void) { return (int)g_clock_ms; }

void wubu_bonzi_tick(int dt_ms) {
    g_clock_ms += dt_ms;
    if (g_clock_ms > 1000000) g_clock_ms %= 1000000;

    /* An explicit mood holds for a moment, then the buddy goes back to
     * reflecting activity. */
    if (g_mood_override == WUBU_BUDDY_STATE_SUCCESS ||
        g_mood_override == WUBU_BUDDY_STATE_ERROR) {
        if (g_clock_ms - g_last_mood_ms > 4000) {
            g_mood_override = -1;
            g_state = WUBU_BUDDY_STATE_DEFAULT;
        }
        return;
    }
    if (g_clock_ms - g_last_activity_ms > BUDDY_IDLE_AFTER_MS &&
        g_state != WUBU_BUDDY_STATE_IDLE) {
        g_state = WUBU_BUDDY_STATE_IDLE;
    }
}


/* Place the mascot in the one region the desktop never uses: the bottom-right
 * corner ABOVE the taskbar.
 *
 * The old placement was x=8, which is precisely where the desktop icon column
 * starts (icons begin at x=20), so the buddy sat ON TOP of them and hid labels.
 * It also butted against the taskbar with no margin, so once the idle bob moved
 * it down its base was clipped by the bar.
 *
 * Spacing comes from wubu_tokens.h so this surface obeys the same scale as every
 * other; the position is clamped so a tiny or odd-sized screen cannot push it
 * off-screen. */
bool wubu_bonzi_place(int screen_w, int screen_h, int taskbar_h)
{
    if (screen_w <= 0 || screen_h <= 0 || taskbar_h < 0) return false;

    const int margin = WUBU_SPACE_SM;
    const int size   = wubu_mascot_size();

    int x = screen_w - size - margin;
    int y = screen_h - taskbar_h - size - margin;
    if (x < margin) x = margin;
    if (y < margin) y = margin;

    return wubu_bonzi_init(x, y);
}

bool wubu_bonzi_init(int x, int y) {
    g_bx = x; g_by = y;
    g_bonzi_enabled = true;
    g_grab = false;
    g_clock_ms = 0;
    g_last_activity_ms = 0;
    g_last_mood_ms = 0;
    g_mood_override = -1;
    wubu_bonzi_set_bubble("Hi! I'm WuBu Buddy!",
                          "Click me for the AGI!");
    return true;
}

int wubu_bonzi_x(void) { return g_bx; }
int wubu_bonzi_y(void) { return g_by; }
int wubu_bonzi_w(void) { return BONZI_W; }
int wubu_bonzi_h(void) { return BONZI_H; }
