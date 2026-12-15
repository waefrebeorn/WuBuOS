#!/usr/bin/env python3
"""Self-contained plain-assert test for tools/engines_count.py.

Run: python3 tools/test_engines_count.py
Exits 0 on success, non-zero on failure.
"""
import json
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
TOOL = ROOT / "tools" / "engines_count.py"


def run(*args):
    return subprocess.run(
        [sys.executable, str(TOOL), *args],
        capture_output=True,
        text=True,
        cwd=ROOT,
    )


def main():
    # 1. --json: exit 0 and output is a JSON object with integer total and buckets summing to total
    r = run("--json")
    assert r.returncode == 0, f"--json: expected exit 0, got {r.returncode}\n{r.stdout}\n{r.stderr}"
    data = json.loads(r.stdout)
    assert isinstance(data, dict), f"--json: expected a JSON object, got {type(data).__name__}"
    assert "total" in data, f"--json: missing 'total' key\n{r.stdout}"
    assert isinstance(data["total"], int) and not isinstance(data["total"], bool), (
        f"--json: 'total' is not an integer: {data['total']!r}"
    )
    assert "buckets" in data, f"--json: missing 'buckets' key\n{r.stdout}"
    buckets = data["buckets"]
    assert isinstance(buckets, dict), f"--json: 'buckets' is not an object: {type(buckets).__name__}"
    for k, v in buckets.items():
        assert isinstance(v, int) and not isinstance(v, bool), (
            f"--json: bucket {k!r} is not an integer: {v!r}"
        )
    assert sum(buckets.values()) == data["total"], (
        f"--json: buckets sum {sum(buckets.values())} != total {data['total']}"
    )

    # 2. default (table): exits 0 and prints something
    r = run()
    assert r.returncode == 0, f"default: expected exit 0, got {r.returncode}\n{r.stdout}\n{r.stderr}"
    assert r.stdout.strip(), "default: empty output"

    print("ALL PASS")
    return 0


if __name__ == "__main__":
    sys.exit(main())
