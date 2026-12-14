# Fujitsu Kozuchi PHOTON (press release, 2026-12-04) - what it is and what it is not

Source: https://global.fujitsu/en-global/pr/news/2026/12/04-02 (2026-12-04, Kawasaki).
Related: the June 2026 technology topic ("up to 475x higher output tokens per GPU").

## Claims, verbatim numbers

- "Fujitsu Kozuchi Parallel Hierarchical Operation for Top-down Networks (PHOTON)" - an AI
  *architecture* plus a "model conversion technology" that "converts any transformer-based
  open-weight model".
- It "interprets text hierarchically as meaningful units, reducing the computation and memory
  required during inference".
- Measured on one PRIMERGY GX2580 M8 node, 4 of 8 NVIDIA B300 GPUs, ~1,000,000-token inputs,
  input:output 15:1, 90% KV-cache hit, concurrent execution: **Laguna S 2.1 (118B total, ~8B
  active) 11.4x throughput**; **Inkling 2 Small (594B) 9.3x**.
- Their own model **PHOTON 35B A3B** (35B total / 3B active - the same shape class as our
  Qwen4-35B-A3B): 26-benchmark geometric mean 56.5% vs Gemma 4 26B A4B 37.6%, better on 21/26,
  up to 8.3x throughput.
- Enterprise orchestration product ("Multi LLM Orchestrator"): route confidential work to a private
  LLM, keep external AI for the rest; claims ~87% fewer external tokens on a coding task and
  90.2% -> 92.2% LiveCodeBench by integrating multiple models.

## Relevance to us, honestly

1. **The measured win is at ~1M-token inputs.** Attention cost dominates there; the stated lever is
   shrinking "computation and memory" by grouping text into hierarchical units. Our decode bar
   (104.7 tok/s) is short-context, single-token, bandwidth-bound with 8/256 experts active - there
   is nothing in a long-context hierarchy for that.
2. **It is a model conversion, not a kernel.** No CUDA/Metal/Vulkan artifacts, no weights, no code
   are published in the release; the June topic page is the closest thing to a technical writeup.
   So there is nothing to port, in contrast with FITQ (normative C99 decoder) or Strata's q4_moe.cu.
3. **The one transferable idea for the WuBu line** is the shape of their efficiency argument:
   spend compute on *where* the information is (hierarchy) rather than on all pairs. That is the
   same bet as our density/amoeba-sphere designs, but their evidence is enterprise GPU servers.
4. A 35B-A3B model scoring 56.5% geomean is worth remembering as a target for the WuBu brain work -
   it is the same total/active parameter shape we run, and Fujitsu say it was "trained from scratch"
   for the architecture.

Verdict: context, not a port. Sequestered so it is not re-fetched, with the reason recorded.
