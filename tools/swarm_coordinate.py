#!/usr/bin/env python3
"""Coordinate a swarm wave: apply green, non-empty patches from the ledger,
syntax-check touched files, commit, and report. Void/failed rows are skipped
with reasons, never counted as done.

Usage:
  python3 tools/swarm_coordinate.py --names dev-a,dev-b
  python3 tools/swarm_coordinate.py --since 2026-12-15T22:00:00Z
  python3 tools/swarm_coordinate.py --names dev-a,dev-b --dry-run

--dry-run prints the plan (tasks it would apply/commit, plus skips/voids
with reasons) and changes nothing: no git apply, no commit. It always
exits 0 -- even with no tasks selected or no tasks file (ledger) present.
"""
import argparse, json, os, subprocess, sys

REPO = "/home/wubu/wubuos"
LEDGER = f"{REPO}/docs/bench-results/swarm-worktrees.jsonl"


def sh(cmd, cwd=REPO):
    return subprocess.run(cmd, shell=True, cwd=cwd, capture_output=True, text=True)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--names", default=None, help="comma-separated task names")
    ap.add_argument("--since", default=None, help="ISO timestamp; rows after it")
    ap.add_argument("--commit-message", default=None)
    ap.add_argument("--dry-run", action="store_true")
    a = ap.parse_args()
    dry = a.dry_run
    empty = {"dry_run": True, "rows": 0, "applied": [], "skipped": []}
    if not a.names and not a.since:
        if dry:
            print("dry-run: no tasks selected; pass --names a,b or --since <ISO ts>")
            print(json.dumps(empty, indent=1))
            return 0
        print("need --names or --since", file=sys.stderr)
        return 2
    try:
        with open(LEDGER) as fh:
            rows = [json.loads(l) for l in fh if l.strip()]
    except FileNotFoundError:
        if dry:
            print(f"dry-run: no tasks file at {LEDGER}; nothing to plan")
            print(json.dumps(empty, indent=1))
            return 0
        raise
    if a.names:
        want = {n.strip() for n in a.names.split(",")}
        rows = [r for r in rows if r.get("name") in want]
    else:
        rows = [r for r in rows if (r.get("ts") or "") > a.since]
    applied, skipped = [], []
    for r in rows:
        name = r.get("name", "?")
        ve = r.get("verify_exit")
        patch = os.path.expanduser(r.get("patch", "") or "")
        size = os.path.getsize(patch) if patch and os.path.exists(patch) else 0
        if ve != 0 or size == 0:
            vout = (r.get("verify_out") or "").strip()
            tag = "void" if vout.upper().startswith("VOID") else "skip"
            reason = f"verify_exit={ve} patch_bytes={size}"
            if dry:
                print(f"dry-run: {tag} {name} ({reason})")
            skipped.append((name, reason))
            continue
        if dry:
            msg = a.commit_message or f"swarm coordinate: {name}"
            touched = [l.split("|")[0].strip()
                       for l in (r.get("diff_stat") or "").splitlines() if "|" in l]
            print(f"dry-run: would apply+commit {name}: {size}B patch {patch}"
                  f" | files: {', '.join(touched) or '?'} | commit: {msg!r}")
            applied.append((name, "would-apply"))
            continue
        if sh(f"git apply --check {patch}").returncode != 0:
            skipped.append((name, "apply-check failed (already applied/conflict)"))
            continue
        if sh(f"git apply {patch}").returncode != 0:
            skipped.append((name, "apply failed"))
            continue
        touched = []
        for line in (r.get("diff_stat") or "").splitlines():
            if "|" in line:
                touched.append(line.split("|")[0].strip())
        bad = [f for f in touched
               if (f.endswith(".py") and sh(f"python3 -m py_compile {REPO}/{f}").returncode != 0)
               or (f.endswith(".sh") and sh(f"bash -n {REPO}/{f}").returncode != 0)]
        if bad:
            sh(f"git apply -R {patch}")
            skipped.append((name, f"syntax fail: {bad}"))
            continue
        msg = a.commit_message or f"swarm coordinate: {name}"
        c = sh(f"git add -A && git commit -q -m '{msg}'")
        applied.append((name, "applied+committed" if c.returncode == 0 else f"commit failed: {c.stderr[:120]}"))
    if dry:
        print("dry-run: plan complete; no patches applied, nothing committed")
        print(json.dumps({"dry_run": True, "rows": len(rows),
                          "applied": applied, "skipped": skipped}, indent=1))
        return 0
    print(json.dumps({"rows": len(rows), "applied": applied, "skipped": skipped}, indent=1))
    return 0 if not any("failed" in s for _, s in skipped) else 1


if __name__ == "__main__":
    sys.exit(main())
