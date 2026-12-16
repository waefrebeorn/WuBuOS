#!/bin/bash
# Nightly Basalt Qwen4: harness row + agentic smoke on 8088 (Basalt 512k + DFlash2,
# the primary live endpoint); 524k ctx test stays on 8084 (Atomic engine); commit after.
# The 524k step is reachability-guarded: 8084 Atomic is the stopped fallback while
# 8088 Basalt is primary, so when 8084 is down the nightly logs
# 'SKIP 524k (8084 Atomic fallback not reachable)', still runs the 8088 parts, and
# exits 0 when they succeed.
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
  echo "[dry-run]   /usr/bin/python3 /home/wubu/wubuos/tools/engine_harness.py --tag nightly-atomic-512k --base-url http://127.0.0.1:8088/v1"
  echo "[dry-run] 2. 524k ctx test (cwd /home/wubu/wubuos; stays on 8084 Atomic engine - 8 GB VRAM cannot co-reside the 8084 Atomic and 8088 Basalt engines):"
  echo "[dry-run]   /usr/bin/python3 tools/engine_ctx_test.py http://127.0.0.1:8084/v1 nightly-atomic-524k 524288 8"
  echo "[dry-run]   (guarded: skipped with a 'SKIP 524k' log line when 8084 Atomic is not reachable; the 8088 parts still run)"
  echo "[dry-run] 3. agentic smoke:"
  echo "[dry-run]   /usr/bin/python3 tools/engine_agentic_session_test.py --base-url http://127.0.0.1:8088/v1 --tag nightly-agentic-smoke --a-tokens 20000 --b-tokens 10000 --out docs/bench-results/agentic-session.jsonl"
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
  HARNESS_RC=0; CTX_RC=0; SMOKE_RC=0
  /usr/bin/python3 /home/wubu/wubuos/tools/engine_harness.py --tag nightly-atomic-512k --base-url http://127.0.0.1:8088/v1
  HARNESS_RC=$?
  cd /home/wubu/wubuos || exit 1
  # 524k ctx test stays on 8084: it needs the 8084 Atomic engine
  # (co-residency with the 8088 Basalt engine is impossible on 8 GB VRAM).
  # Reachability guard: 8084 Atomic is the stopped fallback while 8088 Basalt
  # is primary, so an unreachable 8084 must SKIP the 524k test (logging it),
  # not hard-fail the nightly -- the 8088 harness/smoke still run.
  if curl -sf --max-time 10 http://127.0.0.1:8084/v1/models >/dev/null 2>&1; then
    /usr/bin/python3 tools/engine_ctx_test.py http://127.0.0.1:8084/v1 nightly-atomic-524k 524288 8
    CTX_RC=$?
  else
    echo "$(date -u +%FT%TZ) SKIP 524k (8084 Atomic fallback not reachable)"
  fi
  /usr/bin/python3 tools/engine_agentic_session_test.py --base-url http://127.0.0.1:8088/v1 \
    --tag nightly-agentic-smoke --a-tokens 20000 --b-tokens 10000 \
    --out docs/bench-results/agentic-session.jsonl
  SMOKE_RC=$?
  git add docs/bench-results/harness.jsonl docs/bench-results/agentic-session.jsonl
  git commit -q -m "bench: nightly Atomic IQ4_XS rows + agentic smoke" || true
  git pull -q --rebase origin main 2>/dev/null || true
  git push -q origin main 2>/dev/null || true
  # Nightly status: the 8088 parts (harness + smoke) gate the exit code; the 8084
  # 524k step is optional (skipped when Atomic is down) and never fails the nightly.
  echo "$(date -u +%FT%TZ) nightly Basalt rc: harness=$HARNESS_RC ctx=$CTX_RC smoke=$SMOKE_RC"
  if [ "$HARNESS_RC" -ne 0 ] || [ "$SMOKE_RC" -ne 0 ]; then
    exit 1
  fi
  exit 0
} >> "$LOG" 2>&1
