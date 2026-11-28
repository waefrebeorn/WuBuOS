#!/usr/bin/env python3
"""facade_audit -- find the two defects that make a shell read as a facade.

1. DEAD BUTTON: an app in the desktop registry whose launcher symbol is weak-undefined (or
   absent) in the product binary. The menu entry paints, the click calls through a null
   pointer guarded by an if(), and nothing happens. The oracle is nm on the shipped binary,
   not the presence of a source file: vws_designer.c existed and compiled for a year while
   only its own test linked it.

2. KNOB WITH NO CONSUMER: a settings field that is serialised and parsed back but never read
   by any code outside the settings module. A control panel switch that round-trips perfectly
   and changes nothing is the settings-shaped version of the same lie.

Both fail in BOTH directions: a new dead button fails, and an allowlist entry that starts
passing fails (a stale excuse is how a list of "known dead" becomes permanent).

Usage: python3 tools/facade_audit.py [--binary PATH]
Exit: 0 clean, 1 findings, 2 usage/setup error.
"""

import argparse
import json
import os
import re
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ALLOW = os.path.join(ROOT, "tools", "facade_allowlist.json")


def nm_symbols(binary):
    out = subprocess.run(["nm", binary], capture_output=True, text=True)
    if out.returncode != 0:
        sys.exit(f"facade_audit: nm {binary} failed: {out.stderr.strip()[:200]}")
    defined, weak = set(), set()
    for line in out.stdout.splitlines():
        parts = line.split()
        if len(parts) < 3:
            continue
        kind, name = parts[-2], parts[-1]
        if kind in ("T", "t", "D", "d", "B", "b", "R", "r"):
            defined.add(name)
        elif kind in ("w", "v"):
            weak.add(name)
    return defined, weak


def registry_launchers():
    """name -> launcher symbol, straight out of the ONE app table."""
    src = open(os.path.join(ROOT, "src/apps/apps.c"), errors="ignore").read()
    body = src[src.index("g_app_defs[] ="):]
    body = body[:body.index("};")]
    out = {}
    for m in re.finditer(r'\{\s*"([^"]+)"\s*,\s*"[^"]*"[^,]*,\s*[^,]+,\s*[^,]+,\s*(\w+)\s*\}', body):
        out[m.group(1)] = m.group(2)
    return out


def settings_knobs(root=ROOT):
    """Field names of the settings structs, from the header that declares them."""
    hdr = open(os.path.join(root, "src/gui/wubu_settings.h"), errors="ignore").read()
    knobs = set()
    for m in re.finditer(r"struct\s*\{([^}]*)\}\s*(\w+)\s*;", hdr, re.S):
        for line in m.group(1).splitlines():
            line = line.split("/*")[0].strip()
            if not line.endswith(";"):
                continue
            decl = line[:-1].strip()
            name = decl.split()[-1].strip("*")
            if name and re.fullmatch(r"[a-z_][a-z0-9_]*", name):
                knobs.add(name)
    return knobs


def consumers(knob, root=ROOT):
    hits = []
    for dirpath, _, files in os.walk(os.path.join(root, "src")):
        if "third_party" in dirpath:
            continue
        for f in files:
            if not f.endswith(".c") or "_test" in f:
                continue
            path = os.path.join(dirpath, f)
            if os.path.basename(path).startswith("wubu_settings"):
                continue
            try:
                text = open(path, errors="ignore").read()
            except OSError:
                continue
            if re.search(r"\b%s\b" % re.escape(knob), text):
                hits.append(os.path.relpath(path, root))
    return hits


def keymap_values(root=ROOT):
    """WUBU_KEY_F<n> -> value, from the header that owns the mapping."""
    hdr = open(os.path.join(root, "include/wubu_keys.h"), errors="ignore").read()
    return {int(n): int(v, 16) for n, v in re.findall(r"#define\s+WUBU_KEY_F(\d+)\s+0x([0-9A-Fa-f]+)", hdr)}


def fkey_literal_findings(root=ROOT):
    """Lines that NAME a function key and compare a literal the keymap never produces.

    This is the class that made F2 rename and F5 refresh unreachable: the explorer compared
    0xE03B..0xE03E while the translator produces 0x3C..0x3F. A comment saying "F2" on a line with a
    key comparison is a claim about the keymap, and include/wubu_keys.h is the oracle. The check is
    LINE-scoped because the comment is often at the end of a long if(), not beside the literal.
    """
    want = keymap_values(root)
    out = []
    named = re.compile(r"/\*[^*]*\bF(\d{1,2})\b[^*]*\*/")
    lit = re.compile(r"(?:case\s+|==\s*|!=\s*)0x([0-9A-Fa-f]+)")
    for dirpath, _, files in os.walk(os.path.join(root, "src")):
        if "third_party" in dirpath:
            continue
        for f in files:
            if not f.endswith(".c") or "_test" in f:
                continue
            path = os.path.join(dirpath, f)
            for lineno, line in enumerate(open(path, errors="ignore"), 1):
                if not re.search(r"\bkey|\bkeycode|\bcase\b", line, re.I):
                    continue          # an x86 flag named after an "F" register is not a key
                m = named.search(line)
                if not m:
                    continue
                n = int(m.group(1))
                if n not in want:
                    continue
                lits = [int(x, 16) for x in lit.findall(line)]
                if not lits or want[n] in lits:
                    continue
                out.append(f"WRONG KEY CODE: {os.path.relpath(path, root)}:{lineno} compares "
                           f"0x{lits[0]:X} for F{n}, but the keymap delivers 0x{want[n]:X} "
                           f"(include/wubu_keys.h)")
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--binary", default=os.path.join(ROOT, "src/hosted/wubu"))
    args = ap.parse_args()
    if not os.path.exists(args.binary):
        sys.exit(f"facade_audit: no product binary at {args.binary}; build it first")

    defined, weak = nm_symbols(args.binary)
    allow = {"dead_launchers": {}, "knobs_without_consumer": {}}
    if os.path.exists(ALLOW):
        allow.update(json.load(open(ALLOW)))

    findings, fixed = [], []

    # -- 1. dead buttons -------------------------------------------------
    for label, sym in sorted(registry_launchers().items()):
        if sym in defined:
            if label in allow["dead_launchers"]:
                fixed.append(f"dead_launchers/{label}")
            continue
        state = "WEAK-UNDEFINED" if sym in weak else "NOT LINKED"
        if label in allow["dead_launchers"]:
            print(f"  known-dead  {label:22s} {sym:28s} {state}  ({allow['dead_launchers'][label]})")
            continue
        findings.append(f"DEAD BUTTON: registry entry '{label}' launches via {sym}(), which is {state} in {os.path.relpath(args.binary, ROOT)} -- clicking it does nothing.")

    # -- 2. knobs with no consumer ---------------------------------------
    for knob in sorted(settings_knobs()):
        users = consumers(knob)
        if users:
            if knob in allow["knobs_without_consumer"]:
                fixed.append(f"knobs_without_consumer/{knob}")
            continue
        if knob in allow["knobs_without_consumer"]:
            print(f"  known-dead  setting {knob:22s} no consumer  ({allow['knobs_without_consumer'][knob]})")
            continue
        findings.append(f"KNOB WITHOUT CONSUMER: settings field '{knob}' is serialised but read by no code outside wubu_settings*.c.")

    # -- 3. function keys compared against codes the keymap never produces ----
    for f in fkey_literal_findings():
        findings.append(f)

    for f in findings:
        print("FAIL:", f)
    for f in fixed:
        print("FAIL: stale allowlist entry", f, "-- it passes now; delete the entry")
    print(f"facade_audit: {len(findings)} finding(s), {len(fixed)} stale excuse(s), "
          f"{len(registry_launchers())} registry entries, {len(settings_knobs())} settings fields")
    return 1 if (findings or fixed) else 0


if __name__ == "__main__":
    sys.exit(main())
