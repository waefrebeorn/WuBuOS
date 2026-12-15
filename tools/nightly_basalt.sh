#!/bin/bash
# Nightly Atomic IQ4_XS 512k-capable harness row + 524k ctx test + commit (local).
set -u
LOG=/tmp/nightly_basalt.log
{
  echo "=== $(date -u +%FT%TZ) nightly Basalt Qwen4 ==="
  /usr/bin/python3 /home/wubu/wubuos/tools/engine_harness.py --tag nightly-atomic-512k --base-url http://127.0.0.1:8084/v1
  cd /home/wubu/wubuos || exit 1
  /usr/bin/python3 tools/engine_ctx_test.py http://127.0.0.1:8084/v1 nightly-atomic-524k 524288 8
  git add docs/bench-results/harness.jsonl
  git commit -q -m "bench: nightly Atomic IQ4_XS 512k-capable row" || true
  git pull -q --rebase origin main 2>/dev/null || true
  git push -q origin main 2>/dev/null || true
} >> "$LOG" 2>&1
