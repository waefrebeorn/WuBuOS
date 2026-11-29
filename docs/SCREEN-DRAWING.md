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

## The pointer: save-under and rect-scoped present (measured)

Moving the mouse used to repaint 1920x1080 because the pointer was baked into the composed frame.
It is now composed on top, the way X.Org's miSprite does it: save the pixels under the cursor,
restore them on a move, draw again, and forget the save when something else paints over it.

The invariant that makes it safe: **the cached frame holds the scene WITHOUT the cursor**. Every
presented frame is (scene from cache or fresh render) + (cursor composed with save-under), so a
restore can never resurrect a stale widget.

Measured on the shipped desktop, 10 s pointer sweep:

- before: 44.4% of a core, `drawn=417` scene redraws while merely moving the pointer
- after: **3.0%**, `drawn=51 reused=399 cursor=450`

Three bugs had to be fixed for that number to be real:

1. **The X server's own cursor was never hidden.** The shell draws its own pointer (it eases toward
   the input position); the server drew another. With a full repaint they sat on top of each other;
   with a cached scene they visibly diverged into two arrows. Fixed with a 1x1 blank pixmap cursor.
2. **Motion was treated as content input.** `mev.kind` is 0 for a move, so "kind <= 2" counted every
   motion as a press, and every motion woke the desktop companion. Now only press/release/wheel
   (or a change of hover target, which changes the buddy's balloon help) marks scene input.
3. **The taskbar clock would have frozen.** A cached frame across a minute boundary keeps the old
   time on screen, so a minute change now invalidates the cache. Verified: two captures a minute
   apart differ by 51 pixels, all inside the clock digits (x 1131..1137).

Presentation is rect-scoped too: `hosted_x11_present_rects` copies and `XShmPutImage`s only the old
and new cursor rectangles instead of the full 8 MB.

Still OPEN (SLERM-2046): window CONTENT is repainted whole-frame whenever content input arrives.
The cursor is the proof that the model works; the window path needs per-window damage next.

## Window-scoped redraw and the layers (measured)

The scene is cached WITHOUT the pointer and WITHOUT the desktop companion; both are composed as
layers with save-under. A keystroke then repaints one window, not the desktop.

- typing at 20 keys/s: **35% of a core -> 24%**, and the full scene redraws fell from 54 to 5 in
  the same interval; a window-scoped frame costs **1.24-1.47 ms** against ~9 ms for a full scene.
- the companion's metaball orb costs milliseconds per render, so as a layer it is redrawn at its own
  rate (`WUBU_BUDDY_FPS`, default 8): 8 fps costs ~2.7%, 2 fps ~0.4%. Throttling it is what made the
  layer cheaper than the repaints it replaced.
- **input is an EVENT, not a state**: "input in the last 400 ms" as a redraw reason turned every
  frame after a keystroke into a full scene redraw. The flag is now consumed by one frame.

The correctness oracle for the scoped path is differential and in-product: with
`WUBU_INCREMENTAL_VERIFY=1` every window-scoped frame is compared pixel by pixel against a full
compose of the same state, and mismatches are counted (`bad=` in `[frame]`). Typing and clicking
through the desktop gives `scoped=28 (1.24ms each) bad=0`.

Not yet: a window that MOVES or RESIZES still repaints the whole scene (the old rect must be
repainted with the background and the windows beneath), and the taskbar still repaints as part of
the scene instead of as its own strip.

## The scissor is a promise, and it was being broken

A region repaint says "I will only touch these pixels". Three primitives broke that:

- the **wallpaper cache blit** copied the whole layer row by row (235k px per window move);
- **shading** wrote rows directly, ignoring the clip;
- the **glyph blend on a caller surface** ignored it too.

All three now consult `vbe_clip_contains()`, and `test_vbe_clip` asserts BOTH directions: not one
pixel outside the rect may change, and drawing inside must still happen. Mutation-proven: letting
shading escape fails with 21,600 px, letting the glyph blend escape fails with 1,781 px.

The window **shadow** reaches 2*blur+offset (80 px) beyond the window box, so a move's damage rect
must be padded by `wm_shadow_margin()`; without it the mask of escaped pixels is literally the
outline of the old shadow.

**The move path is opt-in** (`WUBU_REGION_REPAINT=1`) and stays that way until the oracle is clean:
one probe-driven move still paints ~117k px outside its damage rect, and the painters are not yet
all identified. A region repaint that misses a painter leaves stale pixels, which is worse than the
full redraw it replaces. The oracle (`WUBU_INCREMENTAL_VERIFY` + `WUBU_MOVE_PROBE`) compares the
frame before the repaint against the frame after it, and writes the escaped pixels as a PGM mask.

## Two properties, not one

The incremental verifier checks the first property: **nothing painted outside the damage rect**
(`esc=`). It reached 0 only after three separate mechanisms were fixed:

1. the wallpaper cache blit copied the whole layer instead of the clip span (235k px);
2. shading, the RGBA blitter and the taskbar hover card wrote rows directly, ignoring the scissor;
3. **`draw_window()` installed its own content clip and then called `vbe_reset_clip()`**, destroying
   the caller's damage rect -- twice per frame (the content clip, and the taskbar-top clip). Every
   composite that manages the scissor for its own purposes was doing the same damage. The fix is a
   mechanism, not an intention: `vbe_clip_push()` intersects with the clip already in force and
   `vbe_clip_pop()` restores it, so a painter cannot erase its caller's damage by construction.

The second property is **everything that changed inside the rect is actually repainted**, and the
screenshot showed it failing while `esc=0`: after a move, a stale ring of the window's old outline
survived. `esc=0` with a ghost on screen is Win32's documented trap in reverse -- validating more
than you painted is wrong, and so is painting less than you damaged. The verifier must compare the
damage rect against a full compose of the same state (the same differential the window-scoped path
already uses), not only count pixels that escaped.

Until both properties hold, `WUBU_REGION_REPAINT` stays opt-in.

## Clipping is neither culling nor free (measured)

The incremental path is now CORRECT — `esc=0` and a byte-identical full compose inside the damage
rect, over probe-driven moves — and it is still turned off, because it is SLOWER:

```
full redraw       desktop=9.23 ms/frame    drag 18.9% CPU
scissored repaint desktop=16.96 ms/frame   drag 30.9% CPU
after hoisting the glyph loop's per-row clip (full path 9.23 -> 8.65 ms):
full redraw       desktop=8.65 ms/frame
scissored repaint desktop=17.47 ms/frame   -- the delta did NOT move
```

So text is not where the extra ~9 ms lives, even though it was the obvious suspect: the glyph loop
now clamps once per row and the interior carries no clip test, and the scissored frame is unchanged.
The remaining cost is somewhere that has not been named yet -- per-pixel clip tests in the other
writers (`vbe_set_pixel`, the bitmap-font path, `vbe_blend_rect`) are candidates, but candidates are
not evidence. Naming it is the next measurement: instrument the clip-hit counter, or run the same
frame with a full-screen damage rect so the shape of the rect is the only variable.

Two separate mistakes hide behind one number:

- **Clipping is not culling.** A window wholly outside the damage rect must be skipped, not merely
  clipped: the clip stops the writes but the frame still pays chrome, text layout and per-glyph
  testing. `wm_render` now rejects windows that do not intersect the damage rect (free, and it
  helps when the damage is small).
- **Clipping is not free.** The scissor is tested per pixel inside every primitive, so a drag — whose
  damage covers the window's old AND new position, i.e. about half the screen — pays a branch and
  four compares on every pixel while saving only the writes. On a real drag the union of old and new
  is so large that there is little to save in the first place.

The fix is the one the X server has always used: **clamp the span, then loop without tests**. Each
primitive computes its row's usable x-range once per row and draws the interior unconditionally;
the per-pixel `vbe_clip_contains` disappears from the hot loop. Until that lands, `WUBU_REGION_REPAINT`
stays opt-in -- correctness alone does not earn a default, and 84% slower is not an improvement to
ship behind a flag that sounds like one.

## The hidden cost was the cache refusing to work (measured)

After hoisting the glyph loop the scissored frame was still ~9 ms slower. Three instruments settled it,
and one of them caught a bug in the instrument itself:

- a counter on the scissor: **0.0k clip tests per frame** -- the clip was never the cost, so the
  obvious suspect was wrong for a second time. (The counter's first version returned `true`
  unconditionally and made the scissor a no-op; `test_vbe_clip` failed with exactly the mutation
  signature, 21600 px escaped. The gate was live and the numbers below are from AFTER the fix.)
- skipping the background (`WUBU_PERF_SKIP=1`): the paths became 9.22 vs 8.28 ms -- with the wallpaper
  out of the picture the scissored frame was FASTER, and with it in, 9 ms slower.
- `wm_wallpaper_cache_hit()` returned false unless the clip covered the whole surface, so **every
  scissored frame regenerated the wallpaper procedurally**. The cache is usable under a partial clip:
  it holds the whole layer and `wm_wallpaper_cache_blit()` already copies only the clip span. Only
  *storing* needs a full-surface snapshot. One line:

```
full redraw        desktop=9.48 ms/frame    drag 20.0% CPU
scissored repaint  desktop=8.00 ms/frame    drag 18.1% CPU
```

The inside-mismatch now has its own mask (`WUBU_VERIFY_DUMP_INSIDE`): white is where a full compose
differs from the scissored repaint. The picture is not noise and not text -- it is a **thin rounded
line** (the window's bottom outline arc) plus a **~38 px solid bar** just below it, in the window's
bottom-edge/shadow band, together with the companion orb (a save-under layer, so its difference is
expected and is excluded from the escape mask but not from this one).

Correctness over an 899-frame drag with both oracles armed (`WUBU_MOVE_PROBE=1`, cadence 1):
`esc=0` throughout, and **2 of 899** frames disagreed with a full compose -- 1800 px in a 10 px band
and 1899 px in a 143 px band, at the same two damage origins every run (window pushed partly off the
top of the screen, damage beginning at y=-57 and y=-32). The band lies INSIDE the damage rect, so it
is the "painted less than you damaged" direction, not the escaping one. That is the remaining defect
and it is why the path is still opt-in: 0.2% wrong is still wrong.

## The oracle was measuring its own double blend (fixed)

Before blaming the renderer, check the instrument. `hosted_verify_region_inside()` composed the full
scene on top of the ALREADY REPAINTED frame, so every translucent pixel counted twice and the
elevation shadow was reported as a defect. The colour sample named it: greys one gradient step
apart (**0x191919 vs 0x292929**), a band below the window, 1 frame in 1499. The reference must start
from the same base the repaint started from -- the pre-repaint snapshot the escape oracle already
keeps -- and with no snapshot there is no verdict at all, rather than a guessed one.

Two methods earned their keep here and are now standard:

- `WUBU_WINDOW_AT=x,y` pins a window at an exact position, so a defect seen once in fifteen hundred
  frames becomes reproducible on demand. A 1-in-1499 bug is not debuggable by waiting.
- the mismatch print includes the COLOURS at the first differing pixels. A mask says where; a colour
  says which painter (wallpaper, translucent shadow, chrome).

Residual after the fix, characterise it before touching renderer code:

- it is NOT the shadow: `WUBU_NO_SHADOW=1` does not remove it (it changes the rate, not the shape);
- it is NOT a missing or wrong paint: adjacent pixels EXCHANGE values
  (`px 1251,782: repaint=3a3a3a full=242424` and `px 1252,782: repaint=242424 full=3a3a3a`), which is
  the signature of a one-pixel horizontal displacement;
- it sits in the window's bottom ~35 px strip (its status-bar area): the band straddles the window's
  bottom edge (window at y=120..817, band 782..818);
- the clip is never used as a drawing ORIGIN anywhere in `vbe.c` (every use is a comparison), so the
  shift does not come from the scissor; and `vbe_hgradient` iterates its whole span and clips per
  column, so it is not the gradient's ramp either.

Reproduce exactly with `WUBU_WINDOW_AT=250,120` (deterministic placement) plus the two oracles. That
is the next thread to pull, and it is a one-pixel thread -- still the reason the path is opt-in.

## A compose is not idempotent, and that matters beyond the oracle

Two consecutive composes of the same desktop do not produce the same pixels, because `wm_render()`
advances the world: `wubu_bonzi_tick(16)`, `wm_rim_tick()`, `wm_slime_tick()`, `wm_close_tick()`,
`wubu_osd_tick()`, and `hosted_render_desktop()` calls `desktop_tick()`. Paint and simulation are the
same call.

Every consumer that needs a STILL frame -- the verifier, a screenshot, a thumbnail, a print -- gets a
moving one. The oracle proved it the hard way: it reported a one-pixel shift as a rendering defect
(correlation `dy=+1` fits best, 1.54 mean difference against 3.93 at `dy=0`, band colour the shadow
tint `#182130` against grey `#242424`).

`wm_render_set_frozen(true)` gates those ticks for measurement and cut the disagreement (0-2 frames
per 10 s run instead of every frame), but it is a clamp, not the fix: other compose paths still
consume one-shot state. **SLERM-2048** owns the real change -- tick in the loop, not in the painter --
with a gate that composes the same state twice and demands byte-identical frames.

### The gate I wrote for this could not fail

"Compose twice, demand byte-identical frames" PASSES on the unfixed tree -- at 256x256, at 1024x768, and
with a window mid-close. The ticks are wall-clock based, so two composes inside the same millisecond
produce the same pixels; the harness never spans a tick. It was reverted instead of shipped green.

The property that is actually wrong is not "same pixels twice" (a pure renderer still reads the clock,
and reading it twice at different times must give different frames). It is **"a compose mutates
nothing"** -- so the gate has to diff the animation state itself before and after a compose, not the
pixels.

### The clocks moved out of the painter

`wm_render()` no longer advances anything: the bonzi, rim and slime clocks live in `wm_tick()`, called once
per frame from `desktop_tick()`. The gate is in `test_wm` and is two-sided -- the control proves the clock
moves when ticked, so the real check ("a compose leaves it alone") can fail; mutation-proven by putting
`wubu_bonzi_tick(16)` back at the top of `wm_render()` (fails) and removing it again (passes).

Cadence is unchanged, and that is measured, not assumed: with `WUBU_MOVE_PROBE=1` the frame line reports
`clock=2400ms` at `drawn=150` -- exactly 16 ms per composed frame. The observable is
`wubu_bonzi_clock_ms()`, added because three earlier gates were vacuous for want of one (see above).

Still inside the painter: `wubu_osd_tick()`, which is order-coupled to the OSD render beside it. That is
what keeps SLERM-2048 open.

### What removing the clocks from the painter bought the oracle

Measured, same binary, pinned positions:

- `WUBU_WINDOW_AT=100,300` -- **0** mismatches, 0 escapes (was 2);
- `WUBU_WINDOW_AT=250,120` -- **1** mismatch, still the window-top shadow band 1 px off
  (`dy=+1` best, 2.33 vs 4.80 at `dy=0`; colours `#182231` repaint, `#242424` full).

And the shadow is still not the culprit, which is now known more sharply than before:
`WUBU_NO_SHADOW=1` makes it **worse** (3 mismatches at both positions) -- the shadow was masking the
difference, not causing it.

The measurement freeze (`wm_render_set_frozen`) is deleted. With the clocks out of the painter it changed
nothing (1-2 with, 1-2 without), and a switch that switches nothing is dead weight in a tree that already
has too many.

### The last mutator in the painter was the OSD fade

`wubu_osd_tick()` sat inside `wm_render()` next to its own render call. Deleting it from there took the
oracle to **zero mismatches and zero compose-vs-compose drift** at `WUBU_WINDOW_AT=250,120` -- the
position that had failed every run. It now ticks in `wm_tick()` with the other clocks, once per frame
just after the paint.

### How the residue was split (WUBU_VERIFY_DRIFT)

Two composes of one state compared against each other cannot be blamed on the repaint, so the drift
count says which of two different defects you are looking at. Four pinned positions, 16 s each:

- `250,120` -- 0 mismatches, 0 escapes, **0 drift**;
- `100,300`, `0,0` -- 1 mismatch, **drift present**: state still mutates between composes;
- `-40,-55` -- 1 mismatch, **drift 0**: the repaint itself disagrees.

That is two defects named instead of one blurred number. `esc=0` holds at all four positions.

### A hypothesis that its own instrument killed

The residue looked like the companion -- an animated save-under layer, which the escape oracle already
excludes. So the inside oracle was taught to skip that rect **and to say how many pixels it skipped**.
Every run printed `buddy layer skipped: 0 px`: no such layer exists in the hosted paint path, so the
exclusion was dead code and was removed rather than left as decoration.

What the residue actually is, measured at two positions, both at the **bottom** of the window:

- `-40,-55`: bbox `40,684..935,694`, 1806 px, an 11 px bar with rounded ends clustering at x 12-17 and
  902-907;
- `100,300`: bbox `18,809..1117,996`, 2231 px, 187 px tall, the window's bottom strip.

The colours alternate `0x242424` / `0x3a3a3a` between adjacent columns, so this is a **horizontal phase
difference of two pixels** in something periodic, not a missing paint. The next probe is a painter that
derives a repeating pattern's phase from the loop's start coordinate -- which a clip changes.

### Closed: the last disagreement was the oracle, not the painter

The residue was a rounded-corner staircase plus a 3D frame border whose left end had moved a few px.
That is `draw_window` recomputing the drawn height from the wall clock on every compose
(`wm_window_render_h`) while a window is inside its open/close animation: two composes of one state
cannot agree, and the corner arc and border end move with the height.

The verifier now refuses a verdict while a window animates -- and says how many frames it refused, so a
guard cannot silently swallow the whole oracle. Measured: **1 refused of 149**.

With that, four pinned positions (`250,120`, `100,300`, `0,0`, `-40,-55`; `WUBU_MOVE_PROBE` driving
>=50 moves each) report **esc=0** and **inside-mismatch 0**, and the scissored repaint measures
**8.98 ms against 9.47 ms** for the full redraw with the oracle off.

Region repaint is therefore **on by default**. `WUBU_REGION_REPAINT=0` forces the full redraw back. The
scissor itself stays gated by `test_vbe_clip` (6/6, both directions, mutation-proven).

### The clock-read gate worked; the fix did not

The painter still reads the wall clock in one place: `draw_window` asks `wm_window_render_h()` for the
open/close animation height. That is the same class of defect as the ticks, so it got the same treatment:
a gate first.

The invariant is countable, which is why the gate is real: `wm_clock_ms()` counts its own reads, and the
test asserts **compose: zero reads, tick: more**. It went red for the right reason (control passed, the
compose check failed), then the fix cached the drawn height once per frame in `wm_tick()` as `paint_h`.
The gate went green and was mutation-proven -- re-inserting `wm_window_render_h()` in `draw_window` fails
it again.

Then the incremental-repaint oracle reported **one mismatch at all four pinned positions** (2037 px at
`250,120` over `248,838..1265,866`; 1782 px at `-40,-55`) on a tree that otherwise reports **zero**.

An unexplained regression on the metric just closed is not shippable. The field, the tick cache, the gate
and the counter were all reverted, and the tree re-measured back to `mism=0 esc=0 skip=1`. The next probe
is an instrument, not a guess: print `paint_h` at the repaint and at the reference inside one frame --
for the 2037 px band to make sense the two must differ by exactly one tick's worth of animation.

### The height was never the difference

A stage marker (repaint vs verification reference) plus a print of the height each paint uses settled the
question in one run: `render_h == paint_h == w->h` at **both** stages, 840 and 672 for the two windows.
The height is identical inside a frame.

The band that the per-frame cache produced (2037 then 2159 px, same shape) is therefore not a height
defect -- and it is **intermittent**: the same patched binary reported `mism=0` on one run and `mism=1`
on the next, same bbox shape. That intermittency is the real defect: part of the verification cycle still
compares across a tick.

So the next step is not the painter. It is to make the reference identical **by construction** -- compose
it from a snapshot of the frame state the repaint used, instead of re-reading live WM state. Only then is
a per-frame height cache testable rather than flaky, and only then can "a compose reads the clock zero
times" be held as an invariant instead of a coin flip.

### The cursor was the last thing the painter moved

`g_dwm.cursor_x/y` were eased toward the input target **inside `wm_render()`**, so composing a frame moved
the pointer. Any second compose of the same state therefore drew a different cursor -- screenshots,
thumbnails and the incremental verifier all compose again.

The ease now runs in `wm_tick()`, gated two-sided: *control: a tick eases the cursor toward the input
target*, *check: a compose leaves it where it was*. Mutation-proven by putting the ease back in the
painter (the check fails, the control still passes) and restoring it (`test_wm` 84/89, 0 failed). The gate
involves no wall clock -- the ease is a fixed fraction per frame -- so it cannot go vacuous the way a
"two composes within one millisecond agree" test did.

Measured after the move: oracle `mism=0 esc=0` at `250,120` and `-40,-55`; desktop `8.63 ms` (was 8.98).
