# Prefill: batch size is worth 17%, and the coopmat path degrades with M

## External references (same GPU, RTX 5050 Laptop 8GB, 32 GB DDR5)

- llamaperf aggregate for this exact card: https://llamaperf.com/gpu/rtx-5050-laptop-8gb
  - Qwen3.6-35B-A3B, llama.cpp fork + hybrid MoE expert cache (800 MiB), Q4_K_XL,
    q4_0 KV, ctx 90000, **ubatch 4096**, n-cpu-moe 40, MTP draft: **~970-1000 tok/s
    prefill, ~40-46 tok/s decode**.
  - Baseline in the same report (ubatch 1024, no MoE cache): ~480 tok/s prefill,
    41-43 tok/s decode -> "the main gain is roughly 2x prefill" from the batch size.
  - Their branch reached 57-62 tok/s decode at 252K context; the "Moex" engine
    reports 826 tok/s prefill / 59-63 tok/s decode.
- Consequence for us: 775 tok/s prefill was never the hardware ceiling - a peer
  doubles prefill purely by raising the batch, and 59-63 tok/s decode is proven
  on this card. Our 35 tok/s decode is ~2x off a real peer, not a theoretical one.

## Measured on our runner (pfbench2, one r.prefill(M) call, steady = 2nd call)

| M | tok/s | note |
|---|---|---|
| 512 | 758.8 / 762.6 (two interleaved runs) | the number every previous leg quoted |
| 1024 | **890.0** | +17% for a larger batch, no code change |
| 2048 | vkQueueSubmit VK_ERROR_DEVICE_LOST (-4) | heap h0 used 6.05 GB of 8 GB; dies on submit, core dumped |
| 4096 | same device loss | |

So prefill scales with batch up to at least 1024 and the 775 bar is cleared by
15% at M=1024 - but see below before believing it.

## The correctness problem this exposed (new, and bigger than the speed)

`tests/q4_runner_test.cpp` mode `prefill` compares a prefill of M tokens against
M sequential decode steps token by token (relRMS on the residual stream + argmax).
It only ever ran at M=8. Added `Q4PF_M=<n>` so it runs at any M; at M>8 the run
uses one synthetic token stream for both paths.

Pass 1 = `PF_GEMV=1`, i.e. per-token GEMV replay, the exact reference:
Pass 2 = the default coopmat int8 GEMM path:

| M | pass1 max relRMS | pass1 argmax bad | pass2 max relRMS | pass2 argmax bad |
|---|---|---|---|---|
| 8   | 5.9e-06 | 0/8   | 1.8e-01 | 1/8 |
| 16  | 5.7e-06 | 0/16  | 1.3e-01 | 2/16 |
| 64  | 1.4e-02 | 0/64  | 2.2e-01 | 16/64 |
| 256 | 1.5e-01 | 11/256| 1.5e-01 | 39/256 |
| 513 | 1.2e-05 | 0/513 | (5-13e-02 typical) | see note |

Reading it: the coopmat path is already 18% relRMS off at M=8 (the gate tolerated
one argmax flip because that was calibrated at M=8), and it degrades to ~40%
argmax disagreement by M=256. The "exact" pass-1 path is clean through 64, dirty
at 256 (11 argmax flips), and clean again at 513 - not monotone, which points at
a routing/threshold rather than a smooth numeric drift: the expert slot table or
the M-dependent kernel choice, not activation quantisation (which is per
(row, 32-group) in q8_act and cannot grow with M).

**Therefore 890 tok/s at M=1024 is a timing result, not yet a usable one**: it is
the coopmat path, and that path's residual stream is 5-15% off the exact path for
anything past a handful of tokens. The 513-token exact run also measured 184
tok/s (2.789 s), i.e. the exact path at large M is 4x *slower* than the 758 tok/s
we already get at M=512, so "just use the exact path" is not the answer either.

Next: bisect the per-stage relRMS at M=256 (the harness already prints it per
token; it needs it per stage) to find which kernel introduces the divergence,
then either fix that kernel at large M or route those stages to the exact path
and keep the coopmat path for the ones that stay clean.
