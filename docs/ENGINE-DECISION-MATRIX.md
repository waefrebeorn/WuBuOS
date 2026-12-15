# Engine decision matrix — WuBu box (RTX 5050 8 GB, 93 GB RAM)

Cell format: cold prefill tok/s · branch wall (cached tokens) · swarm wall.
All numbers measured 2026-12-15 with `tools/engine_harness.py` / `engine_ctx_test.py`
on the same box; unsourced cells are marked "not measured". Source:
`docs/research/ENGINE-LONGCTX-ASSESSMENT.md` (swarm draft t6 cross-check).

| Engine | 32k | 128k | 256k | 512k |
|---|---|---|---|---|
| Atomic IQ4_XS | 1097.4 · 8.57 s (16,384c) · 7.61 s | 1199.7 · 23.48 s (106,496c, 89 %) · not measured | 952.7 · 66.33 s (208,896c, 80 %) · not measured | 788.0 · 175.89 s (413,696c, 79 %) · not measured |
| Basalt NVFP4 (Qwen4 pack) | 4483.2 · 4.79 s (0c) · 1.84 s | 3198.2 · 31.56 s (0c) · not measured | BLOCKED: KV pool 261,708 cells rejects the 261,620-token compaction prompt (even max_tokens 1) | not measured |
| seppia IQ4_XS | 917.6 · 23.38 s (0c) · 9.13 s | not measured | not measured | not measured |

Pack note: with `kv-pool true` the Qwen4 128k pack still shows 0 % branch reuse
(fresh 3195.9 tok/s, branch 31.65 s/0), while the Inkling Mini pack at 96k reuses
the prefix (97,703/97,710 cached) — reuse is pack-specific, not a kv-pool setting
(the Inkling config also sets mmap/resident-experts; no reuse toggle found in 0.7.3).

### Swarm guidance (2026-12-15)

- Concurrency plateaus at 4 parallel agents; 8 adds no throughput (URE local-LLM bench;
  local-llm-eval eval 2). Run 4 workers, not 8.
- Workers: Atomic 8084 (Qwen4 512k) for tasks needing prefix reuse/long context;
  Inkling Mini on Atomic 128k (727.7 tok/s cold, branch ~100 %) for cheap small-model
  workers on short tasks.
- Inkling Mini workers (Atomic 128k): 2/2 scoped edits verified (205 s, 244 s vs
  Qwen4 529–1106 s) — ~2.5–4.5× faster on scoped edits; use for cheap workers,
  Qwen4 for ambiguous/wide tasks.
- Verified agentic loop (`tools/engine_agentic_session_test.py`): 350k peak —
  199,655 → 349,400 (57.1 % cached) → summary (349,399 cached, 12.41 s) → 1.32 s
  answer; 499k peak — 249,551 → 499,088 (50.0 % cached, 359.63 s) → summary
  (499,087 cached, 13.0 s) → 1.38 s answer. Both 4/4 with both codes correct
  post-compaction.

Guidance:
1. Cold prefill: Basalt NVFP4 wins everywhere measured (4483 @32k, 3198 @128k, ~2.7× Atomic);
   seppia is last (918).
2. Branch/agentic reuse: Atomic's global prefix tree is the only partial-prefix cache
   (89 % @128k, 80 % @256k/512k); Basalt/seppia recompute from 0 cached — Basalt's recompute
   is fast, seppia's is not.
3. 256k is Atomic-only on this box (Basalt's pool ceiling rejects the 261,620-token compaction
   prompt); 512k is measured only on Atomic; swarm wall measured only at 32k
   (Basalt 1.84 s < Atomic 7.61 s < seppia 9.13 s).

Inkling 2 Mini (separate model, NVFP4-MX8 on Basalt / UD-IQ2_XXS GGUF on Atomic):
- Basalt: 32k 1701.7 tok/s, 5/5 accuracy, branch 0 cached, swarm 7.35 s (1 slot);
  96k (97,704 prompt): fresh 82.44 s → 1185.2 tok/s, refire 0.25 s/97,703 cached,
  branch 0.37 s/97,703 cached (prefix reuse measured here, unlike the Qwen4 pack);
  128k blocked — spill plan needs 631 MiB more than the 8 GB card at 131072
  ("--max-context 98304 fits").
- Atomic (UD-IQ2_XXS GGUF, strata-poly): 128k (130,582 prompt) fresh 179.43 s → 727.7
  tok/s, refire 0.51 s/130,581, branch 0.59 s/130,581 (99.99 %); harness 21,953 →
  1002.4 tok/s, swarm 5.46 s; accuracy 5/5 at 512 budget (the 4/5 was a 128-token
  truncation, finish_reason=length, fixed in engine_harness.py c2991d7e). 256k:
  blocked — the 262,144 config serves 21,953 (5/5, 1005.9 tok/s) but rejects a ~259k
  prompt with "not enough VRAM to grow the attention cache"; ceiling between 131k and
  259k.
- Atomic: 128k 1010.1 tok/s, 4/5 (reverse-'straw' miss), branch 93 % cached, swarm 5.4 s.
## Same-task worker A/B (2026-12-15)

`--ttft` on `engine_ctx_test.py` + `engine_session_test.py` (2 files):
- Inkling Mini: 88.3 s, verify 0, diff +13/−1.
- Qwen4-35B-A3B: 1019.8 s, verify 0, diff +105/−6.

Wide `--terse` (4 files incl. docs): Qwen4 107.4 s vs Inkling 133.7 s, both
verify 0, diffs +10/−4 vs +11/−4 — comparable.
Real repo tool (`tools/engines_list.py` + docs): Qwen4 109.5 s vs Inkling 78.1 s,
both verify 0, diffs +65/−0 vs +62/−0.

Read: on concrete repo tasks Inkling is ~1.4× faster with slightly smaller diffs;
on the wide `--terse` edit they're comparable; the ~11× was task-specific (Qwen4
stalled on the `--ttft` implementation). Inkling: default worker for concrete
tasks. Qwen4: wide/ambiguous work. Choose by task shape.

## Choosing an engine

Practical worker guidance for swarm tasks:

- Inkling Mini — default worker for concrete, scoped tasks. Fastest on real repo
  work with small diffs: same-task A/B shows ~1.4× faster on the real repo tool
  (`tools/engines_list.py`, 78.1 s vs 109.5 s, diffs +62/−0 vs +65/−0), and one
  `--ttft` task ran ~11× faster for Inkling (88.3 s vs 1019.8 s — task-specific;
  Qwen4 stalled on that implementation).
- Qwen4-35B-A3B — for wide/ambiguous work spanning many files. On the wide
  `--terse` 4-file edit the two engines were comparable (107.4 s vs 133.7 s,
  both verify 0, diffs +10/−4 vs +11/−4).
- Choose by task shape: concrete → Inkling Mini; wide/ambiguous → Qwen4-35B-A3B.
## Wave 12 (Qwen4, concurrency 3, new tasks — 2026-12-15)

`swarm-ops-docs` 156.6 s (SWARM_OPS_OK); `swarm-health-tool` 304.7 s (HEALTH_OK;
live 200 ok:true, closed port ok:false exit 0); `swarm-health-test` 329.5 s — the
worktree verify used a hardcoded worktree path, but the applied test passes
ALL PASS and the tool behaves correctly on both cases. Ledger row keeps the
original verify_exit 1 as produced.
## Paired wave 13 (q13/i13, no merge between) — 2026-12-15

Same three tasks, engine-prefixed names, both against clean main:
- `engines_search` tool: Qwen4 189.8 s vs Inkling 121.1 s (1.57×); both verify 1
  because the verify piped through `head -1` (header line first) — the tool is
  correct, re-verified SEARCH_JSON_OK with a full-output grep.
- `engines_search` test: Qwen4 404.9 s vs Inkling 283.3 s (1.43×); both verify 1 —
  q13 hardcoded the worktree path; i13 was path-relative but its --json step
  omitted the required --grep (fixed: `--json --grep seppia`); re-verified ALL PASS.
- `Reproduction` docs: Qwen4 488.5 s vs Inkling 359.3 s (1.36×), both REPRO_OK.

Read: Inkling ~1.4–1.6× on these concrete tasks. Verify commands must grep full
output (not head -1), tests must include required flags, and a cross-task test
needs its sibling tool applied before it can pass.
## Vendor caveats: Inkling 2 Mini (cited) — 2026-12-15

Model card (thinkingmachines.ai/model-card/inkling-2-mini/) and the HF blog
(huggingface.co/blog/inkling2mini) state: 1M context, designed for agentic/tool
use, but agentic reliability is lower than larger models at following detailed
instructions and project conventions; it may take destructive actions without
confirmation and may not report outcomes accurately; it recommends output-token
and agent-turn limits. Our paired runs match that profile: Inkling is ~1.4–1.6×
faster on concrete scoped tasks (waves 12–13) but we keep Qwen4 for wide/ambiguous
work and treat Inkling output as needing review. Use it for scoped, reversible
edits behind a verify; never for irreversible actions without confirmation.
## Paired wave 14 (wide 3-file: matrix --json + shell --terse + docs)

Qwen4 252.4 s vs Inkling 169.9 s (1.49×), both verify 0, diffs +28/−10 vs
+27/−10. Inkling is faster even on this wide edit, consistent with waves 12–13
(1.36–1.57×); the one wide 4-file `--terse` task was comparable/slower for
Inkling (133.7 vs 107.4 s). Overall: Inkling is the default worker for concrete
tasks, with review per the vendor caveats.
## Paired wave 15 (3 tasks, concurrency 3) — 2026-12-15

- `engines_count` tool: Qwen4 144.7 s vs Inkling 115.5 s (1.25×), +83 vs +53.
- `engines_count` test: Qwen4 400.4 s vs Inkling 344.1 s (1.16×); both verify 1
  in-worktree because the sibling tool isn't in the isolated worktree (test is
  path-relative and correct); after applying both, the test had invented a
  `--pretty` flag the tool lacks — replaced with a default-table check;
  re-verified ALL PASS.
- `Engine manifest tools` docs: Qwen4 465.4 s vs Inkling 374.6 s (1.24×), +13 vs +5.
Concurrency-3 wall: q15 ~5.3 min, i15 ~4.3 min (Inkling ~1.23× faster).

Read: Inkling ~1.25× on these; cross-task tests need their sibling applied before
the verify passes, and test/tool flag mismatches are caught by re-verifying on main.
## Paired-wave discipline (lesson, 2026-12-15)

For a q/i pair, run both engines BEFORE merging either. Merging q16 (9c5faf60)
before launching i16 made the Inkling task already satisfied on main, so i16
returned EMPTY_PATCH (guard correctly rejected it, verify_exit 1). The q16 result
(98.7 s, ALL CHECKS PASSED, +94) stands; its i16 twin is not recoverable without
reverting main. Rule: q-wave -> i-wave -> compare -> merge winners.
## Strata pinned-prefix test (2026-12-15)

On 8084 with `--prompt-cache 3` added temporarily (backup taken, then reverted):
270k-char (~60k-token) doc, three requests: control (no prefix) 48.3 s / 60,037
prompt / 0 cached; pinned Q1 0.4 s / 60,037 / 60,036 cached; pinned Q2 45.6 s /
60,037 / 4,096 cached. Clean back-to-back retest (no control): pinned Q1
48.3 s / 60,037 / 0 cached; pinned Q2 45.9 s / 60,037 / 4,096 cached — no reuse.
The earlier Q1 hit was the control's standard cache, not the pin. So the
pinned-prefix feature is not reliable in this pattern (usage/flag may differ) —
kept the known-good config without the flag and documented both attempts.
Correct-form retest with {"messages": 1} and --prompt-cache 3: Q1 48.5 s / 0 cached,
Q2 46.0 s / 4,096 cached, and no pin= lines in the journal — the pin still does not
engage through the Atomic wrapper (engine may be older than 0.1.40.2, or the field
is not forwarded). Not reproduced; the normal prefix cache (repeated/branch prompts,
79–99.9 % cached) is what the personal API actually uses.


## Hermes2 tool-loop validation (2026-12-15)

The scripted agentic test (`engine_agentic_session_test.py`) is plain chat completions with
embedded codes — it does not exercise tool calls. Real Hermes2 sessions on the personal API
(8084, qwen4-35b-a3b), `--format stream-json --oneshot --max-turns 8`:

| Task | Tool calls | Elapsed | Input / cache-read / output | Check |
|---|---|---|---|---|
| create `notes.txt` (alpha/beta/gamma), patch beta→BETA + append delta, read back | 3 (`write_file`, `patch`, `read_file`) | 19.5 s | 68,351 / 59,731 / 670 | PASS: exact final contents |
| read 400-line `big.txt`, report line 200 + last, append `verified` | 4 (`execute_code`, `read_file`, `read_file`, `terminal`) | 22.1 s | 85,507 / 83,038 / 1,144 | PASS: 401 lines, line 200 intact, last = verified |

Both correct; 87–97 % of prompt tokens were cache-read. Raw events:
`docs/bench-results/hermes2-toolloop-task{1,2}.jsonl`; ledger: `hermes2-toolloop.jsonl`.
Note: this run used `execute_code`/`terminal` successfully — the older "oneshot blocks those
tools" note needs retesting before relying on it (the block may have been specific to a
`python3 -c` invocation, not the tools).
