# FITQ (Fewest-Instruction Trellis Quantization) - is it relevant to our unpack cost?

Source (user link, 2026-12-14): https://x.com/crazyMLguy/status/2132316318842106241
Repo: https://github.com/Morrowmake/fitq (214 commits, v1.0.5, Apache-2.0 code + CC-BY-4.0 spec).
Spec: FORMAT.md. Python 79% / CUDA 15.8% / Metal 4.3%.

## What it is (from FORMAT.md, not from the tweet)

- Seven code types `t2, t2p5, t3, t3p5, t4, t5, t6`, all `V = 4` values per step, phase period
  4, and explicitly **zero `dp4a` instructions** required.
- The weights are a path through a trellis: the converter searches for the path, the reader
  only **decodes**, in "a few integer instructions per weight", then multiplies in 8-bit
  integer arithmetic (`q - c) * unit * s_row`, one fp16 row scale).
- Six storage kinds: `packed, plain8, int8row, packedrow, exact, signs`.
- Rotation: per-coordinate sign flip + Hadamard over blocks of b coordinates
  (`rot_in`, `rot_out`), with matrices that read the same activation sharing one input sign
  vector ("input group").
- A **complete C99 reference decoder is in the spec (§6.6) with test vectors (§6.8)**, and the
  code licence (Apache-2.0) permits copying it into other software.

Claimed quality: 15.8% lower forward KL than EXL3 at comparable size on Qwen3.8-Flash-Next.
Kernels hardware-tested mainly on Ampere; a contributor (`@tpurtell`, PR #32) added Blackwell
`sm_120`/`sm_121` fused `t2`/`t3` encoders - `sm_120` is **our** GPU. There is also an Apple
Metal encoder, which matters for the macOS leg of WuBuOS.

## Why it is relevant to us specifically

Our formats - `IQ2_XXS`, `IQ2_XS`, `IQ2_S` - are the expensive-to-unpack family: grid lookup
tables plus per-block sign/index arithmetic. Our own efficiency table
(`DECODE-DISPATCH-BOUND.md`) has those three at **8.5%, 11.2% and 16.2% of roofline**, the
worst in the ledger, and the reason is that the decode work per byte is large relative to a
small matrix's transfer. A format whose stated goal is *fewest decode instructions per weight*
attacks that term directly.

It is also the only one of the recent papers/links with a **normative C99 decoder and test
vectors**, i.e. something we can gate bit-exactly without a GPU, in C11, in our tree.

## Honest assessment before doing anything

- Adopting FITQ means **re-quantising a model** with their GPU (CUDA) quantizer and writing a
  Vulkan decoder; it is not a drop-in for the IQ2 GGUF we run today.
- It does not by itself fix our measured bottleneck (per-dispatch latency / serialised
  dependency chain). It shortens each kernel, which helps, but the per-layer persistent
  dispatch is the larger term.
- The interesting overlap is with our own `q4lite` path: upstream already fuses
  swiglu+FWHT-128+Q8_1 activations, and FITQ's rotation blocks are the same family of
  transform. If a FITQ port ever happens it should share that rotation code, not duplicate it.

## The cheap first step, if taken

Port §6.6's C99 decoder to `src/quant/wubu_fitq.c` (C11, no GPU) and validate against §6.8's
test vectors. That is a closed, verifiable gate - no model, no CUDA, no 11 GB download - and it
tells us the real decode cost per weight on our terms before any commitment.
