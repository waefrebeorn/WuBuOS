# The real Strata upstream already has the per-layer persistent MoE that our decode is missing

## Provenance, corrected

Our engine's remote is `origin = joshuaswarren/Strata`, which is a **fork** of
**https://github.com/Niko1221/Strata** (MIT, 63,117 stars, C++, HEAD `53f58154`). The real
upstream is Niko1221, not the fork.

Checked the histories: **there is no merge-base.** Upstream has 11,439 commits we do not
have, we have 259 upstream does not, and they share no common ancestor. So this is not a
branch we can merge - it is a codebase we read and port from, exactly as we did with
`flash_attn_cm2.comp` from llama.cpp. The HF packs are theirs:
`strata-engine/Qwen4-35B-A3B-Strata` (993 likes, 1.77 M downloads/month).

Upstream has **no Vulkan backend at all** (backends: CUDA `.cu`, HIP, Metal, SYCL, spark).
`engine/vulkan` and `vk_rt` are ours; what upstream gives us is the reference semantics and a
test suite (`engine/tests/q4lite/`, `engine/tests/qwen4/`, `engine/tests/gdn/`).

## What their decode actually does (`engine/src/q4lite/q4_moe.cu`, 2,434 lines)

    :1   "One warp computes a row of a weight matrix: lane l owns the 8 weights 8l .. 8l+7 of
          every 256-weight superblock ... accumulates s = fma chain over its 8 products,
          acc = fma(eff, s, acc) over the superblocks"
    :319 k_gemv(const uint8_t* sec4, const ExpertDesc* desc, int layer_base,
                const int* idx, int top_k, int rows, int K, int I, ...)
    :373 "A persistent grid takes work units from a queue (RB rows per warp, one unit =
          nwarps * RB rows): the gate/up rows of all experts first, then the down rows. A
          down unit of expert p waits until all ... " (counters), "The last block to leave
          resets the queue and the counters."
    :352 k_act(...)  "pair p: a = swiglu(gu[p]) / S_xd[e] -> FWHT-128 -> Q8_1"

So, measured against what we spent this session deriving:

1. **One launch per layer over all selected experts.** `k_gemv` takes `ExpertDesc* desc`,
   `idx` and `top_k` - the experts are *data*, not dispatches. Our engine does one dispatch
   per (expert, matrix) and pays for it 366 times a token.
2. **A persistent grid with a work queue**, not a megakernel with grid barriers. That is the
   distinction that explains why our `mk_gdn` megakernel was bit-exact and *not faster*: it
   synchronised phases with a grid barrier, while a queue lets independent units overlap.
   This is the 2.4x we measured ourselves (`launch_lat_test` phase 3: 50 us for one
   `q8_0_mv` dispatch, 20.8 us each for 8 overlapping) - upstream gets it by construction.
3. **Dependency between gate/up and down is handled by per-expert counters**, not a global
   barrier - so the down rows of expert 3 start while expert 5's gate rows still run.
4. **Activations are quantised to Q8_1 after a fused swiglu+FWHT-128**, halving activation
   traffic and folding the rotation into the same kernel.

Estimated effect on us: 1,638 dispatches/token -> ~40 (one per layer). Even at the *single*
dispatch rate we already measured on this GPU (50 us), 40 x 50 us = 2.0 ms of MoE work
against the 5.89 ms we currently spend, before any overlap.

## Their published pack numbers (useful as targets, not as proof for our hardware)

| pack | download | avg bits/weight | same next word as BF16 | changes a 90%-confident word |
|---|---|---|---|---|
| Compact | 11.49 GB | 2.13 | 89.288% | 3.69% |
| Balanced | 22.64 GB | 4.85 | 96.788% | 0.13% |
| Ultra | 28.08 GB | 6.21 | 97.622% | 0.04% |

Also: 10,240 experts (256 per layer x 40), a **0.16 GiB "guide"** that predicts which experts
are needed next so they can be prefetched from RAM/drive, an optional **MTP draft file
(0.38 GB)** for speculative decode, and "starts on 6 GB VRAM". Our IQ2_XXS GGUF is 11.87 GB,
so their **Compact pack is the same size class as what we already run** - their 89.3%
next-word agreement is the quality benchmark for a 2.13 bpw build.

## Next concrete step

Port `k_gemv` + the work-queue scheduler to GLSL as `q4_moe_q.comp`: one dispatch per layer,
grid over a queue of row-units, `ExpertDesc` array in an SSBO, per-expert counters for the
gate/up -> down dependency. Gate it against our existing per-matrix kernels on one real layer
(bit-exact within the existing tolerance), then time it. That replaces 366 dispatches with 1
per layer and is the same 2.4x mechanism we already measured, not a new hypothesis.

## Measured on our GPU: the queue scheduler works (moe_q_probe)

Before writing a fused MoE kernel, prove the *scheduler* on this driver. `shaders/q4/moe_q_probe.comp`
+ `tests/moe_q_test.cpp` implement queue + per-expert counters + end-of-dispatch reset with no dot
arithmetic, so a double-visit or a deadlock is unmissable. 8 expert slots, 16 gate/up units and 8
down units each (192 units), 3 consecutive dispatches.

    blocks  flip  ms     ns/unit  units seen  spin rounds  counters after
      80     0    0.054   94.1    576/576      0            queue=0 blocks=0 experts=0
       8     0    0.151  262.6    576/576      0            queue=0 blocks=0 experts=0
       4     0    0.196  340.8    576/576      0            queue=0 blocks=0 experts=0
      80     1    0.127  221.1    576/576   1708            queue=0 blocks=0 experts=0

`flip=1` hands the down units out first, so a down unit genuinely has to wait for gate/up work
another block is running - that is the dependency path, and it cost 1,708 spin rounds and 2.4x the
time. Every unit was still visited exactly once per dispatch and all counters returned to zero, so
the reset-at-last-block pattern upstream uses (once per layer, preparing the next call) is sound here.

The caveat that matters, researched rather than assumed: **Vulkan gives no forward-progress
guarantee between workgroups** (Khronos Vulkan-Docs issue #2233; the well-known "prefix sum on
Vulkan spins and is allowed to deadlock" discussion). A queue whose units wait on other workgroups
is therefore only sound when every workgroup is co-resident. That is why the probe is run at
80 blocks (20 SMs x 4) and why a genuinely blocking configuration (fewer blocks than waiting units)
was *not* run: it would legally hang the device. Upstream carries the same assumption, and CUDA makes
no stronger promise - they just launch a grid that fits.

Getting the shader to load took one non-obvious step: `moe_q_probe.comp` compiled with plain
`glslangValidator -V` emits `buffer` blocks as storage class *Uniform* (Vulkan 1.0 BufferBlock), and
vk_rt's `reflect_bindings` only recognises storage class 12, so it reported `declared=0` and refused
the dispatch. Build with `--target-env vulkan1.3`, as tools/build_fa_upstream.sh already does.

## The queue is worth 3.90x on real Q4_K arithmetic (q4k_mv_q)

`shaders/q4/q4k_mv_q.comp` is `q4k_mv`'s dot/reduce body verbatim, wrapped in the queue: 16-row
units are pulled from a counter, each describing {matrix, row0} into a DESC table of
{w_byte_off, y_row_off, rows, n_blocks}. `tests/q4k_q_test.cpp`, 4 matrices of 64/32/48/16 rows,
n_in 512, 160 output rows:

    reference   4 dispatches   0.055 ms
    queued      1 dispatch     0.014 ms    3.90x
    bit-identical: YES (0/160 differ), counters back to 0/0

Same bytes in, same bytes out - this is not an approximate fusion.

### What blocks wiring it into decode today

The measured 3.90x needs several matrices writing into ONE output buffer, because the shader has a
single `Y` binding. The places that qualify are already batched (`gemv_x` with IDX+YOFF for MoE
gate/up/down, which is why those are one dispatch per kind). The dense trunk's GEMVs write to
DIFFERENT buffers - `qkvz`, `ba`, `block`, `buf*` - so fusing them needs a Y descriptor array
(`layout(buffer, set=0, binding=0) buffer Y[]` + `NonUniformResourceIndex`). That is the same
`vk::Arg::BArr` plumbing already in production for 25 dl-wrap pieces, so it is a bounded change:
extend q4k_mv_q to index Y, then fuse a layer's dense q4k set (qkv_gate, beta_alpha, ssm_out,
ffn) into one dispatch.

Recorded because it is the difference between "queue is a nice idea" and "queue is worth measuring":
the arithmetic is identical, the speedup is 3.90x, and the only blocker is output-buffer plumbing.

### Blocker removed: the queued kernel can write several output buffers

`q4k_mv_q` now indexes a Y descriptor array (`buffer YT { float yt[]; } ybuf[4]`, `nonuniformEXT`).
`tests/q4k_q_test` splits its four matrices across two output buffers:

    reference   4 dispatches   0.058 ms
    queued      1 dispatch     0.016 ms   3.57x
    bit-identical: YES (0/160 differ), counters 0/0

The array MUST be sized: vk_rt's `reflect_bindings` walks only `OpTypeArray`, so `ybuf[]` reflects
as a count of 1, the second descriptor is never bound, and writes to `ybuf[1]` vanish silently
(measured: 48 of 160 rows zero). With `ybuf[4]` the two-buffer case is exact.
