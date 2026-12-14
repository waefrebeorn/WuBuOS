# PHOTON ×2 — paired paper note (2026-12-13)

Two unrelated papers share the name PHOTON. Both sequestered together at
WaefreBeorn's direction ("BOTH PAPERS BOTH LINKS ITS BOTH").

## 1. PHOTON — Hierarchical Autoregressive Modeling (ACL 2026)

- **Source:** https://aclanthology.org/2026.acl-long.1778.pdf (ACL 2026 long paper 1778)
- **Team/affiliation:** Fujitsu / RIKEN (Ichikawa et al.)
- **Domain:** text language modeling architecture (replaces flat token-by-token scan)
- **Core mechanism — multi-resolution vertical scanning:**
  - Bottom-up encoder: chunker + context encoder compress tokens into coarse latent streams, hierarchically (multi-resolution levels)
  - Top-down decoders reconstruct fine-grained token states in parallel; attention is chunk-local
  - **Recursive generation:** decode updates only the coarsest stream — no bottom-up re-encoding of newly generated tokens; only the hierarchical decoder stays resident
- **Claimed result:** up to **10³× throughput per unit memory** vs Transformers, driven by slashing decode-time KV-cache traffic; better throughput–quality Pareto than vanilla and Block Transformer baselines
- **AJ (@ItsmeAjayKV) X post 2132105371636654106** ("PHOTON、マジですごいです！！") most likely showcases this line of work (media not retrievable via text extract)

## 2. PHOTON — 3D Medical VLM (ICLR 2026)

- **Source:** https://proceedings.iclr.cc/paper_files/paper/2026/file/633780c1344d0c95e4d2dd3431fe08d9-Paper-Conference.pdf (ICLR 2026)
- **Team/affiliation:** Tsinghua / DAMO Academy (Fang et al.)
- **Domain:** 3D medical visual question answering over CT/MRI volumes
- **Core mechanism:**
  - Volumes represented as **variable-length token sequences** — no slice sampling, no fixed-length compression (preserves volumetric continuity)
  - **ITS (Instruction-conditioned Token Scheduling):** instruction-aware saliency + per-instance threshold prediction drops instruction-irrelevant visual tokens (with their caches/PEs) in the forward pass
  - **SGP (Surrogate Gradient Propagation):** straight-through gradient restoration so discrete token dropping remains differentiable during training
  - Regularizers against language-only hallucination bias
- **Reported results:** SOTA accuracy on DeepTumorVQA / 3D-RAD class benchmarks at lower cost — Photon-3B training memory **9.2 GiB vs Qwen2.5-VL-3B 26.0 GiB**; ~**5.4× / 1.9×** training speedups reported

## Contrast

| | ACL PHOTON | ICLR PHOTON |
|---|---|---|
| Problem | autoregressive LM decode cost (KV traffic) | 3D volume token explosion in MLLMs |
| Compression axis | **time/hierarchy**: coarse latent streams over long sequences | **space/relevance**: drop instruction-irrelevant visual tokens |
| Training change | new architecture (hierarchical encoder/decoder) | discrete token scheduling + surrogate gradients on existing VLM recipe |
| Headline metric | throughput per unit memory (≤10³×) | accuracy at ~⅓ training memory |
| Shared theme | **don't materialize/process the full flat token set** — restructure what the model touches | same |

## WuBu relevance / synthesis seed

Both are trained architectures — neither drops into the Qwen4 GGUF Vulkan lane
(Strata, ~760 tok/s prefill / ~35 tok/s decode as of LEG205) directly. Transferable
ideas, in order of applicability:

1. **ICLR-style instruction-conditioned dropping → expert/token pruning analog:**
   our decode stages/loads experts the router picks; a learned saliency gate that
   also drops low-value *activations* (not just experts) targets the same
   dispatch-latency wall measured in decode profiling (1650 dispatches/token).
2. **ACL-style coarse-state residency → KV-FS metabolism:** recursive generation
   (update only the coarsest stream, keep only the decoder resident) maps onto
   WuBuWizard's KV=FS hot-swap design — coarse latent summaries resident on GPU,
   fine detail fetched from the KV store on demand. This rhymes with the
   PLE (per-layer embedding) tables already in the Qwen4 path.
3. **Combined seed (both papers at once):** a hierarchical KV store where each
   level's tokens are instruction-scheduled (dropped/merged at the coarse levels,
   full fidelity fetched only for attended spans). This is a training-side
   research spike, not a kernel patch — filed here, not scheduled against the
   775/104.7 engine bars.

## Provenance

- ACL PDF fetched via web_extract 2026-12-13 (first 12k chars; title/abstract/mechanism verified)
- ICLR PDF fetched via web_extract 2026-12-13 (first 12k chars; abstract/mechanism/results verified)
- X post 2132105371636654106 fetched via web_extract (text + metrics only; attached media not returned)
