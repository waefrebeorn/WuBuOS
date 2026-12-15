#!/usr/bin/env python3
"""Self-contained plain-assert test for tools/engines_search.py edge cases.

Run: python3 tools/test_engines_search_edges.py
Exits 0 on success, non-zero on failure.
"""
import json
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
TOOL = ROOT / "tools" / "engines_search.py"


def run(*args):
    return subprocess.run(
        [sys.executable, str(TOOL), *args],
        capture_output=True,
        text=True,
        cwd=ROOT,
    )


def main():
    # 1. --grep zzz-no-match: exit 1
    r = run("--grep", "zzz-no-match")
    assert r.returncode == 1, f"--grep zzz-no-match: expected exit 1, got {r.returncode}\n{r.stdout}\n{r.stderr}"

    # 2. --json --grep zzz-no-match: prints an empty JSON array and exits 1
    r = run("--json", "--grep", "zzz-no-match")
    assert r.returncode == 1, f"--json no-match: expected exit 1, got {r.returncode}\n{r.stdout}\n{r.stderr}"
    data = json.loads(r.stdout)
    assert isinstance(data, list), f"--json no-match: expected a JSON array, got {type(data).__name__}"
    assert data == [], f"--json no-match: expected empty array, got {data!r}"

    print("ALL PASS")
    return 0


if __name__ == "__main__":
    sys.exit(main())
