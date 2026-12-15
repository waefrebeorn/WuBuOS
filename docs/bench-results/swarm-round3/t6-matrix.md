# t6-matrix

Query: Use your file-read tool only if needed; do not run shell commands or code
execution (blocked). Build a decision matrix for the WuBu box: rows = engines 
(Atomic IQ4_XS, Basalt NVFP4, seppia IQ4_XS), columns = context 
32k/128k/256k/512k, cells = cold prefill tok/s, branch wall/cached, swarm wall. 
Use only measured numbers from 
/home/wubu/wubuos/docs/research/ENGINE-LONGCTX-ASSESSMENT.md (read it with the 
file-read tool if needed); mark unsourced cells 'not measured'. Be concise 
(table + 3 lines of guidance).

────────────────────────────────────────
The user is asking me to read the file /home/wubu/wubuos/docs/research/ENGINE-LONG
CTX-ASSESSMENT.md and create a decision matrix. Let me try reading it with the file
 reading tool.
∴ Thought for 1s
────────────────────────────────────────

📖 Read ENGINE-LONGCTX-ASSESSMENT.md  0.1s

────────────────────────────────────────
Let me build the decision matrix. Rows = engines: Atomic IQ4_XS, Basalt NVFP4, se
ppia IQ4_XS. Columns = context 32k/128k/256k/512k. Cells = cold prefill tok/s, branch
 wall/cached, swarm wall.

Let me extract the measured numbers:

**Atomic IQ4_XS:**
- 32k: cold prefill 1097.4 tok/s (long 21,314 pt, 19.42 s); branch 8.57 s (16,384
 cached); swarm wall 7.61 s
- 128k: cold prefill 1199.7 tok/s (109.03 s); branch 23.48 s, 106,496 cached (89%
); swarm — not measured at 128k? The swarm measurement was at 32k (7.61 s). At 12
8k, no swarm. Mark as not measured.
- 256k: cold prefill 952.7 tok/s (274.62 s); branch 66.33 s, 208,896 cached (80%);
 swarm not measured.
- 512k: cold prefill 788.0 tok/s (656.2 s); branch 175.89 s, 413,696 cached (79%);
 swarm not measured.

**Basalt NVFP4 (Qwen4 pack):**
- 32k: cold prefill 4483.2 tok/s (4.75 s); branch 4.79 s, 0 cached; swarm wall 1.
84 s
- 128k: cold prefill 3198.2 tok/s (40.9 s); branch 31.56 s, 0 cached; swarm not measured
.
- 256k: blocked by pool ceiling (261,708 cells; 261,620 prompt rejected). So "blocked
" — not measured / rejected.
- 512k: not measured (and probably blocked too, but the doc only says 256k is blocked
; 512k is not measured).

**seppia IQ4_XS:**
- 32k: cold prefill 917.6 tok/s (23.23 s); branch 23.38 s, 0 cached; swarm wall 9
.13 s
- 128k: not measured.
- 256k: not measured.
- 512k: not measured.

Note: the user said "Basalt NVFP4" — the Qwen4 NVFP4 pack is the relevant one (the
 Inkling Mini NVFP4 is a different model). Use the Qwen4 pack numbers.

Also note: Atomic IQ4_XS 32k cold prefill — there are two numbers: 1097.4 (IQ4_XS
 control, long 21,314 pt) and 1207.6 (IQ2_XXS). Since the row is IQ4_XS, use 1097
.4.

Branch wall/cached: format as "wall s / cached %".

Swarm wall: only measured at 32k for all three engines.

Let me build the table. Cells are compact: "cold tok/s | branch wall/cached | swarm
 wall".

Guidance 3 lines:
1. Cold prefill: Basalt NVFP4 dominates (4483 @32k, 3198 @128k, ~2.7× Atomic); se
ppia is slowest.
2. Branch/agentic reuse: Atomic's global prefix tree wins (89% cached @128k, 80% @
256k); Basalt/seppia recompute from zero (Basalt is fast on recompute, seppia is slow
).
3. 256k is Atomic-only (Basalt's pool ceiling 261,708 cells rejects the 261,620 comp
action prompt); 512k is Atomic-only measured; swarm wall favors Basalt at 32k (1.
84 s) but only measured there.

Keep it concise. Plain text, no markdown rendering — but the user asked for a table
. In a plain terminal, markdown doesn't render. Should use a plain-text table (aligned
 columns) or a simple layout. The instructions say markdown doesn't render — aster
isks and headers appear as-is. So use a plain-text table with spaces/pipes. Pipe characters
 are fine as plain text.

Let me format:

ENGINE            | 32k                          | 128k ...

Actually, each cell has 3 sub-values. Might be better to do one table per metric,
 or a compact cell format. Let me do one table with cells like "cold 1097 | br 8.
6s/16k | sw 7.6s".

Let me write it out:

Rows: Atomic IQ4_XS, Basalt NVFP4, seppia IQ4_XS
Columns: 32k, 128k, 256k, 512k
Cell format: cold tok/s · branch wall (cached) · swarm wall

Atomic IQ4_XS:
- 32k: 1097 · 8.57s (16,384c) · 7.61s
- 128k: 1199.7 · 23.48s (106,496c, 89%) · not measured
- 256k: 952.7 · 66.33s (208,896c, 80%) · not measured
- 512k: 788.0 · 175.89s (413,696c, 79%) · not measured

Basalt NVFP4 (Qwen4 pack):
- 32k: 4483.2 · 4.79s (0c) · 1.84s
- 128k: 3198.2 · 31.56s (0c) · not measured
- 256k: blocked (pool ceiling 261,708 cells; 261,620 prompt rejected)
- 512k: not measured

seppia IQ4_XS:
- 32k: 917.6 · 23.38s (0c) · 9.13s
- 128k/256k/512k: not measured

Guidance 3 lines. Done. Keep it concise.
∴ Thought for 23s
────────────────────────────────────────

────────────────────────────────────────
☤ Hermes
Decision matrix — all numbers from ENGINE-LONGCTX-ASSESSMENT.md (2026-12-15). Cell format: cold prefill tok/s · branch wall (cached) · swarm wall.ENGINE           | 32k                              | 128k                             | 256k                            | 512k-----------------+----------------------------------+----------------------------------+---------------------------------+---------------------------------Atomic IQ4_XS    | 1097.4 · 8.57s (16,384c) · 7.61s| 1199.7 · 23.48s (106,496c,89%)  | 952.7 · 66.33s (208,896c,80%)  | 788.0 · 175.89s (413,696c,79%)                 |                                  |          · swarm: not measured  |          · swarm: not measured |          · swarm: not measuredBasalt NVFP4     | 4483.2 · 4.79s (0c) · 1.84s     | 3198.2 · 31.56s (0c)            | BLOCKED: pool cap 261,708 cells| not measured(Qwen4 pack)     |                                  |          · swarm: not measured  | rejects 261,620-tok prompt     |seppia IQ4_XS    | 917.6 · 23.38s (0c) · 9.13s     | not measured                    | not measured                    | not measuredGuidance:1. Cold prefill: Basalt NVFP4 wins everywhere measured (4483 @32k, 3198 @128k, ~2.7x Atomic); seppia is last (918).2. Branch/agentic reuse: Atomic's global prefix tree is the only partial-prefix cache (89% @128k, 80% @256k/512k); Basalt/seppia recompute from 0 cached — Basalt's recompute is fast, seppia's is not.3. 256k is Atomic-only on this box (Basalt's KV pool ceiling rejects the 261,620-token compaction prompt); 512k measured only on Atomic; swarm wall measured only at 32k (Basalt 1.84s < Atomic 7.61s < seppia 9.13s).
────────────────────────────────────────

Resume this session with:
  hermes --resume local-cdd68b6beee7e8077a5bba201f46a1be113dc086fad368300f65345686f0d89e

Session:        local-cdd68b6beee7e8077a5bba201f46a1be113dc086fad368300f65345686f0d89e
Duration:       1m 37s
Messages:       4 (1 user, 2 tool calls)

