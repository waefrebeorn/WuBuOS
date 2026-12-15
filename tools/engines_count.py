#!/usr/bin/env python3
"""Count engines by MB bucket from /home/wubu/opt/engines/MANIFEST.tsv."""
import argparse
import json
import sys

MANIFEST = "/home/wubu/opt/engines/MANIFEST.tsv"

BUCKETS = [("<20", 0, 20), ("20-50", 20, 50), ("50-100", 50, 100), ("100+", 100, None)]


def bucket_of(mb):
    for name, lo, hi in BUCKETS:
        if mb >= lo and (hi is None or mb < hi):
            return name
    return "100+"


def main():
    ap = argparse.ArgumentParser(description="Count engines by MB bucket.")
    ap.add_argument("--json", action="store_true", help="print single-line JSON")
    args = ap.parse_args()

    counts = {name: 0 for name, _, _ in BUCKETS}
    total = 0
    with open(MANIFEST, "r", encoding="utf-8") as f:
        lines = f.read().splitlines()
    for line in lines[1:]:
        line = line.strip()
        if not line:
            continue
        parts = line.split("\t")
        if len(parts) < 3:
            continue
        try:
            mb = float(parts[2])
        except ValueError:
            continue
        counts[bucket_of(mb)] += 1
        total += 1

    if args.json:
        print(json.dumps({"total": total, "buckets": counts}))
        return

    print("Bucket\tCount")
    for name, _, _ in BUCKETS:
        print(f"{name}\t{counts[name]}")
    print(f"total\t{total}")


if __name__ == "__main__":
    main()
