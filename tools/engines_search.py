#!/usr/bin/env python3
"""Filter /home/wubu/opt/engines/MANIFEST.tsv by a --grep PATTERN substring."""
import argparse
import json
import sys

MANIFEST = "/home/wubu/opt/engines/MANIFEST.tsv"


def load_entries():
    entries = []
    with open(MANIFEST, "r", encoding="utf-8") as f:
        header = f.readline().strip().split("\t")
        for line in f:
            line = line.strip("\n")
            if not line:
                continue
            parts = line.split("\t")
            if len(parts) < 4:
                continue
            repo, commit, mb, path = parts[0], parts[1], parts[2], parts[3]
            entries.append({"repo": repo, "commit": commit, "MB": mb, "path": path})
    return entries


def main():
    ap = argparse.ArgumentParser(description="Filter engines manifest by substring.")
    ap.add_argument("--grep", required=True, help="substring to match (case-insensitive? no: substring)")
    ap.add_argument("--json", action="store_true", help="print single-line JSON array")
    args = ap.parse_args()

    entries = load_entries()
    matches = [e for e in entries if args.grep in e["repo"] or args.grep in e["commit"] or args.grep in e["path"] or args.grep in e["MB"]]

    if args.json:
        print(json.dumps(matches))
    else:
        if matches:
            headers = ["repo", "commit", "MB", "path"]
            widths = [len(h) for h in headers]
            for e in matches:
                row = [e["repo"], e["commit"], e["MB"], e["path"]]
                for i, cell in enumerate(row):
                    widths[i] = max(widths[i], len(cell))
            print("\t".join(h.ljust(widths[i]) for i, h in enumerate(headers)))
            print("\t".join("-" * widths[i] for i in range(len(headers))))
            for e in matches:
                row = [e["repo"], e["commit"], e["MB"], e["path"]]
                print("\t".join(cell.ljust(widths[i]) for i, cell in enumerate(row)))
        else:
            print("(no matches)")

    sys.exit(0 if matches else 1)


if __name__ == "__main__":
    main()
