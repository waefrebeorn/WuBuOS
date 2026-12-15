# t2b-512k-plan

Query: Answer directly, no tools: do not read files, do not run commands, do not
use code execution. Design a 512k-context verification plan for the local 
Qwen4-35B-A3B endpoint at http://127.0.0.1:8084/v1 (Atomic Engine, IQ4_XS, 
max_model_len 524288). Include KV memory math for 512k at q4_0 and int8 with 
your assumptions stated, prompt sizes to run, metrics to record (prefill tok/s, 
TTFT, cached tokens, peak RAM/VRAM), and failure modes. Be concise (under 400 
words) with concrete numbers.

────────────────────────────────────────
The user is asking for a verification plan for a 512k context on a local Qwen4-35
B-A3B endpoint. No tools, answer directly, under 400 words, with concrete numbers
.

Let me think about the KV memory calculation. Qwen4-35B-A3B — this is a hypothetical
 model (Qwen3-30B-A3B exists, but the user says Qwen4-35B-A3B). I should state my
 assumptions explicitly.

Assumptions: I need to guess the architecture. For a 35B MoE A3B model, a reasonable
 guess: 64 layers? Let me think about what's plausible. Qwen3-30B-A3B: 48 layers,
 32 Q heads, 4 KV heads (GQA), head_dim 128. If Qwen4-35B-A3B is similar: assume 
48 layers, 4 KV heads, head_dim 128.

KV per token = 2 (K+V) × num_layers × num_kv_heads × head_dim × bytes.

For 48 layers, 4 KV heads, 128 dim:
- Per token per layer: 2 × 4 × 128 = 1024 elements
- × 48 layers = 49,152 elements/token
- q4_0: 4.5 bits/element ≈ 0.5625 bytes → about 27.6 KB/token… let me calculate: 
49152 × 0.5625 = 27,648 bytes ≈ 27 KB/token.
- int8: 49,152 bytes ≈ 48 KB/token.

At 512k tokens:
- q4_0: 524288 × 27,648 bytes = 14.49 GB. Let me calculate: 524288 × 27648 = 5242
88 × 27648. 524288 × 27000 = 14.16e9, 524288 × 648 = 339.7e6 → about 14.5 GB. So about
 14.5 GB.
- int8: 524288 × 49152 = 25.77 GB. About 25.8 GB.

GPU is RTX 5050 Laptop 8GB — so 512k KV won't fit entirely on GPU. Will need CPU off
load or partial. Weights: IQ4_XS for 35B ≈ 35B × about 0.56 bytes ≈ about 19–20 GB
? IQ4_XS is about 4.25 bpw → 35e9 × 4.25/8 ≈ 18.6 GB. So the model itself doesn't
 fit in 8GB VRAM either — this is a CPU/hybrid inference situation. Actually, the
 user says "local Qwen4-35B-A3B endpoint" — probably running on CPU with partial off
load. RAM is 93GB so no problem.

I should state assumptions explicitly and note that the numbers scale linearly with
 layer count/KV head count.

Prompt sizes: e.g., 1k, 8k, 32k, 128k, 256k, 512k (or 500k to leave room for output
). Metrics: prefill tok/s, TTFT, cached tokens (prompt cache hit), peak RAM/VRAM.


Failure modes: OOM at long context, attention kernel fallback, cache eviction/thr
ashing, TTFT explosion, numerical degradation at long context (needle test), context
 truncation, KV quantization quality.

Keep under 400 words. Be concise. No tools. Let me write it.

Word count budget: aim for about 350 words.

Structure:
1. Assumptions
2. KV calculation
3. Test ladder (prompt sizes)
4. Metrics
5. Failure modes

Let me draft:

Assumptions: Qwen4-35B-A3B ≈ 48 layers, GQA 4 KV heads, head_dim 128 (Qwen3-30B-A
3B class). IQ4_XS weights ≈ 18–19 GB. 8GB VRAM + 93GB RAM → hybrid/CPU inference;
 KV is mostly in RAM.

KV per token = 2 × 48 × 4 × 128 = 49,152 elements.
- int8: 48 KB/token → 512k = about 25.8 GB
- q4_0 (4.5 bpw): about 27 KB/token → 512k = about 14.5 GB
Plus about 1–2 GB overhead for compute buffers/allocator. Both fit in 93GB RAM; neither
 fits in 8GB VRAM, so expect CPU-bound prefill.

Test ladder (chat/completions, max_tokens=1 for pure prefill measurement; then a few
 with output):
- 1k, 8k, 32k, 128k, 256k, 500k tokens (500k leaves headroom for output + cache overhead
; 524288 is the hard cap).
- Repeat each 3 times; also run a 2nd pass of the same prompt to measure cache hits
.
- Needle-in-haystack at 128k/256k/500k to verify attention correctness, not just throughput
.

Metrics per run:
- Prefill tok/s (prompt_tokens / prefill time)
- TTFT (first token latency)
- Cached tokens (prompt_cache_hit / server-reported cached count)
- Peak RSS (RAM) and VRAM (nvidia-smi sampling)
- Decode tok/s at 128k+ (memory bandwidth bound)
- Server log: actual max_model_len acceptance, truncation warnings

Failure modes:
- OOM/abort at 256k+ if KV + weights + buffers exceed RAM budget, or if VRAM offload
 is misconfigured
- Silent truncation: server accepts 512k but drops tokens — verify with needle test
 and echo check
- Cache thrashing: repeated long prompts evict each other; cached_tokens=0 on 2nd
 pass
- TTFT superlinear blowup (attention O(n²) on CPU) — record the curve, don't assume
 linear
- q4_0 KV quality degradation: needle recall drops vs int8 at same length
- Engine rejects >512k or misreports context length

That's about right. Let me count words and trim. Should be fine, about 330 words.


One note: the user said "answer directly, no tools" — so I just answer. Also, the
 model name Qwen4-35B-A3B doesn't exist as far as I know (Qwen3-30B-A3B does), but
 the user is asking for a plan with assumptions stated — I'll state the architectural
 assumptions explicitly. That's exactly what they asked for ("state your assumptions
").

Format: plain text CLI, no markdown rendering. Use plain layout with indentation.
 Keep it concise.
∴ Thought for 25s
────────────────────────────────────────

────────────────────────────────────────
☤ Hermes
VERIFICATION PLAN — 512k context, Qwen4-35B-A3B @ 127.0.0.1:8084/v1ASSUMPTIONS (stated, since exact config unverified):- Arch guess: 48 layers, GQA 4 KV heads, head_dim 128 (Qwen3-30B-A3B class). All KV math scales linearly with these — recompute if the real config differs.- IQ4_XS weights ≈ 18–19 GB. With 8 GB VRAM + 93 GB RAM, inference is CPU/hybrid; KV lives mostly in RAM.KV MATH at 524,288 tokens:- Elements/token = 2 (K+V) × 48 × 4 × 128 = 49,152- int8: 48 KB/token → ~25.8 GB total- q4_0 (4.5 bpw): ~27 KB/token → ~14.5 GB total- Plus ~1–2 GB compute/allocator overhead. Both fit 93 GB RAM; neither fits 8 GB VRAM → expect CPU-bound prefill.PROMPT LADDER (chat/completions, max_tokens=1 for pure prefill; then a few with real output):- 1k, 8k, 32k, 128k, 256k, 500k tokens. 500k leaves headroom under the 524,288 cap for output + cache overhead.- 3 repeats each; then a second pass of the identical prompt to measure cache hits.- Needle-in-haystack probes at 128k/256k/500k to verify attention correctness, not just throughput.METRICS PER RUN:- Prefill tok/s (prompt_tokens / prefill wall time)- TTFT (first-token latency)- Cached tokens (server-reported cache hit count)- Peak RSS (RAM) and peak VRAM (sampled nvidia-smi)- Decode tok/s at 128k+ (bandwidth-bound)- Server log: truncation warnings, actual accepted context lengthFAILURE MODES:- OOM/abort at 256k+ if KV + weights + buffers exceed budget or VRAM offload is misconfigured- Silent truncation: server accepts 512k but drops tokens — catch via needle test and echo check- Cache thrashing: repeated long prompts evict each other; cached_tokens=0 on second pass- Superlinear TTFT blowup (CPU attention is O(n²)) — record the curve, don't assume linear- q4_0 KV quality loss: needle recall degrades vs int8 at equal length- Engine rejects >512k or misreports max_model_lenSuccess gate: 500k prefill completes without truncation, needle recall ≥90% at 256k+, peak RAM < 60 GB, and the tok/s-vs-length curve is documented.
────────────────────────────────────────

Resume this session with:
  hermes --resume local-704147c8730d162463d78325733705e57f708850220d6090210ebafe202eed6f

Session:        local-704147c8730d162463d78325733705e57f708850220d6090210ebafe202eed6f
Duration:       49s
Messages:       2 (1 user, 0 tool calls)

