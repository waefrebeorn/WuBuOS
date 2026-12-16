# Personal API — deployment note (WuBu box)

Live endpoint: Basalt 0.7.3 serving Qwen4-35B-A3B NVFP4 + RadixArk DFlash2 drafter on
`http://127.0.0.1:8088/v1` (OpenAI-compatible), `max_model_len` 524288, 1 slot,
persistent service `basalt-qwen4-512k` (systemd --user). Hermes2 (`~/.hermes2`,
local-only) points at 8088. 8084 (Atomic 512k AR) is the fallback; one runs at a
time on the 8 GB 5050 (co-residency OOMs).

Measured (2026-12-15, `tools/engine_ctx_test.py`):
- 512k window (524,288): fresh 656.2 s → 788.0 tok/s; refire 0.42 s / 523,210 cached
  (99.99 %); branch 175.89 s / 413,696 cached (79 %) → 622.7 tok/s on the new tail.
- 256k (261,620 measured): fresh 274.62 s → 952.7 tok/s; branch 66.33 s /
  208,896 cached (80 %).
- Compaction point: 50 % of 524,288 = 262,144 tokens (Hermes2
  `compression.threshold = 0.5`).
- Agentic loop (2026-12-15, tools/engine_agentic_session_test.py): 199,655 →
  349,400 prompt (57.1 % cached, 192.43 s) → compaction summary (349,399 cached,
  693 tok, 12.41 s) → post-compaction answer 532 tok / 1.32 s, both codes correct;
  peak ~350k. Repeat at 249,551 → 499,088 (50.0 % cached, 359.63 s) → summary
  (499,087 cached, 670 tok, 13.0 s) → answer 520 tok / 1.38 s; peak ~499k,
  under the 512k cap.

Engine choice:
- Atomic: the only engine with server-side prefix reuse (89 % @128k, 80 % @256k/512k)
  and the only one measured at 256k/512k. Use it for agentic/multi-turn traffic.
- Basalt NVFP4 (Qwen4 pack): cold prefill 4483 tok/s @32k, 3198 @128k, but 0 % branch
  reuse and a KV-pool ceiling of 261,708 cells — the 261,620 compaction prompt is
  rejected even at `max_tokens 1`; 256k is Atomic-only. Useful for single long
  prompts ≤ ~257k tokens.
- seppia IQ4_XS: 917.6 tok/s @32k, 0 % branch; last of the three.
- Inkling 2 Mini: Basalt NVFP4-MX8 1701.7 tok/s @32k, 5/5; 96k (97,704 prompt)
  1185.2 tok/s fresh, refire 0.25 s/97,703 cached, branch 0.37 s/97,703 cached (prefix
  reuse); 128k needs 631 MiB more than the 8 GB card (spill plan; 98,304 fits);
  Atomic 128k (130,582 prompt) 727.7 tok/s fresh, branch 0.59 s/130,581 (99.99 %),
  5/5 accuracy at a 512-token budget (the 4/5 was a 128-token truncation, fixed in
  engine_harness.py c2991d7e); 256k blocked between 131k and 259k (VRAM attention growth).

Operational notes:
- The 512k server holds 7.48 GiB VRAM; stop it before loading Basalt/Inkling
  (`fuser -k 8084/tcp`, then start the other engine on 8081, then restore 8084).
- Basalt/Atomic are started as transient systemd user units (`systemd-run --user
  --unit=...`); `systemctl start` fails on them after they exit.
- Harness: `tools/engine_harness.py` (--ttft, --timeout, --session, --json on the
  ctx test); logs append to `docs/bench-results/harness.jsonl`.
- Terse mode: `--terse` on `tools/engine_ctx_test.py`, `tools/engine_session_test.py`
  and `tools/engine_harness.py` suppresses the pretty-printed output while keeping
  `--json` intact (alias of `--quiet` where one exists). Default behavior unchanged.
- `tools/engine_matrix.py --json` prints a single-line JSON summary (`{"engines": [...]}`)
  instead of the markdown table (`--csv` unchanged); `tools/engine_longctx_bench.sh --terse`
  suppresses progress output (tee/echo) while keeping `--json` intact. Default behavior unchanged.
- Agentic loop: `tools/engine_agentic_session_test.py` (long turn → history →
  compaction summary → post-summary answer); logs append to
  `docs/bench-results/agentic-session.jsonl`.
- Engine list tool: `tools/engines_list.py` prints the engine build manifest
  (`/home/wubu/opt/engines/MANIFEST.tsv`) as a table (repo, commit, MB, path);
  `--json` prints a single-line JSON array.
- Nightly (02:30, cron): harness row + 524k ctx test + agentic smoke on 8088,
  commit/push (`tools/nightly_basalt.sh`).
- Swarm: Hermes2 one-shot agents edit git worktrees (`tools/swarm_worktrees.py`);
  the coordinator runs the deterministic verify and applies patches; 6/6 impl tasks
  verified in round 2.

## Engine manifest tools
- `tools/engines_list.py` — prints the engine build manifest (`/home/wubu/opt/engines/MANIFEST.tsv`) as a table (repo, commit, MB, path); `--json` prints a single-line JSON array. Test: `tools/test_engines_list.py` (plain-assert gate, subprocess).
- `tools/engines_search.py` — filters the manifest by a `--grep PATTERN` substring (repo/commit/MB/path); `--json` prints a single-line JSON array. Test: `tools/test_engines_search.py` (plain-assert gate, subprocess).
- `tools/engines_count.py` — counts engines by MB bucket (<20 / 20-50 / 50-100 / 100+); `--json` prints a single-line JSON object. Test: `tools/test_engines_count.py` (plain-assert gate, subprocess).

## Manifest tool reference
- `python3 tools/engines_list.py [--json]` — prints the engine build manifest (`/home/wubu/opt/engines/MANIFEST.tsv`) as a table (repo, commit, MB, path); `--json` prints a single-line JSON array. Test: `python3 tools/test_engines_list.py` (plain-assert gate, subprocess).
- `python3 tools/engines_search.py --grep PATTERN [--json]` — filters the manifest by a `--grep PATTERN` substring (repo/commit/MB/path); `--json` prints a single-line JSON array. Test: `python3 tools/test_engines_search.py` (plain-assert gate, subprocess).
- `python3 tools/engines_count.py [--json]` — counts engines by MB bucket (<20 / 20-50 / 50-100 / 100+); `--json` prints a single-line JSON object. Test: `python3 tools/test_engines_count.py` (plain-assert gate, subprocess).

## Swarm operations
- Engine choice: Inkling Mini is the default for concrete, scoped tasks;
  Qwen4-35B-A3B (Atomic, 512k) for wide/ambiguous tasks where the larger
  context is needed. Measured: Inkling Mini 128k 205 s / 244 s per task vs
  Qwen4 529–1106 s (swarm wave 5, `tools/engine_session_test.py --json` +
  `tools/engine_matrix --csv`).
- Concurrency: 4 agents is the plateau. Beyond 4, throughput does not improve —
  keep swarm fan-out at 4 workers.
- Empty-patch rule: a task with no diff is not a success. A worker returning
  an empty patch has not done the work and must not be counted as verified;
  the runner records it as `verify_exit 1 EMPTY_PATCH` (wave 11: Inkling rows
  had empty patches because the tasks were already satisfied on main).

## Swarm dev workflow
- Task queue: a JSON array file (e.g. `/tmp/swarm-tasks-<name>.json`); each entry is
  `{"name": "...", "prompt": "...", "owned": ["path/glob"], "verify": "cmd"}`.
  `owned` restricts the agent to those paths (the runner appends the restriction to the
  prompt); `verify` is the deterministic gate command run inside the worktree. Read-only
  audit/design tasks omit both.
- Runner invocation: `python3 tools/swarm_worktrees.py <tasks.json> [concurrency]
  [base_url] [agent_cmd]`. Each task gets a worktree at `../wubuos-wt/<name>` on branch
  `swarm/<name>` cut from main; the agent runs with cwd in the worktree; the patch is
  saved to `~/swarm-out/<name>.patch` and the row appended to
  `docs/bench-results/swarm-worktrees.jsonl`. Concurrency defaults to 2; use 4 (the
  measured plateau). `agent_cmd` defaults to
  `hermes2 chat -q <prompt> --oneshot --base-url <base> --format text`.
- Per-model usage: the runner prepends a MODEL USAGE block to every worker prompt
  (`tools/swarm_prompt.py`, gated by `tools/test_swarm_prompt.py`); see
  `docs/MODEL-USAGE.md` for the cards, sampling/effort, caveats, and engine params.
- pre-flight guard: before the agent runs, the runner executes the task's `verify`
  command on the pristine worktree; if it passes, the task is already satisfied on main
  and is skipped (logged as `verify_exit 1`, no agent run, no patch). An empty patch
  after the agent is likewise not a success (`EMPTY_PATCH`).
- Coordinator loop (verify-then-apply/commit): `python3 tools/swarm_coordinate.py
  --names a,b` or `--since <ISO ts>` reads the ledger and applies only rows with
  `verify_exit 0` and a non-empty patch: `git apply --check`, then `git apply`, then
  syntax-checks the touched files (`python3 -m py_compile` for .py, `bash -n` for .sh,
  reverting the patch on failure), then commits as `swarm coordinate: <name>`.
  Void/failed rows are skipped with reasons and never counted as done; `--dry-run`
  reports what would be applied. The runner never auto-merges — merges are left to the
  coordinator.
- Engine choice: Inkling Mini (8085 unit) for concrete, scoped tasks;
  Qwen4-35B-A3B (Basalt 512k + DFlash2, 8088) for wide/ambiguous tasks where the
  larger context and drafting speed are needed (fallback Atomic 8084 AR). See the
  measured numbers below and the A/B in docs/research/DRAFTERS-SURVEY.md.

## Reproduction

Swarm wave (one wave = one tasks file, one runner invocation):

    python3 tools/swarm_worktrees.py <tasks.json> [concurrency] [base_url] [agent_cmd]

- tasks.json entry: {"name": "...", "prompt": "...", "owned": ["path/glob"], "verify": "cmd"}
- concurrency: default 2; use 4 (the plateau).
- base_url: default http://127.0.0.1:8088/v1 (Basalt Qwen4 512k + DFlash2).
  Fallback: http://127.0.0.1:8084/v1 (Atomic 512k AR). For Inkling Mini, 8085.
- agent_cmd: default `hermes2 chat -q <prompt> --oneshot --base-url <base> --format text`;
  override with a custom command (it is .format()'d with prompt= and base=).
- Each task gets a worktree at ../wubuos-wt/<name> on branch swarm/<name> from main;
  the agent runs with cwd in the worktree; verify runs in the worktree; the patch is
  saved to ~/swarm-out/<name>.patch and logged to docs/bench-results/swarm-worktrees.jsonl.
  Merges are left to the coordinator.

Engine port swap (primary Basalt 512k on 8088, fallback Atomic 512k AR on 8084;
optional Inkling 8085). Only one runs at a time on the 8 GB 5050.

To the 8084 fallback (Atomic AR):

    systemctl --user stop basalt-qwen4-512k
    fuser -k 8088/tcp
    systemd-run --user --unit=atomic-512k-restore51 --collect --working-dir=/home/wubu/opt/engines/atomic-engine \
      /home/wubu/opt/engines/atomic-engine/terminal/.venv/bin/python terminal/serve/server.py \
      --engine strata --config strata-iq4xs-512k.json --port 8084 --no-api-key
    # point ~/.hermes2 base_url and the swarm base_url back to http://127.0.0.1:8084/v1

Back to the 8088 primary (Basalt + DFlash2):

    fuser -k 8084/tcp
    systemctl --user start basalt-qwen4-512k
    # point base_url back to http://127.0.0.1:8088/v1

Inkling Mini on 8085 (optional): stop the 8088/8084 engine, start the 8085 unit,
point base_url at 8085, then restore. See docs/research/ENGINE-LONGCTX-ASSESSMENT.md.
(The 8088 engine is the persistent systemd --user service `basalt-qwen4-512k`.)

Empty-patch rule: a task with no diff is not a success. A worker returning an empty
patch has not done the work and must not be counted as verified; the runner records
it as `verify_exit 1 EMPTY_PATCH` (wave 11: Inkling rows had empty patches because
the tasks were already satisfied on main).
