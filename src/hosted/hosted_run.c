/*
 * hosted_run.c -- WuBuOS hosted-mode run loop, shutdown, blit + accessors
 *
 * Self-contained concern split out of hosted.c: the frame loop, the teardown
 * sequence, the blit shim, mode switching, and the behavioral-test accessors
 * (kernel-ready / wm-has-windows). Orchestrates the render + input sub-modules
 * and the Wayland blit via hosted_internal.h entry points.
 *
 * Depends on the VBE, WM, screenshot/clipboard/notify/session/settings public
 * APIs and the Wayland blit hooks. No PE launch, no init, no Styx wiring.
 */

#include "hosted_internal.h"
#include "hosted_world.h"   /* the hosted world provider: re-publish the surface after a resize */
#include "hosted_buddy_layer.h"
#include "hosted_fs_persist.h"
#include "hosted_probe.h"    /* WUBU_MOVE_PROBE / WUBU_DUMP_RECTS: debug probes, inert unless asked */
#include "hosted_stats.h"    /* [perf] / [frame]: the numbers, gated on their env vars */
#include "hosted_verify.h"   /* WUBU_INCREMENTAL_VERIFY: the differential oracle for scoped repaints */
#include "../kernel/wubu_drv_thermal.h"
#include "../kernel/wubu_evdev.h"
#include "../gui/buddy_sprite.h"
#include "../gui/shell/parental_guard.h"   /* family limits lock the session when the window closes */
#include "hosted_agent_channel.h"

#include "../kernel/vbe.h"
#include "../gui/wm.h"
#include "../gui/wm_frame_policy.h"
#include "../gui/wm_internal.h"   /* g_dwm: the pointer position the renderer eased */
#include "../gui/wm_cursor.h"
#include "../runtime/wubu_agi_play.h"
#include "../gui/shell/shell_session.h"
#include "../gui/shell/startmenu.h"
#include "../gui/wubu_screenshot.h"
#include "../gui/wubu_clipboard.h"
#include "../gui/shell/wubu_notify.h"
#include "../gui/wubu_session.h"
#include "../gui/wubu_settings.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "../kernel/input.h"

/* Frame-rate request from the environment, clamped: junk or out-of-range
 * falls back to the default rather than spinning at 0 fps or dividing by 0. */
static long fps_env(const char *name, long dflt, long lo, long hi) {
    const char *s = getenv(name);
    if (!s || !*s) return dflt;
    char *end = NULL;
    long v = strtol(s, &end, 10);
    if (*end || v < lo || v > hi) return dflt;
    return v;
}

/* -- Frame cache -------------------------------------------------------------
 * Measured: an idle desktop redrew two windows 15 times a second (5.34 ms of content a frame) while
 * nothing on screen changed. The policy (wm_frame_policy.h) says when the composed frame is still
 * what the screen should show; then it is re-presented with one copy instead of a redraw. The
 * mascot rests after 12 s idle, which is what makes "nothing changed" reachable at all.
 *
 * The cache is only ever a copy of a frame that was DRAWN, so it cannot invent pixels; when the
 * policy is unsure it says REDRAW, and the cache follows the drawing. */
/* Two clocks: ANY input keeps the frame rate up (the pointer must stay smooth), while only input
 * that can change CONTENT (keys, buttons, wheel) forces a scene repaint. */
static long g_last_scene_input_ms;
static int  g_last_clock_minute = -1;

static long wall_now_ms(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1000L + t.tv_nsec / 1000000L;
}

/* Input is an EVENT, not a state: its effect is delivered in the frame that follows it. Treating
 * "input in the last 400 ms" as a reason to repaint made every frame after a keystroke a full
 * scene redraw (measured: 35% of a core for typing at 20 keys/s, and only 1.45 ms of that was the
 * window being repainted). Each flag is consumed by the next frame. */
static bool g_scene_dirty;    /* an input event the next frame must draw */
static bool g_window_input;   /* ... and it was keyboard input, so one window suffices */

void hosted_mark_scene_input(void) { g_last_scene_input_ms = wall_now_ms(); g_scene_dirty = true; }
void hosted_mark_window_input(void) { g_window_input = true; }

/* Counters for the two incremental paths: how many frames used each, and what the scoped ones cost.
 * The differential oracle that CHECKS them lives in hosted_verify.c; the counters stay here, with
 * the frames they count, and the [frame] line prints them. */
static long g_scoped_frames;
static long long g_scoped_ns;
static long g_region_frames;
static int  g_region_present_n;

/* The taskbar clock is part of the scene. Reusing a frame across a minute boundary would freeze
 * the displayed time until something else happened to redraw -- so a minute change invalidates. */
static bool clock_minute_changed(void) {
    time_t now = time(NULL);
    struct tm tm_now;
    localtime_r(&now, &tm_now);
    if (tm_now.tm_min != g_last_clock_minute) { g_last_clock_minute = tm_now.tm_min; return true; }
    return false;
}

static WmFrameNeed g_last_need;   /* why the last frame was (or was not) reused */
static long         g_last_since_input = -1;
static uint32_t *g_frame_cache;
static int       g_frame_cache_w, g_frame_cache_h, g_frame_cache_valid;
static uint32_t *g_frame_cache_src;   /* the surface the cached frame already sits in */
static long      g_frames_drawn, g_frames_reused;
static long      g_cursor_frames;   /* frames where only the pointer was recomposed */
/* The rectangles this frame changed, for a rect-scoped present. Set to count 0 for a full present. */
static int  g_present_rects[32];     /* x,y,w,h per entry, up to 8 */
static int  g_present_nrects;

/* Returns true when the frame was reused (no drawing happened). */
static bool frame_cache_try_reuse(uint32_t *target, int w, int h, long since_input_ms) {
    if (!target || !g_frame_cache_valid) return false;
    if (g_frame_cache_w != w || g_frame_cache_h != h) return false;
    WmFrameNeed need;
    wm_frame_need(&need);
    long since_scene = g_last_scene_input_ms ? (wall_now_ms() - g_last_scene_input_ms) : 1000000L;
    need.input_recent = g_scene_dirty;          /* the event that has not been drawn yet */
    if (clock_minute_changed()) return false;    /* the clock text must tick */
    g_last_need = need;
    g_last_since_input = since_input_ms;
    /* The cache holds the SCENE, so a moving cursor does not force a scene redraw: the pointer is
     * composed on top with save-under every frame. */
    if (wm_frame_scene_needs_redraw(&need)) return false;
    /* When the same surface holds the frame we composed (single-buffered host surface: fb == back),
     * the pixels are ALREADY there -- copying 8 MB to say "unchanged" was costing ~5% of a core. */
    if (target != g_frame_cache_src)
        memcpy(target, g_frame_cache, (size_t)w * (size_t)h * 4u);
    g_frames_reused++;
    return true;
}

static void frame_cache_store(const uint32_t *drawn, int w, int h) {
    size_t bytes = (size_t)w * (size_t)h * 4u;
    if (g_frame_cache_w != w || g_frame_cache_h != h) {
        free(g_frame_cache);
        g_frame_cache = malloc(bytes);
        g_frame_cache_w = w;
        g_frame_cache_h = h;
        g_frame_cache_valid = 0;
    }
    if (!g_frame_cache) return;
    memcpy(g_frame_cache, drawn, bytes);
    g_frame_cache_src = (uint32_t *)drawn;
    g_frame_cache_valid = 1;
    g_frames_drawn++;
}

/* hosted_verify_scoped composes the whole scene through this: the oracle needs a painter, not a
 * hosted_state_t, so it stays free of the renderer's types. */
/* The reference compose PAINTS and nothing else. It used to call hosted_render_desktop(), which ends in
 * desktop_tick() -- so the reference advanced the world (measured: two composes of the same state drift
 * by 4264 px over the band 0,807..1259,838) and the oracle was partly measuring its own moving state.
 * Now that the clocks live in wm_tick()/desktop_tick() and not in the painter, the reference can do the
 * honest thing: desktop_render() only. */
static void verify_render_scene(void *ctx) {
    (void)ctx;
    desktop_render(NULL, vbe_width(), vbe_height());
}

int hosted_run(hosted_state_t *state) {
    fprintf(stderr, "WuBuOS running. Mode: %s\n",
            state->mode == HMODE_GUI ? "GUI" :
            state->mode == HMODE_TEMPLE ? "Temple" :
            state->mode == HMODE_CONSOLE ? "Console" : "Headless");

    struct timespec last;
struct timespec last_input;
    clock_gettime(CLOCK_MONOTONIC, &last);
    /* 60 fps while the user is interacting -- input is sampled once per loop,
     * so the loop rate IS the input latency -- and a lower rate when idle.
     * A full-rate redraw of a 1920x1080 desktop cost a whole core; idling at
     * 20 fps measured 31% of a core with nothing happening (headless weston
     * probe). The mascot and clock only need a few frames a second, so the
     * idle rate is tunable and defaults lower -- WUBU_FPS_IDLE / WUBU_FPS_ACTIVE
     * exist so the number can be measured instead of argued about. */
    const long frame_ns_active = 1000000000L / fps_env("WUBU_FPS_ACTIVE", 60, 1, 240);
    /* Idle at 15, measured -- and the old "not 8, a 125 ms tick felt broken" fear no longer
     * applies: the wait below is an EVENT wait on the display connection, so an X event wakes the
     * loop at once and the next iteration dispatches it. The tick only decides how often an idle
     * desktop is REPAINTED. Measured on this box (1920x1080, X11): 30 fps idle = 28.8% of a core,
     * 15 fps = 12.5%, 8 fps = 12.9% -- below 15 the remaining cost is not frame rate, so 15 is the
     * knee: half the heat and fan for a desktop nobody is touching. */
    const long frame_ns_idle   = 1000000000L / fps_env("WUBU_FPS_IDLE", 15, 1, 240);
    long last_input_ms = last.tv_sec * 1000L + last.tv_nsec / 1000000L;

    bool screenshot_requested = (state->screenshot_path != NULL);
    int frame_count = 0;

    while (state->running) {
        /* X11 input FIRST. It used to be pumped at the END of the frame, so a pointer move
         * was queued after dispatch had already run and only took effect one frame later --
         * with the idle rate that is up to 125 ms of lag on every app and on the window. */
        hosted_perf_begin();
        if (hosted_x11_present_active() && hosted_x11_present_pump())
            state->running = false;
        hosted_perf_end(HOSTED_PERF_X11);

        hosted_perf_begin();
        hosted_wl_dispatch();
        hosted_perf_end(HOSTED_PERF_WL);

        hosted_perf_begin();
        int had_input = hosted_input_dispatch();
        /* An X event is input even if the same frame's dispatch already drained the queue: without this the
         * loop dropped to the 30 fps idle rate mid-drag (measured). */
        if (hosted_x11_present_activity()) had_input = 1;
        hosted_perf_end(HOSTED_PERF_INPUT);
        if (had_input) {
            clock_gettime(CLOCK_MONOTONIC, &last_input);
            last_input_ms = last_input.tv_sec * 1000L +
                            last_input.tv_nsec / 1000000L;
        }

        /* Gamepads: drain evdev every frame and route it through Steam
         * Input's mapping table into the kernel input queue. Every frame,
         * not throttled -- input latency is visible. */
        hosted_perf_begin();
        wubu_evdev_poll();
        hosted_perf_end(HOSTED_PERF_EVDEV);

        /* The AGI play loop, throttled to about twice a second (the policy
         * is tick-driven): perceive -> decide -> act -> learn. Each learn
         * writes /kv/world/tick_<N> and the /n/kv mirror.
         * wubu_agi_play_tick() returns the ACTION (>=0) or -1 when the
         * session is stopped -- it is not a status code. */
        if (frame_count % 20 == 0) {
            /* The agent's requests (buddy mood, walkthrough) arrive through
             * its own namespace; act on them here. */
            hosted_agent_channel_poll();
            /* Family limits: throttled inside the guard, so this is one stat + one localtime a minute. */
            (void)wubu_parental_enforce(time(NULL), 30);
            if (wubu_agi_play_tick() >= 0) wubu_agi_play_learn();
            /* The buddy reports the thermal state for real: past 85C on the
             * CPU or the GPU the box is on fire and he reaches for the
             * extinguisher. Below that, activity drives the pose. */
            int hot = wubu_thermal_temp(WUBU_THERMAL_CPU);
            int ghot = wubu_thermal_temp(WUBU_THERMAL_GPU);
            if (hot >= 85 || ghot >= 85) wubu_bonzi_mood(WUBU_BUDDY_STATE_OVERHEAT);
        }
        frame_count++;

        if (state->framebuffer) {
            if (state->mode == HMODE_GUI) {
                /* Render into the SHM buffer the compositor is NOT holding:
                 * it reads the one committed last, so a mid-render read can
                 * never show a half-drawn frame. */
                shm_buffer_t *rb = &g_shm_bufs[g_shm_render_idx];
                VBEState *vs_rt = vbe_state();
                /* The real render target: the SHM buffer when one is in use, otherwise the VBE
                 * surface the X11 presenter reads. Keying the cache on the SHM buffer alone made it
                 * dead code under X11 -- measured: drawn=0 reused=0 for 18 s of idle desktop. */
                uint32_t *target = rb->pixels ? rb->pixels : (vs_rt ? vs_rt->fb : NULL);
                int tw = rb->pixels ? rb->width : (vs_rt ? vs_rt->width : 0);
                int th = rb->pixels ? rb->height : (vs_rt ? vs_rt->height : 0);
                if (rb->pixels)
                    vbe_set_render_target(rb->pixels, rb->width, rb->height);
                struct timespec tnow;
                clock_gettime(CLOCK_MONOTONIC, &tnow);
                long since_input = tnow.tv_sec * 1000L + tnow.tv_nsec / 1000000L - last_input_ms;
                hosted_perf_begin();
                hosted_move_probe();
                bool reused = target && frame_cache_try_reuse(target, tw, th, since_input);

                /* Keyboard input changes one window's content: repaint that window's rect only. */
                bool scoped = false;
                int scope_id = 0, wx = 0, wy = 0, ww = 0, wh = 0;
                if (!reused && g_window_input && target) {
                    WmFrameNeed n2;
                    wm_frame_need(&n2);
                    int fid = g_dwm.focused_id;
                    if (fid > 0 && !n2.overlay_open && !n2.window_animating && !n2.screensaver_active &&
                        wm_window_rect(fid, &wx, &wy, &ww, &wh) && ww > 0 && wh > 0) {
                        scoped = true;
                        scope_id = fid;
                    }
                }
                g_window_input = false;
                g_scene_dirty = false;

                if (!reused && !scoped) {
                    /* A window that moved or resized does not need the whole scene: repaint the
                     * union of its old and new rects, scissored, so the vacated part is redrawn
                     * from what is underneath and the new part from the window. */
                    int drect[4];
                    /* ON by default. It was opt-in while the painters were still being made to
                     * honour the scissor; the oracle now reports esc=0 and 0 inside-mismatches over
                     * 149 probe-driven frames at four pinned window positions, and the scissored
                     * repaint measures FASTER than the full redraw it replaces (8.98 ms vs 9.47 ms
                     * desktop). WUBU_REGION_REPAINT=0 forces the full redraw back. */
                    bool region = false;
                    {
                        int d2[4];
                        bool possible = wm_scene_damage_rect(d2);   /* always update its history */
                        const char *rp = getenv("WUBU_REGION_REPAINT");
                        if (possible && !(rp && *rp && rp[0] == '0')) {
                            for (int k = 0; k < 4; k++) drect[k] = d2[k];
                            region = true;
                        }
                    }
                    wm_render_set_cursor_draw(false);   /* scene only: layers are composed below */
                    wm_render_set_buddy_draw(false);    /* the orb is a layer (see below) */
                    if (region) {
                        /* The honest question is "did this repaint touch anything outside its
                         * rect", so the reference is the frame as it was a moment ago, not a
                         * cached scene that may legitimately differ. */
                        hosted_verify_snapshot(target, tw, th);
                        vbe_set_clip(drect[0], drect[1], drect[2], drect[3]);
                        hosted_render_desktop(state);
                        vbe_reset_clip();
                        g_region_frames++;
                        /* (a) nothing outside the damaged rect may have changed: the scissor is
                         *     only honest if every primitive honours it. */
                        hosted_verify_region(target, tw, th, drect, g_dwm.cursor_x, g_dwm.cursor_y);
                        /* (b) everything the damage promised must actually be painted: compare the
                         *     rect against a full compose. */
                        hosted_verify_region_inside(target, tw, th, drect, verify_render_scene, state);
                        g_present_rects[0] = drect[0]; g_present_rects[1] = drect[1];
                        g_present_rects[2] = drect[2]; g_present_rects[3] = drect[3];
                        g_region_present_n = 1;
                        /* the cached scene is only valid for the rect we just repainted */
                        if (target) frame_cache_store(target, tw, th);
                    } else {
                        hosted_render_desktop(state);
                        g_region_present_n = 0;
                        if (target) frame_cache_store(target, tw, th);
                    }
                    hosted_dump_rects_once();
                    wm_cursor_invalidate();             /* whatever was under the pointer is gone */
                    hosted_buddy_layer_invalidate();    /* and under the companion */
                    vbe_swap();
                }
                g_present_nrects = 0;
                if (target) {
                    int ox = 0, oy = 0, ow = 0, oh = 0;
                    bool had_old = wm_cursor_saved_rect(&ox, &oy, &ow, &oh);
                    /* Compose the pointer: restore the background it covered, save the new spot,
                     * then draw. Restore is a no-op after a scene redraw (invalidated), which is
                     * what keeps a stale widget from being resurrected. */
                    wm_cursor_restore(target, tw, th);

                    int nrects = 0;
                    if (g_region_present_n > 0) {
                        for (int k = 0; k < 4; k++) g_present_rects[k] = g_present_rects[k];
                        nrects = g_region_present_n;
                        g_region_present_n = 0;
                    }
                    /* Companion layer (save-under, throttled): see hosted_buddy_layer.h. */
                    {
                        int brect[4];
                        if (hosted_buddy_layer_compose(target, tw, th, brect)) {
                            for (int k = 0; k < 4; k++) g_present_rects[nrects * 4 + k] = brect[k];
                            nrects++;
                        }
                    }
                    if (scoped) {
                        vbe_set_render_target(target, tw, th);
                        struct timespec s0, s1;
                        clock_gettime(CLOCK_MONOTONIC, &s0);
                        wm_render_window_layer(target, tw, th, scope_id);
                        clock_gettime(CLOCK_MONOTONIC, &s1);
                        g_scoped_ns += (long long)(s1.tv_sec - s0.tv_sec) * 1000000000LL +
                                       (s1.tv_nsec - s0.tv_nsec);
                        /* Keep the scene cache in step, or the next cursor-only frame would present
                         * the window's previous content. */
                        if (g_frame_cache_valid && g_frame_cache && wx >= 0 && wy >= 0 &&
                            wx + ww <= tw && wy + wh <= th) {
                            for (int row = 0; row < wh; row++)
                                memcpy(g_frame_cache + (size_t)(wy + row) * (size_t)tw + (size_t)wx,
                                       target + (size_t)(wy + row) * (size_t)tw + (size_t)wx,
                                       (size_t)ww * 4u);
                        }
                        g_present_rects[nrects * 4 + 0] = wx; g_present_rects[nrects * 4 + 1] = wy;
                        g_present_rects[nrects * 4 + 2] = ww; g_present_rects[nrects * 4 + 3] = wh;
                        nrects++;
                        g_scoped_frames++;
                        /* The oracle: a full compose must agree inside the window rect. */
                        int wrect[4] = { wx, wy, ww, wh };
                        hosted_verify_scoped(target, tw, th, wrect, scope_id,
                                             verify_render_scene, state);
                    }
                    if (had_old) {
                        g_present_rects[nrects * 4 + 0] = ox; g_present_rects[nrects * 4 + 1] = oy;
                        g_present_rects[nrects * 4 + 2] = ow; g_present_rects[nrects * 4 + 3] = oh;
                        nrects++;
                    }
                    if (nrects > 0) {
                        g_present_rects[nrects * 4 + 0] = g_dwm.cursor_x;
                        g_present_rects[nrects * 4 + 1] = g_dwm.cursor_y;
                        g_present_rects[nrects * 4 + 2] = WMB_CURSOR_W;
                        g_present_rects[nrects * 4 + 3] = WMB_CURSOR_H;
                        nrects++;
                        g_present_nrects = nrects;
                    }
                    vbe_set_render_target(target, tw, th);
                    wm_cursor_save(target, tw, th, g_dwm.cursor_x, g_dwm.cursor_y);
                    vbe_draw_cursor(g_dwm.cursor_x, g_dwm.cursor_y);
                    g_cursor_frames++;
                }
                hosted_perf_end(HOSTED_PERF_RENDER);
                hosted_stats_frame(frame_count,
                    &(hosted_frame_stats_t){ g_frames_drawn, g_frames_reused, g_cursor_frames,
                                             g_scoped_frames, g_scoped_ns, g_region_frames,
                                             hosted_verify_escaped(), hosted_verify_mismatches(),
                                             g_last_since_input },
                    &g_last_need);
                /* The GUI presents straight out of the VBE/Shm buffer; the
                 * shadow framebuffer is only needed for screenshots. */
                if (state->screenshot_path) {
                    VBEState *vs = vbe_state();
                    if (vs && vs->fb) {
                        memcpy(state->framebuffer, vs->fb,
                               (size_t)state->width * state->height * 4);
                    }
                }
            } else if (state->mode == HMODE_TEMPLE) {
                for (int i = 0; i < state->width * state->height; i++)
                    state->framebuffer[i] = 0x00000000;
            } else {
                /* HMODE_HEADLESS or HMODE_CONSOLE - render desktop for screenshot */
                hosted_render_desktop(state);
                vbe_swap();
                VBEState *vs = vbe_state();
                if (vs && vs->fb) {
                    memcpy(state->framebuffer, vs->fb,
                           (size_t)state->width * state->height * 4);
                }
            }
        }

        static int path_logged;
        if (!path_logged) {
            path_logged = 1;
            fprintf(stderr, "[path] present=%s mode=%d wl_surface=%p x11=%d\n",
                    g_wl.surface ? "wayland" : hosted_x11_present_active() ? "x11" : "none",
                    (int)state->mode, (void *)g_wl.surface, hosted_x11_present_active());
        }
        if (g_wl.surface) {
            hosted_wl_frame_render();
        } else if (hosted_x11_present_active()) {
            VBEState *vs = vbe_state();
            hosted_perf_begin();
            if (vs && vs->fb) {
                bool partial = g_present_nrects > 0 && !getenv("WUBU_NO_PARTIAL") &&
                               hosted_x11_present_rects(vs->fb, g_present_rects, g_present_nrects);
                if (!partial) hosted_x11_present_frame(vs->fb);
                hosted_perf_count_present();
                g_present_nrects = 0;
            }
            hosted_perf_end(HOSTED_PERF_PRESENT);
        }

        /* If screenshot requested in headless mode, render a couple frames and exit */
        if (screenshot_requested && state->mode == HMODE_HEADLESS) {
            frame_count++;
            if (frame_count >= 2) {  /* Render a couple frames to ensure desktop is drawn */
                state->running = false;
                break;
            }
        }

        /* If headless mode without screenshot, just render once and exit */
        if (state->mode == HMODE_HEADLESS && !screenshot_requested) {
            frame_count++;
            if (frame_count >= 1) {
                state->running = false;
                break;
            }
        }

        struct timespec now;
        clock_gettime(CLOCK_MONOTONIC, &now);
        long now_ms = now.tv_sec * 1000L + now.tv_nsec / 1000000L;
        long frame_ns = (now_ms - last_input_ms < 1500) ? frame_ns_active
                                                       : frame_ns_idle;
        if (getenv("WUBU_FPS_DEBUG") && (frame_count % 30) == 0)
            fprintf(stderr, "[fpsdbg] frame=%d had_input=%d since_input=%ldms -> %s\n",
                    frame_count, had_input, now_ms - last_input_ms,
                    frame_ns == frame_ns_active ? "ACTIVE" : "idle");
        long elapsed = (now.tv_sec - last.tv_sec) * 1000000000L +
                       (now.tv_nsec - last.tv_nsec);
        if (elapsed < frame_ns) {
            /* Wait for the frame deadline IN THE EVENT WAIT, not in a blind
             * sleep: an input or compositor event then wakes the loop at
             * once, so a keystroke lands on the next frame instead of up to
             * a full frame later. poll() only reports readiness -- the next
             * iteration's hosted_wl_dispatch() consumes it. Headless (no
             * display) keeps the plain sleep. */
            long wait_ms = (frame_ns - elapsed) / 1000000L;
            if (wait_ms < 1) wait_ms = 1;
            int woke = (g_wl.surface) ? hosted_wl_wait_ms((int)wait_ms)
                                      : (hosted_x11_present_active()
                                             ? hosted_x11_wait_ms((int)wait_ms) : -1);
            if (woke < 0) {
                /* No display (headless): nothing can wake us early. */
                struct timespec slp = {0, frame_ns - elapsed};
                nanosleep(&slp, NULL);
            }
        }
        /* FULLSCREEN / resize: the surface changed size, so the guest must re-init at that size. Passing the
         * new size is the difference between a fullscreen session and a 1400x880 letterbox stretched over the
         * panel -- the guest reflows its desktop, panels and windows to the real surface. */
        {
            int nw = 0, nh = 0;
            if (hosted_x11_take_resize(&nw, &nh) && nw > 0 && nh > 0 &&
                (nw != state->width || nh != state->height)) {
                vbe_shutdown();
                state->width = nw;
                state->height = nh;
                state->fb_pitch = nw * 4;
                vbe_init(nw, nh);
                /* Re-publish through the provider: it re-reads the surface the session now draws into
                 * (vbe_draw_surface), so the snapshot follows the real geometry instead of a stale size. */
                hosted_world_refresh();
                if (hosted_x11_resize_surface(nw, nh) != 0)
                    fprintf(stderr, "[hosted] could not resize the surface to %dx%d\n", nw, nh);
                else
                    fprintf(stderr, "[hosted] surface re-init %dx%d (same window, focus kept)\n", nw, nh);
            }
        }

        hosted_perf_frame_tick();
        clock_gettime(CLOCK_MONOTONIC, &last);
    }
    return 0;
}

void hosted_shutdown(hosted_state_t *state) {
    fprintf(stderr, "WuBuOS shutdown...\n");

    /* Durable namespace.  Without this every change made during the session is
     * thrown away on exit -- the single worst property this OS had. */
    hosted_fs_flush();

    /* Save screenshot if requested: the writer picks PNG or PPM from the extension. Naming a PPM
     * ".png" (which this did) produces a file no viewer opens. */
    if (state->screenshot_path && state->framebuffer) {
        uint32_t *fb_src = NULL;
        VBEState *vs = vbe_state();
        if (vs && vs->fb) fb_src = vs->fb;
        if (!fb_src) fb_src = state->framebuffer;
        if (fb_src && hosted_screenshot_write(state->screenshot_path, fb_src, state->width, state->height))
            fprintf(stderr, "Screenshot saved to %s\n", state->screenshot_path);
    }

    wm_shutdown();
    desktop_shutdown();
    startmenu_shutdown();
    wubu_screenshot_shutdown();
    wubu_clipboard_shutdown();
    wubu_notify_shutdown();
    wubu_session_shutdown();
    wubu_settings_shutdown();
    vbe_shutdown();
    input_shutdown();

    hosted_wl_disconnect();

    if (state->framebuffer) free(state->framebuffer);
    memset(state, 0, sizeof(*state));
}

void hosted_blit(hosted_state_t *state) {
    if (!state) return;
    if (hosted_x11_present_active()) {
        VBEState *vs = vbe_state();
        if (vs && vs->fb) hosted_x11_present_frame(vs->fb);
        return;
    }
    hosted_wl_frame_render();
}

void hosted_set_mode(hosted_state_t *state, hosted_mode_t mode) {
    state->mode = mode;
    fprintf(stderr, "Mode: %s\n", mode == HMODE_GUI ? "GUI" :
            mode == HMODE_TEMPLE ? "Temple" : "Other");
}

int hosted_kernel_ready(void) {
    VBEState *vs = vbe_state();
    return (vs && vs->fb && vs->back && vs->width > 0) ? 1 : 0;
}

int hosted_wm_has_windows(void) {
    return wm_window_count() > 0 ? 1 : 0;
}
