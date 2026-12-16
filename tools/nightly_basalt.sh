#!/bin/bash
# Nightly Atomic IQ4_XS 512k-capable harness row + 524k ctx test + commit (local).
# --dry-run: print the nightly steps that would run and exit 0; run nothing heavy.
set -u

DRY_RUN=0
for arg in "$@"; do
  if [ "$arg" = "--dry-run" ]; then
    DRY_RUN=1
  fi
done

if [ "$DRY_RUN" = 1 ]; then
  echo "[dry-run] nightly Basalt Qwen4: steps that would run (nothing executed):"
  echo "[dry-run] 1. harness row:"
  echo "[dry-run]   /usr/bin/python3 /home/wubu/wubuos/tools/engine_harness.py --tag nightly-atomic-512k --base-url http://127.0.0.1:8084/v1"
  echo "[dry-run] 2. 524k ctx test (cwd /home/wubu/wubuos):"
  echo "[dry-run]   /usr/bin/python3 tools/engine_ctx_test.py http://127.0.0.1:8084/v1 nightly-atomic-524k 524288 8"
  echo "[dry-run] 3. agentic smoke:"
  echo "[dry-run]   /usr/bin/python3 tools/engine_agentic_session_test.py --base-url http://127.0.0.1:8084/v1 --tag nightly-agentic-smoke --a-tokens 20000 --b-tokens 10000 --out docs/bench-results/agentic-session.jsonl"
  echo "[dry-run] then: git add/commit/push of docs/bench-results/harness.jsonl + agentic-session.jsonl"
  exit 0
fi

LOCK=/tmp/nightly_basalt.lock
exec 9>"$LOCK"
if ! flock -n 9; then
  echo "$(date -u +%FT%TZ) nightly Basalt already running; exiting" >&2
  exit 0
fi
LOG=/tmp/nightly_basalt.log
{
  echo "=== $(date -u +%FT%TZ) nightly Basalt Qwen4 ==="
  /usr/bin/python3 /home/wubu/wubuos/tools/engine_harness.py --tag nightly-atomic-512k --base-url http://127.0.0.1:8084/v1
  cd /home/wubu/wubuos || exit 1
  /usr/bin/python3 tools/engine_ctx_test.py http://127.0.0.1:8084/v1 nightly-atomic-524k 524288 8
  /usr/bin/python3 tools/engine_agentic_session_test.py --base-url http://127.0.0.1:8084/v1
    --tag nightly-agentic-smoke --a-tokens 20000 --b-tokens 10000
    --out docs/bench-results/agentic-session.jsonl
  git add docs/bench-results/harness.jsonl docs/bench-results/agentic-session.jsonl
  git commit -q -m "bench: nightly Atomic IQ4_XS rows + agentic smoke" || true
  git pull -q --rebase origin main 2>/dev/null || true
  git push -q origin main 2>/dev/null || true
} >> "$LOG" 2>&1
