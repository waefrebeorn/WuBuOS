# Fujitsu Kozuchi PHOTON - the press release, the paper (arXiv:2512.20687v2), and the numbers audited

Sources
- Press release 2026-12-04: https://global.fujitsu/en-global/pr/news/2026/12/04-02
- Research topic 2026-06-24 ("475x"): https://global.fujitsu/en-global/technology/research/article/topics/202606-photon-architecture
- **Paper**: PHOTON: Hierarchical Autoregressive Modeling for Lightspeed and Memory-Efficient Language
  Generation, Ichikawa, Takagi, Nakagawa, Kanazawa, Sakai - arXiv:2512.20687 (v1 2025-12-22, v2
  2026-01-08), ACL 2026 long paper, CC-BY-NC-ND.

## What the paper actually builds

A hierarchy of latent streams: a bottom-up encoder compresses tokens into coarse states
(`T/C` at each level), and lightweight top-down decoders reconstruct token representations **in
parallel across independent lower-level contexts** with strictly bounded local attention. Plus
*RecGen*: during decoding only the coarsest stream grows and is updated from the decoder-side
bottleneck, so bottom-up re-encoding (and its KV traffic) disappears. Trained on the Pile, 2048
context, one epoch, at 600M / 900M / 1.2B - i.e. **trained from scratch, not converted**. The word
"upcycle" does not appear in the paper: the press release's "converts any open-weight model" is not
in this work.

## The gainz, read off Table 1 rather than the abstract

DE = decode-heavy = 128 input / 2048 output, which is our regime (short prompt, long continuation).
TPM is tokens/s per GiB.

| DE regime | TPM (K tok/s/GiB) | throughput (K tok/s) | mem (GiB) |
|---|---|---|---|
| vanilla 600M | 7.35 | 1.69 | 0.230 |
| vanilla 1.2B | 2.56 | 1.00 | 0.390 |
| Block Transformer 600M | 1528.71 | 47.39 | 0.031 |
| PHOTON 600M | 3062.17 | 70.43 | 0.023 |
| PHOTON 1.2B | 1216.67 | (27.5-scale) | 0.036 |

Three honest readings, and the third is the one to quote:

1. **475x** = 2.56 -> 1216.67 TPM at 1.2B in DE. That is per-GiB, and it multiplies a 10.8x memory
   reduction by ~27x throughput **against a 1.00 K tok/s vanilla baseline for a 1.2B model on an
   H200**. A 1.2B model that slow is a framework measurement, not a kernel measurement, so most of
   the multiplier is baseline weakness.
2. **The paper's own prose and its table disagree.** The text says DE throughput rises 41.7x/32.3x/
   43.8x and memory falls 10.0x/13.1x/10.8x; Table 1 gives 1.49x throughput (47.39 -> 70.43) and
   1.35x memory (0.031 -> 0.023) at 600M. Both cannot describe the same run. Treat the abstract
   multipliers as unaudited.
3. **Against the closest prior art, the real architectural gain is ~1.5x throughput and ~2.0x per
   GiB** (PHOTON 3062 vs Block Transformer 1528 TPM at 600M, in DE). That is the number worth
   carrying, and it costs a retrain of a hierarchical model.

## Why this is context for us and not a port

- Nothing published: no code, no weights, no kernels. Unlike FITQ (normative C99 decoder, test
  vectors) or Strata (`q4_moe.cu`), there is no artifact to read.
- The mechanism's payoff is parallel emission across bounded local contexts, which a
  pretrained flat-context model cannot do; our Qwen4-35B-A3B runs token-by-token.

## The gainz that ARE ours, and were already measured in this tree

The paper's lesson - emit more than one token per global pass - has a no-retrain form on our own
artifact: Qwen4-35B-A3B ships a **full MTP block** at `blk.40` (30 tensors: attn q/k/v/output +
qq/kv norms, 256 experts d_ff 512, hc_attn/hc_ffn, indexer, and `nextn.{enorm,hnorm,eh_proj,
hc_head_norm,hc_head_down,hc_head_up}`), probed from the GGUF this session:

    blk.40.nextn.eh_proj.weight      [4096, 2048]  Q4_K
    blk.40.nextn.hc_head_down.weight [8192, 256]   Q4_K
    blk.40.nextn.hc_head_up.weight   [256, 8192]   Q4_K
    blk.40.nextn.{enorm,hnorm,hc_head_norm}.weight   F32 gammas

Acceptance is already measured in the C lineage (see the `qwen4-mtp-draft-path` skill): 67% at n=3,
47/48 greedy agreement, and the traps around it (output.weight projection, hnorm width, per-stream
block input, absolute RoPE, draft-cache tier).

**And that is the retread this entry exists to stop:** `engine/vulkan/src/q4_runner.cpp` contains no
`nextn`/`mtp` handling at all - `grep -n "nextn\|mtp"` is empty - so the Vulkan engine loads 760
dense tensors and never touches the draft head that sits in the same file. The C tools speculate;
the fast engine does not. Wiring the head into the runner is the shortest measured path from 30
tok/s toward the 104.7 bar: one draft costs one block (~1/40 of a token pass) and converts a
full 22.9 ms pass into up to two tokens.
