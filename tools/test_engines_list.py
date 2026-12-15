#!/usr/bin/env python3
"""Self-contained gate for tools/engines_list.py -- plain asserts, no pytest.

Runs the real script as a subprocess (stdlib only, no network):
  1. --json mode: output parses as a non-empty JSON list; every entry is a
     dict with string keys repo/commit/MB/path; MB is numeric.
  2. default pretty mode: exits 0 and prints a header line naming the columns.

Exit 0 = ALL PASS; any failure raises AssertionError with a diagnostic.
"""
import json
import math
import os
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
SCRIPT = os.path.join(HERE, "engines_list.py")
KEYS = ("repo", "commit", "MB", "path")


def run(args):
    """Run engines_list.py with args; return CompletedProcess (text mode)."""
    assert os.path.exists(SCRIPT), f"missing script: {SCRIPT}"
    return subprocess.run(
        [sys.executable, SCRIPT] + args,
        capture_output=True, text=True, timeout=60,
    )


def load_json(text):
    try:
        return json.loads(text)
    except ValueError as e:
        raise AssertionError(
            f"--json output is not valid JSON: {e}\n"
            f"first 200 chars: {text[:200]!r}"
        ) from e


# --- 1. --json mode ---------------------------------------------------------
p = run(["--json"])
assert p.returncode == 0, (
    f"--json exited {p.returncode}; stderr: {p.stderr.strip()!r}"
)
rows = load_json(p.stdout)
assert isinstance(rows, list), f"--json parsed to {type(rows).__name__}, want list"
assert len(rows) > 0, "--json parsed to an empty list"

for i, row in enumerate(rows):
    assert isinstance(row, dict), \
        f"entry {i} is {type(row).__name__}, want dict: {row!r}"
    for k in KEYS:
        assert k in row, f"entry {i} missing key {k!r}: {row!r}"
        assert isinstance(row[k], str), (
            f"entry {i} key {k!r} is {type(row[k]).__name__}, want str: {row!r}"
        )
    try:
        mb = float(row["MB"])
    except ValueError:
        raise AssertionError(
            f"entry {i} (repo={row['repo']!r}) MB is not numeric: {row['MB']!r}"
        )
    assert math.isfinite(mb), (
        f"entry {i} (repo={row['repo']!r}) MB is not finite: {row['MB']!r}"
    )

# --- 2. default pretty mode -------------------------------------------------
p = run([])
assert p.returncode == 0, (
    f"pretty mode exited {p.returncode}; stderr: {p.stderr.strip()!r}"
)
lines = p.stdout.splitlines()
assert lines, "pretty mode printed no output"
header = lines[0]
for col in ("REPO", "COMMIT", "MB", "PATH"):
    assert col in header, f"pretty header missing {col!r}: {header!r}"

print(f"test_engines_list: ALL PASS ({len(rows)} engines)")
