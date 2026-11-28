# Screen drawing: the one standard, and where its rules come from

Two measured facts forced this:

1. An idle WuBuOS desktop burned **28.8% of a core** repainting 1080p at 30 fps; at 15 fps it was
   12.5%, and below that the cost stopped falling (`WUBU_RENDER_PROBE=2`: background 1.84 ms,
   window content 5.34 ms, shadow 0.98 ms, taskbar 0.10, overlays 0.06).
2. WEMU had **no screen path at all** — no framebuffer, no present. Any future VGA or virtio-gpu
   device would have grown its own blitter, which is how a project ends up with three of them.

## The rules (read from the primary sources, not invented here)

- **Level zero: noticing that nothing changed and not rendering.** emersion, *Introduction to
  damage tracking* (2019): "Level zero of damage tracking is noticing when nothing changes and
  stopping rendering."
- **Frame damage vs buffer damage, and buffer age.** With N buffers you do not draw into the buffer
  on screen, so what you must repaint is the union of the damage since *that* buffer was last
  presented. EGL reports it as `EGL_EXT_buffer_age`; double buffering means age 2. Drawing only the
  last frame's damage into a 2-frame-old buffer leaves stale pixels — the classic flicker.
- **Damage is a region, accumulated by union.** `wl_surface.damage_buffer`: "the new pending damage
  is the union of old pending damage and the given rectangle"; the compositor clears it as it
  repaints. X.Org DAMAGE 1.1: rectangles may over-report but must never under-report, and
  `DamageSubtract` clears what has been repaired.
- **Move/resize: damage, do the thing, damage again.** Damaging only the new position leaves the old
  one on screen (emersion).
- **The Swiss-cheese problem.** Many small rectangles cost more than one big blit; simplify to a
  bounding box above a threshold (emersion; wlroots does it automatically).
- **Present the FRAME damage, keep the history.** wlroots passes `wlr_output_set_damage` the frame
  damage, not the buffer damage, and keeps the ring for the next few frames.

## One implementation, two consumers

`src/wemu/src/wemu_damage.{h,c}` — pure C11, no allocations, no I/O (one owner: the submodule that runs the screen):

- `WubuDamage`: clipped rectangles, union-on-add, merge of touching rects, cap of 16 with automatic
  simplification, `full` promotion, area accounting.
- `WubuDamageRing`: per-frame damage with buffer age (`wubu_damage_ring_buffer_damage(age)` returns
  full damage when the age is unknown, which is the safe direction).

Consumers:

- `src/wemu/src/wemu_display.c` — WEMU's screen seam: a framebuffer, `wemu_display_fill()` for
  emulated devices, `wemu_display_acquire()` for the buffer damage to repaint, and
  `wemu_display_present()` which **does not call the presenter when nothing changed**.
- The hosted shell's frame cache (`src/hosted/hosted_run.c`) already implements level zero: a
  frame is reused when `wm_frame_policy.h` says nothing on screen changed, which requires the
  desktop companion to rest (`BONZI_REST_MS`), because an animation nobody asked for keeps the
  whole compositor awake.

The next step for the shell is SLERM-2044: have the renderer report damage into this same ring, so
a redraw touches only the changed rectangles instead of the whole frame.

## Gates

- `test_damage` (wemu suite; reachable from the main tree as `test_wemu_damage`): 24 checks — merging, clipping, full
  promotion, simplification, and the buffer-age rule. Mutation: ignoring `age` in
  `wubu_damage_ring_buffer_damage` fails the age-2 and depth-3 checks.
- `test_display` (same suites): 19 checks through a presenter
  spy — nothing-changed presents nothing, an exact rect is reported for a guest write, off-screen
  writes present nothing, scattered writes are simplified, age-2 acquire includes the previous
  frame. Mutation: removing the level-zero check fails 5 checks.

Both gates fail when the mechanism is broken, and both run where the code runs.
