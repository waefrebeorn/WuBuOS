# Devil's-advocate gap check — swarm / engine / personal-API claims (2026-12-15)

Purpose: stress every claim we have made, mark confidence, name the failure modes,
and say what would change the conclusion. Nothing here is a finding unless it was
executed; void legs are listed so they are not re-counted as evidence.

## Claims and evidence

| Claim | Evidence | Confidence | Gaps / failure modes | What would change it |
|---|---|---|---|---|
| Atomic IQ4_XS serves 512k end-to-end | fresh 656.2 s / 788 tok/s; refire 0.42 s / 523,210; branch 175.89 s / 413,696 (79 %); 622.7 tail | High for that config/run | one fresh run (after a client-cut retry), no repeats; KV q4_0-in-RAM assumption; no concurrent long-loop test at 512k (only 4-way 20k sessions); no ppl/accuracy at 512k beyond the 5/5 harness | 3 repeats; concurrent 512k agent loops; ppl at 512k |
| 256k-ish compaction works (350k / ~499k loops, correct post-summary answers) | agentic-session.jsonl 2 rows, 4 turns each | Medium-high | scripted prompts/codes, not real Hermes2 tool loops; one run each | real Hermes2 tool-loop sessions; repeats |
| Basalt 256k impossible on 8 GB | 9 probes: pool cap 261,708 @300k; 261,620 rejected even max_tokens 1 | High for v0.7.3 this box | newer version/config not exhaustively tested | a 0.7.4+ or different KV/expert config |
| Inkling 96k/128k numbers; 256k boundary 131k–259k | harness rows; 256k rejects ~259k | Medium | boundary not pinned; config/version specifics | pin the boundary; newer engine |
| Seppia last (917.6 tok/s, 0 cached) | one row | Low-medium | single run, no repeats | repeats |
| vLLM/SGLang ruled out on 8 GB | weight arithmetic (44 GiB NVFP4 / 72.7 GB BF16+PLE) | High for the arithmetic | offload/PCIe estimates not measured | an offload measurement |
| Swarm A/B: Inkling ~1.2–1.6× on concrete tasks | valid paired waves 13/14/15/17 (q then i, no merge, verify 0, non-empty patches) | Medium | single run per task, no repeats/variance; task-specific; patch quality not reviewed beyond verify+size | repeats; review gate on diffs |
| Void legs: i11/i12/i16 Inkling, early wave 11/12 empty patches | ledger rows with EMPTY_PATCH/PREFLIGHT-style causes | n/a (void) | my process errors (merged before the second leg; verify-side bugs) | none needed — excluded |
| 4-way concurrency correct (identical vs distinct prompts) | 8 sessions, all codes correct | Medium-high | scripted specs, not real Hermes2 tool loops; one server slot | real tool-loop concurrency; long loops |
| Personal API under Hermes2 swarm | 2 real tool-loop tasks correct on 8084 (3–4 calls, 19–22 s, 87–97 % cache read) — matrix section 2026-12-15 | Medium-high for short multi-tool tasks | only 2 short tasks; long/ambiguous tool loops and reliability repeats not run | repeat on long/ambiguous tasks; check tool availability (this run used execute_code/terminal) |
| Pinned prefix (strata_prefix) reuse | two forms tested; no reuse, no pin=N | Unresolved (not "no") | engine version <0.1.40.2 and/or wrapper not forwarding | raw Strata 0.1.40.2+ / research_run.py |
| Nightly cron fires and pushes | syntax-checked only | Unverified | not observed to fire | wait for a fire / run it manually |
| Hermes2 swarm does wubuos dev | harness works (worktrees/verify/patches); coordinator manual | Medium for scoped work | no automated apply/commit/retry yet (adding); no review gate beyond verify; workers can't self-verify (no shell/exec) | coordinator automation + a real tool-loop task |

## Process gaps

- Void rows remain in the ledger (marked); keep them, never count them as evidence.
- No repeats/statistics for key timings; single-run A/Bs are noisy.
- No token/cost accounting per task; no monitoring beyond logs.
- Untracked src/strata-vk-wubu.patch (pre-existing, not ours).
- Compaction has hidden details; recovery via session_search.

## What would change the conclusions

1. Real Hermes2 tool-loop sessions on 8084 (multi-turn, file edits) — the actual use case.
2. 3× repeats for the 512k fresh/refire and the paired swarm timings.
3. Pinned prefix via raw Strata 0.1.40.2+ or research_run.py.
4. Inkling 256k boundary pin.
5. Observe the nightly cron fire.
