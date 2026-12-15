# t3b-doc-audit

Query: Read-only audit using your file-read tool only: do not run shell commands
and do not use code execution (they are blocked in this mode). Read 
/home/wubu/wubuos/docs/research/ENGINE-LONGCTX-ASSESSMENT.md and list any stale,
contradictory or unverified numbers with the line and the correction. If it is 
accurate, say so explicitly. Be concise.

────────────────────────────────────────
The user is requesting a read-only audit of a specific file. I should use read_file
 to read the file, and then analyze it. Shell commands and code execution are not
 permitted. Let's read the file.
∴ Thought for 1s
────────────────────────────────────────

📖 Read ENGINE-LONGCTX-ASSESSMENT.md

────────────────────────────────────────
The user is asking for a read-only audit of this file. I should check for stale, contradictory
, or unverified numbers. I can't run shell commands or code execution. But I can use
 read_file and search_files (file-reading tools). The user said "use only file-reading
 tools" — read_file, search_files are file-reading tools. Let me cross-check the numbers
 against the actual bench-results files and other documents in the repo.

Key claims to verify:
1. Line 4: GGUF metadata context_length = 1,048,576, 41 blocks, 2 KV heads, key/value
 length 256 → 1,056 B/token/layer int8, ~528 B/cell q4_0. Let me compute: 2 KV heads
 × 256 dim × 2 (K and V) = 1024 bytes/token/layer int8. Hmm, 1024, not 1056. Wait
 — maybe there's something else. 2 heads × 256 = 512 per K, 512 per V = 1024 B/token
/layer int8. The doc says 1,056. That's off by 32. Unless head_dim is 264? Unlikely
. Let me check: 1056 = 2 × 528. 528 = 2 × 264? Hmm. Or maybe they included something
. Actually, q4_0 is 4.5 bits per weight, so ~528 B/cell would be 1056 × 4.5/8 = 5
94, not 528. Hmm, "q4_0 ~528 B/cell" — 1056/2 = 528, so they're just halving it, but
 q4_0 is 4.5 bits not 4 bits, so it should be ~594 B. Actually, q4_0 KV in llama.cpp
 is stored as 32-value blocks with scale+min: 18 bytes per 32 values = 4.5 bits/value
. So 1024 B int8 → 576 B q4_0. The doc's 528 assumes exactly half (4 bits). Minor
.

Also "1,056 B/token/layer int8" — if 2 KV heads × 256 = 512 elements per K, 512 per
 V, total 1024 elements = 1024 B int8. So 1056 is wrong unless there's an extra 3
2 bytes. Hmm, maybe they used head_dim 264? Unlikely. Let me check the actual model
 metadata if available. I can search for GGUF metadata files in the repo.

2. Line 6: "q4_0 KV ≈ 11 GB at 512k" — 528 B/cell × 41 layers × 524288 tokens = 5
28 × 41 × 524288 = 528 × 21,495,808 = 11,349,786,624 ≈ 11.3 GB. OK, consistent with
 their (slightly wrong) 528. With correct 576 B: 12.4 GB. fp16: 1024 × 41 × 52428
8 = 22.0 GB, not 43 GB! Wait: 1024 B/token/layer × 41 layers × 524288 = 22,011,61
3,184 ≈ 22 GB. The doc says fp16 ≈ 43 GB at 512k. That's 2× off. Unless they used
 2048 B/token/layer. Hmm, 43 GB = 2 × 22 GB. So either the per-token number is wrong
 or the fp16 number is wrong. Let me recompute: fp16 = 2 bytes per element. Elements
 per token per layer = 2 KV heads × 256 × 2 (K+V) = 1024 elements. × 2 bytes = 20
48 B/token/layer. × 41 layers × 524288 tokens = 2048 × 41 × 524288 = 44,023,226,3
68 ≈ 44 GB ≈ 43 GB (GiB: 44.02e9 / 2^30 = 41.0 GiB). Hmm, so fp16 ≈ 41 GiB ≈ 43 GB
? 44.02 GB (decimal) or 41 GiB. The doc says 43 GB. Close-ish but ambiguous.

But then int8 should be 1024 B/token/layer, not 1056. And q4_0 should be ~576 B (
4.5 bits), not 528. Let me recompute q4_0: 1024 elements × 4.5/8 = 576 B/token/layer
. × 41 × 524288 = 576 × 21,495,808 = 12.38 GB ≈ 11.5 GiB. The doc says 11 GB. Hmm
, 11 GB decimal vs 11.5 GiB… their 528 B gives 11.35 GB decimal = 10.57 GiB. So "
≈ 11 GB" is roughly consistent with their 528 number.

So the internal arithmetic: 1056 B/token/layer int8. Where does 1056 come from? 1
056 = 2 × 528. If KV heads = 2, head_dim = 256: K = 512, V = 512 → 1024. To get 1
056 you'd need 528 per K and 528 per V, i.e., 264 elements per head… or maybe they
 included a per-layer scale? Or maybe the model actually has different dimensions
. Let me check if there's a GGUF metadata dump in the repo. I should search.

Actually wait — maybe the model has 2 KV heads but head_dim is 256, and they computed
 2 heads × 256 × 2 (K+V) = 1024… plus 32? Hmm. Or maybe they used "key/value length
 256" as head_dim and got 2×256×2 = 1024, then wrote 1056 by mistake. Or the actual
 model metadata might say something different. Let me search the repo for the metadata
.

3. Line 16-21 results table: I can cross-check against docs/bench-results/longctx
-runs.jsonl if it exists. Let me search.

4. Line 21: "llama.cpp 512k: 464.89 prefill, 1127.8 s prompt" — check: 524288 / 1
127.8 = 464.9 tok/s. Consistent.

5. Line 19: strata 131,071 prompt, prefill 1239.09 tok/s. 131071/1239.09 = 105.8 s
. Plausible.

6. Line 20: 524,287 prompt, 691.98 tok/s, TTFT 758 s. 524287/691.98 = 757.7 s. Cons
istent.

7. Line 250: Basalt fresh 41.22 s → 3173.4 tok/s. 130,808/41.22 = 3173.4. Consistent
. Atomic 109.03 s → 1199.7: 130,808/109.03 = 1199.7. Consistent.

8. Line 252: branch 23.48 s, 106,496 cached, "1035.7 tok/s on new 24k". 130,808 -
 106,496 = 24,312 new tokens. 24,312/23.48 = 1035.4. Close to 1035.7. OK.

9. Line 275: 256k fresh: 274.62 s → 952.7 tok/s. 261,620/274.62 = 952.7. Consistent
.

10. Line 277: branch 66.33 s, 208,896 cached → 795.0 tok/s on new 52k. 261,620 - 
208,896 = 52,724. 52,724/66.33 = 794.9. Consistent.

11. Line 236-237: "prefill 4483 (Basalt NVFP4 pack) > 1766 (Inkling Mini, different
 model) > 1097 (Atomic IQ4_XXS) > 918 (seppia IQ4_XXS)". Wait — line 237 says "Atomic
 IQ4_XXS" but earlier the control section says Atomic IQ4_XS (line 165: UD-IQ4_XS
). IQ4_XXS vs IQ4_XS — line 237 says "IQ4_XXS" for both Atomic and seppia, but the
 model is UD-IQ4_XS (line 140-141: UD-IQ4_XS). So line 237 has a stale/wrong quant
 name: should be IQ4_XS. Also line 172 says "Atomic +20% prefill" — 1097.4 vs 917
.6 = 1.196x, OK.

Line 178: "Atomic IQ2 1207 vs seppia IQ4 918 = 1.32x" — 1207.6/917.6 = 1.316. OK.
 "same-quant 1097 vs 918 = 1.20x" — 1097.4/917.6 = 1.196. OK.

Line 205: Basalt Inkling Mini: "long 21,953 pt: 12.43 s → 1766.5 prefill tok/s". 
21,953/12.43 = 1766.1. Close (1766.5 vs 1766.1 — rounding, fine).

Line 232: Basalt Qwen4: "long 21,314 pt: 4.75 s → 4483.2 prefill tok/s". 21,314/4
.75 = 4487.2. Hmm, 4483.2 vs 4487.2 — slight mismatch. Let me compute: 21314/4.75
 = 4487.16. The doc says 4483.2. That would imply 4.7543 s. Rounding of 4.75 could
 explain: if actual time was 4.754 s, then 4483.4. So probably fine, just rounding
. Not a real contradiction.

Line 233: "refire 0.15 s (21,310 cached)" — prompt is 21,314 pt but cached is 21,
310? Slight mismatch but could be tokenizer difference. Hmm, earlier refires cached
 all (21,314). Here 21,310. Minor, could be real.

Line 234: "swarm 4 × 6629 pt: wall 1.84 s (first 1.49 s uncached, followers 6625/
6628 cached)". 6625/6628 vs 6629 — minor.

Line 123: "short (491 pt): 2.03 s, 13 ct → 241.8 prefill tok/s". 491/2.03 = 241.9
. OK.

Line 124: "long (21,314 pt): 17.65 s → 1207.6 prefill tok/s". 21314/17.65 = 1207.
6. OK.

Line 125: "refire: 0.46 s, cached_tokens 21,313 → ~46,578 total tok/s effective".
 21313/0.46 = 46,332. Hmm, 46,578 vs 46,332. If 0.4575 s → 46,586. Rounding. Fine
.

Line 126: "branch (21,316 pt, 16,384 cached): 6.47 s → 761.8 prefill tok/s on the
 new tail". New tail = 21,316 - 16,384 = 4,932. 4932/6.47 = 762.3. Close. OK.

Line 152: seppia "short (491 pt): 1.7 s → 288.9 tok/s" — 491/1.7 = 288.8. OK. "long
 (21,314 pt): 23.23 s → 917.6" — 21314/23.23 = 917.5. OK.

Line 171: "short 491 pt | 3.29 s (149 tok/s)" — 491/3.29 = 149.2. OK.

Line 106: "20,429-token prompt (first call): 16.44 s → ~1243 tok/s prefill" — 204
29/16.44 = 1242.6. OK.

Line 108: "60x TTFT collapse" — 16.44/0.27 = 60.9. OK.

Line 210-211: "branch c=1→16: aggregate prefill ~240-250 tok/s, wall 14.4→139.5 s
" — hmm, this is about Atomic. Not easily verifiable.

Line 214: "Inkling 2 Small (Thinking Machines, 594B total / 17B active, 1M ctx): GG
UF IQ1_S 129.7 GB, Q4_K_M 369 GB — infeasible here (83 GB free)". Hmm, Q4_K_M of 
594B params would be ~330-370 GB, plausible. IQ1_S ~130 GB plausible. "83 GB free
" — RAM is 93 GB; free could be 83. Can't verify without shell. Unverified but plausible
.

Line 223: "DSpark drafter: 512-token generation with default spec 8 = 8.2 s vs --
spec 1 = 9.1 s → ~10% decode win (62 vs 56 tok/s)". 512/8.2 = 62.4; 512/9.1 = 56.
3. OK. But wait — "~10% decode win": 62/56 = 1.107, so ~11%. Fine.

Line 53: "NVFP4 ~8 GiB per 1M tokens" — for vLLM Qwen4. Can't verify offline.

Line 55: "FP8 39.7 GB + 20.5 GB PLE, BF16 72.7 GB + 41 GB PLE" — hmm, BF16 of 35B
 = 70 GB, plausible. FP8 = 35 GB, plausible. PLE = per-layer embeddings? Can't verify
.

Line 63: "keeps 32/256 experts per layer on GPU (~12.25 GiB GPU, 98-99 tok/s decode
 on RTX PRO 6000)". Can't verify.

Line 66: "pip install ktransformers (0.6.2.post4)". Can't verify.

Line 72: "model_overrides.custom:local-qwen4.qwen4-35b-a3b.context_window = 52428
8 (set, verified)". This is about Hermes config — I could check ~/.hermes2/config
.yaml? But that's outside the repo and reading it is a file read, which is allowed
 ("use only file-reading tools"). Hmm, the user said read-only audit using file-reading
 tools. Reading config.yaml is a file read. But the instruction says "Read /home/w
ubu/wubuos/docs/research/ENGINE-LONGCTX-ASSESSMENT.md and list any stale, contradictory
 or unverified numbers". The main task is auditing that file. Cross-checking against
 bench-results JSONL would be valuable. Let me search for those files.

Line 73-74: "compression.threshold = 0.5, threshold_tokens = null → compaction point
 = 0.5 × 524288 = 262,144 tokens (256k)". 0.5 × 524288 = 262,144. OK.

Line 269: "Atomic 512k accepted: /v1/models reports max_model_len 524288 on port 
8084".

Line 270: "256k (262,144-token) prompt test running in background (atomic-iq4xs-2
56k)". But line 272 says "256k context (261,620-token prompt)". Contradiction: line
 270 says 262,144-token prompt test, line 272-274 says 261,620-token prompt. Hmm —
 line 270 says the test is "running in background", and line 272 reports results with
 261,620 tokens. The prompt size differs: 262,144 vs 261,620. Could be that the harness
 generated a 261,620-token prompt (close to 256k). Minor inconsistency in description
 but not necessarily a numeric error. Actually, line 270 says "256k (262,144-token
) prompt test running" and then line 272 says "256k context (261,620-token prompt
)". These are two different numbers for the same test. One is stale. Worth flagging
.

Line 278: "the prefix tree holds 80 % of a 256k branch" — 208,896/261,620 = 79.8%.
 OK.

Line 279: "a full 512k fresh prompt would be ~9-10 min at this rate" — 524,288/95
2.7 = 550 s = 9.2 min. OK.

Line 257-258: "Note Atomic CLI on IQ2_XXS measured 1239.09 tok/s at 128k earlier —
 consistent with the HTTP IQ4_XS 1199.7." OK.

Line 29-30: "strata ... fastest at 128k (1239/62 vs llama.cpp 631/22)". Matches table
 lines 17, 19. OK.

Line 4: "41 blocks" — Qwen4-35B-A3B… can't verify without model metadata. Let me search
 the repo for GGUF metadata or model info.

Line 5: "key/value length 256" — head_dim 256.

Now the big arithmetic issue: 1,056 B/token/layer int8. Let me think about what the
 actual Qwen4-35B-A3B config might be. If it's a Qwen3-30B-A3B-like architecture:
 48 layers, 4 KV heads (GQA), head_dim 128. But this doc says 41 blocks, 2 KV heads
, head_dim 256. Hmm, "Qwen4-35B-A3B" is a fictional/future model in this timeline
. I can't verify the metadata from memory. But internal arithmetic: 2 KV heads × 
256 head_dim × 2 (K+V) = 1024 elements/token/layer. int8 = 1024 B. The doc says 1
056 B. That's a 32 B discrepancy — unless there's an extra component (e.g., a per
-head scale, or a 32-element something). 1056 - 1024 = 32. Hmm, maybe they added 
16 bytes for K and 16 for V scale? Or maybe head_dim is actually 264? Unlikely.

Actually wait — maybe they computed 2 heads × 256 × 2 = 1024 and then… no. Or "key
/value length 256" means something else. Let me check if there's a metadata dump in
 the repo. Let me search for "1048576" or "context_length" or GGUF info files.

Also fp16 ≈ 43 GB at 512k: with 1024 B/token/layer int8, fp16 = 2048 B/token/layer
 → 2048 × 41 × 524288 = 44.02 GB (decimal) = 41.0 GiB. The doc says 43 GB. If they
 meant GiB, 41 GiB ≠ 43. If decimal GB, 44 ≠ 43. Either way slightly off, but "≈".
 Hmm. But if they used their 1056 number: fp16 would be 2112 B/token/layer → 2112
 × 41 × 524288 = 45.4 GB. Still not 43.

Actually, maybe they computed fp16 as 2× the int8 number: 1056 × 2 = 2112 B → 45.
4 GB ≈ 43? No. Or maybe they computed 43 GB from 1024 B: 1024 × 2 (fp16) = 2048 ×
 41 × 524288 = 44.0 GB ≈ 43? Close-ish.

Let me check q4_0: llama.cpp q4_0 KV = 4.5 bits/element (32-element block: 16 bytes
 data + 2 bytes scale… actually q4_0 block = 18 bytes per 32 values = 4.5 bits). 
1024 elements × 4.5/8 = 576 B/token/layer. × 41 × 524288 = 12.38 GB = 11.5 GiB. The
 doc says "≈ 11 GB at 512k" — if GiB, 11.5 GiB ≈ 11? If decimal, 12.4 ≠ 11. Their
 528 B/cell gives 11.35 GB decimal = 10.6 GiB. So "≈ 11 GB" is consistent with their
 528 number in decimal GB.

So the chain: 1056 B int8 (should be 1024), 528 B q4_0 (should be ~576 with 4.5-bit
 blocks, or 512 with pure 4-bit), 11 GB at 512k (consistent with 528), 43 GB fp16
 (inconsistent with both 1024 and 1056 — should be ~44 GB decimal / 41 GiB with 1
024 B int8 base… wait let me redo).

fp16: 2 bytes per element. Elements = 1024/token/layer. So 2048 B/token/layer. Total
 = 2048 × 41 × 524,288 = 2048 × 21,495,808 = 44,023,226,368 bytes = 44.0 GB (decimal
) = 41.0 GiB. Doc says 43 GB. Off by ~2-3%. Hmm, "≈ 43 GB" — if they computed 105
6 × 2 = 2112 → 45.4 GB, that's further off. If they computed 1024 × 2 = 2048 → 44
.0 GB, then 43 is a bit low. Either way, the fp16 number doesn't cleanly follow from
 the stated per-token numbers. Actually wait — maybe they used 41 layers but… let
 me try: 43 GB = 43e9 bytes. 43e9 / (41 × 524288) = 43e9/21,495,808 = 2000.4 B/token
/layer. So they used ~2000 B/token/layer fp16, i.e., ~1000 B int8. Close to 1024 but
 not exact. Hmm.

Or maybe they computed in GiB: 43 GiB = 46.16e9 bytes → 2147 B/token/layer. That's
 close to 2112 (their 1056×2). So "43 GB" might actually be 43 GiB computed from their
 1056 number: 2112 × 41 × 524288 = 45,399,146,496 bytes = 42.28 GiB ≈ 43 GiB? 42.
3 GiB, rounds to 42, not 43. Hmm.

This is getting into the weeds. The key auditable findings:

A. Line 5: "1,056 B/token/layer int8" — with the stated metadata (2 KV heads, head
_dim 256, K+V), the correct number is 1,024 B/token/layer (2×256×2×1 byte). 1056 appears
 to be an arithmetic error (or includes an unexplained +32 B).

B. Line 5: "~528 B/cell q4_0" — q4_0 is 4.5 bits/element (18 bytes per 32-value block
), so from 1024 B int8 it's ~576 B/token/layer, not exactly half (528). The "half
" assumption underestimates by ~9%.

C. Line 6: "q4_0 KV ≈ 11 GB at 512k" — follows from the 528 number (11.3 GB); with
 correct 576 B it's ~12.4 GB. So this is downstream of B.

D. Line 6: "fp16 ≈ 43 GB at 512k" — with 1024 B/token/layer int8 base, fp16 = 204
8 B/token/layer → 44.0 GB (41.0 GiB). 43 GB doesn't match either interpretation cleanly
; it's ~2-7% off depending on units. Actually, hmm, let me reconsider. Maybe I should
 double-check: is it possible the model has more KV heads? If 4 KV heads: 4×256×2
 = 2048 elements → int8 2048 B, fp16 4096 B → fp16 total = 88 GB. No. If 2 KV heads
 with head_dim 256: as computed. The doc's own metadata gives 1024. So 43 GB is inconsistent
 with the doc's own metadata by ~2% (44 vs 43) — borderline. But combined with the
 1056 error, the whole chain is shaky.

Actually, let me reconsider 1056. Maybe they computed: 2 KV heads × 256 = 512 per
 K. 512 per V. Total 1024. Then… 1056? Maybe they added 32 for something. Or maybe
 head_dim is 264? Or maybe they miscomputed 2×256×2 = 1056? No, 2×256×2 = 1024. 2
×264×2 = 1056. Hmm, 264 = 256+8? Unclear. Or maybe they did (2×256 + 2×256) × 1.0
3125? No.

Wait — maybe the actual model metadata says head_dim = 256 but there are also per
-head scales or the KV includes a "key/value length 256" that's actually 264? I can
't verify the actual GGUF metadata without shell. Let me search the repo for any GG
UF metadata dumps or model config files that might confirm.

Let me also check the bench-results files: docs/bench-results/longctx-runs.jsonl and
 harness.jsonl. These would let me verify the table numbers. Let me search.

Also line 9-10: harness path ~/wubuos/tools/engine_longctx_bench.sh → I can check
 if that file exists (read_file on directory listing or search_files). And line 1
15: engine_harness.py. Line 245: engine_ctx_test.py.

Also line 39: "llama.cpp Vulkan ... (rebuilt? not yet after update)" — the "(rebuilt
? not yet after update)" is a stale/uncertain note. Line 84: "Optionally rebuild build
-vk at fdbe493" — consistent with line 39.

Line 81: "llama.cpp 512k numbers (in flight)" — but line 21 already has llama.cpp
 512k numbers (464.89/21.19). Contradiction: line 81 says "in flight" but line 21
 reports them. Actually, line 21 might have been added later and line 81 is stale
. Or line 21 is the result and line 81 wasn't updated. Either way, it's a stale/contr
adictory item.

Line 270: "256k (262,144-token) prompt test running in background" vs line 272: "
256k context (261,620-token prompt)" — the prompt token count differs (262,144 vs
 261,620). One is stale.

Line 237: "Atomic IQ4_XXS" and "seppia IQ4_XXS" — should be IQ4_XS (per lines 140
, 165). Stale/wrong quant name.

Line 205: "Atomic 1097, seppia 918" — matches.

Line 211: "cached-prefix aggregate is flat ~70 tok/s from c=1 to c=16 (Atomic)" —
 hmm, this seems oddly low compared to other numbers, but it's a specific measurement
 I can't verify. Actually wait, line 210 says "branch c=1→16: aggregate prefill ~
240-250 tok/s, wall 14.4→139.5 s". Let me check: if aggregate prefill is 240-250 tok
/s and wall goes from 14.4 to 139.5 s… 14.4 s × 250 = 3600 tokens; 139.5 × 240 = 
33,480. Hmm, these don't obviously correspond to the branch test (21,316 pt). Actually
, this might be a different test (c=1 to c=16 concurrency sweep). Can't verify. But
 "flat ~70 tok/s" for cached-prefix aggregate seems inconsistent with the refire numbers
 (0.28-0.46 s for 21k = 46k+ tok/s). But "aggregate" under concurrency c=16 might
 mean per-request throughput… unclear. I'll flag as unverifiable/possibly confusing
 but not definitively wrong.

Line 214: "Inkling 2 Small ... 594B total / 17B active" — can't verify offline. "
GGUF IQ1_S 129.7 GB, Q4_K_M 369 GB" — Q4_K_M of 594B ≈ 594 × 0.56 bytes ≈ 333 GB…
 actually Q4_K_M is ~4.85 bits/weight ≈ 0.6 bytes → 356 GB. 369 GB plausible. IQ1
_S ~1.7 bits → 126 GB. Plausible. "83 GB free" — RAM 93 GB, so 83 free plausible.
 Unverifiable but plausible.

Line 53: "NVFP4 ~8 GiB per 1M tokens" for vLLM Qwen4 — this is a claim from a blog
; can't verify offline. But note: with 2 KV heads × 256 head_dim, NVFP4 (4.25 bits
?) KV per token per layer ≈ 1024 × 4.25/8 = 544 B → per 1M tokens × 41 layers = 2
2.3 GB = 20.8 GiB. The doc says ~8 GiB per 1M tokens. Hmm, that's a big discrepancy
 — but the vLLM claim says "only the 10 QSA layers keep KV" — so only 10 layers, not
 41! 544 B × 10 × 1M = 5.44 GB = 5.07 GiB. Hmm, ~5 GiB, not 8. Or with different quant
… Actually "QSA layers" might be a different architecture detail. Can't verify; it
's a cited blog claim. I'll note it as unverifiable from the box but internally cited
.

Actually, I should be careful: the user asked to "list any stale, contradictory or
 unverified numbers with the line and the correction". So I should focus on numbers
 that are (a) internally contradictory, (b) arithmetically wrong, (c) stale (contr
adicted by later text in the same doc), or (d) unverifiable. For (d) I should be jud
icious — many numbers are external measurements I can't verify without shell. But
 I CAN verify against the bench-results JSONL files if they exist in the repo. Let
 me check.

Let me search for:
- docs/bench-results/longctx-runs.jsonl
- docs/bench-results/harness.jsonl
- tools/engine_longctx_bench.sh
- tools/engine_harness.py
- tools/engine_ctx_test.py
- Any GGUF metadata dumps

Let me do these searches in parallel.

Also, I should check the Hermes config for the context_window claim (line 72) — but
 that's ~/.hermes2/config.yaml, outside the repo. The user said "read-only audit using
 your file-read tool only" — reading config.yaml is a file read. But the instruction
 focuses on the assessment doc. I'll check if it's easy. Actually, the operator instructions
 say HERMES_HOME is ~/.hermes2 and its settings are in ~/.hermes2/config.yaml. Reading
 it to verify line 72 would be thorough. But it might contain secrets — I should be
 careful not to print secrets. I can search for the specific key. Let me use search
_files for "context_window" in ~/.hermes2/config.yaml. Actually, search_files with
 path. Hmm, but the user said "do not run shell commands and do not use code execution
" — search_files and read_file are file-reading tools, allowed. Let me be judicious
: the main audit is the doc itself. Cross-referencing with bench-results is high-value
. Config check is secondary.

Let me start with searches.

Actually, let me reconsider the scope. The user wants a concise audit. The highest
-value findings are:
1. The KV arithmetic chain (lines 5-6): 1056 vs 1024, 528 vs 576, 11 GB, 43 GB.
2. Stale "in flight" (line 81) contradicted by line 21.
3. Prompt token count mismatch (line 270 vs 272): 262,144 vs 261,620.
4. Quant name error (line 237): IQ4_XXS should be IQ4_XS.
5. Any contradictions with bench-results JSONL.

Let me verify against the JSONL files and check the harness scripts exist. Let me
 search.

Let me also double-check the "41 blocks" and metadata by searching for any model info
 in the repo.

Let me run parallel searches.
∴ Thought for 126s
────────────────────────────────────────

────────────────────────────────────────
☤ Hermes
I'll audit this doc against the repo's own evidence. Let me pull the bench-results files and harness scripts it cites, plus any model metadata, in parallel.
────────────────────────────────────────

🔎 Grep longctx-runs|harness.jsonl|engine_longctx|engine_harness|engine_ctx_test  0.5s
📖 Read bench-results  0.5s
🔎 Grep 1048576|context_length|1,048,576|IQ2_XXS|UD-IQ  0.5s

────────────────────────────────────────
The bench-results file exists. Let me read longctx-runs.jsonl and harness.jsonl and
 cross-check the numbers in the table. Also, let me check the GGUF metadata claims
 — there might be a metadata dump somewhere. Let me read both JSONL files.
∴ Thought for 1s
────────────────────────────────────────

────────────────────────────────────────
☤ Hermes
The cited result files exist. Reading them to cross-check the table numbers:
────────────────────────────────────────

📖 Read longctx-runs.jsonl
📖 Read harness.jsonl

────────────────────────────────────────
Now I have the raw data. Let me cross-check the document's claims against the JSON
L.

**longctx-runs.jsonl:**
- Line 1: llama.cpp ctx 512, avg_ts 638.331 → document line 16: 638.33 ✓. Decode 
20.79 — the truncated portion probably contains the decode. Can't verify decode from
 the truncated output, but prefill matches.
- Line 2: llama.cpp ctx 131072, avg_ts 630.968 → document line 17: 630.97 ✓.
- Line 3: strata ctx 131072, prefill_tok_s 1239.09, decode 62.17 → document line 
19 ✓.
- Line 4: strata ctx 4096, prefill 75.15, decode 73.59 → document line 18 ✓. Note
: the document says "prompt ctx 16" — the JSONL has prefill_tokens 15, ctx 4096. The
 document's table says "16" for prompt ctx. JSONL: prefill_tokens: 15. Hmm, document
 line 18 says prompt ctx 16, but the JSONL says 15 tokens were prefilled. Minor discrepancy
 (16 vs 15). Actually, the document's table column is "prompt ctx" — for the 512 row
, the JSONL's n_prompt is 512. For the strata tiny row, prefill_tokens is 15. The
 document says 16. Minor: 15 vs 16. Also, the atomic 8k smoke test (longctx line 
7) says "16-token prompt" with prefill_tokens 16. So the strata tiny row is 15 tokens
, and the document says 16. Small error, worth noting.
- Line 5: strata 524288: prefill 691.98, decode 47.75, ttft_ms 757962.4 → document
 line 20: TTFT 758 s ✓ (757.96 s ≈ 758).
- Line 6: llama.cpp 524288: avg_ts 464.893, avg_ns 1127760246182 → 1127.76 s → document
 line 21: 464.89, 1127.8 s ✓.

**harness.jsonl:**
- Line 1 atomic-engine-strata-poly: short 2.03 s, 491 pt, 241.8 ✓ (document line 
123). long 17.65 s, 21314, 1207.6 ✓ (line 124). refire 0.46 s, cached 21313, total
_tok_s 46577.9 → document line 125 says "~46,578 total tok/s" ✓. branch 6.47 s, 2
1316 pt, cached 16384, prefill 761.8 ✓ (line 126). swarm wall 5.28 ✓ (line 127). swarm
0 cached 4096 ✓, swarm1 cached 6628 ✓. Document line 128 says "three followers 6,
628 cached (0.2 tok/s new prefill), ~1,258–1,502 total tok/s each" — swarm0 total
 1502.1 ✓. The truncated portion probably contains the rest. OK.
- Document line 121: "accuracy 5/5 exact ... note 'Warts' capitalised on reverse test
" — JSONL line 1: got "Warts", exact true ✓.
- Line 3 seppia: short 1.7 s 288.9 ✓; long 23.23 s 917.6 ✓; refire 0.36 s cached 
21314 ✓; branch 23.38 s cached 0, 911.5 ✓; swarm wall 9.13 ✓, swarm0 8.06 s cached
 0 ✓, swarm1 cached 6629 ✓. Document lines 152-156 ✓.
- Line 4 atomic-engine-iq4xs: short 3.29 s 149.3 → document line 171 says "3.29 s
 (149 tok/s)" ✓. long 19.42 s 1097.4 ✓ (line 172). refire 0.28 s cached 21313 ✓ (
line 173). branch 8.57 s cached 16384 ✓ (line 174). swarm wall 7.61 ✓ (line 175).

- Line 5 basalt-inkling-mini: short 1.85 s 498 pt 269.3 ✓ (line 205). long 12.43 s
 21953 pt 1766.5 ✓. refire 0.71 s cached 21952 ✓ (line 206). branch 12.52 s cached
 0 ✓. swarm wall 7.35 ✓, swarm0 6.04 s cached 0 ✓, swarm1 cached 6821 ✓ (line 207
). Note: document line 207 says "4 × 6821 pt" but the JSONL's prompt_tokens is 68
22. Minor: 6821 vs 6822. Also, document line 205 says "short 498 pt" ✓ matches JSON
L's 498.
- Line 6 basalt-inkling-mini-b4: swarm wall 25.3 ✓ (document line 220: "25.3 s / 
25.4 s"). Line 7 b8: wall 25.42 → document says 25.4 ✓.
- Line 8 basalt-qwen4-pack: short 0.43 s 1140.4 ✓ (line 232). long 4.75 s 4483.2 ✓
. refire 0.15 s cached 21310 ✓ (line 233). branch 4.79 s cached 0, 4446.6 ✓. swarm
 wall 1.84 ✓, swarm0 1.49 s cached 0 ✓, swarm1 cached 6625 ✓ (line 234: "followers
 6625/6628 cached" ✓).
- Line 10 basalt-qwen4-128k: fresh 41.22 s 130808 pt 3173.4 ✓ (line 250). refire 
0.16 s cached 130804 ✓ (line 251). branch 41.34 s cached 0 ✓ (line 252).
- Line 11 atomic-iq4xs-128k: fresh 109.03 s 1199.7 ✓. refire 0.44 s cached 130807
 ✓. branch 23.48 s cached 106496, 1035.7 ✓ (line 252).
- Line 12 atomic-iq4xs-256k: fresh 274.62 s 261620 pt 952.7 ✓ (line 275). refire 
0.41 s cached 261619 ✓ (line 276). branch 66.33 s cached 208896, 795.0 ✓ (line 27
7).

So the harness numbers are all verified against harness.jsonl.

Now, discrepancies found:

1. **Document line 18**: strata tiny prompt "prompt ctx 16" — JSONL line 4 has pre
fill_tokens: 15 (ctx 4096). Minor: 15 vs 16. Actually, wait, let me re-read. Document
 table line 18: "| strata CUDA 0.1.75.2 | 16 | 75.15 | 73.59 | tiny prompt, startup
-dominated |". JSONL: "prefill_tok_s":75.15,"prefill_tokens":15. So the prompt was
 15 tokens, not 16. Minor error. Hmm, but is "prompt ctx" the same as prefill_tokens
? For other rows, prompt ctx = n_prompt (512, 131072, 524288, 131071, 524287). For
 strata 131071: JSONL prefill_tokens 131071 ✓. So yes, prompt ctx should be 15, not
 16. Minor.

2. **Document line 207**: "swarm 4 × 6821 pt" — JSONL line 5 has prompt_tokens 68
22. Minor: 6821 vs 6822. Also, document line 206 says refire cached 21,952 ✓ matches
.

3. **Document line 270 vs 272**: "256k (262,144-token) prompt test running in background
" vs "256k context (261,620-token prompt)". JSONL line 12: prompt_tokens 261620. So
 the actual test used 261,620 tokens; line 270's "262,144-token" is stale/wrong (
that's the nominal 256k, but the harness generated 261,620). Line 270 is stale.

4. **Document line 81**: "llama.cpp 512k numbers (in flight)" — but line 21 already
 reports them (464.89/21.19, 1127.8 s), and longctx-runs.jsonl line 6 confirms. St
ale "Open/next" item.

5. **Document line 237**: "1097 (Atomic IQ4_XXS) > 918 (seppia IQ4_XXS)" — the quant
 is UD-IQ4_XS (lines 140-141, 165; harness tag atomic-engine-iq4xs). "IQ4_XXS" is
 wrong; should be IQ4_XS. Stale/wrong name.

6. **KV arithmetic (lines 4-6)**:
   - "2 KV heads, key/value length 256" → elements per token per layer = 2 heads ×
 256 × 2 (K+V) = 1024. int8 = 1024 B/token/layer. Document says **1,056 B/token/layer
** — off by 32 B (3%). Unless the metadata has something extra. Can't verify the actual
 GGUF metadata (no shell), but from the document's own stated metadata, 1024 is the
 correct derivation. 1056 doesn't follow.
   - "~528 B/cell q4_0" — q4_0 is 4.5 bits/element (18 bytes per 32-value block),
 so from 1024 B int8 → 576 B, not 528 (which is exactly half, i.e., assuming 4.0 bits
). Underestimates by ~9%.
   - "q4_0 KV ≈ 11 GB at 512k" — from 528 B: 528×41×524288 = 11.35 GB ✓ internally
 consistent, but downstream of the 528 error; with 576 B it's 12.4 GB.
   - "fp16 ≈ 43 GB at 512k" — from 1024 B int8 base: fp16 = 2048 B/token/layer → 
2048×41×524288 = 44.0 GB (41.0 GiB). 43 GB doesn't match either 44.0 (decimal) or
 41.0 (GiB). From the document's own 1056: 2112×41×524288 = 45.4 GB. So 43 GB is inconsistent
 with the document's own metadata under any unit interpretation. Hmm, wait — let me
 double-check. Maybe they computed fp16 = 2× int8 = 2×11 GB? No, that would be 22
. Or maybe they used a different layer count? 43e9/(524288×2) = 41,008 bytes/layer
... hmm. Let me try: if fp16 is 43 GB and tokens are 524288, layers 41: bytes/token
/layer = 43e9/(524288×41) = 2000.4. So they used ~2000 B/token/layer fp16 = ~1000
 B int8. That's close to 1024 but not exact, and doesn't match their stated 1056 either
. So the fp16 number is internally inconsistent with the stated per-token figure.


   Actually, wait. Let me reconsider. Maybe I should double-check "41 blocks". The
 JSONL says model_n_params 56,376,690,560 (56.4B — hmm, that's the IQ2_XXS parameter
 count... actually, model_n_params in llama-bench is the number of parameters in the
 model file, and for a 35B MoE... 56B? That's odd. Actually, "Qwen4-35B-A3B" — 35
B total? But model_n_params says 56.4B. Hmm, maybe the GGUF has 56B parameters (including
 embeddings etc.)? Or maybe the model is actually larger. Anyway — the document says
 "35B" following the model name. Not a numerical error in the document per se.

   Actually, wait, model_n_params 56,376,690,560 — that's what llama-bench reports
 as the model's parameter count. If the model is "35B-A3B", total parameters should
 be ~35B. 56B is odd. But that's the JSONL's data, not the document's claim. The document
 doesn't state a parameter count. Skip.

   About "41 blocks": can't verify without the GGUF metadata. The document claims
 it. Unverifiable from the repo (no metadata dump found). Let me note it as unver
ifiable but plausible. Actually — wait, is there a way to verify? The model file is
 at /home/wubu/models/qwen4-35b/. Reading the GGUF header would require shell/binary
 reading. read_file on a .gguf would be binary. Not feasible. So "41 blocks, 2 KV
 heads, key/value length 256" is unverifiable from the repo. But the internal arithmetic
 from those numbers gives 1024, not 1056.

   Hmm, actually, let me reconsider 1056 once more. 1056 = 1024 + 32. Or 1056 = 2
 × 528. Or... if KV heads = 2, head_dim = 256, and there's also a "key/value length
" that includes something else... actually, maybe the model has 2 KV heads with head
_dim 256, but llama.cpp also stores per-head scales? No. Or maybe the document author
 computed 2×256×2 = 1024 and then added 32 for... something. Or maybe they miscomputed
 2×264×2. Either way, from the stated metadata, 1024 is correct and 1056 is an arithmetic
 error.

   Actually, hold on. Let me reconsider whether "key/value length 256" might mean
 something else. In GGUF metadata, there's "qwen4exp.key_length" and "value_length
" — these are the head_dim. If key_length = 256 and there are 2 KV heads (qwen4exp
.expert_count... no). Actually, for GQA: n_head_kv = 2. KV per token per layer = n
_head_kv × (key_length + value_length) = 2 × (256+256) = 1024 elements. int8 = 10
24 B. So yes, 1024.

   Unless the document means something by "cell". "~528 B/cell q4_0" — "cell" might
 mean per K or per V? 528 = 1056/2. If "cell" = one of K/V, then per K per token per
 layer = 528 B q4_0... but that's still downstream of 1056.

   OK, my verdict on lines 4-6: the per-token int8 figure (1056) doesn't follow from
 the stated metadata (should be 1024); the q4_0 figure (528) assumes exactly 4 bits
 but q4_0 is 4.5 bits (should be ~576); the 512k q4_0 total (11 GB) is consistent
 with the wrong 528 (correct: ~12.4 GB); the fp16 total (43 GB) is inconsistent with
 the stated metadata under any unit reading (correct: ~44 GB decimal / ~41 GiB). These
 are the main "unverified/contradictory numbers".

   Hmm, but wait — I should be careful. The user asked for "stale, contradictory or
 unverified numbers". The KV arithmetic is internally contradictory (1056 doesn't
 follow from 2×256×2). That's a solid finding. But I can't verify the underlying metadata
 (41 blocks, 2 KV heads, 256) from the repo. So I should say: given the document's
 own stated metadata, the arithmetic is wrong; the metadata itself is unverifiable
 from the repo.

   Actually, let me reconsider the fp16 number once more. 43 GB. If they computed
 fp16 as 2 bytes × 1024 elements × 41 layers × 524288 tokens = 44.02 GB and rounded
 to "43"? That's a stretch. Or if they used GiB: 44.02e9/2^30 = 41.0 GiB → "41", not
 43. Or if they used their 1056: 1056×2×41×524288 = 45.4 GB → "45", not 43. None give
 43. So 43 is just wrong/inconsistent. Actually, hmm, what if they computed fp16 =
 2× the q4_0 number? 2×11 = 22. No. What if fp16 KV = 43 GB comes from a different
 layer count? 43e9/(2048×524288) = 40.05 layers. So ~40 layers, not 41. Interesting
 — if the model actually has 40 layers (not 41), then fp16 = 2048×40×524288 = 42.
99 GB ≈ 43 GB! And q4_0 = 576×40×524288 = 12.1 GB. Hmm. So maybe the model has 40
 layers and the document's "41 blocks" is wrong, or the document used 40 for the fp
16 calc and 41 for... no.

   Actually, this is speculative. The cleanest statement: the per-token and total
 figures don't cohere. From the stated metadata (2 KV heads × 256 × K+V = 1024 elements
/token/layer): int8 = 1024 B (not 1056), q4_0 ≈ 576 B (not 528), q4_0@512k ≈ 12.4
 GB (not 11), fp16@512k ≈ 44 GB / 41 GiB (not 43). The document's numbers are each
 individually ~3-9% off and mutually inconsistent.

   Hmm, but actually, I realize I should double-check the q4_0 bit width. llama.cpp
's GGMLType q4_0: 32 values per block, 16 bytes (32×4 bits) + 2 bytes scale (fp16
) = 18 bytes per 32 values = 4.5 bits/value. Yes. So 1024 elements × 4.5/8 = 576 B
. Correct.

   But wait — for KV cache, llama.cpp's q4_0 might use a different block size? Actually
, for KV cache quantization, q4_0 uses the same 32-value block. So 4.5 bits. Yes.


   OK. But I want to be careful not to over-claim. The user wants concise findings
. Let me focus on the solid ones:

   Solid findings (internally contradictory or stale, verifiable from the document
/repo itself):
   - Line 5: "1,056 B/token/layer int8" — from the stated 2 KV heads × 256 × (K+V
), it's 1024 B. Arithmetic error.
   - Line 5: "~528 B/cell q4_0" — q4_0 is 4.5 bits/element → ~576 B, not exactly half
 (528). Underestimate.
   - Line 6: "q4_0 KV ≈ 11 GB at 512k" — consistent with the wrong 528; with 576 B
 it's ~12.4 GB.
   - Line 6: "fp16 ≈ 43 GB at 512k" — inconsistent with the stated metadata (should
 be ~44 GB decimal / ~41 GiB); doesn't follow from 1056 either (would be 45.4 GB).

   - Line 18: strata tiny "prompt ctx 16" — longctx-runs.jsonl has prefill_tokens
 15.
   - Line 81: "llama.cpp 512k numbers (in flight)" — stale; line 21 + JSONL already
 have them (464.89/21.19).
   - Line 207: "4 × 6821 pt" — harness.jsonl has prompt_tokens 6822.
   - Line 237: "Atomic IQ4_XXS" / "seppia IQ4_XXS" — should be IQ4_XS (per lines 
140/165 and harness tag atomic-engine-iq4xs).
   - Line 270: "256k (262,144-token) prompt test" — the actual test (line 272, JSON
L line 12) used 261,620 tokens. Stale.

   Unverifiable from the repo (external claims, no shell):
   - Lines 4-5: GGUF metadata "context_length = 1,048,576, 41 blocks, 2 KV heads,
 key/value length 256" — no metadata dump in the repo; can't confirm. (But the arithmetic
 derived from it is wrong anyway.)
   - Lines 52-66: vLLM/SGLang/KTransformers claims (blog/PR numbers) — external, cited
, unverifiable offline.
   - Line 214: Inkling 2 Small sizes (129.7 GB IQ1_S, 369 GB Q4_K_M), "83 GB free
" — external/unverifiable.
   - Lines 210-211: Atomic concurrency sweep numbers (c=1→16, ~240-250 tok/s, wall
 14.4→139.5 s, "flat ~70 tok/s") — not in harness.jsonl or longctx-runs.jsonl; possibly
 in swarm-sweep.jsonl. Let me check swarm-sweep.jsonl!

   Actually, let me check swarm-sweep.jsonl — it might contain the concurrency sweep
 data referenced in lines 210-211. Let me read it. Also swarm-worktrees.jsonl. And
 I should verify the "41 blocks" claim — maybe there's a model info file somewhere
. Let me also check if there's a GGUF metadata dump in the repo.

   Also, document line 3 says "24 threads" and the JSONL says n_threads 20, cpu i
7-14650HX. My memory says "24 log CPU = 16 phys cores". The document says "24 threads
" for the box — that's the logical CPU count, fine. The bench used -t 20. Not a contradiction
.

   Let me read swarm-sweep.jsonl to check lines 210-211, and search for any GGUF metadata
 / model config in the repo.

   Actually, the user asked to be concise. I've already done substantial verification
. Let me do one more round: read swarm-sweep.jsonl (to check the concurrency claims
 in lines 210-211), and search for model metadata (to check "41 blocks"). Then write
 up.

   Let me reconsider: is it worth checking swarm-sweep.jsonl? Lines 210-211 make specific
 claims: "branch c=1→16: aggregate prefill ~240-250 tok/s, wall 14.4→139.5 s" and
 "cached-prefix aggregate is flat ~70 tok/s from c=1 to c=16 (Atomic)". These are
 about Atomic under concurrency. swarm-sweep.jsonl might have this. Let me check.
 If it does and matches, good. If it doesn't, these are unverifiable.

   Let me read swarm-sweep.jsonl and search for metadata.
∴ Thought for 89s
────────────────────────────────────────

────────────────────────────────────────
☤ Hermes
Harness numbers check out against harness.jsonl and longctx-runs.jsonl. Two more things to verify: the concurrency-sweep claims (lines 210-211) against swarm-sweep.jsonl, and whether the GGUF metadata ("41 blocks, 2 KV heads") is recorded anywhere in the repo.
────────────────────────────────────────

📖 Read swarm-sweep.jsonl  0.1s
🔎 Grep 41 block|block_count|n_head_kv|key_length|head_dim|1056|1,056  0.1s

────────────────────────────────────────
Now I have the swarm-sweep data. Let me cross-check lines 210-211 of the document
 against swarm-sweep.jsonl:

Document lines 210-211: "Max-swarm readout: Basalt is single-slot (queued, no batching
); Atomic serializes prefill under concurrency (branch c=1→16: aggregate prefill ~
240-250 tok/s, wall 14.4→139.5 s); cached-prefix aggregate is flat at ~70 tok/s from
 c=1 to c=16 (Atomic)."

swarm-sweep.jsonl:
- branch mode: c=1 wall 14.379 s, prefill_tok_s 722.7; c=4 wall 27.42, prefill 24
0.6; c=8 wall 72.619, prefill 242.3; c=16 wall 139.531, prefill 252.2.
  - Document says "branch c=1→16: aggregate prefill ~240-250 tok/s, wall 14.4→139
.5 s". Wall 14.4→139.5 ✓ (14.379→139.531). But "aggregate prefill ~240-250 tok/s"
 — at c=1 prefill is 722.7 tok/s, not 240-250. 240-250 is the c=4/8/16 values. So
 the document's "~240-250 tok/s" describes c≥4, but the range "c=1→16" suggests it
 applies across the whole range. At c=1 it's 722.7. So this is a bit misleading/in
accurate: aggregate prefill is 722.7 at c=1, dropping to ~240-252 at c=4-16. The document
's phrasing "branch c=1→16: aggregate prefill ~240-250 tok/s" is wrong for c=1. Actually
, re-reading: "Atomic serializes prefill under concurrency (branch c=1→16: aggregate
 prefill ~240-250 tok/s, wall 14.4→139.5 s)". Hmm, the point being made is that under
 concurrency prefill is serialized → aggregate stays flat at ~240-250 while wall grows
. But at c=1 it's 722.7. So "~240-250" only holds for c≥4. The c=1 value of 722.7
 contradicts "flat ~240-250 from c=1". This is a minor inaccuracy. Actually, the document
 says "aggregate prefill ~240-250 tok/s" for the c=1→16 range, which is wrong at c
=1 (722.7). Worth flagging as a minor inaccuracy.

- cached mode: c=1 aggregate 59.5, c=4 67.6, c=8 69.8, c=12 69.1, c=16 69.2. Document
 says "cached-prefix aggregate is flat at ~70 tok/s from c=1 to c=16". c=1 is 59.
5, not ~70. c=4-16 is 67-70. So "flat ~70 from c=1" is slightly off at c=1 (59.5),
 but roughly flat at ~60-70. Minor. Actually "~70" vs 59.5 at c=1 — that's a 15% deviation
. Borderline. The document says "flat ~70 tok/s from c=1 to c=16" — c=1 is 59.5. Minor
 inaccuracy but the "flat" claim roughly holds (59.5-69.8). I'll note it as minor
.

Also, the first block of swarm-sweep (lines 1-12, no "mode" field) — these are the
 default (non-cached?) mode with cached_tokens high (6628 out of 6629). Wait, these
 have cached_tokens 6628, 13256, etc. — nearly all cached. aggregate_tok_s 63-79.
 These look like cached-prefix runs too. Actually, lines 1-12 have no "mode" field
 but have high cached_tokens. Lines 13-17 have mode:"cached". Lines 18-21 have mode
:"branch". So lines 1-12 might be an earlier/different mode. Confusing, but the document
 only references branch and cached-prefix, which correspond to lines 13-21. OK.

So the concurrency claims (lines 210-211) are broadly supported by swarm-sweep.json
l, with two minor inaccuracies:
- "branch c=1→16: aggregate prefill ~240-250 tok/s" — at c=1 it's 722.7 tok/s (only
 c≥4 is ~240-252).
- "cached-prefix aggregate is flat at ~70 tok/s from c=1" — at c=1 it's 59.5.

These are minor. I'll mention them briefly.

Now, the GGUF metadata search: no metadata dump found in the repo (only the document
 itself mentions 41 blocks / 2 KV heads / 1056). So "41 blocks, 2 KV heads, key/value
 length 256" is unverifiable from the repo. And the arithmetic derived from it (1
056) is wrong anyway (should be 1024).

Wait — actually, let me reconsider. Is it possible the metadata is correct and my
 arithmetic is wrong? Let me think about what "1,056 B/token/layer int8" could mean
.

If the model has 2 KV heads with head_dim 256:
- K per token per layer: 2 × 256 = 512 elements
- V per token per layer: 2 × 256 = 512 elements
- Total: 1024 elements → 1024 B at int8.

For 1056, you'd need 1056 elements. 1056 = 2 × 528 = 2 × 2 × 264. Or 1056 = 1024 +
 32. Hmm. Or maybe the model has a different head_dim. If head_dim = 264: 2×264×2
 = 1056. But "key/value length 256" is stated. So 256 ≠ 264.

Alternatively, maybe there are additional per-head or per-layer scales. But those
 would be tiny.

Or — maybe the document computed 2 KV heads × 256 × 2 (K+V) = 1024, then added 32
 bytes for something (e.g., a per-token scale, or rounding). But 32 B is oddly specific
.

Actually, wait. Let me reconsider: maybe "key/value length 256" refers to something
 else, and the actual head_dim is different. But I can't verify the metadata. The
 cleanest audit statement: from the document's own stated metadata (2 KV heads, K
/V length 256), int8 KV is 2×256×2 = 1024 B/token/layer, not 1056. The 1056 figure
 doesn't follow from the stated metadata. And the metadata itself (41 blocks, 2 KV
 heads, 256) is not recorded anywhere in the repo, so it's unverifiable.

Hmm, but actually — I realize I should double-check: is it possible the document is
 right and I'm wrong about q4_0? Let me reconsider "~528 B/cell q4_0". If "cell" means
 per K or per V (not K+V combined), then per K per token per layer at q4_0 = 512 elements
 × 4.5/8 = 288 B. Not 528. If "cell" = K+V combined = 1024 elements × 4.5/8 = 576
 B. Not 528. 528 = 1056/2, so the document is just halving the (wrong) 1056. So 5
28 is downstream of the 1056 error AND assumes 4.0 bits instead of 4.5.

OK, I'm confident in the KV arithmetic findings.

Now let me also reconsider the fp16 "43 GB". From 1024 B int8 base: fp16 = 2048 B
/token/layer. × 41 layers × 524288 tokens = 44.02 GB (decimal) = 41.0 GiB. Document
 says 43 GB.

Hmm, what if the document used 40 layers? 2048 × 40 × 524288 = 42.99 GB ≈ 43 GB! So
 if the model actually has 40 blocks (not 41), fp16 = 43 GB. But the document says
 "41 blocks". So either:
- The document's "41 blocks" is wrong (should be 40), and fp16 43 GB is right for
 40 layers, OR
- The document's "41 blocks" is right, and fp16 should be 44 GB (not 43).

Interesting. Let me check q4_0 with 40 layers: 576 × 40 × 524288 = 12.08 GB. Document
 says 11 GB. With 41 layers and 528 B: 528×41×524288 = 11.35 GB ≈ 11. With 40 layers
 and 576: 12.08. Hmm.

Actually, the document's numbers are internally inconsistent no matter what:
- 1056 B int8 (should be 1024 from stated metadata)
- 528 B q4_0 (should be 576; 528 = 1056/2, assuming 4.0 bits)
- 11 GB q4_0 @512k (consistent with 528×41, but 528 is wrong)
- 43 GB fp16 @512k (consistent with 2048×40, i.e., 40 layers, but document says 4
1; OR consistent with 2112×41=45.4 if using their 1056, which it's not)

So the fp16 43 GB suggests 40 layers, while the q4_0 11 GB suggests 41 layers (with
 the wrong 528 B). The document is internally inconsistent about layer count too.
 This is messy.

Cleanest audit: the KV budget block (lines 4-6) has arithmetic that doesn't cohere
. From the stated metadata (2 KV heads × 256 × K+V = 1024 elements/token/layer):
- int8 should be 1,024 B/token/layer (document: 1,056 — off by 32 B / 3%)
- q4_0 should be ~576 B/token/layer (4.5 bits/element), not 528 (which assumes exactly
 4 bits and is just 1056/2)
- q4_0 @512k should be ~12.4 GB (document: 11 GB, downstream of the 528 error)
- fp16 @512k should be ~44 GB / 41 GiB (document: 43 GB — matches 40 layers, not the
 stated 41)
And the underlying metadata (41 blocks, 2 KV heads, 256) is not recorded anywhere
 in the repo, so it's unverifiable.

Actually, I want to be careful and not over-claim. Let me reconsider whether I'm sure
 about q4_0 = 4.5 bits. GGML q4_0: block of 32 weights, 16 bytes of quants (4 bits
 each) + 2 bytes of scale (fp16) = 18 bytes per 32 weights = 4.5 bits/weight. Yes
, this is standard. For KV cache, llama.cpp uses the same q4_0 block format. So 4
.5 bits is right. 1024 elements × 4.5/8 = 576 B. Confident.

But — one caveat: for KV cache, llama.cpp might use a different quantization scheme
, or the "q4_0" for KV might have different overhead. Actually, no, KV cache q4_0
 uses the same ggml q4_0 block. So 576 B.

OK. But I realize the user wants conciseness. Let me not over-engineer. The key findings
:

**Contradictory / arithmetically wrong (lines 4-6, KV budget):**
- Line 5: "1,056 B/token/layer int8" — from the stated 2 KV heads × 256 × (K+V), it
's 1,024 B. The 1,056 doesn't follow.
- Line 5: "~528 B/cell q4_0" — q4_0 is 4.5 bits/element → ~576 B, not 528 (528 = 
1056/2, assuming 4.0 bits).
- Line 6: "q4_0 KV ≈ 11 GB at 512k" — consistent with the wrong 528 B; with 576 B
 it's ~12.4 GB.
- Line 6: "fp16 ≈ 43 GB at 512k" — with the stated 41 layers it's ~44 GB (41 GiB);
 43 GB matches 40 layers, contradicting the stated "41 blocks".
- Lines 4-5: the metadata itself (41 blocks, 2 KV heads, K/V length 256, context_length
 1,048,576) is not recorded anywhere in the repo → unverifiable.

**Stale / contradictory within the document:**
- Line 81: "llama.cpp 512k numbers (in flight)" — stale; line 21 and longctx-runs
.jsonl already report them (464.89 prefill / 21.19 decode, 1127.8 s).
- Line 270: "256k (262,144-token) prompt test running in background" — stale; the
 actual test (line 272, harness.jsonl line 12) used 261,620 tokens.
- Line 237: "Atomic IQ4_XXS" and "seppia IQ4_XXS" — wrong quantization name; should
 be IQ4_XS (lines 140-141, 165; harness tag `atomic-engine-iq4xs`).

**Minor numeric mismatches against the JSONL:**
- Line 18: strata tiny "prompt ctx 16" — longctx-runs.jsonl has prefill_tokens 15
.
- Line 207: "4 × 6821 pt" — harness.jsonl has prompt_tokens 6822.
- Lines 210-211: "branch c=1→16: aggregate prefill ~240-250 tok/s" — swarm-sweep.json
l has 722.7 tok/s at c=1 (only c≥4 is ~240-252); "cached-prefix flat ~70 from c=1
" — c=1 is 59.5.

**Verified accurate (spot-checked against JSONL):**
- All harness table numbers (lines 123-128, 152-159, 171-175, 205-207, 232-234, 2
50-252, 275-277) match harness.jsonl.
- longctx table (lines 16-21) matches longctx-runs.jsonl (638.33, 630.97, 1239.09
/62.17, 75.15/73.59, 691.98/47.75 TTFT 758 s, 464.89/1127.8 s).
- Derived ratios (1.32x, 1.20x, 60x TTFT collapse, 80% prefix, ~9-10 min for 512k
) are arithmetically correct.

**Unverifiable from the repo (external claims, no shell):**
- vLLM/SGLang/KTransformers numbers (lines 52-66): blog/PR claims, cited but not ver
ifiable offline.
- Inkling 2 Small sizes + "83 GB free" (lines 214-215).
- Basalt pack sizes / load figures (lines 197-199, 228-229) — not in the JSONL.
- DSpark draft numbers (lines 222-224) — not in the JSONL.
- strata "generate-only / serve rejected" (lines 32-34) — behavioral claim, not ver
ifiable from the repo.

Hmm, that's a lot. The user wants conciseness. Let me prioritize: the user asked to
 "list stale, contradictory, or unverified numbers with line numbers and corrections
". So I should list them. But I should be concise. Let me group:

1. KV budget arithmetic (lines 4-6) — the main substantive finding. Contradictory
.
2. Stale items (lines 81, 270, 237).
3. Minor JSONL mismatches (lines 18, 207, 210-211).
4. Note what's verified accurate.
5. Note what's unverifiable (external).

Actually, let me reconsider the severity. The user said "if accurate, say so explicitly
". The document is mostly accurate (all the measured harness/longctx numbers check
 out against the JSONL). The issues are: the KV budget arithmetic block (lines 4-
6) is internally inconsistent, a few stale lines, a wrong quantization name, and two
 minor token-count mismatches. So I shouldn't say "accurate" — I should list the specific
 issues. But I should also note that the bulk of the measured numbers are verified
.

Let me reconsider the KV arithmetic once more, because it's my headline finding and
 I want to be right.

Stated metadata: "2 KV heads, key/value length 256".
- KV elements per token per layer = n_head_kv × (head_dim_k + head_dim_v) = 2 × (
256 + 256) = 1024.
- int8 (1 B/element): 1024 B/token/layer. Document: 1,056. ✗ (off by 32 B)
- q4_0 (4.5 bits/element = 0.5625 B/element): 1024 × 0.5625 = 576 B/token/layer. Document
: 528. ✗ (528 = 1056/2, assuming 4.0 bits)
- fp16 (2 B/element): 2048 B/token/layer.

At 512k (524,288 tokens), 41 layers:
- q4_0: 576 × 41 × 524,288 = 12.38 GB. Document: 11 GB. ✗ (document's 11 GB = 528
×41×524288 = 11.35 GB, using the wrong 528)
- fp16: 2048 × 41 × 524,288 = 44.02 GB = 41.0 GiB. Document: 43 GB. ✗ (43 GB ≈ 20
48×40×524288 = 42.99 GB, i.e., 40 layers, contradicting the stated 41)

So yes, the KV block is internally inconsistent. Confident.

But wait — I should double-check: is it possible the document's "1,056" and "528"
 and "11 GB" and "43 GB" are all just rough estimates and the user doesn't care? The
 user explicitly asked for "stale, contradictory, or unverified numbers with line
 numbers and corrections". So yes, I should flag them. The KV block is contradictory
 (the numbers don't follow from the stated metadata, and are mutually inconsistent
 about layer count).

Actually, let me reconsider whether I'm being too harsh. The document says "→ 1,0
56 B/token/layer int8, ~528 B/cell q4_0 → q4_0 KV ≈ 11 GB at 512k, fp16 ≈ 43 GB at
 512k". The "→" suggests derivation. If the derivation is wrong, that's a legitimate
 audit finding. And the fp16 43 GB vs 44 GB (41 layers) is a real inconsistency. So
 yes, flag it.

One more consideration: maybe the document's author had access to the actual GGUF
 metadata and the "41 blocks / 2 KV heads / 256" is a simplification, and the real
 numbers give 1056. But I can't verify that, and the document presents these as the
 basis. So the audit finding stands: from the stated metadata, the arithmetic is wrong
; the metadata is unverifiable from the repo.

OK, let me also reconsider: should I check the Hermes config for line 72 (context
_window = 524288)? The user said "read-only audit using file-reading tools only".
 Reading ~/.hermes2/config.yaml is a file read. But it's outside the repo and might
 contain secrets. The claim is "set, verified". I could search for "context_window
" in the config. But the user's focus is the assessment document. I'll skip the config
 check — it's a minor claim and the document says it's verified. Actually, let me
 reconsider — the user wants thoroughness ("list stale, contradictory, or unverified
 numbers"). The config claim is "unverified" from the document's perspective, but
 the document says "set, verified". I could quickly check. But reading config.yaml
 risks exposing secrets. I'll use search_files with a narrow pattern to avoid dumping
 secrets. Actually, search_files returns matching lines, which for a config might
 include the context_window line but not secrets. Let me do a narrow search. Hmm,
 but the user said "be concise" and the main task is the document. I think the config
 check is optional. Let me skip it to stay concise, OR do one narrow search.

Actually, I'll do one narrow search for context_window in ~/.hermes2/config.yaml to
 verify line 72, since it's a specific falsifiable claim. But I need to be careful
 not to dump secrets. search_files with pattern "context_window" and path ~/.hermes
2/config.yaml. That should only return the matching line. Let me do it. Actually,
 the operator instructions say the config is at ~/.hermes2/config.yaml. Let me search
 it.

Hmm, but actually — is this worth it? The user wants a concise audit of the document
. The config claim is one line. I'll do the narrow search since it's cheap and makes
 the audit complete. But I won't make a big deal of it.

Actually, let me reconsider the scope creep. The user said: "Read /home/wubu/wubuos
/docs/research/ENGINE-LONGCTX-ASSESSMENT.md and list stale, contradictory, or unverified
 numbers with line numbers and corrections. If accurate, say so explicitly. Be concise
."

So the task is: audit that document. I've read it and cross-checked against the repo
's bench-results. I have enough to write a concise audit. The config check is a nice
-to-have but not essential. Given "be concise", I'll skip the config check and focus
 on the document's internal consistency + repo cross-check. Actually, I already have
 enough. Let me not do more tool calls and write the audit.

Wait, but I should double-check one thing: the document line 72 says context_window
 = 524288 "set, verified". And lines 73-74 say compression.threshold = 0.5 → 262,
144. These are about Hermes config, not the engine. The user's audit is about the
 document's numbers. The 262,144 = 0.5 × 524288 is arithmetically correct. Whether
 the config is actually set is a separate matter. I'll note it as "claims verified
 but not re-checked here" or just skip. Given conciseness, I'll skip.

Let me also reconsider: are there any other internal contradictions I missed?

- Line 3: "24 threads" — box has 24 logical CPUs (my memory: 24 log CPU). Bench used
 -t 20. Not a contradiction (box has 24, bench used 20).
- Line 4: "2 shards, 21.8 GB" — JSONL model_size 23,385,775,616 bytes = 21.78 GiB
 = 23.39 GB (decimal). Document says 21.8 GB. If GiB, 21.78 ≈ 21.8 ✓. If decimal GB
, 23.4 ≠ 21.8. So the document is using GiB but labeling it GB. Minor unit ambiguity
. Actually, 23,385,775,616 / 2^30 = 21.78 GiB. So "21.8 GB" is really 21.8 GiB. Minor
 unit sloppiness, but consistent with GiB. I won't flag it (too minor, and the document
 uses GB/GiB loosely throughout).

Actually, hmm, this unit ambiguity is relevant to the KV budget too (11 GB, 43 GB
 — GB or GiB?). But I've already flagged the KV arithmetic as inconsistent regardless
 of units. So I won't belabor units.

- Line 92: "8k ctx smoke: 16-token prompt → 64.3 tok/s prefill, 62.76 tok/s decode
" — JSONL line 7: prefill_tok_s 64.3, gen_tok_s 62.76 ✓.
- Line 94: "32k ctx: prefill 1471.9 tok/s, decode 54.42 tok/s" — JSONL line 8 ✓.
- Line 106: "20,429-token prompt: 16.44 s → ~1243 tok/s" — JSONL line 9: first_call
_s 16.44, first_call_tok_s 1243 ✓.
- Line 107: "repeat 0.27 s, cached_tokens 20428" — JSONL line 9 ✓.

OK, the Atomic Engine sections (lines 86-128) all check out.

Let me also verify line 143: "ready 11.3 s; moe-cache 64/256 slots x 31 layers = 
3.15 GiB VRAM". 64×31 = 1984 slots. 3.15 GiB / 1984 = 1.67 MiB/slot. Plausible but
 unverifiable. Not in JSONL. Skip.

Line 199: "Loaded 17.0 GiB total (2.7 GPU + 14.3 RAM)" — 2.7+14.3 = 17.0 ✓ internally
 consistent. Unverifiable externally.

Line 229: "Loaded 19.6 GiB (5.6 GPU + 14.0 RAM)" — 5.6+14.0 = 19.6 ✓.

OK. I think I have a complete picture. Let me write the concise audit.

Structure:
1. Verdict: mostly accurate — all measured harness/longctx numbers verified against
 the repo's JSONL. But the KV budget block (lines 4-6) is arithmetically inconsistent
, plus a few stale lines and two minor token-count mismatches.
2. List of issues with line numbers + corrections.
3. Note what's verified.
4. Note what's unverifiable (external).

Let me be concise. I'll use plain text (no markdown, per the CLI note). Actually,
 the note says "Markdown does NOT render — asterisks, headers, and fences appear as
 literal characters". So I should use plain text with indentation and blank lines
. Let me avoid markdown headers/bold. I'll use plain lines.

Let me draft:

---

Audit of docs/research/ENGINE-LONGCTX-ASSESSMENT.md (read-only, cross-checked against
 docs/bench-results/*.jsonl and tools/).

Verdict: the measured numbers are accurate — every harness and long-context figure
 I spot-checked matches the repo's JSONL exactly. But the KV-budget block at the top
 is arithmetically inconsistent, and a few lines are stale or misnamed.

CONTRADICTORY — KV budget (lines 4-6):
The doc states the metadata (2 KV heads, K/V length 256) then derives numbers that
 don't follow from it:
- Line 5 "1,056 B/token/layer int8": 2 heads x 256 x (K+V) = 1,024 B, not 1,056.
- Line 5 "~528 B/cell q4_0": q4_0 is 4.5 bits/element (18 B per 32-value block), so
 ~576 B, not 528. 528 is just 1,056/2, i.e., it assumes exactly 4 bits.
- Line 6 "q4_0 KV ~11 GB at 512k": follows from the wrong 528 B; with 576 B it's ~
12.4 GB.
- Line 6 "fp16 ~43 GB at 512k": with the stated 41 layers it's ~44 GB (41 GiB). 4
3 GB matches 40 layers, contradicting the doc's own "41 blocks".
- Lines 4-5: the metadata itself (41 blocks, 2 KV heads, length 256, context_length
 1,048,576) is not recorded anywhere in the repo, so it's unverifiable — and the arithmetic
 built on it is wrong regardless.

STALE / MISNAMED:
- Line 81 "llama.cpp 512k numbers (in flight)": stale — line 21 and longctx-runs.json
l already report them (464.89 prefill / 21.19 decode, 1127.8 s prompt).
- Line 270 "256k (262,144-token) prompt test running": stale — the actual test (line
 272, harness.jsonl) used 261,620 tokens.
- Line 237 "Atomic IQ4_XXS" / "seppia IQ4_XXS": wrong quant — should be IQ4_XS (lines
 140-141, 165; harness tag atomic-engine-iq4xs).

MINOR MISMATCHES vs the JSONL:
- Line 18 strata tiny "prompt ctx 16": longctx-runs.jsonl records prefill_tokens 
15.
- Line 207 "4 x 6821 pt": harness.jsonl records prompt_tokens 6822.
- Lines 210-211 "branch c=1->16: aggregate prefill ~240-250 tok/s": swarm-sweep.json
l shows 722.7 tok/s at c=1 (only c>=4 is ~240-252); "cached-prefix flat ~70 from c
=1" is 59.5 at c=1.

VERIFIED ACCURATE (spot-checked against harness.jsonl / longctx-runs.jsonl):
- longctx table (lines 16-21): 638.33, 630.97, 1239.09/62.17, 75.15/73.59, 691.98
/47.75 (TTFT 758 s), 464.89/1127.8 s — all match.
- Atomic/seppia/Basalt harness rows (lines 123-128, 152-159, 171-175, 205-207, 23
2-234) and the 128k/256k rows (250-252, 275-277) — all match.
- Derived ratios are correct: 1.32x / 1.20x (line 178), 60x TTFT collapse (line 1
08), 80% prefix (line 278), ~9-10 min for a full 512k (line 279), 262,144 = 0.5 x
 524,288 (line 74).

UNVERIFIABLE FROM THE REPO (external claims, no shell in this mode):
- vLLM/SGLang/KTransformers figures (lines 52-66) — cited blog/PR numbers.
- Inkling 2 Small sizes + "83 GB free" (lines 214-215).
- Basalt pack sizes / load splits (lines 197-199, 228-229) and DSpark draft numbers
 (lines 222-224) — not in any JSONL.
- strata "generate-only, serve rejected" (lines 32-34) — behavioral claim.

Bottom line: the empirical results are solid and reproducible from the repo's own
 logs. Fix the KV-budget arithmetic (lines 4-6), drop the stale "in flight" line (
81), correct the quant name (237), and reconcile the 262,144 vs 261,620 (270/272).
 Everything else is accurate or clearly-labeled external.

---

Hmm, that's pretty long. The user said "be concise". Let me trim. But the user also
 asked to "list stale, contradictory, or unverified numbers with line numbers and
 corrections" — so a list is expected. I'll keep the list but tighten the prose. Let
 me cut the "VERIFIED ACCURATE" section down to one line, and compress the unverifiable
 section.

Actually, I think the level of detail is appropriate for an audit. But let me tighten
. I'll cut redundancy.

Let me reconsider: the user said "if accurate, say so explicitly". The document is
 NOT fully accurate (KV block is wrong, stale lines). So I shouldn't say "accurate
". But I should say the measured numbers are accurate. My verdict line handles that
.

Let me also reconsider whether to include the "unverifiable" section. The user asked
 for "unverified numbers" — so yes, I should list numbers I can't verify. But I should
 be brief. I'll compress to a few lines.

Let me also double-check my line numbers are right by re-reading the relevant lines
:
- Line 4: "(2 shards, 21.8 GB). GGUF metadata: `context_length = 1,048,576` (1M native
), 41 blocks,"
- Line 5: "2 KV heads, key/value length 256 → **1,056 B/token/layer int8, ~528 B/c
ell q4_0** →"
- Line 6: "q4_0 KV ≈ 11 GB at 512k, fp16 ≈ 43 GB at 512k. RAM is 93 GB, VRAM 8 GB
: long-context KV must"
- Line 18: "| strata CUDA 0.1.75.2 | 16 | 75.15 | 73.59 | tiny prompt, startup-dominated
 |"
- Line 81: "- llama.cpp 512k numbers (in flight)."
- Line 207: "- swarm 4 × 6821 pt: wall 7.35 s; first 0 cached (6.04 s), followers
 6821 cached."
- Line 210-211: "Max-swarm read-out: Basalt is single-slot (queueing, no batching
); Atomic serializes prefill under / concurrency (branch c=1→16: aggregate prefill
 ~240-250 tok/s, wall 14.4→139.5 s); cached-prefix / aggregate is flat ~70 tok/s from
 c=1 to c=16 (Atomic)."
- Line 237: "Qwen4 leaderboard (32k ctx, same harness): prefill 4483 (Basalt NVFP
4 pack) > 1766 (Inkling Mini, / different model) > 1097 (Atomic IQ4_XXS) > 918 (se
ppia IQ4_XXS)."
- Line 270: "256k (262,144-token) prompt test running in background (`atomic-iq4xs
-256k`)."
- Line 272: "## 256k context (261,620-token prompt) — Atomic IQ4_XS, ctx 524288 —
 2026-12-15"

Yes, line numbers are right.

Wait, line 207: the document says "followers 6821 cached" but harness.jsonl line 
5 swarm1 has cached_tokens 6821. And prompt_tokens is 6822. So the document's "4 ×
 6821 pt" — the prompt is 6822 pt, and followers cached 6821. So "6821 pt" is wrong
 (should be 6822 pt), but "followers 6821 cached" is right. Let me re-read line 2
07: "- swarm 4 × 6821 pt: wall 7.35 s; first 0 cached (6.04 s), followers 6821 cached
." So "4 × 6821 pt" describes the prompt size as 6821, but it's actually 6822. And
 "followers 6821 cached" matches JSONL (swarm1 cached 6821). So the prompt-size number
 (6821) is off by one from the JSONL (6822). Minor. I'll note it.

Actually, wait — let me double-check. harness.jsonl line 5 (basalt-inkling-mini):
 swarm requests have prompt_tokens 6822. Document line 207 says "4 × 6821 pt". So
 yes, 6821 vs 6822. Off by one. Minor.

Hmm, but actually the document line 205 says "short 498 pt" and JSONL says prompt
_tokens 498 ✓. And line 205 "long 21,953 pt" and JSONL 21953 ✓. So the document is
 usually precise. The 6821 vs 6822 is a minor slip.

OK. Let me also reconsider line 18. Document: strata tiny "prompt ctx 16". JSONL line
 4: prefill_tokens 15, ctx 4096. So the prompt was 15 tokens. Document says 16. Off
 by one. But wait — the atomic 8k smoke (line 92) says "16-token prompt" and JSON
L line 7 has prefill_tokens 16. So the strata tiny row (line 18) is a different run
 with 15 tokens. The document says 16, which is wrong (should be 15). Minor.

Actually, hold on. Let me re-read JSONL line 4: {"ts":"2026-12-15T09:20Z","engine
":"strata-cuda","ctx":4096,"depth":0,"n_gen":8,"prefill_tok_s":75.15,"prefill_tokens
":15,...}. Yes, prefill_tokens 15. Document line 18 says prompt ctx 16. So 15 vs 
16. Minor mismatch.

OK, I'm confident. Let me write the final concise audit. I'll trim the verified section
 to one line and compress unverifiable.

Actually, I realize I should present this cleanly. Let me write it as plain text with
 clear sections. I'll keep it tight.

One more thing: the user said "do not run shell commands and do not use code execution
 (they are blocked in this mode)". I've only used read_file and search_files, which
 are file-reading tools. Good. I have not run any shell or code execution. My audit
 is based purely on file reads. Good.

Let me write the final response. I'll be concise but complete. I'll lead with the
 verdict, then the issues, then a brief note on what's verified and what's unverifiable
.

Actually, I want to reconsider the fp16 43 GB finding once more, because it's a strong
 claim. Let me recompute very carefully.

fp16 KV at 512k, 41 layers, 2 KV heads, head_dim 256:
- Elements per token per layer = 2 × 256 × 2 = 1024 (K and V).
- fp16 = 2 bytes/element → 2048 B/token/layer.
- Total = 2048 B × 41 layers × 524,288 tokens.
- 2048 × 41 = 83,968.
- 83,968 × 524,288 = ?
  - 83,968 × 500,000 = 41,984,000,000
  - 83,968 × 24,288 = 83,968 × 24,000 = 2,015,232,000; 83,968 × 288 = 24,182,784;
 sum = 2,039,414,784
  - Total = 41,984,000,000 + 2,039,414,784 = 44,023,414,784 bytes ≈ 44.02 GB (decimal
) = 41.0 GiB.

So fp16 @512k, 41 layers = 44.0 GB (decimal) or 41.0 GiB. Document says 43 GB.

If 40 layers: 2048 × 40 × 524,288 = 81,920 × 524,288 = 42,949,672,960 ≈ 42.95 GB ≈
 43 GB. So 43 GB matches 40 layers.

So the document's "43 GB" is consistent with 40 layers, but the document says "41
 blocks". Contradiction. Confirmed.

And q4_0 @512k, 41 layers, 576 B/token/layer:
- 576 × 41 × 524,288 = 23,616 × 524,288 = 12,381,590,528 ≈ 12.38 GB. Document says
 11 GB.
- With the document's 528 B: 528 × 41 × 524,288 = 21,648 × 524,288 = 11,349,786,6
24 ≈ 11.35 GB ≈ 11 GB. So the document's 11 GB uses 528 B (wrong) and 41 layers.

So the document is using 41 layers for q4_0 (11 GB) but 40 layers for fp16 (43 GB
). Internally inconsistent layer count. Confirmed.

Great, my findings are solid. Let me write.

Actually, I realize the cleanest way to state the KV finding is: "the four numbers
 (1056, 528, 11 GB, 43 GB) don't cohere with each other or with the stated metadata
; they appear to mix a 3% error in the per-token int8 figure, a 4.0-bit assumption
 for q4_0, and two different layer counts (41 for q4_0, 40 for fp16)."

But that's wordy. Let me just list each with its correction.

Let me write the final response now. Plain text, concise, with line numbers.

I'll structure as:
- One-line verdict.
- "Contradictory (KV budget, lines 4-6):" with 4-5 bullets.
- "Stale / misnamed:" with 3 bullets.
- "Minor vs JSONL:" with 3 bullets.
- "Verified:" one line.
- "Unverifiable (external):" one or two lines.
- Bottom line: one line.

Let me keep each bullet tight.
∴ Thought for 162s
────────────────────────────────────────

────────────────────────────────────────
☤ Hermes
Audit complete — read-only, cross-checked against docs/bench-results/{longctx-runs,harness,swarm-sweep}.jsonl and the cited tools/ scripts. No shell or code execution used.VERDICT: the measured results are accurate — every harness and long-context figure I spot-checked matches the repo's JSONL exactly. But the KV-budget block at the top is arithmetically inconsistent, and a few lines are stale or misnamed.CONTRADICTORY — KV budget (lines 4-6). The doc states metadata (2 KV heads, K/V length 256) then derives numbers that don't follow from it:- Line 5 "1,056 B/token/layer int8": 2 heads x 256 x (K+V) = 1,024 B, not 1,056.- Line 5 "~528 B/cell q4_0": q4_0 is 4.5 bits/element (18 B per 32-value block) → ~576 B, not 528. 528 is just 1,056/2, i.e. it assumes exactly 4 bits.- Line 6 "q4_0 KV ~11 GB at 512k": follows from the wrong 528 B; with 576 B it's ~12.4 GB.- Line 6 "fp16 ~43 GB at 512k": with the stated 41 layers it's ~44 GB (41 GiB). 43 GB matches 40 layers — so the doc uses 41 layers for the q4_0 figure but 40 for fp16. Internally inconsistent.- Lines 4-5: the metadata itself (41 blocks, 2 KV heads, length 256, context_length 1,048,576) is recorded nowhere in the repo → unverifiable, and the arithmetic built on it is wrong regardless.STALE / MISNAMED:- Line 81 "llama.cpp 512k numbers (in flight)": stale — line 21 and longctx-runs.jsonl already report them (464.89 prefill / 21.19 decode, 1127.8 s prompt).- Line 270 "256k (262,144-token) prompt test running": stale — the actual test (line 272, harness.jsonl) used 261,620 tokens.- Line 237 "Atomic IQ4_XXS" / "seppia IQ4_XXS": wrong quant — should be IQ4_XS (lines 140-141, 165; harness tag atomic-engine-iq4xs).MINOR MISMATCHES vs the JSONL:- Line 18 strata tiny "prompt ctx 16": longctx-runs.jsonl records prefill_tokens 15.- Line 207 "4 x 6821 pt": harness.jsonl records prompt_tokens 6822.- Lines 210-211 "branch c=1→16: aggregate prefill ~240-250 tok/s": swarm-sweep.jsonl shows 722.7 tok/s at c=1 (only c>=4 is ~240-252); "cached-prefix flat ~70 from c=1" is 59.5 at c=1.VERIFIED ACCURATE: longctx table (lines 16-21), all Atomic/seppia/Basalt harness rows (123-128, 152-159, 171-175, 205-207, 232-234), the 128k/256k rows (250-252, 275-277), and the derived ratios (1.32x/1.20x line 178, 60x TTFT collapse line 108, 80% prefix line 278, ~9-10 min for 512k line 279, 262,144 = 0.5 x 524,288 line 74) all match the logs.UNVERIFIABLE FROM THE REPO (external, no shell in this mode): vLLM/SGLang/KTransformers figures (52-66), Inkling 2 Small sizes + "83 GB free" (214-215), Basalt pack sizes/load splits (197-199, 228-229), DSpark draft numbers (222-224), and strata "generate-only, serve rejected" (32-34). These are cited but not reproducible from the repo.Bottom line: the empirical results are solid and reproducible from the repo's own logs. Fix the KV-budget arithmetic (4-6), drop the stale "in flight" line (81), correct the quant name (237), and reconcile 262,144 vs 261,620 (270/272). Everything else is accurate or clearly-labeled external.
────────────────────────────────────────

Resume this session with:
  hermes --resume local-0477558f3a4351741984a198b006e5b2470988ee598583b138d61965aa62ad67

Session:        local-0477558f3a4351741984a198b006e5b2470988ee598583b138d61965aa62ad67
Duration:       8m 46s
Messages:       14 (1 user, 12 tool calls)

