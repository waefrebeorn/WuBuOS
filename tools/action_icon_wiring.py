#!/usr/bin/env python3
"""action_icon_wiring.py -- the menus must ask for icons that exist.

The resolver gate (test_wubu_action_icons) proves the ART is complete and distinct. It cannot see whether
anyone USES it, and a menu that passes "deleta" instead of "delete" resolves to nothing and draws a blank
row -- visible only to a person looking at the screen. This gate closes that gap statically:

  * every icon name at a ctx_menu_add_item_icon call site must exist in the baked manifest;
  * the number of wired call sites must not fall below a MEASURED floor (may only rise), so "remove the
    icons to make the build quiet" is a failure, not a simplification.
"""
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
DATA = ROOT / "src/gui/icons/wubu_icons_data.h"
SHELL = ROOT / "src/gui/shell"

# Measured 2026-11-28: 14 wired menu items. This floor exists so the wiring cannot be deleted quietly.
FLOOR_CALL_SITES = 14


def manifest():
    text = DATA.read_text()
    block = re.search(r"wubu_icon_action_names\[[^\]]*\]\s*=\s*\{(.*?)\};", text, re.S)
    if not block:
        raise SystemExit("action_icon_wiring: no action manifest in %s" % DATA.name)
    return set(re.findall(r'"([^"]+)"', block.group(1)))


def call_sites():
    pat = re.compile(r'ctx_menu_add_item_icon\s*\([^;]*?"([^"]+)"\s*\)\s*;', re.S)
    out = []
    for f in sorted(SHELL.glob("*.c")):
        for m in pat.finditer(f.read_text(errors="replace")):
            line = f.read_text(errors="replace")[:m.start()].count("\n") + 1
            out.append((f.relative_to(ROOT), line, m.group(1)))
    return out


def main():
    have = manifest()
    if not have:
        print("action_icon_wiring: FAIL -- the manifest is empty")
        return 1
    sites = call_sites()
    bad = [(f, l, n) for (f, l, n) in sites if n not in have]
    for f, l, n in bad:
        print("  %s:%d asks for icon \"%s\", which has no master" % (f, l, n))
    if bad:
        print("action_icon_wiring: FAIL -- %d call site(s) request an icon that does not exist" % len(bad))
        return 1
    if len(sites) < FLOOR_CALL_SITES:
        print("action_icon_wiring: FAIL -- only %d wired menu items (floor %d); icons were removed, not fixed"
              % (len(sites), FLOOR_CALL_SITES))
        return 1
    print("action_icon_wiring: %d menu item(s) wired, every icon name exists (%d masters)"
          % (len(sites), len(have)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
