#!/usr/bin/env python3
"""Self-contained plain-assert test for tools/engine_matrix.py (no pytest).

Checks:
  1. `engine_matrix.py --csv` exits 0
  2. its first output line contains 'engine_tag' (the CSV header)

Run: python3 tools/test_engine_matrix.py
Exits 0 on success, non-zero on failure.
"""
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
TOOL = ROOT / "tools" / "engine_matrix.py"


def run(*args):
    return subprocess.run(
        [sys.executable, str(TOOL), *args],
        capture_output=True,
        text=True,
        cwd=ROOT,
    )


def main():
    # --csv: exit 0 and a header line containing 'engine_tag'
    r = run("--csv")
    assert r.returncode == 0, (
        f"--csv: expected exit 0, got {r.returncode}\n{r.stdout}\n{r.stderr}"
    )
    lines = r.stdout.splitlines()
    assert lines, f"--csv: empty output\n{r.stderr}"
    assert "engine_tag" in lines[0], (
        f"--csv: first line does not contain 'engine_tag': {lines[0]!r}"
    )

    print("ALL PASS")
    return 0


if __name__ == "__main__":
    sys.exit(main())