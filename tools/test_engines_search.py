#!/usr/bin/env python3
"""Self-contained plain-assert test for tools/engines_search.py.

Run: python3 tools/test_engines_search.py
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
    # 1. --grep seppia: exit 0 and output contains 'seppia'
    r = run("--grep", "seppia")
    assert r.returncode == 0, f"--grep seppia: expected exit 0, got {r.returncode}\n{r.stdout}\n{r.stderr}"
    assert "seppia" in r.stdout, f"--grep seppia: output missing 'seppia'\n{r.stdout}"

    # 2. --json --grep seppia: exit 0 and output is a JSON array
    r = run("--json", "--grep", "seppia")
    assert r.returncode == 0, f"--json: expected exit 0, got {r.returncode}\n{r.stdout}\n{r.stderr}"
    data = json.loads(r.stdout)
    assert isinstance(data, list), f"--json: expected a JSON array, got {type(data).__name__}"

    # 3. --grep zzz-no-match: exit 1
    r = run("--grep", "zzz-no-match")
    assert r.returncode == 1, f"--grep zzz-no-match: expected exit 1, got {r.returncode}\n{r.stdout}\n{r.stderr}"

    print("ALL PASS")
    return 0


if __name__ == "__main__":
    sys.exit(main())
