#!/usr/bin/env bash
# verify_hosted_world.sh -- the gate for defect #1 in
# docs/compendium/04-roadmap/open-defects-display.md:
# "A hosted session populates no world snapshot."
#
# The Control Panel's Display page had no true values to show in a hosted
# session (and, before the plausibility checks, printed uninitialised memory
# as a display: 51325x35144). The fix is a hosted world provider installed at
# startup that fills wubu_world_snapshot() with what the session ACTUALLY
# knows -- the draw surface from vbe_draw_surface() (stride + height), the
# X11/desktop size -- and reports "not reported" (0) for anything the host
# does not expose.
#
# This gate builds and runs the provider's test (src/hosted/hosted_world_test.c),
# which drives the REAL path -- provider -> world bridge -> VBE surface ->
# Display page -- and asserts:
#   * the snapshot reports the real draw surface (stride + height from
#     vbe_draw_surface) and FOLLOWS it when the surface is retargeted;
#   * fields the host does not expose (connector, VRAM, refresh) are reported
#     as "not reported" (0) -- never fabricated;
#   * the Display page draws the real surface and "not reported", and never
#     prints uninitialised garbage or an invented refresh rate.
#
# On an UNMODIFIED tree the gate FAILS: the provider (src/hosted/hosted_world.c)
# does not exist, so the test cannot build. It passes only once the hosted world
# provider is implemented and installed at startup. There is no echo-OK path:
# the assertions run against the real code.
set -u

ROOT=$(cd "$(dirname "$0")/.." && pwd)
cd "$ROOT" || exit 1

# ── The gate's sources must exist ───────────────────────────────────────────
# On a pristine tree the provider is absent -- that IS defect #1, and this is
# where the gate fails, with the reason stated rather than a bare compile error.
missing=0
for f in src/hosted/hosted_world.c src/hosted/hosted_world.h \
         src/hosted/hosted_world_test.c \
         src/kernel/wubu_world.c src/kernel/wubu_world.h \
         src/kernel/vbe.c src/kernel/vbe.h \
         src/gui/control_panel_display.c; do
    if [ ! -f "$f" ]; then
        echo "[verify_hosted_world] FAIL: missing $f" >&2
        missing=1
    fi
done
if [ "$missing" -eq 1 ]; then
    echo "[verify_hosted_world] FAIL: the hosted world provider is not implemented" >&2
    echo "[verify_hosted_world]       (defect #1 open: a hosted session populates no world snapshot)" >&2
    exit 1
fi

# ── Build the gate ───────────────────────────────────────────────────────────
# One self-contained link of the REAL units the defect touches: the provider,
# the world bridge, the VBE surface, the hosted driver backend, the X11 screen
# size, and the Control Panel Display page. No fakes: the only stand-in is the
# audio sink the Sound applet references (unrelated to the display path; the
# tree's own test_cp_applets.c provides the identical no-op).
OUT=build/verify/hosted_world_test
mkdir -p build/verify

echo "[verify_hosted_world] building the hosted world provider gate..."
if ! gcc -O1 -g -std=c11 -D_POSIX_C_SOURCE=200809L -DWUBU_NO_LIBM \
    -Iinclude -Isrc/gui -Isrc/runtime -Isrc/kernel -Isrc/hosted -Isrc/audio -Isrc/gui/gfx -w \
    src/hosted/hosted_world_test.c \
    src/hosted/hosted_world.c \
    src/kernel/wubu_world.c \
    src/hosted/wubu_hosted_hw.c src/kernel/wubu_drm_probe.c src/kernel/wubu_thermal_read.c \
    src/kernel/vbe.c src/kernel/vbe_font.c src/kernel/input.c \
    src/hosted/hosted_input_map.c \
    src/hosted/hosted_x11_present.c src/hosted/hosted_x11_surface.c src/hosted/hosted_x11_rects.c \
    src/gui/control_panel.c src/gui/control_panel_text.c src/gui/gfx/wubu_scroll.c \
    src/gui/control_panel_display.c src/gui/control_panel_network.c src/gui/control_panel_ai.c \
    src/gui/control_panel_people.c src/gui/control_panel_programs.c src/gui/control_panel_theme.c \
    src/gui/control_panel_sound.c src/gui/control_panel_hardware.c src/gui/control_panel_firmware.c \
    src/gui/control_panel_mirror.c src/gui/control_panel_account.c src/gui/control_panel_limits.c \
    src/gui/control_panel_signin.c \
    src/runtime/wubu_mirror.c src/runtime/wubu_ai_link.c src/runtime/wubu_people.c src/runtime/wubu_pkgx.c \
    src/runtime/wubu_userinfo.c src/runtime/wubu_parental.c src/runtime/wubu_biometric.c \
    src/gui/wubu_sound.c src/runtime/wubu_firmware.c src/gui/wubu_theme.c src/runtime/wubu_palette.c \
    src/kernel/wubu_math.c src/gui/cp_test_klog.c \
    src/gui/shell/shell_text.c src/runtime/wubu_text_face.c src/runtime/wubu_text_cache.c \
    src/runtime/wubu_truetype.c src/runtime/wubu_truetype_raster.c src/runtime/wubu_utf8.c \
    src/runtime/wubu_crc32.c src/runtime/wubu_str.c \
    -o "$OUT" -lm -lX11 -lXext -ldl; then
    echo "[verify_hosted_world] FAIL: the gate did not build" >&2
    exit 1
fi

# ── Run the gate ─────────────────────────────────────────────────────────────
echo "[verify_hosted_world] running the gate..."
if "$OUT"; then
    echo "[verify_hosted_world] PASS: the hosted world snapshot reports the real surface" >&2
    echo "[verify_hosted_world]       and 'not reported' for the fields the host does not expose" >&2
    exit 0
else
    echo "[verify_hosted_world] FAIL: the hosted world snapshot is wrong (see above)" >&2
    exit 1
fi