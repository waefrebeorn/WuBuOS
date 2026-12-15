# Deferred barriers: four independent sources agree, and one is exactly our workload

Research triggered by the leg237 result (two of four dispatch pairs have a barrier they do not need).
The question was not "can we skip barriers" but "what is the correct, general rule" - because `Q4NOBAR`
(blanket removal) was both wrong and slower, and `Q4NB_AFTER` (name pairs) is only a probe.

## 1. NVIDIA, Vulkanised 2026 (Jeff Bolz) - "Scheduling/Barrier Optimizations"

Source: https://vulkan.org/user/pages/09.events/vulkanised-2026/0930-Jeff-Bolz-NVIDIA.pptx.pdf

The talk describes exactly this problem in a compute graph:

- "Rather than a PipelineBarrier between each dispatch, track and defer until needed"
- "Keep lists of unsynced nodes: `unsynced_nodes_written`, `unsynced_nodes_read`"
- "When processing a node: check destination against unsynced written+read; check all srcs against unsynced written"
- "Important to check for tensors overlapping in memory - not just comparing logical tensors"
- "Pre-sort the graph to move independent nodes next to each other, to maximize the benefit of deferred barriers"
- Result: **"Down to 12 syncs out of 35 nodes"**, and **">50% speedup from initial fusion/scheduling work"**

That is the algorithm. Our `Dispatch` already carries `args` as `Buffer + offset`, so a hazard check is
computable without new plumbing: two dispatches are safe to overlap unless one's write range intersects the
other's read or write range.

## 2. VulkanForge v0.4.6 - the same fix in a GDN model, with two numbers we recognise

Source: https://raw.githubusercontent.com/maeddesg/vulkanforge/main/RELEASE_NOTES_v0.4.6.md

- "**G-6: Barrier-elision (+4.6% Qwen3.6 decode)** - removed 10 redundant trailing `VkMemoryBarrier`s in SSM
  step functions that drained the GPU dispatch pipeline between RAW-independent dispatches. GPU-busy fraction
  jumped from **80% to 92%**."
- "**G-7: Async-decode re-enabled (+12.6%)** - the 'async produces 0 speedup' workaround was caused by those
  same trailing barriers stalling the pipeline."

The second one is directly relevant: we measured `Q4ROUTE_ASYNC=1` at 27.2 tok/s vs 28.8 and shelved async as
"worse". VulkanForge found the SAME symptom and the cause was trailing barriers, not asynchrony. **Our async
negative result must be re-run after barrier work, not before it.**

## 3. llama.cpp PR #20377 - GATED_DELTA_NET barriers, our dominant layer type

Source: https://github.com/ggml-org/llama.cpp/pull/20377

- "Load both s_w and s_kg before the first barrier instead of using separate barriers for each. Reduces
  per-token barriers from 3 to 2, eliminating 64 barriers per chunk."
- "Remove unnecessary barrier after A-matrix dot product writes."
- "GDN per-op: 6818 -> 5205 us (**-23.6%**). 16/16 tests pass."

Qwen4-35B-A3B is mostly GDN layers, and our GDN path is `mk_gdn`/`gdn_step`/`prep_*` with a barrier between
each. Three barriers per GDN step is exactly the shape this PR fixed. Bank conflicts also mattered there
("padded s_A stride 64 -> 65"), which is worth checking in our GDN shader independently.

## 4. Queue family: NOT our problem (checked, so it stops being a suspect)

Source: https://gist.github.com/joshuaswarren/c4feecce7fcca0d3416c42dafac9ff93

Per-dispatch cost on RADV: graphics family 3.8-4.9 us, compute-only family 17-19 us, and "removing the barrier
does not change it either". Our `vk_rt.cpp:345` picks the FIRST family with `VK_QUEUE_COMPUTE_BIT`, which on this
NVIDIA laptop is family 0 (graphics+compute). So we are on the fast family already and the 14 us per dispatch we
measure is the dependency chain, not the queue. Ruled out with evidence rather than assumed.

## What this changes in the plan

The remaining work is not "fewer dispatches" (fusion, bounded ~8 ms). It is **deferred barriers with hazard
tracking**, which the NVIDIA talk quantifies at >50% on a 35-node graph, and which two independent GDN/SSM
projects report as +4.6% and -23.6% respectively on their own decode paths. Our 1,608-dispatch chain with 2 of
4 sampled pairs carrying a barrier they do not need is consistent with those source graphs.

Order of work:
1. Hazard-tracked barrier elision in the tape builder (read/write sets from `Dispatch::args`).
2. Re-check `Q4ROUTE_ASYNC` after (1) - VulkanForge's G-7 says our async negative was a barrier artifact.
3. GDN-specific barrier reduction following PR #20377 (3 -> 2 per step) if (1) does not already cover it.

## What the numbers add up to: we are at 23% of roofline, the bar is 66%

With the barrier work exhausted, the accounting is now unambiguous:

```
decode 36.0 tok/s            = 27.8 ms/token
traffic per token (measured) = 2.41 GB
achieved bandwidth           = 87 GB/s   = 23% of 384 GB/s
104.7 tok/s needs            = 252 GB/s  = 66% of roofline
ratio to the bar             = 2.91x
```

**66% of peak bandwidth is an ordinary number for a competent Vulkan GEMV** - it is what llama.cpp is doing when
it hits that decode rate on the same card. So the gap is not dispatch count (barrier elision is now measured out:
+2.9% total), and it is not physics. It is per-kernel bandwidth efficiency, and it is roughly 2.9x.

The precedent that says this is reachable: the same wide-load rewrite that leg230 applied to `q5k_logits` made
that kernel **2x faster per call**. The reason it showed no end-to-end change is that `q5k_logits` runs once per
token, while `q4k_mv` (4.32 ms/token), `q8_0_mv` (3.32), `q6k_mv3` (2.82), `iq2xs_mv` (2.33) and `iq2s_mv` (2.14)
run 110-272 times. Applying the load pattern where it is hot is the same change with the payoff attached.

Concretely, `q4k_mv.comp` today loads a 4-byte word per 4 elements:

    const uint w = w4[qb >> 4u][(qb >> 2u) & 3u];

llama.cpp's M=1 path uses 16-byte vectors (uvec4) per lane and dequantizes into registers/shared memory, so the
instruction count per byte drops ~4x and the kernel stops being issue-bound. It is the same transformation as
leg230, on the kernel that actually dominates.

Order of work from here:
1. `q4k_mv` wide-load body (4.32 ms/token, biggest single line).
2. `q8_0_mv` (272 dispatches/token, 3.32 ms) - the count leader.
3. `q6k_mv3`, `iq2xs_mv`, `iq2s_mv`.
Gate each on `seq:` + `full40`, measure interleaved, and keep only what moves the number.

## INTERFACE FACT: shaders MUST be built with `--target-env vulkan1.3` (SPIR-V 1.6)

Any shader change silently fails at pipeline creation with

    strata-vk: run_graph: more buffer args than declared bindings: q4k_mv declared=0

if the rebuilt `.spv` is SPIR-V **1.0** (what plain `glslangValidator -V` emits). The committed `.spv` files are
SPIR-V **1.6**, i.e. built with:

    glslangValidator -V --target-env vulkan1.3 shaders/q4/<kernel>.comp -o shaders/q4/<kernel>.spv

The engine loads `.spv` at runtime (no shaderc in this build), and its reflection finds zero bindings in a 1.0
module. `-g` does not fix it and is not needed. This cost an hour and a false "the rewrite is broken" conclusion -
record it before it costs another.

## q4k_mv wide-load rewrite: measured NEUTRAL, reverted

With the toolchain fixed, the change (one `uvec4` load per superblock instead of four indexed 4-byte words;
`qwb` is provably 16-byte aligned because `blk` is a multiple of 144 = 9*16) was bit-exact and seq-clean:

    N=48 interleaved, .spv swapped between runs:  old 35.8 / 35.7   wide 33.9 / 35.6

Neutral to slightly negative. So `q4k_mv` is NOT load-instruction-bound in the way `q5k_logits` was: the driver
already fuses those four adjacent 4-byte loads, or the kernel is bound elsewhere (barrier/occupancy). The
"2x per call" precedent did not transfer, and that is now measured rather than assumed.

## The corrected arithmetic: the gap is host-side submit+fence, not kernel bandwidth

Recomputing bytes-per-pipeline properly overturns the "23% of roofline is kernel inefficiency" reading:

- `q4k_mv`: 110 dispatches/token at 39.3 us, and the dense Q4_K tensors are ~9.4 MB each (attn_q [2048,8192]) -
  that is ~1.0 GB of traffic in 4.32 ms = **231 GB/s = 60% of peak**. Not broken.
- Total per-token traffic 2.41 GB at 60% of peak would be **10.5 ms** of kernel time, not 27.8 ms.

So ~17 ms of every token is NOT kernel execution. And it is not GPU idle waiting for the *next* kernel either,
because the host records the whole tape in 2.1 ms/token (leg227 `rec_host`). What is left is the submit path
itself: **51 submits/token, measured earlier at ~264 us per submit+fence = ~13.5 ms/token**, with the GPU starved
behind each one. That is the single largest term in the token and it has never been measured in isolation.

Next measurement (cheap, decisive, not yet done): a null-tape benchmark - submit an empty command buffer and
fence-wait, 1,000 times, and report the mean. If it is ~264 us, the fix is to collapse submits (which requires
GPU-side expert routing so a layer does not need a host readback); if it is 10-20 us, this whole line is wrong and
the 17 ms lives somewhere else.

Do that BEFORE building anything else. It decides between two completely different architectures.

## MEASURED: dispatch overhead is 1.84 us, so the 17 ms is per-dispatch memory-latency exposure

`tests/launch_floor_test` (run from the shader root, shaders are resolved relative to cwd):

```
tape 2000 dispatches: 3.684 ms -> 1.84 us/dispatch (exec+gap)
```

So the launch path is CHEAP: 1,608 dispatches/token cost ~3 ms of gap+launch, not 17 ms. That kills the
"submit+fence is 13.5 ms" hypothesis I wrote one note earlier - and it also kills the plain dispatch-count story.

The number that actually explains it is already in this ledger: the same 4.46 MB `q8_0_mv` dispatch costs
**50 us alone (89 GB/s) but 20.8 us each when eight back up in one tape (214 GB/s)**. A single dispatch pays the
full memory-latency ramp - the SMs go idle waiting for the first lines while nothing else is in flight. With
1,608 small dispatches in a chain, that ramp is paid 1,608 times: ~10-25 us of exposed latency each, which is the
~17 ms.

Which means the only cure that fits the measurements is **fewer, larger dispatches**, i.e. fusion - not barrier
elision (measured +2.9%), not launch reduction (1.84 us), not wide loads (neutral). Fusion gives each dispatch
enough work to keep the memory system saturated across its own ramp.

Fusion order, by measured time and COUNT:
1. dense GEMV groups that share an input (q/k/v at 110-272 dispatches/token across q4k/q8_0/q6k/iq2*),
2. the expert FFN RAW chain silu -> gemv -> wacc (a single fused kernel also removes 2 of its 3 dispatches),
3. GDN prep chain (prep_conv + prep_shift + prep_l2 -> one kernel, 30 layers x 2 dispatches saved).

## leg283: q8_0_mv dispatch census per layer (probe) - four same-x calls fusible into one

Probe (temporary print in Runner::gemv for type 8, reverted): per layer the q8_0_mv dispatches are, in order,
repeating every layer:
    rows=260 n_in=8192 x2    rows=64 n_in=2048    rows=256 n_in=2048
    rows=512 n_in=2048 x2    rows=2048 n_in=512
(the 2048x512 one has a different x width; the 64/256/512/512 are all n_in=2048 = the same `mixed` vector)

Occupancy math (16 rows per workgroup): 64 rows = 4 WGs, 256 = 16, 512 = 32, on 20 SMs. The 4-WG dispatch leaves
80% of the GPU idle, the 16-WG one 20%. Fusing the four same-x dispatches (total 1344 rows = 84 WGs) into ONE
dispatch removes 3 launches/layer (120 per token) and turns three under-occupied dispatches into one full one.
That is the first fusion target: a `gemv_multi` kernel taking a small table {woff, rows, yoff} per matrix and a
row->matrix prefix so block g knows which weight block to read; x is shared.

## leg285: which call sites are the same-x q8 group (constants: NE=2048, NVH=32, NKV=2, HD=256)

  rows=64  n_in=2048  = ssm_beta_alpha (2*NVH=64)   line ~1010/1082  x = mixed
  rows=512 n_in=2048  = attn_k (NKV*HD=512)          line ~1127       x = mixed
  rows=512 n_in=2048  = attn_v (NKV*HD=512)          line ~1130       x = mixed
Hence the fusible same-x set is {ssm_beta_alpha, attn_k, attn_v} (1088 rows, 136 WGs). BUT: ssm_beta_alpha is in
the GDN branch and consumed by gdn_step immediately, attn_k/v are in the attention branch - they are not adjacent
in program order. To fuse: hoist the three gemv_d calls to the top of the layer (all three only read `mixed`,
write different buffers) and dispatch one q8_0_mv_multi covering woff/rows/yoff of all three, then let the
branches consume their outputs. That is the wiring change for leg286 (no shader work left).

## leg288: post-w2 decode profile (N=32 tokens, tape)

    q4k_mv_ilp  169.4 ms / 3520 disp (110/token, 48 us)  5.3 ms/token
    q8_0_mv     125.4 ms / 7744 disp (242/token, 16.2 us) 3.9 ms/token
    q6k_mv3     114.4 ms / 2240 disp (70/token, 51 us)   3.6 ms/token
    q5k_logits   80.3 ms /   32 disp (1/token, 2.5 ms)    2.5 ms/token
    q8_0_mv_w2    6.4 ms /  960 disp (30/token, 6.7 us)   0.2 ms/token   <- new, ~2.4x cheaper per dispatch
    total 837.2 ms / 32 = 26.2 ms/token

q8_0_mv dispatch bandwidth: 260x8192 -> 2.26MB/16us = 141 GB/s; 512x2048 and 2048x512 -> 1.11MB ~ 69 GB/s;
256x2048 -> 557KB ~ 35 GB/s (32 WGs). The 256/512-row ones are bandwidth-poor, so the remaining q8 lever is
split-K over the block dimension (2 WGs per row) or the packed-arena multi fusion - not more occupancy tinkering.
