# Kinetic / RAD-1 — external datapoint (2026-12-15)

Source: velo_research (@Velocity) post 2026-12-15, https://x.com/velo_research/status/2132900774514503838
Grounding: github.com/Veloresearch/kinetic (README, CHANGELOG 0.1.1 2026-12-15, technical report 2026-11-10, how-it-is-fast).

## What they claim (their repo/README — external, not measured by us)
- Qwen4-35B-A3B on a 6 GB RTX 3060 laptop: 32K context, ~45 tok/s base, ~94 tok/s with RAD-1 on code edits.
- Kinetic = open-source (Apache-2.0) Rust engine; reads the same GGUF as llama.cpp; CPU/CUDA/Vulkan; OpenAI-compatible server.
- RAD-1 = exact speculative decoding with NO user-chosen draft model: combines (a) conversation context, (b) earlier requests, (c) the model's own MTP/prediction block; verifies every guess in one pass; output identical to plain decoding (greedy or sampled).
- v0.1.1: drafts Qwen4-35B-A3B with RadixArk's DFlash2 (`Qwen4-35B-A3B-Dflash2`); drafts up to 127 tokens verified in one pass (Inkling 2 on CUDA); cuts draft length to what pays.
- Flywheel: MoE expert cache (in-use experts on GPU, rest in system RAM) — lets a 12 GB Q2_K_XL Qwen3.5-35B-A3B run on 6 GB.
- XLC-1: keeps Qwen4 sparse-attention KV in host memory/disk (same tokens as GPU) for long context.

## Our measured numbers (this box, 8 GB RTX 5050 — primary 8088)
- Basalt Qwen4-35B-A3B NVFP4 + RadixArk DFlash2, ctx 512K: ~88-108 tok/s per request at 128K/256K/512K; draft acc ~61-67%. (Atomic IQ4_XS AR fallback ~60-70 tok/s.)

## Honest comparison (NOT a head-to-head)
- Different GPU (6 GB 3060 vs 8 GB 5050), quant (their GGUF quant unknown; ours NVFP4/IQ4_XS), context (32K vs 512K), and workload (their "code edits" vs our per-request long-ctx throughput).
- Cleanest shared axis = WITH-drafting throughput: their ~94 tok/s (6 GB, 32K, RAD-1/DFlash2) vs our ~88-108 tok/s (8 GB, 512K, DFlash2). Comparable in the ~90-100 tok/s band — they win nothing there despite a much weaker card; our differentiators are 16x the context and GPU headroom.
- Their 45 -> 94 (~2.1x) is the RAD-1 draft speedup on code edits; our with/without-drafter split is not in the current measurement set (see open: measure Basalt no-drafter baseline to make the same claim).

## Relevance / why it matters here
- VALIDATES the DFlash2 drafter choice: an independent engine (Kinetic) gets ~94 tok/s on a 6 GB card using RadixArk DFlash2 — same drafter family as our Basalt 512K primary.
- RAD-1's multi-source exactness (context + earlier requests + model MTP block, chosen online) is the same idea as our swarm/cache-refire and Hermes agentic reuse — agents resend files/tool output; RAD-1 drafts from that. Direct conceptual link to our cache-refire work.
- XLC-1 (sparse KV in host/disk) is relevant to our 512K long-context work (keeping KV off-GPU for the sparse-attention window).

## Decision
- Reference only, NOT a default switch: Kinetic is a different stack (Rust/GGUF) from our Strata/Atomic/Basalt; standing rule is "strata and Vulkan is gospel" and we have a working Basalt 512K primary on 8088. A/B would need GPU exclusivity (cannot co-reside on the 8 GB 5050) and is only worth it if we want a llama.cpp-compatible Apache-2.0 cross-check.
