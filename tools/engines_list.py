#!/usr/bin/env python3
"""engines_list.py -- print the engine build manifest as a table.
Reads /home/wubu/opt/engines/MANIFEST.tsv (repo, commit, MB, path) and prints
a pretty table by default; --json prints a single-line JSON array.
Stdlib only, no network.
Usage: python3 tools/engines_list.py [--json] [--version]
"""
import argparse
import json
import sys
from pathlib import Path

MANIFEST = Path("/home/wubu/opt/engines/MANIFEST.tsv")
VERSION = "1.0"

def load_manifest(path):
    rows = []
    with path.open(encoding="utf-8") as fh:
        header = fh.readline().strip().split("\t")
        for line in fh:
            line = line.strip()
            if not line:
                continue
            parts = line.split("\t")
            if len(parts) < 4:
                continue
            rows.append({
                "repo": parts[0],
                "commit": parts[1],
                "MB": parts[2],
                "path": parts[3],
            })
    return rows

def pretty(rows):
    cols = ["repo", "commit", "MB", "path"]
    widths = {c: max(len(c), max((len(r[c]) for r in rows), default=0)) for c in cols}
    header = "  ".join(c.upper().ljust(widths[c]) for c in cols)
    sep = "  ".join("-" * widths[c] for c in cols)
    print(header)
    print(sep)
    for r in rows:
        print("  ".join(r[c].ljust(widths[c]) for c in cols))
    print(f"\n{len(rows)} engines")

def main():
    ap = argparse.ArgumentParser(description="Print the engine build manifest as a table.")
    ap.add_argument("--json", action="store_true", help="print a single-line JSON array")
    ap.add_argument("--version", action="store_true",
                    help="print tool name, version and manifest entry count")
    args = ap.parse_args()
    if not MANIFEST.exists():
        print(f"error: manifest not found: {MANIFEST}", file=sys.stderr)
        sys.exit(1)
    rows = load_manifest(MANIFEST)
    if args.version:
        print(f"engines_list {VERSION} ({len(rows)} manifest entries)")
        return
    if args.json:
        print(json.dumps(rows, separators=(",", ":")))
    else:
        pretty(rows)

if __name__ == "__main__":
    main()
