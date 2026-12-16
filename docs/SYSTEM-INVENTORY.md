# System inventory & development workflow — 2026-12-16

Fine-tooth comb of everything on the box, rated for usage/evidence/health, and one
workflow for developing across the WuBu paradigm (OS body, compiler, brain, GPU lens,
compositor, serving engines, swarm, Hermes agent).

## Rating key

- **Usage:** `IN USE` (serving/active) · `REFERENCED` (tests/benches/nightly/configs) ·
  `DORMANT` (no references found) · `STALE` (obsolete/duplicate).
- **Evidence:** `MEASURED` (bench rows) · `VERIFIED` (tests/gates pass) ·
  `DOCUMENTED` (docs only) · `NONE`.
- **Health:** `ACTIVE` (recent commits) · `FROZEN` (old last touch) · `ORPHAN` (no refs).
- **Action:** `KEEP` · `ARCHIVE` · `DELETE` (after a reference grep) · `MERGE` (proof
  branch into main) · `PRESERVE` (wip branch).

## Headline

- **wubuos** main: clean, `93a16602` (defect 1 fixed d233b6d6; defect 2 closed-by-code 2026-12-16; taskmaster register 93a16602), 3.2 G. 89 non-main branches:
  proof/wip work (`leg/*`), mostly 2026-11-20/21, a few 12-15; 37 carry
  `wip: preserve …` commits from the checkout cleanup.
- **Engines:** 43 dirs, 8.8 G total. 3 serving (`atomic-engine`, `basalt-bin`,
  `seppia-bin`); the rest are bench/research clones (TensorRT-LLM, flashinfer, MNN,
  TensorFold, RedKnot, sglang, llama.cpp, Atomic-Chat, atomic-llama-cpp-turboquant, …).
- **Models:** in use ~72 G (qwen4-basalt 33, qwen4-35b-iq4xs 30, inkling 8.8);
  referenced ~83 G (qwen4-35b IQ2_XXS 23, models/basalt 19, models/strata 14,
  drv621 15, q4ref 12 oracle); `ornith`/`mubit` deleted (unreferenced); empty pack
  dir removed.
- **Repos (~55 with .git):** core active — wubuos, wubunos (wubu-integration),
  wubulens, wubucompositor, WuBuKernel, WuBuTiling, WuBuWeb, WET, VWS, W-Code,
  WuBuHIVE; proof — wemu + 48 `wemu-leg-*` repos and `wubuos-leg-ct-ir`; archival —
  big-mac, chimera-vocal-synth, mindpalace, c11-reference-porting, wubu-f16-bits,
  wubu-register-stacking.
- **Tools:** swarm loop (`swarm_worktrees.py`, `swarm_coordinate.py`,
  `hermes2_swarm.py`), engine tests/list/search/count/health, sweeps. Stale clutter: `tools/swarm-tasks*.json` (5 repo copies) — archived to
  `/tmp/swarm-task-archive/20261216/`; live queues are `/tmp/swarm-tasks*.json`.
- **Evidence:** 10 ledgers, 194 rows; void rows marked; tool-loop and defect-1 gates
  pass. Gap check is the living unverified list.
- **Services:** 8088 up (Basalt Qwen4-35B-A3B NVFP4 + RadixArk DFlash2, 512k,
  persistent `basalt-qwen4-512k`); 8084 down (Atomic IQ4_XS fallback, service
  `atomic-512k-strata`, start on demand); 8085 down (Inkling, on demand);
  Hermes gateway + wubu_mcp; cron nightly 02:30. Only one engine runs at a
  time on the 8 GB 5050 (co-residency OOMs).
- **Hermes:** `micro_compact: true`, `protect_last_n: 50`, `threshold: 0.5`,
  aux `deepseek-v4.1-flash-1214` (1 M window, same as main — no clamp).
  `/context [all]` verified to exist (official slash-commands reference; read-only,
  local, no LLM call / prompt-cache impact).

## Core repos

| Repo | Role | Health/usage | Action |
|---|---|---|---|
| wubuos | OS body: hosted/kernel/gui/runtime, swarm tools, docs | ACTIVE, clean, 93a16602 | KEEP (main) |
| wubunos | compiler (wubu-integration branch) | ACTIVE (2026-12-08) | KEEP |
| wubuwizard | brain — lives in wubuos/src/brain (remote waefrebeorn/wubuwizard); ~/wubuwizard is an empty stale build dir | REFERENCED | KEEP (use src/brain; ignore ~/wubuwizard) |
| wubulens | GPU lens / task manager | ACTIVE-ish (2026-11-11) | KEEP |
| wubucompositor | compositor | FROZEN (2026-11-19) | KEEP (host seam) |
| WuBuKernel / WuBuTiling / WuBuWeb | kernel/tiling/web components | ACTIVE/FROZEN | KEEP (components) |
| WET / VWS | applet frameworks (submodules of wubuos) | FROZEN (2026-11-09) | KEEP (submodules) |
| W-Code | agentic IDE | ACTIVE (2026-11-25) | KEEP |
| WuBuHIVE | hive/registry | ACTIVE (2026-12-03) | KEEP |
| wemu (+48 `wemu-leg-*`) | emulation legs (proof branches; several dirty in-progress) | ACTIVE proof | PRESERVE/MERGE as gates pass |
| wubuos-leg-ct-ir | CT proof worktree/branch | FROZEN (2026-11-20) | PRESERVE |
| big-mac / chimera-vocal-synth / mindpalace / c11-reference-porting / wubu-f16-bits / wubu-register-stacking | archival/reference | FROZEN/ORPHAN | ARCHIVE (keep, not serving) |

## Engines (43 dirs, 8.8 G)

| Class | Items | Usage | Action |
|---|---|---|---|
| Serving | `atomic-engine` (630 M, 8084, IQ4_XS 512k), `basalt-bin` (324 M, NVFP4 packs), `seppia-bin` (1.4 G) | IN USE | KEEP |
| Bench/reference | sglang, TensorRT-LLM, RedKnot, TensorFold, MNN, Atomic-Chat, atomic-llama-cpp-turboquant, llama.cpp (kept, user-disliked), Strata/terminal/serve | REFERENCED (benches) | KEEP for benches; llama.cpp never default |
| Research clones | flashinfer (1.1 G), and the rest of the 43 | DORMANT for serving | ARCHIVE if space needed; keep for comparison |

Rule: never default to llama.cpp; serving is Atomic (long context) / Basalt (cold
prefill) / seppia (last); Inkling is a worker, not a serving default.

## Models

| Model | Size | Usage | Action |
|---|---|---|---|
| qwen4-basalt (NVFP4 .basalt) | 33 G | IN USE (Basalt) | KEEP |
| qwen4-35b-iq4xs (IQ4_XS) | 30 G | IN USE (Atomic 512k) | KEEP |
| inkling-2-mini (IQ2_XXS) | 8.8 G | IN USE (workers/8085) | KEEP |
| qwen4-35b (IQ2_XXS) | 23 G | REFERENCED (ctx/session tests) | KEEP |
| models/basalt | 19 G | REFERENCED (nightly/manifest/Inkling configs) | KEEP |
| models/strata | 14 G | REFERENCED (long-ctx bench) | KEEP |
| drv621 (trunk40) | 15 G | REFERENCED (long-ctx bench/assessment) | KEEP |
| q4ref | 12 G | REFERENCED (parity oracle) | KEEP |
| ornith, mubit | — | DORMANT (deleted) | DELETED |

## Tools & swarm infrastructure

- **Swarm loop (ACTIVE/VERIFIED):** queue JSON → `swarm_worktrees.py` (worktree,
  pre-flight verify on pristine — PASS ⇒ `PREFLIGHT_FAIL`, skip; Hermes2 oneshot
  worker; verify; patch; ledger) → **review** (patch + verify genuine, fails on
  main, exercises the real path) → apply → smoke → commit → clean worktree/branch.
  `swarm_coordinate.py` applies green non-empty patches and commits; review defect
  fixes manually. Void/incomplete rows are logged, never counted.
- **Engine tools (ACTIVE/VERIFIED):** `engine_harness.py`, `engine_ctx_test.py`,
  `engine_session_test.py`, `engine_agentic_session_test.py` (scripted chat — not
  tool loops), `engine_matrix.py`, `engine_longctx_bench.sh`, `engines_list/search/
  count/health`, their `test_*.py`.
- **Real tool-loop validation:** `hermes2-toolloop-task{1,2}.jsonl` + ledger
  (2/2 correct, 3–4 calls, 19–22 s, 87–97 % cache read).
- **Stale clutter:** `tools/swarm-tasks*.json` (5 repo copies) — ARCHIVED to
  `/tmp/swarm-task-archive/20261216/`; the live queues are `/tmp/swarm-tasks*.json`.
- **Hermes tools (ACTIVE):** facts.json pins chromium-1254, cua-driver-0.52.0,
  node 26.12.1, npm 12.2.2, pnpm 12.15.0, python 3.14.9. Old versions removed.

## Branches / worktrees / proof work

- wubuos: 89 non-main branches (`leg/*`), proof/wip; 37 carry wip-preserve commits.
  Merge when a gate passes; otherwise PRESERVE. Checkouts: only main (+ any live
  task worktree); the 37 checkouts were removed after committing.
- wemu: `wemu` on `leg/user-mode-vsl` (dirty 8 — in progress) + 48 `wemu-leg-*`
  repos (proof legs, some dirty). PRESERVE; merge per gate.
- Rule: never delete a dirty worktree/checkout without committing its state to a
  branch first (what got the 12 G back safely).

## Docs / evidence

- `docs/ENGINE-DECISION-MATRIX.md` — measured matrix, pack notes, vendor caveats,
  paired-wave notes, tool-loop + defect-1 sections.
- `docs/research/SWARM-GAP-CHECK.md` — claims/evidence/gaps; the tool-loop row is
  updated (2/2); still open: pinned prefix, Inkling 256k boundary, repeats,
  nightly cron observation.
- `docs/PERSONAL-API.md`, `docs/research/ENGINE-LONGCTX-ASSESSMENT.md`,
  `DECODE-DISPATCH-BOUND.md`, `open-defects-display.md` (defect 1 fixed d233b6d6;
  defect 2 closed-by-code 2026-12-16, guard PASS); `WUBUOS-TASKMASTER.md`
  (reconciled gap/taskmaster view).
- Ledgers (`docs/bench-results/*.jsonl`): harness 29, swarm-worktrees 73,
  hermes2-toolloop task1 14 / task2 45, concurrency 8, swarm-sweep 21,
  longctx-runs 9, hermes2-swarm 6, agentic-session 2, hermes2-toolloop 2. Void rows
  are marked; never counted as evidence.

## The workflow (one path for all of the paradigm)

1. **Serving / personal API:** 8084 Atomic IQ4_XS 512k by default (claim: 512k,
   256k compaction point). Basalt NVFP4 for cold-prefill/long-prompt throughput
   (≤ ~257k; 256k impossible, closed). Inkling (96k/128k) for swarm workers;
   Qwen4 for wide/ambiguous. seppia last. Concurrency 2–3 (one slot; prefill
   serializes). 8085 (Inkling) start/stop on demand.
2. **Repo development (default):** defect/tool/doc task → queue JSON → swarm loop
   (preflight guard, Hermes2 worker, verify) → **review** → apply/smoke/commit →
   clean → ledger. Inkling for scoped reversible edits, Qwen4 for wide/ambiguous
   and defect fixes. Nothing auto-merges; nothing unrun is committed; void rows
   logged.
3. **Proof/branch work:** work on a `leg/*` branch; run the gate; merge when it
   passes; the wip-preserve commits are the safety net. wemu legs same pattern.
4. **Models/engines:** keep IN USE + REFERENCED; delete/archive DORMANT only after
   a system-wide reference grep; the tables above are the action list. Engine
   clones are research — archive if space is needed, keep serving/bench.
5. **Hermes:** compression as set (micro_compact, protect_last_n 50, threshold
   0.5, aux flash 1M). `/context [all]` (alias `/ctx`) is a real slash command —
   read-only, computed locally, no LLM call, no prompt-cache impact (official
   slash-commands reference). `/compress here [N]` summarizes everything except
   the most recent N exchanges (default 2), kept verbatim; a focus topic narrows
   what the summary preserves. Gateway/messaging surfaces have their own limited
   command sets — check `/help` there. `/restart` if micro-compaction isn't live.
6. **Evidence discipline:** every claim has a ledger row or doc citation; void rows
   marked; verify must fail on main; no unrun artifacts committed; the gap check is
   the living list of what's unverified.

## Action list / next

- Defect 2 — CLOSED-BY-CODE (verify_metal_dump_ack.sh PASS, 2026-12-16).
  Next: L10 `pkg list` CLI (swarm-friendly; first attempt failed at the runner,
  no patch — retry with a cleaner scope or do it manually), then L7/L12/L15/
  L17/L19 (coordinator-long). Devil's-advocation review in DEVILS-ADVOCACY.md.
- Archive `tools/swarm-tasks{2,3,impl,impl2}.json` (stale clutter).
- Merge the wip/proof branches whose gates pass; keep the rest.
- If space is needed again: archive research engine clones (keep the 3 serving +
  bench ones); models are already minimal except the referenced bench artifacts.
- Refresh: rerun this survey (repos/engines/branches/tools/ledgers) after big
  changes; the ratings should be re-checked, not assumed.

## Refresh checklist

1. `git -C /home/wubu/wubuos status` + branch list; 2. engine dirs/sizes + which
   serve; 3. models + reference greps; 4. dirty worktrees (commit before remove);
   5. ledger row counts + void rows; 6. services (8084/8085, gateway, cron);
   7. Hermes config values vs facts.json.
