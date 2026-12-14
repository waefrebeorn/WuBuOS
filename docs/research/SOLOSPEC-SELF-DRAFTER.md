# SoloSpec: the model as its own diffusion drafter (NVIDIA, 2026-12)

Source: @bebuu_ai 2026-12-13 https://x.com/bebuu_ai/status/2132245429672927303
"3.65x faster, ZERO quality loss, NO draft model. 1,016 tokens/sec on qwen 3.8
27B coding. Open-sourced SoloSpec weights."

Verified real (not a hype post):
- Paper: **SoloSpec: Turning Any LLM into Its Own Diffusion Drafter**
  https://nvlabs.github.io/SoloSpec/downloads/SoloSpec.pdf
- HF collection https://huggingface.co/collections/nvidia/solospec with
  `nvidia/Qwen3.8-27B-SoloSpec` (commit 2e1c77c5: "matched rank-128 SoloSpec
  adapter and LiteTree head"), `NVIDIA-Nemotron-3.5-Lightning-30B-A3B-SoloSpec`
  (4a8587f7, model card + checksums), `diffusiongemma-26B-A4B-it-NVFP4-SoloSpec`.

Mechanism: a rank-128 LoRA plus a LiteTree head lets the base model draft several
tokens in one diffusion-style forward pass; verification against the base model is
what gives "zero quality loss". No second model, no separate draft weights.

Why this matters to us specifically: our decode is **bandwidth**-bound (~61 GB/s
effective against 384 GB/s, 1.7 GiB of weights streamed per token). Speculative
decoding is the one technique that attacks that directly - N accepted tokens per
weight streaming pass, so tok/s scales with acceptance length rather than with
achieved bandwidth. 35 tok/s x ~3 = exactly our 104.7 bar, so a 3.65x self-drafter
is sufficient, not merely helpful.

Blocker: there is no Qwen4-35B-A3B adapter published - the collection covers
Qwen3.8-27B, Nemotron-3.5-Lightning-30B-A3B and DiffusionGemma-26B. So this is
either (a) train a SoloSpec adapter for our model, or (b) study the released
Nemotron-30B-A3B adapter (same A3B shape class) to learn the head/LoRA layout and
the acceptance schedule, then port the *scheme* into the Vulkan runner where the
verification GEMM already exists (prefill path, M = k).
