# Swarm-dev design philosophy (correction, 2026-12-15)

## Principles

1. Delivery over benchmarking: measure only what changes a decision. A/B trivia stops
   when the delivery loop works.
2. Verified work over speed: a task is done when its verify passes on main and a smoke
   passes — not when a patch exists.
3. Automation over coordination: queue -> pre-flight -> run -> verify -> apply/commit
   -> report, with retry/failover. The coordinator, not a human per wave.
4. Real usage over synthetic: validate with Hermes2 tool loops / multi-turn, not
   scripted codes.
5. Review gate for irreversible/destructive actions: no auto-merge of anything that
   deletes, overwrites outside owned paths, or needs judgment; coordinator review.
6. Explicit non-claims: voids and unresolved items stay visible (see SWARM-GAP-CHECK).
7. Failover and retry: a failed task retries on the other engine, then escalates.
8. One-slot awareness: the 512k API serializes prefill; concurrency 2-3, share prefixes.

## The loop

- Queue: JSON {name, prompt, owned, verify} (tools/swarm-tasks*.json).
- Runner: swarm_worktrees.py — worktree per task, pre-flight verify on the pristine
  tree (PASS => PREFLIGHT_FAIL, skip), Hermes2 oneshot worker (file edits only),
  verify, patch, ledger row; empty patch => verify_exit 1.
- Coordinator: tools/swarm_coordinate.py — apply green non-empty patches, syntax-check
  touched files, commit, report; skip/void rows logged with reasons.
- Review: coordinator (me/Hermes2) reviews applied diffs; irreversible actions need
  explicit approval.
- Acceptance for a swarm-dev wave: >=1 green task, non-empty patch, verify 0, smoke
  pass, committed; void/failed tasks reported, never counted as done.

## What this changes

- No more ad-hoc A/B waves until the coordinator is exercised on real dev tasks.
- Real Hermes2 tool-loop validation on 8084 before trusting "swarm for Hermes2".
- Repeats for key claims; pinned prefix via raw Strata/research_run.py; nightly cron
  observed.
