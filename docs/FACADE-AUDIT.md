# Facade audit: where the OS is not real yet

Measured on branch `main` at the commit that introduced `tools/facade_audit.py`. Counts below are
produced by the commands named beside them; a number without a command is a claim, not evidence.

## Headline

The shell is not a fake: windows, files, terminals and menus are backed by real code. What is fake is
the **edges** — the controls that promise a capability and then call a null pointer, write a status
line, or store a preference nobody reads. Those are invisible to a screenshot and invisible to a test
that only asserts "no crash", which is why they accumulated.

## 1. Buttons that did nothing (FIXED)

`nm src/hosted/wubu` reported the launcher symbols of two desktop entries as **`w` (weak undefined)**:
`launch_vws_designer` and `launch_wet_applet`. Both had complete implementations
(`src/apps/vws_designer.c`, `src/apps/wet_applet.c`) that were compiled into **their own tests only**
— never into `GUI_OBJS`. Clicking "VWS Designer" or "WET Applet" called through an `if (fn)` guard
that was false forever, so the click did nothing and no error was printed.

Fixed by linking them and their real dependencies (`vws_lua.c`, `vws_form.c`, `vws_templates.c`,
`vws_emit.c`, `vws_load.c`) into the product object list. `tools/facade_audit.py` now fails when any
of the 29 registry entries has a launcher that is weak-undefined or absent in the shipped binary.

## 2. Settings controls that change nothing (OPEN: SLERM-2042)

`tools/facade_audit.py` compares every field of the settings structs against code outside
`wubu_settings*.c`. **27 fields have no consumer**; 3 of those are data, not controls, leaving **24
user-facing knobs that are stored, parsed back, and read by nothing**:

- input: `repeat_rate`, `repeat_delay`, `double_click_time`, `natural_scroll`, `scroll_lines`,
  `scroll_tick_lines`, `left_handed`, `mouse_keys`, `sticky_keys`, `slow_keys`, `bounce_keys`,
  `capslock_ctrl`, `compose_key`, `numlock_on`
- accessibility: `screen_reader`, `screen_magnifier`, `reduce_animations`
- display: `fractional_scaling`, `mirror_displays`
- history/theme/fonts: `remember_history`, `remember_recent`, `use_custom_colors`, `monospace_size`
- (`location_services` also has no consumer but is a privacy store, not a UI control)

This is the settings-shaped version of the same lie: the JSON round-trips perfectly, so a gate that
tests serialisation passes, while the machine behaves exactly as before.

## 3. Actions that pretended (FIXED: SLERM-2043)

- `explorer_rename()` renamed the selected file to `name_renamed` on click ("for now, append
  _renamed to demonstrate") — destructive: the user asked for an edit and got a suffix. **Now** an
  inline field (`src/gui/explorer_rename.c`): seeded with the current name and selected, Enter
  applies exactly what was typed through the guest store's own rename, Esc leaves the file alone,
  and an empty / duplicate / path-separator name keeps the field open with the reason on screen.
- `explorer_show_properties()` printed "Properties: name (size)" into the **status bar**. **Now** a
  real dialog (`src/gui/explorer_props.c`) with type, size, modified, created and the full path,
  centred in its window at every resolution, dismissed by Enter, Esc or a click.
- `wubu_settings_get_cursor_size()` still returns the literal `24`; the stored preference is ignored.

### What driving it on a real desktop found (four defects a unit test could not)

1. **F2 was unreachable in the shipped app.** The explorer compared `0xE03B` while
   `input_scancode_to_key()` delivers the Set-1 code `0x3C`; F3/F4/F5 were equally fictional, and
   `control_panel_ai/programs/people` used `0xE034` for F5 and `regedit` `0xE035` for F2. Fixed by
   `include/wubu_keys.h` as the single owner, and `facade_audit` now fails any line that names a
   function key and compares a literal the keymap never produces.
2. **The field drew an empty box.** `vbe_ellipsize(text, w, text, cap)` clears its output before
   measuring its input, so one buffer in and out erased the name. A render assertion (ink 81183 vs
   9198, failing at 9198 vs 9198) now pins it.
3. **The dialog was wired into a renderer the product does not use.** `explorer_render()` is the
   standalone renderer the tests drive; the shipped window paints through `app_explorer_draw()`.
   The product path now paints dialogs last, and the test drives `app_explorer_draw()` and requires
   the dialog's rect to CHANGE between frames (0/30820 with the call removed, 1378/30820 with it).
4. **Dismissing on the click's release closed the dialog the click had just opened.** Modal mouse
   handling now acts on the press only.

The test double was a facade too: `styxfs_rename()` in `explorer_test_stub.c` answered success
without moving anything, so a rename test could have passed with no rename. It now renames in the
guest store. `styxfs_remove()` and `styxfs_open()` remain success-answering stubs.

## 4. The stub surface, counted

| class | count | command |
|---|---|---|
| stub / "not implemented" / placeholder mentions | 642 | `grep -rn -iE 'not implemented\|unimplemented\|stub\|placeholder\|coming soon' src --include=*.c \| grep -v _test` |
| TODO / FIXME / XXX | 502 | `grep -rn -E 'TODO\|FIXME\|XXX' src --include=*.c \| grep -v _test` |
| weak symbols | 395 | `grep -rn '__attribute__((weak))' src --include=*.c` |
| `#if 0` blocks | 101 | `grep -rn '#if 0' src --include=*.c` |
| function bodies with no statements | 218 | `tools/facade_audit.py` companion scan |

Weak linkage deserves the emphasis: it is the mechanism that turns a missing module into a silent
no-op instead of a link error. That is the right tool for optional backends (`vbe_set_text_scale`
when VBE is absent) and the wrong tool for required features, because the failure has no symptom.

## 5. What the gates now enforce

- `test_facade_audit` (`tools/facade_audit.py`) is in the critical-runtime tier. It fails for a
  dead launcher, for a knob without a consumer, for a **function key compared against a code the
  keymap never produces**, and for a **stale allowlist entry** — an excuse that starts passing is
  itself a failure, so the list can only shrink.
- Mutation-proven: deleting an allowlisted knob fails as a new finding; listing a live launcher
  (Notepad) as dead fails as stale; restoring `0xE034` for F5 fails as a wrong key code.

## 6. Honest limits of this audit

- "Has a consumer" is a text search for the field name, not a proof the consumer uses it correctly.
- Empty function bodies counted by brace inspection can include legitimate no-op hooks
  (allocator frees on a static arena).
- The audit covers the shell and settings. The kernel's syscall table, the WSL/VSL bridge and the
  .wet applet surface are not covered by these two checks and need their own contracts.

## 7. Process hygiene and idle cost (measured on the shipped binary)

`ps` on this box: **zero zombie processes, one desktop instance, no stray test binaries** — the
shell does reap host-launched children (`desktop_tick()` calls `waitpid(WNOHANG)` per launched pid).
What it did have was an expensive idle: the compositor repaints the full desktop at a fixed rate
whether or not anything moved.

| measurement | value |
|---|---|
| idle CPU at `WUBU_FPS_IDLE=30` | 28.8% of a core |
| at 15 (the new default) | 12.5% (14.8% including startup) |
| at 8 | 12.9% — a floor, so frame rate is not the only cost |
| frame cost, `WUBU_RENDER_PROBE=2` | background 1.84 ms, icons+windows 6.94 ms (window content 5.34, shadow 0.98), taskbar 0.10, overlays 0.06 |

The idle default now sits on the measured knee (15 fps) because the frame wait is an **event wait**
on the display connection: an X event wakes the loop immediately, so a lower repaint rate costs no
input latency. The remaining ~9 ms of window content per frame is SLERM-2044 (damage-driven repaint),
which is the only way to reach a truly idle desktop; lowering the frame rate further does not.
