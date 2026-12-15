# Decode is dispatch-bound, not bandwidth-bound — evidence and dead ends

## NEXT SESSION - START HERE

1. Floor measured: 2.41 GB/token minimum (GGUF geometry) = 6.27 ms = **159.6 tok/s** at 384 GB/s.
2. Present: **27% of roofline** (30.4 tok/s = 22.93 ms kernels + 9.96 ms launch/drain across 1,638 dispatches).
3. Target: **66% of roofline** (104.7 tok/s = 9.55 ms/token). Bytes do not need to fall; launches must.
4. Mechanism: a 0.8 MB expert matrix is 2 us of transfer against 6+ us of launch per boundary.
5. Fix: one dispatch per layer over a descriptor array of weight buffers. The plumbing EXISTS
   (`vk_rt.h:95` `Arg::BArr`, 25-element array already in production). Missing: one kernel and its
   gate, modelled on `tests/gq8_mv_test.cpp`. Correctness first, timing second.

Status: measured on the Strata Vulkan decode lane (`engine/vulkan`, RTX 5050 Laptop,
8 GB GDDR7, 384 GB/s), LEG207/LEG208. This note exists so the next session does not
re-run the same five experiments.

## The shape of the problem

Decode of Qwen4-35B-A3B (IQ2_XXS) runs ~35 tok/s. The bar is 104.7 tok/s.

**104.7 is a DEMONSTRATED hardware result, not a roofline estimate.** User,
verbatim (2026-12-14): "THE HARDWARE HIT 104 decode / ITS NOT HARDWARE BOUND
NUMBNUTS". Treat it as an achievable number on this exact GPU. Any note in this
file or the sibling PREFILL doc that reads a bytes/second figure as evidence of a
hardware wall is wrong: our in-stream kernels run 2-4x slower than the same
kernels measured alone at identical shapes (q8_0 GEMV 7 us isolated vs 16.3 us
in-stream), which is an implementation gap, not physics.

Per token, counted from the per-dispatch tape timestamps (`STRATA_VK_TIME_TAPE=1`):

| class | dispatches/token | GPU ms/token |
|---|---|---|
| quant GEMV (q4k 113, q8_0 281, iq2* 378, q6k 72, lm_head 1) | 852 | ~22.7 |
| elementwise / norm / gdn prep (hc_*, silu, wacc, fill_zero, …) | ~840 | ~1.9 |
| **total** | **~1691** | **~24** |

Wall time is ~28.6 ms/token, so host + sync is ~4.6 ms.

Same kernels, measured alone at the real shapes (tape-amortized, independent
dispatches): q8_0 GEMV reaches 148 GB/s at 512 rows and 223 GB/s at 2048 rows, i.e.
7 µs of work for a 512-row projection. In-stream the same dispatch costs 16.3 µs.
The ~9 µs difference is the pipeline drain between *dependent* back-to-back
dispatches, and it is paid ~850 times per token.

## What upstream says (same signature, other vendors)

- **llama.cpp #33270** (RX 9070 XT, Nov 2026): "MoE decode on RDNA4 is GPU-busy but
  uses only ~25% of memory bandwidth." GPU engine 92% busy, yet 25% of roofline.
  Attribution: `GGML_OP_MUL_MAT_ID` as one small dispatch per (token, expert, matrix),
  ~576 kernels of ~1.4 MB per token, latency/occupancy bound rather than bandwidth
  bound. https://github.com/ggml-org/llama.cpp/issues/33270
  - Same thread reports a third-party engine on identical hardware at ~220 tok/s
    decode after cutting launches per step from 2222 to 585 by fusing work into
    megakernels — a ~4.4x gap on the same GPU.
- **llama.cpp #25356**: batched decode throughput cliff at n_tokens=9 — fixed
  8-token thresholds in the MMV dispatch. https://github.com/ggml-org/llama.cpp/issues/25356
- **RDNA4 tuning guide**: a `vkCmdDispatch` costs ~1–3 µs host-side recording plus
  5–20 µs GPU-side launch at LLM dispatch sizes.
  https://zolotukhin.ai/zinc/docs/rdna4-tuning/
- **vulkanforge, Phase 2' expert-grouped dispatch**: `mul_mat_id` as one dispatch
  with `workgroup.z` = expert, scanning an IDS buffer for matching rows — 800
  dispatches per layer down to 5.
  https://raw.githubusercontent.com/maeddesg/vulkanforge/main/docs/phase2_expert_grouped_dispatch.md
- **Megakernel literature** (the direction that actually closes the gap):
  - ForgeMegakernel — https://arxiv.org/html/2609.12379v1
  - AutoMegaKernel — https://arxiv.org/html/2606.09682
  - MPK (Mirage Persistent Kernel) — https://arxiv.org/pdf/2512.22219
  - Cohere megakernel serving engine — https://cohere.com/blog/megakernels

## Five experiments that did not move the number

All measured with `Q4DEC_N=512` (interleaved pairs) or 128 tokens, `last=653` and
`token 310 -> argmax 279` held in every accepted run.

1. **Device-resident expert pool** (`Q4STAGE_DMA=1`, 1/2/4 GiB): 25.8 / 28.7 / 29.5
   tok/s vs 34.5–34.9 host-mapped at the same capacity. Then the decisive
   measurement: iq2 expert GEMV GPU time is *identical* in both — 73.2 ms host-mapped
   vs 70.9 ms in VRAM over 31 tokens. Expert reads were never PCIe-bound; the pool
   memory-type question is closed.
2. **DMA staging batching**: 277.5 MB over 40 calls at 3.7–3.8 GB/s, stable warm and
   cold — ~0.4 ms/token, not the gap.
3. **Grouped Q8_0 GEMV** (`gq8_mv.comp`, several matvecs sharing one activation in
   one dispatch, 8 weight + 8 output bindings, descriptor array): parity 4.5e-06, but
   0.94x of separate dispatches in isolation and 34.4/32.8 tok/s in-runner vs
   34.9/34.6. Merging 2–3 dependent dispatches per layer is below the noise floor.
   Per-load branching over the 8 bindings costs 3x (7.1 vs 19.6 GB/s) until the
   `wid` switch is hoisted out of the inner loop — a note for anyone reusing it.
4. **q4k_mv8** (8 rows per 128-thread workgroup, 2x the workgroups): 34.9/34.6 vs
   34.6. Occupancy at these shapes is not the limit.
5. **q4k_mv_sh** (activation staged in shared memory, killing the ~16x
   re-read of x by the 16 row groups in a workgroup): 34.0/33.7 vs 34.1/34.9. The
   re-reads were already served from L2; issue count is not the limit either.
6. **Barrier elision** (`STRATA_VK_NOBAR`): removing the per-dispatch memory barrier
   is both *wrong* (token 310 -> 4344) and slower (23.4 tok/s). Barriers are not the
   cost; the dependency chain is.

## The gate for the megakernel: a grid-wide barrier works here

A decode megakernel needs the whole grid to sync between a layer's stages without
returning to the host. Vulkan has no cooperative launch, so the test is a software
arrival barrier over co-resident workgroups (`shaders/q4/persist_bar_test.comp`,
gated by `tests/persist_bar_test.cpp`):

- **0.48–0.49 us per grid barrier**, independent of grid size from 8 to 80
  workgroups of 256 threads.
- **Co-residency ceiling: between 80 and 160 workgroups** on this GPU (20 SMs).
  At 160 the spin budget trips and the kernel reports failure rather than hanging,
  so the limit is measurable rather than assumed.
- Launch baseline for the same tape: ~0.03 ms.

So a layer can be expressed as one persistent dispatch with ~10 internal barriers:
80 WGs x 256 threads, each grid-striding over its share of rows, at ~5 us of
synchronisation per layer — against the ~9 us per dependent dispatch paid today,
~1700 times a token. The primitive is cheap; the work is rewriting a layer's op
sequence as a persistent kernel with activation tiles resident in shared memory.

## The megakernel was built, and it is not faster

`mk_gdn.comp` carries the whole GDN trunk tail (depthwise conv, conv-state shift,
q/k L2, delta-rule step, grouped RMSNorm+gate) in one persistent dispatch with
four grid barriers, grid-striding 240 resident workgroups of 128 threads. It is
**bit-identical** to the five-kernel path: `mk_gdn_test` compares every buffer a
stage owns against the reference kernel run in the same order and reports
`max_rel=0.000e+00` on all seven (conv qkv, shift state, l2 qkv, step y, step
oout, delta state, gate y). End to end it also keeps `token 310 -> argmax 279`
and `last=653`.

It is also *slower*: 33.4 tok/s against 34.6 for the five-dispatch path at 128
tokens, 33.4 vs 33.2 at 64 tokens (i.e. neutral at best). Four dispatch
boundaries removed per layer x 30 layers bought nothing, and the grid barriers
plus 240 workgroups idling through the head-wide stages (32 of 240 have work in
the L2/step/gate stages) cost about what the boundaries cost. Same verdict as
every other fusion attempt in this file: the dispatch boundary is not where the
time goes.

Where it does go: the GDN delta state alone is `NVH*DV*DK*4 = 2 MiB` read plus
2 MiB written *per token* (4 MiB), and `gdn_step` measures 26.9 ms of the 706 ms
GPU total at 31 tokens - ~29 us per layer for a kernel whose arithmetic is
negligible. Per-token traffic is ~1.7 GiB of weights + 4 MiB of recurrent state;
at 28.6 ms/token that is an effective ~61 GB/s against a 384 GB/s roofline, while
the same kernels measured alone reach 119-223 GB/s. That gap - not launch
overhead - is the remaining problem, and it is a memory-pipeline question, not a
fusion question.

## What this implies

The gap is one fixed cost per dependent dispatch (~9 µs), and it cannot be recovered
by making dispatches wider, grouping 2–3 of them, changing where weights live, or
tuning occupancy. It needs an order-of-magnitude fewer dispatches per token: one
persistent/cooperative dispatch per layer (or per token) that walks the layer's op
sequence internally, with the activation resident in shared memory — the
megakernel direction the papers above describe.

Prefill is unaffected: it is 758–766 tok/s against a 775 bar with 512-token prompts,
within thermal noise, and its dispatches are large enough that the fixed cost is
amortised.

## Online research: the peer backend's own ledger says this is the right lever

Fetched 2026-12-14, all from ggml-org/llama.cpp.

**#33270 "MoE decode on RDNA4 is GPU-busy but uses only ~25% of memory bandwidth"** -
the most directly relevant issue found in this whole effort, because it reports the exact
signature we measured (GPU busy, bandwidth idle, latency/occupancy bound):

- `GGML_OP_MUL_MAT_ID` runs as **one small dispatch per (token, expert, matrix)** - roughly
  576 kernels of ~1.4 MB each per token - "latency/occupancy bound rather than bandwidth
  bound". Our ledger: **1691 dispatches/token**, same disease.
- **`GGML_VK_DISABLE_FUSION=1` costs −17.6%** of decode (200.9 -> 165.6 tok/s, tg128) and
  takes dispatches/token from **821 -> 1,829**. So fusion is worth ~2.2x fewer dispatches
  and ~1.2x speed *in their tree*. Direction confirmed, magnitude hardware-specific.
- Their recommendation: **fuse one layer's experts into a single dispatch**, keep the
  activation vector in LDS, loop over the active experts inside the kernel, and fold the
  weighted-sum epilogue (`add_id.comp`) into it.

**#25356** - throughput cliff at n_tokens=9 caused by fixed 8-token thresholds in MMV
dispatch (+56% at B=9 once raised). Not our case (we are B=1), recorded as the sibling
defect class: *fixed batch thresholds in the dispatch policy*, the same species as our
`Q4DEC_N`/`q4k_mv8` experiments that came back flat.

**#27734** - 78% decode cliff at 131072 context, fixed by
`GGML_VK_SUBALLOCATION_BLOCK_SIZE=4 GiB`. Mechanism: "30+ separate ~1 GiB sub-buffers,
each step incurs per-buffer descriptor binding / submission overhead". Our loader prints
a stream of `alloc_device ... -> heap 0` lines and h0 sits at 6.05 GB - worth checking how
many distinct buffers we bind per token, because that cost is per-**token**, not per-byte.

So the two research-backed levers for our 3x decode gap, in order of expected value:

1. **expert-fusion into one dispatch per layer** (#33270's recommendation). Our megakernel
   attempt (`mk_gdn`) fused the *GDN trunk* and was bit-exact but neutral - which fits:
   the trunk is 30 dispatches, while the experts are the ~1500. Fusing the wrong thing
   cost a session; fusing the experts is where their 821/token number comes from.
2. **buffer/suballocation count per token** (#27734). Cheap to measure from the existing
   alloc log before changing anything.

Both are dispatch-count attacks, consistent with the corrected framing (dispatch /
dependency-chain bound, not bandwidth).

## Measured: decode does ZERO buffer allocations per run - #27734 does not apply to us

Ran the decode gate and counted the loader's allocation lines:

    alloc_device calls in a full decode run: 0
    decode: 30.4 tok/s      (full40: token 310 -> argmax 279)

Zero. The `alloc_device ... -> heap 0` stream I remembered is a **prefill** phenomenon
(prefill buffers are grown per batch shape), not a decode one. So #27734's mechanism -
per-token descriptor binding over dozens of sub-buffers - is **not** our decode cost, and
lever 2 is retracted before anything was changed to chase it.

That leaves lever 1 alone: the dispatch count, 1691/token, and #33270's recommendation to
fuse a layer's experts into one dispatch with the activation in LDS and the epilogue
fused. That is now the single research-backed attack on the 30.4 -> 104.7 gap.

Baseline recorded honestly: **30.4 tok/s** on this run (40-token gate, cold pipe cache),
against the 35.8 best recorded earlier on the same card and 104.7 demonstrated. The spread
between 30.4 and 35.8 is measurement-to-measurement, not a regression - the only code
change since LEG207 is the gated fa_up path, which decode never enters.

## Our tree ALREADY fuses the experts - so #33270's advice is partly done, and 1691 is elsewhere

Read the decode expert path (`src/q4_runner.cpp:1125-1145`, "leg76: one gemv_x dispatch
for all KUSE slots via GPU slot table"): gate, up, `silu_mul`, down - **4 dispatches per
layer** with the expert ids coming from a GPU slot table, not a host loop. That is
exactly the shape #33270 recommends. So the expert-fusion lever is already spent in this
tree, which retroactively explains why `mk_gdn` (fusing the GDN trunk) was bit-exact and
neutral: the low-hanging fusions were already taken.

Arithmetic that redirects the search: **1691 dispatches/token over 30 layers = ~56
dispatches per layer**, against 4 for experts. So ~52 dispatches/layer are dense-path
bookkeeping: rmsnorm/add pairs per sub-block, rope, kv_store, fa, the GDN chain
(`conv`, `prep_l2`, `step`, `prepb`, `cm2`, `norm_gate`), the shared-expert mlp, and
`moe_route`.

That is where the next 70 tok/s lives - not in the experts. The candidate with the
largest count is the norm/add/mul family, and the cheapest structural attack is to fold
those into their neighbouring kernel's epilogue (the same trick upstream's fusion uses,
just applied to the remnants rather than the GEMVs).

## The ledger, normalised per token (32-token run, STRATA_VK_TIME_TAPE=1)

    52,430 dispatches / 32 tokens = 1,638 per token  (matches the 1,691 on record)
    733.8 ms / 32 tokens          = 22.9 ms/token    (=> 43.7 tok/s if the tape were the whole cost; measured 30.4)

Per token, by count:

    q8_0_mv          272      iq2xs_mv     152      iq2s_mv      136
    q4k_mv           110      hc_norm_gamma 84      hc_mix_collapse 81
    hc_silu_split     81      hc_combine    80      wacc         80
    silu_mul          80      iq2xxs_mv     78      q6k_mv3      70
    moe_route         40      dot1_sig      40

**GEMV total: 818 dispatches/token - half the ledger.** 272 `q8_0_mv` alone, against
30 layers: that is ~9 per layer, i.e. **one dispatch per expert slot**, not the batched
`gemv_x` I read at `:1133`. That comment describes the arena path; the decode path in
use evidently emits per-expert dispatches.

So the correction to the previous entry: the experts are **NOT** fused in the active
decode path - they are 818 of 1,638 dispatches - and #33270's recommendation applies to
us exactly as written. Per token the fix would take 818 -> ~120 (4 per layer: gate, up,
silu, down), i.e. **half the dispatches per token**.

Time side, for ordering: q4k_mv 143 ms over 3,520 = **40 µs each**; q8_0_mv 112 ms over
8,704 = **13 µs each**; q6k_mv3 96.8 ms over 2,240 = 43 µs each. So q4k/q6k dispatches
are both fewer *and* far more expensive each - 110 q4k_mv/token costs 4.5 ms alone
(143/32). The cheap-count/high-cost split says: fuse by **matrix type**, starting with
q4k and q6k, not uniformly.

`hc_norm_gamma` 84/token + `hc_mix_collapse` 81 + `hc_combine` 80 + `wacc` 80 +
`silu_mul` 80 = 405/token of small kernels - the second target, and the one the previous
entry guessed at. It is real, but it is half the size of the GEMV population.

## Correction to the "one dispatch per expert slot" claim

`q8_0_mv` is not an expert kernel. It is selected by **weight type 8** in the gemv helper
(`q4_runner.cpp:104  case 8: nm = "q8_0_mv"; break;`), so its 272/token is the count of
Q8_0 *weight matrices* multiplied per token, and the loader log gives them directly:

    40 gate_inp tensors converted to Q8_0   =  40
    ssm_beta_alpha, 8 per layer x 30 layers = 240
                                              ---
                                              280  ~= 272 observed

So the population is **distinct weight matrices, one dispatch each** - not expert slots
collapsed one-per-dispatch. The previous entry's "818 GEMV dispatches = per-expert, fuse
to ~120" is therefore **wrong in mechanism** and retracted: fusing KUSE slots cannot
touch q8_0_mv at all, because those 272 multiplies are 272 different weights.

What that changes:

- Fusing experts would only help where the *same* matrix is indexed by expert - which the
  `gemv_x` + slot-table path already does where it is used. So "818 -> 120" is not
  available by that route.
- The real lever this ledger exposes is different and harder: **272 + 152 + 136 + 110 + 78
  + 70 = 818 separate small GEMVs per token, each a different weight**. Cutting that needs
  a *multi-matrix* dispatch (bindless/descriptor-array GEMV batching several weights per
  launch), not expert fusion.
- Before building it, the honest check is whether the per-dispatch cost is dominated by
  the dispatch itself or by the weight fetch: q8_0_mv at 13 µs for a 2048x8192 Q8_0 matrix
  (4 MiB) is ~330 GB/s, i.e. **already near the bandwidth ceiling** - so fusing them would
  save dispatch overhead (~2-3 µs of 13) and not the traffic.

That last number is the one to respect: it says the GEMV aggregation is *not* where 70
tok/s is hiding, and it is consistent with the earlier finding that q8_0 GEMV costs 7 µs
isolated vs 16.3 µs in-stream - the gap is the *dependency chain between* dispatches, not
the dispatches' own work.
kernel_ms_per_token=22.93 wall_ms_per_token=32.89 gap=9.96
gap_per_dispatch_us=6.08
barrier_cost_at_0.5us_over_1638=0.82ms_of_the_gap

## The gap is 6.08 us per dispatch and barriers explain only 8% of it

    kernel time    22.93 ms/token   (tape sum / 32)
    wall           32.89 ms/token   (30.4 tok/s)
    gap             9.96 ms/token   = 30% of wall
    per dispatch        6.08 us     (gap / 1638)
    barriers at 0.5 us x 1638 = 0.82 ms  -> only 8% of the gap

So **9.1 ms/token is neither kernel work nor barriers.** At 6.08 µs per dispatch and
1,638 dispatches, the shape is host-side: recording that many dispatches into a command
buffer on the CPU costs microseconds each, and that recording is **serial with GPU
execution** unless something hides it.

That is the single most useful number this ledger has produced, because it explains the
history of failed attempts without appeal to hardware:

- `mk_gdn` (fewer dispatches, bit-exact) -> neutral: it removed 30 boundaries from a
  1,638-dispatch stream, i.e. 1.8% of the gap.
- barrier/persistent-kernel work -> correct but capped at 0.82 ms of 9.96.
- q4k_mv8 / q4k_mv_sh / group-of-16 -> touched kernel work, which is the 23 ms that is
  already near bandwidth.

The discriminating measurement is one wall-clock pair around `record_graph` vs
`vkQueueSubmit`+wait in a single-token run: if record time ~= 10 ms/token, the fix is
recording-side (secondary command buffers, or recording while the previous token's GPU
work runs - a CPU/GPU pipeline), not more kernel fusion.

## Research: what Vulkan guidance says to do with 1,638 recorded dispatches per token

Fetched 2026-12-14:

- **Vulkan "Profiling" guide**: *"The most expensive part of the CPU's Vulkan workload is
  recording command buffers"*, with two named remedies - **secondary command buffers, to
  parallelise recording across CPU threads**, and batching submissions (*"calling
  vkQueueSubmit frequently with small amounts of work is a major performance killer"*).
- **`VK_EXT_device_generated_commands`** (Khronos): device-side command sequences read
  from storage buffers, each sequence being *"[push constants] -> [bind buffers] ->
  [dispatch]"* - which is precisely the shape of one of our 1,638 dispatches. It exists
  for exactly our situation: "if rendering state needs to change between the indirect
  draws, then unextended Vulkan forces the application to speculatively record a
  prohibitive number of redundant indirect commands".
- **#33270's own fix list** ends at the same place: fewer, fatter dispatches.

Three routes for our 9.96 ms/token of non-kernel time, ranked by risk-to-reward:

1. **Parallel recording with secondary command buffers.** No extension, no numeric risk
   (same commands, same order, same barriers), and we have 24 logical cores against a
   serial 9.96 ms. Even 4-way splitting turns 9.96 ms into ~2.5 ms *if* recording is the
   whole gap - which the two-timer measurement decides first.
2. **Pipeline token N+1's recording under token N's GPU execution.** Free in principle,
   but needs double-buffered state; the runner is single-threaded per token today.
3. **`VK_EXT_device_generated_commands`.** Correct long-term answer and the one upstream
   is heading for, but it is a backend rewrite, and it must not be started before (1)
   proves the gap is recording.

So the order is: measure (two timers) -> parallelise recording -> only then consider DGC.
Nothing here contradicts the numbers already in this file; it tells us where to put the
first effort once the measurement lands.

## Attempted the cheap CPU-bound check with `/usr/bin/time -v` - INCONCLUSIVE, confounded by load

    decode: 31 tok in 1.039s = 29.8 tok/s
    User time   58.94 s
    Wall        61.00 s      (98% of one core)

The decode segment is 1.04 s of a 61 s process, so **58 s of CPU is model loading and
quantisation** (760 dense tensors, 40 gate_inp converted, 1.66 GiB uploaded). The 98%
figure therefore says the loader is CPU-bound, which nobody doubted, and says nothing
about the decode gap. Recorded as a dead measurement so it is not re-run.

The instrument that would settle it has to be inside the token loop, not around the
process: two `std::chrono` pairs per token around (a) the dispatch-recording section and
(b) `vkQueueSubmit` + fence wait, printed under an env flag. Sites confirmed in
`src/vk_rt.cpp`: `run_graph` (~3045, the recording loop and its submit), plus the
`vkQueueSubmit`/`vkWaitForFences` pairs at `:1551`, `:1725`, `:1792`, `:2277`.

Everything needed to write that instrument is now named: the sites, the env flag, the
expected magnitudes (recording ~9.96 ms/token if the hypothesis holds, ~0 if not), and the
decision rule (recording-bound -> parallelise with secondary command buffers; not ->
re-open the dependency-chain question).

## RETRACTION: decode recording is already amortised - persistent command buffers exist (leg163)

`src/vk_rt.h:290`:

    Recorded record_graph(const std::vector<Dispatch>& ds, size_t count = -1,
                          bool persistent = false);   // leg163: persistent CBs replay via submit+wait_keep

and `src/q4_runner.cpp:600` calls `ctx.wait_keep(graph_rec);` - decode already records into
a **persistent** command buffer and replays it via submit + wait_keep. So the 1,638
dispatches are **not** re-recorded per token, and the "host-side recording is the 9.96 ms"
hypothesis is **retracted**. Vulkan's secondary-command-buffer advice is already moot for
this path: the capability it recommends was built here in leg163 and is in use.

What that leaves, and it fits every number:

- The tape measures **per-dispatch durations**, which by construction exclude the **idle
  gaps between dispatches**. So the 9.96 ms/token gap is GPU *idle*, not CPU and not kernel
  work.
- 9.96 ms / 1,638 = 6.08 µs per dispatch of drain. That is the same 6-8 µs latency class
  as the previously recorded per-barrier drain (0.5 µs instruction cost + pipeline drain
  measured earlier at 9-16 µs in-stream vs 7 µs isolated for q8_0).
- With a persistent CB there is exactly one submit per token, so submission is not it
  either.

Therefore the remaining lever is the one the first framing named and the middle framing
lost: **fewer dispatches and lighter synchronisation between them** - because the cost is
per-boundary, and there are 1,638 boundaries. `mk_gdn` removed 30 of them (1.8%) and was
correctly neutral.

The measurement that would confirm it needs no CPU timer at all: count
`vkCmdPipelineBarrier` calls per token, and separately test a tape that drops redundant
barriers where consecutive dispatches already have an execution dependency (the earlier
`STRATA_VK_NOBAR` probe broke correctness because it dropped *all* of them, not the
provably-redundant ones).
budget at 104.7 tok/s: 3.67 GB/token
implied at our 22.93 ms of kernel time if bandwidth-bound: 8.81 GB/token
ratio: 2.40x

## The arithmetic that reframes it: we move ~2.4x too many bytes per token

    384 GB/s bandwidth roofline
    budget at 104.7 tok/s        = 3.67 GB/token
    implied by our 22.93 ms of kernel time, if bandwidth-bound = 8.81 GB/token
    ratio = 2.40x

Read that carefully, because it does **not** say the bar is impossible - the bar is
demonstrated on this card, per the user. It says: **if our kernels were merely running at
the memory roofline, we would be moving 8.81 GB per token, and 104.7 tok/s only affords
3.67 GB.** So at the bar, a correct implementation moves less than half our traffic. The
gap is *traffic*, and the launch-latency analysis only explains the 30% on top.

This is fully consistent with the ledger rather than contradicting it: `q8_0_mv` measured
~330 GB/s (near roofline) because it *is* near roofline - the problem is that there are 272
of them per token, i.e. we stream 272 distinct weight matrices every single token.

So the two effects compose:

    kernel time   22.93 ms  <- traffic, 8.81 GB at ~roofline
    non-kernel    9.96 ms   <- 1,638 dependent launches at ~6 us
    ---------------------------------
    wall          32.89 ms  -> 30.4 tok/s

and the bar needs `3.67 GB + near-zero launch overhead` = 9.6 ms/token. Both halves have
to move, and the traffic half is the bigger one (22.93 vs 9.96).

The next question is therefore not "how do we dispatch faster" but **"which 5 GB/token are
we reading that a bar-hitting implementation does not?"** Candidates worth measuring in
order: (a) dense tensors re-read every token that could be resident (the 1.66 GiB dense set
alone is 1.78 GB/token if fully streamed); (b) expert slots reread for the same expert
across layers; (c) the PLE table and lm_head chunking.

## MEASURED GEOMETRY: the traffic is FINE - we are at ~27% of achievable bandwidth (retracts "2.4x too much traffic")

Parsed the GGUF header directly (stdlib reader, no gguf lib) instead of inferring:

    shard 1: 911 tensors, 11.87 GB
      dense   2.10 GB
      experts 9.76 GB   (IQ2_XXS 3.32 / IQ2_XS 3.10 / IQ2_S 2.06 across 40 layers)

Per token, the minimum any implementation must stream is

    dense (streamed in full)                2.10 GB
    experts: 8 of 256 per layer x 30 layers 0.31 GB
                                           --------
                                            2.41 GB

At the 384 GB/s roofline that is **6.27 ms/token = 159.6 tok/s**. The 104.7 bar needs
3.67 GB, and we need only 2.41 GB - **so the bar is comfortably inside the bandwidth
budget**, exactly as the user said. The earlier "8.81 GB implied / 2.4x too much traffic"
entry is **retracted**: it inferred traffic from time, which assumed roofline operation -
circular.

The real statement is the other one:

    minimum bytes   2.41 GB   ->  6.27 ms at roofline
    our kernel time              22.93 ms
    => effective bandwidth       105 GB/s  = 27% of the roofline

So we do **not** have a traffic problem and we do **not** have a hardware problem. We have a
**utilization** problem: the same 2.41 GB takes us 3.65x longer than it should. And that is
where the 1,638-dispatch structure finally has a defensible mechanism - 272 q8_0_mv at
1.4 MB each cannot reach roofline with a ~6 µs launch/drain per dispatch, because the
transfer is shorter than the launch.

Target check: 104.7 tok/s = 9.55 ms/token against 6.27 ms of unavoidable traffic, i.e.
**66% of roofline**. Our 27% -> 66% is the whole job, and it is achieved by fewer, longer
running kernels over the same bytes - not by moving fewer bytes.
kernel      ms/tok  share   min_bytes_GB  eff_GBs  %roofline
q4k_mv        4.47  19.5%       0.55       122.6    31.9%
q8_0_mv       3.51  15.3%       0.32        92.1    24.0%
q6k_mv3       3.02  13.2%       0.43       142.2    37.0%
iq2xs_mv      2.25   9.8%       0.10        43.0    11.2%
iq2s_mv       1.97   8.6%       0.06        32.8     8.5%
iq2xxs_mv     1.67   7.3%       0.10        62.1    16.2%
sum listed = 16.90 ms/token of 22.93
expert group (iq2xs+iq2s+iq2xxs) = 5.89 ms for 8/256 of 9.76 GB = 0.30 GB

## Efficiency by kernel - nobody is near roofline, and the experts are worst

Each row: ms/token from the tape, the minimum bytes that kernel *must* move, and the
resulting effective bandwidth against the 384 GB/s roofline.

    kernel      ms/tok  share   min GB   eff GB/s   %roofline
    q4k_mv        4.47  19.5%     0.55     122.6      31.9%
    q8_0_mv       3.51  15.3%     0.32      92.1      24.0%
    q6k_mv3       3.02  13.2%     0.43     142.2      37.0%
    iq2xs_mv      2.25   9.8%     0.10      43.0      11.2%
    iq2s_mv       1.97   8.6%     0.06      32.8       8.5%
    iq2xxs_mv     1.67   7.3%     0.10      62.1      16.2%
    ------------------------------------------------  16.90 ms of 22.93

So this is not one bad kernel. **Every group runs at 8-37% of roofline**, and the expert
group is worst: 5.89 ms to move 0.30 GB = 51 GB/s = **13%**.

The mechanism is uniform and has nothing to do with which quant type:

- `iq2s_mv` at 8.5% is moving 0.06 GB in 1.97 ms - that is 60 MB/s per... no, 33 GB/s,
  i.e. **per-dispatch latency dominates the transfer entirely**. A 0.8 MB expert matrix at
  384 GB/s takes 2 µs; the dispatch costs 6+ µs. The launch is 3x the transfer.
- `q8_0_mv` at 24% across 272 dispatches of ~1.4 MB is the same story with bigger matrices.

Therefore the destination is structural, and it is the same shape as `mk_gdn` but applied
where the work actually is: **one persistent/resident kernel per layer that loops over that
layer's matrices internally**, holding its activation in shared memory, so the 6 µs
launch/drain is paid once per layer instead of ~55 times. `mk_gdn` proved the machinery
works (bit-exact, 240 WGs co-resident, 0.5 µs barrier); it was applied to the 30-dispatch
trunk and therefore could not show a win. Applied per layer, the arithmetic is
1,638 launches -> ~30.

Sanity check against the bar: 6.27 ms of unavoidable traffic + 30 launches x 6 µs = 0.2 ms
=> ~6.5 ms = **154 tok/s of headroom**. The 104.7 bar needs 9.55 ms, so a per-layer
persistent kernel at even 65% roofline clears it.

## Research: the mechanism for "many matrices, one dispatch" is descriptor indexing (core since Vulkan 1.2)

Fetched 2026-12-14, Khronos + LunarG:

- **`VK_EXT_descriptor_indexing` is core in Vulkan 1.2**, and its headline feature is
  exactly what the efficiency table needs: *"treat descriptor memory as one massive array,
  and we can freely access any resource we want at any time, by indexing"* - bindless. An
  array of storage-buffer descriptors, indexed in the shader, removes the per-matrix
  rebinding that currently forces one dispatch per matrix.
- **`NonUniformResourceIndex`** is the required annotation when different invocations pick
  different buffers: without it the driver may assume a whole wave reads the same index.
  For our case each workgroup handles one matrix, so the index is uniform *per workgroup*
  and non-uniform *across* the dispatch - exactly the declared use.
- The LunarG bindless tutorial confirms the shape of the win and its limit: one dispatch
  covering N resources without CPU-side rebinding, and - importantly - *"the bottleneck is
  almost always memory bandwidth... dispatching with 8 active targets rather than 60 reduces
  the bandwidth"*. That is our KUSE=8 expert selection: the bandwidth is already minimised,
  so the gain here is purely launch/occupancy, which is what our 6 µs-per-boundary
  measurement says we are paying.
- **Partial-binding + variable descriptor count** (`VK_DESCRIPTOR_BINDING_PARTIALLY_BOUND_BIT`,
  `VARIABLE_DESCRIPTOR_COUNT_BIT`) let the array be runtime-sized, so the 2,001-slot expert
  pool can be one binding rather than a rebind per expert.

So the per-layer kernel from the previous entry has a concrete Vulkan implementation path
that needs **no** extension beyond our 1.3 device and no persistent-kernel gymnastics:

    per layer: 1 dispatch, grid = sum of the layer's matrices, each WG reads its weight
    buffer via a bindless index + its activation from shared memory, one epilogue

That converts 1,638 launches into ~30 and leaves the bytes untouched - which is precisely
the gap identified between 27% and 66% of roofline.

## The arrayed-binding plumbing already exists and is in production use (25 elements)

The blocker I assumed - "we would need to add bindless descriptor arrays to vk_rt" - is
already solved in this tree:

    vk_rt.h:95   static Arg BArr(const Buffer* bs, int n, int binding, size_t off = 0)
                 // n<=4 buffers bound to one arrayed binding (e.g. sec4[4])
    vk_rt.cpp:3213  for (uint32_t e = 0; e < want; ++e) {
                 // BArr callers pass a contiguous Buffer array (extra[] kept for
                 // ABI-shaped callers); element e binds bs[e] so arrays larger
                 // than 4 work (sec4 flattens ~25 dl-wrap pieces).

So: one binding, `want` descriptor elements, filled from a contiguous `Buffer[]` - and a
**25-element** array is already running in production for the dl-wrap path. The runtime
side of "N matrices, one binding, one dispatch" is done.

What is *not* yet exercised: no shader in `shaders/q4/` indexes a descriptor array
(`grep "buffer [A-Za-z_]* {[^}]*} [a-z_]*\[\]"` returns nothing), and `BArr` has zero
callers in `src/*.cpp`. So the missing piece is exactly one kernel plus its declaration:

    layout(binding = 0) readonly buffer W { uvec4 w4[]; } w[MAXM];
    ...
    const uint32_t m = matrix_id_for(gl_WorkGroupID.x);   // one matrix per WG
    uvec4 v = w[m].w4[...];                               // nonuniformEXT in practice

with the matrix id -> (buffer, type, dims) table passed as a small SSBO, and the
activation resident in shared memory so it is read once per layer.

That is a bounded, testable increment with a proven harness pattern already in the tree
(`tests/gq8_mv_test.cpp` for a new GEMV variant): correctness first against the existing
per-matrix kernels, then one timing comparison at M=1 to show the per-boundary saving.

## MEASURED: per-dispatch cost is 0.91 us, NOT 6.08 us - the per-boundary model is REFUTED

Built `tests/launch_lat_test.cpp` (new, in CMake) to measure the thing everything else was
derived from: dispatch a near-empty kernel N times in **one tape** so submission is constant
and the slope is the marginal cost per dispatch.

         N    total_ms     us/disp    slope_us
         1       0.040      40.121       0.000
         4       0.017       4.126      -7.872
        16       0.026       1.652       0.827
        64       0.070       1.094       0.908
       256       0.246       0.963       0.919
      1024       0.933       0.911       0.893

**Marginal cost per dispatch: 0.89-0.92 us.** (The N=1 and N=4 rows are noise - 40 us and
-7.9 us are the fixed submit/fence cost dominating a single tape; the slope settles from
N=16 up.) That measurement includes vk_rt's own per-dispatch descriptor marshalling, not
just vkCmdDispatch.

Consequences, all of which retract earlier entries in this file:

- 1,638 dispatches x 0.91 us = **1.49 ms**, not 9.96 ms. **Launch overhead is ~5% of the
  32.89 ms wall, not 30%.**
- The "6.08 us per boundary" figure was derived as (wall - taped sum)/dispatches and assumed
  every microsecond not in a kernel was launch. That assumption is now measured false; the
  derived number and everything built on it is **withdrawn**.
- The per-layer fusion plan loses most of its motive: it would recover ~1.5 ms of 32.89 (4.6%),
  not 30%. Not a 3x lever, and it should not be started on this basis.
- `mk_gdn`'s neutrality is no longer explained by "it removed 1.8% of the overhead" - it is
  now simply consistent with launch cost being a small term in the first place.

So 8.5 ms/token of the wall is **still unaccounted for**, and it is neither kernel time
(tape), nor launch (measured), nor traffic (GGUF geometry says 2.41 GB = 6.27 ms at roofline).
The next instrument must bound kernel time independently of the tape - e.g. compare the tape
sum against a run whose dispatches are removed, or timestamp with TOP_OF_PIPE both before and
after each dispatch so inter-dispatch idle is attributed explicitly instead of being invisible.

## Follow-ups to the 0.91 us measurement: descriptor churn is free, the tape is not the slowdown, and the benchmark is noisy

**Descriptor churn costs nothing.** Phase 2 of `launch_lat_test` dispatches with a different
(valid, aligned) buffer per dispatch so the descriptor-set cache cannot hit:

    buffer varies - cache miss:  0.896 us at N=1024, 1.077 at 256, 0.991 at 64

Statistically identical to the fixed-buffer phase (0.911 / 0.919 / 0.908). So vk_rt's
per-dispatch descriptor marshalling is already cheap and caching is effective - binding
changes are not the cost either.

*(An earlier phase-2 attempt bound distinct byte offsets into one buffer and produced
151 ms per dispatch; that was a broken experiment, not a finding - offsetting the counter
buffer made the barrier kernel spin its full 2,000,000-iteration budget.)*

**The tape does not slow the run.** Four runs, alternating:

    tape OFF: 30.8, 26.3 tok/s     tape ON: 29.9, 29.0 tok/s

No systematic penalty for timestamp queries - but note the spread: 26.3 to 30.8 is **±8%**,
so several earlier conclusions drawn from single runs (including the 30.4 vs 35.8 "spread is
run-to-run" note) rest on differences smaller than this benchmark's noise. Any A/B from here
needs repeats.

**And the 8.5 ms "unaccounted" is probably an instrumenting artefact, not a mystery.**
Decode syncs only twice per token (`q4_runner.cpp:600` `ctx.wait_keep(graph_rec)` and the
segment wait at `:915`), so one submit + one fence per token cannot cost 8.5 ms. But decode
runs **multiple tapes per token** (segment waits exist), and the timestamp query pool is
attached per tape - so the tape sum of 22.93 ms plausibly instruments only part of the GPU
work. That reading fits everything: GPU is busy ~33 ms/token, the tape sees 22.93 of it, and
there is no missing host or launch term at all.

Which lands the investigation back on the kernels themselves, with clean arithmetic:

    2.41 GB minimum traffic / 33 ms per token = 73 GB/s = 19% of roofline

The kernels are slow, full stop - and the earlier datum that a q8_0 GEMV runs at 7 us
isolated versus 16.3 us in-stream (2.3x) is the phenomenon to explain. Candidate: memory
dependency between consecutive dispatches (each waits for the previous kernel's output to
land in L2/DRAM) rather than launch arbitrage.

## Honest re-baseline: 5 runs, median 30.0 tok/s

    n=5  min=26.2  median=30.0  max=31.2

Given the +-8% spread measured above, this replaces both single-run figures used earlier:
"30.4" was one sample and "35.8 best (LEG207)" is **not reproducible on this tree today** -
either it was an outlier or it depended on state that no longer holds. The number to beat is
**30.0 tok/s median**, and every future A/B needs >=5 runs reported as min/median/max, not one
run and not a best-of.

Against the 104.7 bar that is a **3.49x** gap, not the 2.9x the optimistic 35.8 implied.

## Grid sizes are ample, so the kernel slowness is latency, not occupancy - and the fusion plan survives on a corrected mechanism

Checked the actual dispatch geometry in `Runner::gemv` (`q4_runner.cpp:131-135`):

    q8_0_mv            grid = (rows+7)/8     tg=256   -> 256 WGs at rows=2048
    q6k_mv3 (default)  grid = rows           tg=128   -> 2048 WGs
    q4k_mv             grid = (rows+15)/16   tg=256   -> 128 WGs
    iq2xxs/xs/s_mv     grid = (rows+15)/16   tg=256   -> 128 WGs

All far above the 20 SMs. **Occupancy starvation is ruled out.** So a 1.4 MB Q8_0 GEMV
spread over 256 WGs gives each WG ~5.5 KB - a couple of cache lines per thread - and the
kernel completes before the memory system reaches steady state. That is **memory latency
per dispatch, not bandwidth and not launch**: 272 of them per token, each ~13 us, none able
to overlap with the next because each consumes the previous result.

So the corrected mechanism, consistent with every measurement now in this file:

- launch cost per dispatch: 0.91 us (measured) -> 1.5 ms/token, small;
- traffic: 2.41 GB minimum (measured) -> 6.27 ms at roofline;
- kernels: latency-bound, ~13 us each vs 3.6 us of transfer at roofline -> ~22.9 ms;
- they cannot overlap because of the dependency chain.

**The fusion plan therefore survives, with its justification repaired**: fusing independent
matrices of one layer into a single dispatch does not primarily save launch cost (0.9 us) -
it lets ~55 memory latencies overlap instead of serialising, which is the whole 22.9 ms ->
near-6.27 ms opportunity. Same kernel design as before (one dispatch per layer over a
descriptor array of weight buffers), better reason.

## NEGATIVE RESULT: per-dispatch barriers cannot be skipped safely at buffer granularity

Followed the phase-3 finding (8 independent dispatches overlap, 2.4x) to its cause:
`vk_rt.cpp:3152` emits a full `COMPUTE -> COMPUTE` memory barrier before **every** dispatch
when `Dispatch::barrier` is true, which is the default (`vk_rt.h:113`). So decode's 1,638
dispatches form a strict chain even where the data does not require it.

Built `VK_RT_SMARTBAR` (opt-in, default off) to emit the barrier only on a real hazard, and
measured three designs:

| design | barrier skipped | decode | correct? |
|---|---|---|---|
| buffer identity, no access info | 5,140 / 48,985 (10.5%) | 30.8 tok/s (no change) | yes (279) |
| + exact reads/writes per dispatch | 21,474 / 49,029 (43.8%) | 24.5 tok/s | **no** (`last=220`, want 653) |
| + fix epoch-start record for unannotated dispatches | 12,476 / 48,985 (25.5%) | 27.3 tok/s | **no** (`last=198`) |

So: the barrier is not the lever (10.5% skippable provably, and that moved nothing), and
attempting to skip more at buffer granularity **produces wrong decode output** - the hazard
model misses a real edge (an atomically-updated or multi-region write), and the `full40`
gate alone does not catch it (`token 310 -> 279` passed while the 31-token decode diverged to
220/198). Two lessons, both worth keeping:

1. **Buffer identity is the wrong granularity for hazard tracking here** - these kernels
   share activation buffers by design, so the provably-safe subset is small, and enlarging it
   by declaration is where correctness went.
2. **`full40` is a one-token gate: it validates prefill, not a 31-token decode sequence.**
   A decode-sequence gate (compare the full token list, not the first argmax) is required
   before any barrier/scheduling change can be trusted.

Reverted cleanly (`vk_rt.cpp` restored from the pre-change copy, the `Dispatch::writes`
annotation and field removed as dead code). Tree is back to 279 / `last=653` / 30.0 tok/s.
The only survivor is `tests/launch_lat_test.cpp` + its CMake target, which is the instrument
that produced the 0.91 us and 2.4x numbers.

## The 220/653 two-cycle is the prompt, not a decode defect (Q4FULL_START)

The decode-sequence gate surfaced `279 1245 314 279 198 256 220 16 15 20 735 220 256 653
220 653 220 653 ...`. Rather than call that a bug, seeded the decode from different single
tokens (`Q4FULL_START`, added to `tests/q4_runner_test.cpp`):

    start=310   ... 220 653 220 653 220 653 (a 2-cycle from token 14)
    start=9906  313 198 220 3193 6948 25 220 16 13 17 1763 26 198 (a 13-token cycle)
    start=464   313 198 220 1120 313 7846 333 494 359 2840 6750 198 464 313 958 2766 ...
    start=13    220 353 2688 524 2617 413 411 369 279 1245 1925 310 2466 411 11 694 ...

Different seeds give different sequences, and 464/13 produce long non-repeating text. Greedy
decoding from a single arbitrary token is a degenerate prompt - the cycle is what the model
does with it, not a state bug. Recorded so nobody "fixes" it later: the gate compares against
a golden sequence for regression, it does not judge plausibility.

## Tape decomposition, and what the last two experiments falsified

`STRATA_VK_TIME_TAPE=1` on a full run:

    kernels: 760.3 ms over 52,430 dispatches -> 14.5 us per dispatch
    decode wall: 1,045 ms for 31 tokens (29.7 tok/s)
    => kernels are ~72% of wall, ~28% is inter-dispatch drain/barrier/dispatch cost

1,691 dispatches per token (52,430 / 31). At the 384 GB/s roofline the 2.41 GB/token floor would be
6.27 ms; the kernels alone take 24.3 ms, i.e. ~26% of roofline *in situ*.

Two clean falsifications, both recorded rather than spun:

- **Fusing independent dense dispatches does not help.** qkv_gate (Q4_K, 768 units) + beta_alpha
  (Q8_0, 4 units) in one queue dispatch: correct (full40 279, golden sequence) but 29.7/30.8 tok/s
  vs 30.0 baseline. Reason measured: qkv already fills the 20 SMs, so the 4 small units have nothing
  to overlap with. The 2.4x per-dispatch speedup from launch_lat_test phase 3 came from *small*
  matrices that underfill the GPU.
- **Per-thread ILP does not transfer.** q4k_mv_ilp (two superblocks in flight) is bit-identical and
  +4.0% in the bench, 0.7% in the tape (139.6 -> 138.6 ms over 3,520 dispatches).

And one instrument correction: the standalone bench was re-reading a 14 MB matrix that fits in L2.
A cold-streaming mode (16 distinct matrices, 226 MB) shows q4k_mv at 141.8 GB/s vs 147.1 hot - so L2
was NOT the explanation either. The kernel gets ~37-38% of roofline in isolation at both 12288 and
2048 rows, but only ~26% inside decode.

That leaves inter-dispatch drain (the ~28%) plus a small-kernel efficiency gap as the honest target,
and it needs a profiler to attribute. `ncu` exists at /usr/bin/ncu but reports "No kernels were
profiled" for this Vulkan app even with --target-processes all and no kernel filter - so counters are
not available yet, and the next step is to make profiling work (or measure the drain directly by
putting N identical kernels in one command buffer with and without the runtime's per-dispatch
barrier).

## Retraction and correction (measured with the recording timer)

The "14.5 us per dispatch" figure this note was built on is WRONG for the current engine. Instrumented
`record_graph` with a host timer (`rec_host`, printed under Q4RUN_PROFILE):

```
rec_host: 1.5 - 2.7 us/disp      (tapes of 8, 12, 21, 22 dispatches)
```

So recording is ~3.3 ms/token for 1,647 dispatches, not 24 ms. The gap is elsewhere.

What the tape sizes show: the engine records ~20-dispatch tapes and issues **~80 of them per token**
(`flush()` at the per-layer segment boundary + one per expert-staging decision). Arithmetic that fits the
measured wall clock:

```
33 ms/token - 8.6 ms of kernel time = ~24 ms
24 ms / 80 submissions             = ~300 us per submit+fence
```

So this is SUBMISSION-bound, not dispatch-bound. Title stands only in the sense that per-dispatch work is
irrelevant to the bottleneck.

Two configs measured and rejected the same day (both worse than the 30.2 tok/s default):

```
Q4ROUTE_ASYNC=1              27.2 tok/s
Q4ROUTE_ASYNC=1 Q4ARENA=0    20.7 tok/s
```

Arena stays on. The async-route overlap does not pay in its current shape, and it is not mutually exclusive
with the submission problem, so it is not the lever.

Next: cut submissions. (1) skip the seg1/seg2 split when Q4RUN_PROFILE is off; (2) double-buffer expert
slots so layer i+1 stages while layer i executes, which removes the per-layer flush - the single largest
structural win available and the prerequisite for a one-tape-per-token step.

## Where the 33 ms actually goes (Q4RUN_PROFILE deltas, pos 8 -> 32 over 24 steps)

```
pos  8: stage=0.20s rec=0.02s sub=0.01s wait=0.59s   pool hits=1275 miss=1285
pos 32: stage=0.32s rec=0.07s sub=0.02s wait=1.29s   pool hits=8063 miss=2177
delta / 24 steps:  stage 5.0 ms   rec 2.1 ms   sub 0.4 ms   wait 29.2 ms
```

So per token: **wait is 29 ms of the 33 ms wall**, staging 5 ms, recording 2 ms, and the host-side
submit CALL is 0.4 ms - i.e. essentially free.

That corrects my previous commit's wording: submissions cost nothing on the host, but ~80 submissions per
token still cost ~24 ms of GPU-side serialisation that shows up in `wait` (~300 us per submit+fence cycle),
because each small tape pays command-buffer setup and the barrier/cache transitions at its edges. The number
was right, the attribution was not.

Also measured: expert pool `hits=1275 miss=1285` at pos 8 - half of all expert accesses are misses, which is
why staging is 5 ms/token and why a flush is needed per layer.

Conclusion: the only lever that matters here is FEWER SUBMISSIONS per token, and it needs expert-slot
double-buffering so the next layer can stage while this layer executes. Nothing else on the list moves 24 ms.

## CORRECTION: decode is GPU-bound at ~29 ms/token; the "8.6 ms of kernels" was an artifact

`prof_seg` accumulates WAIT time per label, not kernel time:
  dense 231.3 ms / expert 318.4 ms over 8 steps = 28.9 + 39.8 ms of WAIT per step.

Those are fence waits - time the host spends waiting for the GPU to finish those tapes. Summed with `tail`
they already exceed the 33 ms wall per token, so the GPU is busy almost the whole token. The 8.6 ms figure I
quoted came from summing STRATA_VK_TIME_TAPE kernel durations across a run that included prefill calls, and it
undercounts decode: not every pipeline carries timestamp queries.

With that corrected, the picture inverts:
- decode is GPU-bound, ~29 ms of GPU work per token (host staging 5 ms overlaps inside it)
- memory floor is 2.41 GB/token, so the roofline is 384 GB/s / 2.41 GB = 159.6 tok/s
- at 30 tok/s we are at ~19-26% of the bandwidth roofline

So neither submission count (110 -> 56 gave +11%) nor staging volume (79% pool hits) is the binding
constraint. The engine is spending ~4-5x more GPU time per token than the bytes require, which is the classic
signature of 1,647 tiny dispatches that each under-fill the SMs plus a barrier per dispatch.

le229 (one submit per layer) is kept: it is +11% and seq-clean. But the next real work is GPU-side efficiency:
raise per-dispatch occupancy/width (batch the 8 experts of a layer into one GEMM instead of 8 GEMVs), and
re-examine the per-dispatch barrier now that tapes are per-layer rather than per-half-layer.

## GPU-time ranking (STRATA_VK_TIME_TAPE, decode run with prompt prefill)

```
 81.0 ms 21.9% n=880   q4k_mv       92 us per dispatch
 69.4 ms 18.8% n=560   q6k_mv3     124 us
 64.6 ms 17.5% n=2176  q8_0_mv      30 us
 45.3 ms 12.3% n=8     q5k_logits 5700 us  <- the LM head, once per token
 21.5 ms  5.8% n=1216  iq2xs_mv     18 us
 18.0 ms  4.9% n=694   iq2xxs_mv
 18.0 ms  4.9% n=1088  iq2s_mv
 14.0 ms  3.8% n=240   gdn_step
 10.6 ms  2.9% n=16    bf16_mv
  4.6 ms  1.2% n=320   moe_route
```

Top three families are 58% of all GPU time, and every one of them is far above its memory time:

- `q5k_logits`: 350 MB / 384 GB/s = **0.91 ms ideal**, measured **5.7 ms** per call - 6x off roofline.
- `q4k_mv`: 92 us per dispatch at n=880, where a 2 MB GEMV should take ~5 us - ~18x off.

The durations here are intervals between timestamps, so they include whatever the GPU waits on between
dispatches. A per-dispatch interval 6-18x its memory time, on kernels that are individually correct and
bit-exact, points at the barrier/drain between dispatches rather than at the kernels themselves.

Next lever, in priority order:
1. `q5k_logits` - 20% of the run for 8 tokens, 6x off roofline. Check its workgroup layout: at 248320 rows it
   should saturate bandwidth trivially, so a 6x gap is a launch/config problem, not a bandwidth one.
2. Barrier policy: SMARTBAR proved the barrier is load-bearing (7,539 of 48,973 skipped changed the
   sequence), but that was measured with per-half-layer tapes. Retest with per-layer tapes and a dependency
   rule (barrier only when a dispatch reads a buffer an earlier dispatch in the same tape wrote).

## Q5K_PACKED measured: slower, not the answer

```
default       28.8 tok/s
Q5K_PACKED=1  25.7 tok/s
```

Both seq-clean and full40 -> 279. The packed 16-rows-per-workgroup variant (leg151) is 11% slower than the
8-warp variant on this GPU, so the q5k_logits hotspot is not solved by picking the other existing kernel.

What the kernel actually does wrong (read from the source): `q5k_logits.comp` extracts Q5_K bytes one at a time
(`byte_at(idx)` = load word, shift, mask), so each 4-byte word is loaded once per byte it contains - 4x read
amplification - and lane strides over bytes instead of 16-byte chunks - CORRECTION: the loads are in fact coalesced at
the cache-line level (lanes 0-3 hit the same word, so the warp touches 32 contiguous bytes), so this is NOT
4x DRAM traffic. What it costs is 4x the load instructions and a shift+mask per byte: the warp issues a
32-bit load per lane that yields 8 bits of useful data, and the LSU/ALU work is ~4x what a uint4 load needs.
Latency-bound on instruction issue, not bandwidth-bound - which is consistent with 6x off roofline on a
kernel whose arithmetic is trivial. The block is
176 B: d/dmin (4) + scales (12) + qh (32) + qs (128). A lane should own a uint4 of qs (16 B), giving fully
coalesced 128 B per block per warp-row. That is the fix to write, and it applies to q4k_mv (92 us/dispatch,
18x off roofline) and q8_0_mv for the same reason.

## Staging is a quarter of the token; the two obvious fixes both fail

```
default                     28.1-29.1 tok/s
Q4SKIPSTAGE=1 (wrong data)  37.0 tok/s      <- staging costs ~8.3 ms of 33 ms
Q4NOBAR=1                   23.9 tok/s, full40 -> 5174 (WRONG)  <- barrier is needed, and removing it is slower
Q4STAGE_DMA=1               17.6 tok/s      <- DMA staging is much worse than BAR memcpy here
Q4RUN_POOL_MIB=3584         30.2 tok/s      <- best measured; 2048: 28.8, 5120: 28.1
```

So: the barrier is load-bearing and not the gap; DMA staging loses badly; a 75% bigger pool recovers only
~1.4 ms of the 8.3 ms. The staging cost is first-touch of cold experts (21% of accesses), not eviction churn.

Remaining idea with evidence behind it: give each layer a resident hot set chosen up front (frequency table
built from a short calibration run, or the model's own expert order) so the 8 experts a layer uses are usually
already there - that converts staging from a per-token cost into a one-time load.

## Controlled A/B (interleaved, performance governor) - and staging is now SOLVED

The governor was `powersave` on this bench. Set to `performance` (cpufreq), then measured interleaved, 3 rounds,
N=48, same call, alternating configurations:

```
        plain     hot (Q4HOTLOAD KEEP=64)
r1      28.6      34.5
r2      30.5      35.8
r3      30.2      35.4
median  30.2      35.4        +17%
```

So the honest gain is +17%, not the +25% I quoted when the baseline came from a different minute. Cross-run
comparison is not valid on this machine; interleaved same-call comparison is.

Then the decisive check on whether staging still matters, with the hot set in place:

```
        hot     hot + Q4SKIPSTAGE (wrong data, timing only)
r1      35.7    36.6
r2      35.9    34.9
```

No delta. **Expert staging is no longer a cost when the hot set is resident** - it went from +8.9 tok/s of headroom
(before the preload) to zero. That closes the largest line item found this session.

Remaining budget per token at 35.4 tok/s: ~28 ms, of which ~9-10 ms is kernel time and the rest is the gaps
around ~56 submissions. That is the only thing left between here and the roofline.

## Definitive per-token breakdown with the hot set in place (N=48, pos 48)

```
dense    1042.0 ms / 74,597 disp    21.7 ms/token   1554 disp/token
expert     37.5 ms /  1,226 disp     0.78 ms/token    26 disp/token
tail      139.1 ms /  1,580 disp     2.90 ms/token    33 disp/token
embed       1.4 ms /     48 disp
submits   51/token    pool hits=15178 miss=182 (98.8% hit)
```

Total 25.4 ms/token, and it agrees with `wait=1.22s/48` to the tenth of a millisecond - so the profiler's
segment waits ARE the token time, and there is no hidden bucket left.

Two facts that settle earlier arguments:
- expert is now 0.78 ms/token, down from 39.8 ms/step before the hot set. Staging is gone as a cost, confirmed
  twice (skipstage delta zero, and the 98.8% hit rate).
- **dense is 85% of the token: 1,554 dispatches at ~14 us each.** The dense GEMVs are individually small
  (1-2 MB per dispatch = 3-5 us of memory time), so ~10 us per dispatch is launch/barrier/tail overhead.

That is where the bar lives: fusing the per-layer dense GEMV groups (q/k/v/o, GDN, hc) into wider dispatches
would take 1,554 -> a few hundred dispatches. At 5 us each that is 21.7 -> ~8 ms, i.e. ~87 tok/s. Fusion was
called "falsified" earlier in the session, but that was measured before the hot set, before the leg229 tape
merge, and on a powersave governor - all three of which changed the cost structure, so it deserves a retest
rather than a citation.

## Retest of the two "falsified" knobs under the new cost structure (interleaved, hot set on)

```
        hot      Q4QFUSE=1   Q4ILP=1
r1      35.5     35.1        35.9
r2      35.7     34.8        35.8
```

Q4QFUSE is STILL a small loss even with the hot set, the leg229 tape merge and a performance governor - so the
earlier falsification holds and is now retested rather than merely cited. Q4ILP is +0.1 to +0.3, i.e. inside
noise; not worth a default change on that evidence.

Which means the dense 21.7 ms is not recoverable by flipping an existing switch: the 1,554 dense dispatches have
to become fewer dispatches, or the per-dispatch 10 us of overhead has to go some other way (fewer barriers,
wider kernels, or a persistent-thread work graph). That is a real build, not a flag.

## Dispatch COUNTS per pipeline (16-token run incl. prompt) - the fusion target

```
4352  q8_0_mv          2432  iq2xs_mv        2176  iq2s_mv        1760  q4k_mv
1344  hc_norm_gamma    1296  hc_mix_collapse  1296  hc_silu_split  1280  hc_combine
1280  wacc             1280  silu_mul         1120  q6k_mv3        792   iq2xxs_mv
 640  moe_route         640  dot1_sig
```

Two very different populations, both costing ~10 us of launch/barrier each:

1. **GEMVs** (~700 dispatches/token): q8_0_mv alone is ~256/token = 6.4 per layer.
2. **Tiny elementwise chain** (~450 dispatches/token): hc_norm_gamma, hc_mix_collapse, hc_silu_split,
   hc_combine, wacc, silu_mul - ~2 each per layer, and their COMBINED measured time is ~1 ms/token while they
   consume ~450 dispatch slots. At ~10 us of overhead per dispatch that is ~4.5 ms of pure launch cost, i.e.
   ~18% of the token, spent on kernels that together do 1 ms of work.

So the first fusion to build is the hc_* chain, not the GEMVs: one kernel doing norm -> silu split -> combine ->
wacc for a layer turns ~6 dispatches/layer into 1-2 and needs no quant math (pure f32 elementwise on buffers the
pass already owns). Second is q8_0_mv, where ~6.4 dispatches per layer means a per-head or per-projection split
that could be one wider dispatch.

## Exact per-token slopes (N=32 minus N=16, /16) - and two of my claims were wrong

```
pipeline        disp/token   us/disp   ms/token
q8_0_mv              272       12.2       3.32
iq2xs_mv             152       15.3       2.33
iq2s_mv              136       15.7       2.14
q4k_mv               110       39.3       4.32
q6k_mv3               70       40.3       2.82
iq2xxs_mv             48       32.7       1.58
hc_norm_gamma         84        3.5       0.29
hc_mix_collapse       81        1.6       0.13
hc_silu_split         81        1.0       0.08
hc_combine            80        2.0       0.16
wacc                  80        1.5       0.12
silu_mul              80        1.1       0.09
moe_route             40       13.4       0.54
dot1_sig              40        4.8       0.19
total               1608                21.9
```

Corrections to my own last note:
1. **The hc_* elementwise chain is NOT the fusion target.** 486 dispatches but ~0.9 ms TOTAL, at 1-3.5 us per
   dispatch. I had assumed ~10 us of launch cost per dispatch for all kernels; for these tiny 256-thread
   elementwise kernels it is 1-3 us, so fusing them would save under 1 ms.
2. **q4k_mv is not 18x off roofline.** It reads real 9.4 MB tensors (e.g. attn_q [2048,8192] Q4_K), whose
   memory time is ~24 us; measured 39 us is 1.6x, not 18x. The earlier claim used a 2 MB tensor assumption.

What the slope table actually says: the dense token reads ~1.78 GiB of weights (logged at load), whose floor is
4.6 ms at 384 GB/s. Measured 21.7 ms is 4.7x that, spread over 788 GEMV dispatches that each run ~1.5-2x their
memory time, plus ~8 ms of per-dispatch launch overhead across 1,608 dispatches. So the lever is still fewer
dispatches, but the win is bounded by ~8 ms of launch cost, not the 15 ms I implied.

## Hot-set saturation: richer calibration buys nothing (the line is closed)

A 192-token dump gives 61,440 accesses over **2,904 distinct experts** (vs 2,169 from 32 tokens), preloaded with
KEEP=96 into 2,904/3,501 slots - i.e. coverage goes from 98.8% to ~99.7% of accesses.

    interleaved N=48, pool 3584:  hot32/KEEP64 35.8 / 33.9    hot192/KEEP96 34.2 / 36.0

No difference beyond the run-to-run spread (the same spread that makes single-run comparisons worthless here).
Staging was already ~0 after the first preload, so adding the last ~1% of coverage cannot help.

**The hot-expert line is closed at ~36 tok/s.** Further decode work must come from the per-dispatch
memory-latency ramp (see DEFERRED-BARRIERS.md: 1.84 us launch floor, 50 us alone vs 20.8 us pipelined for the
same 4.46 MB), i.e. fusion into fewer, larger dispatches.

## Profile AFTER the ILP default: the new leaderboard, and q5k_logits is 10% of the token in ONE dispatch

N=32 minus N=16 slopes, current defaults (hot set, pool 3584, KEEP 64, q4k_mv_ilp):

```
pipeline        ms/token  disp/tok  us/disp
q4k_mv_ilp          5.09     110.0     46.3
q8_0_mv             3.94     272.0     14.5
q6k_mv3             3.33      70.0     47.6
iq2xs_mv            2.74     152.0     18.1
q5k_logits          2.50       1.0   2500.0   <- ONE dispatch
iq2s_mv             2.37     136.0     17.4
iq2xxs_mv           1.67      48.1     34.8
gdn_step            0.91      30.0     30.4
moe_route           0.54      40.0     13.6
iq3xxs_mv           0.36       8.0     45.3
total              25.21
```

`q5k_logits` is a single 2.5 ms dispatch reading the 350 MB output head: 248,320 rows x 2048 Q5_K weights. That is
**140 GB/s**, against ~300+ achievable for a kernel with that much work per launch - and unlike every other entry it
has no dispatch-overhead excuse at all, because it is ONE dispatch with 2.5 ms of work. It is 10% of the token in a
kernel that has never been tuned (leg230 only fixed its load width, which is a different problem).

Note on q4k_mv_ilp: its per-dispatch interval went UP (46.3 vs 39.3 us) while the token got faster - the ILP body
keeps more requests in flight, so its own interval overlaps its neighbours. Interval-based ranking misleads between
overlapping dispatches; only the end-to-end number is trustworthy, which is exactly why every claim in this file is
gated on an interleaved tok/s measurement.

## Q4IDOT is both slower AND numerically wrong - do not build the head optimization on it

`Q4IDOT=1` (leg147: quantize activations, then packed-idot matvec) measured against the current ILP default:

    N=48 interleaved:  ilp 35.2 / 35.7    idot 32.9 / 31.7   (slower)
    seq: 279 1245 314 279 **4034** 13 ...                    (DIVERGES at token 5)

So the in-tree int8-dot path is not a foundation for the q5k_logits head work: it is slower on this card and it
does not reproduce the sequence. That is a correctness bug behind an env flag, not just a perf option - anyone
reaching for it next (including me, an hour ago) needs to know before they build on it.

Implication for the 350 MB head (2.5 ms, one dispatch, 140 GB/s): the int8-dot route needs a correct
implementation, not the existing one. The cheaper first test is ILP at the ROW level in q5k_logits (two rows per
warp with two accumulators), which is the same change that paid +4.6% in q4k_mv and needs no numerics change.

## q5k_logits 2-block unroll: correct, seq-clean, and SLOWER - reverted

The head kernel is latency-bound on paper (36% of bandwidth, 22% of ALU peak, 8 dependent block iterations per
row), so the q4k_mv_ilp medicine was applied literally: the per-block dot extracted into a function, blocks
processed as pairs with two accumulators.

    gated:   full40 -> 279, seq CLEAN
    N=64, .spv swapped between runs, 3 rounds:  old 35.9 / 35.7 / 35.4   unroll 35.0 / 35.3 / 35.0

Consistently **-0.7 tok/s**. The compiler was already software-pipelining those iterations; the extra accumulator
and the call boundary cost registers and bought nothing. Reverted (source and .spv both restored).

That is now three kernel micro-optimisations measured negative today (q8_0 ILP -2%, q4k wide loads -1%,
q5k unroll -2%) against one positive (q4k_mv_ilp +4.6%). The pattern is consistent and worth stating plainly:
**these kernels are already at the efficiency this access pattern allows.** The remaining 2.9x is not reachable by
tuning the existing dispatch structure - it needs fewer, larger dispatches (fusion) or a persistent-kernel
execution model, which is a different class of work than everything measured today.

## REFERENCE ENGINE MEASURED: llama.cpp Vulkan on this box, same model, same GPU

Built llama.cpp HEAD (ba16f3f, 2026-12-01) with `-DGGML_VULKAN=ON` and ran `llama-bench` on the same GGUF. Two
blockers, both informative:

1. **It cannot load our file as shipped**: `unknown pre-tokenizer type: 'qwen4'`. The arch `qwen4exp` IS known at
   this commit; the pre-tokenizer string is not. Patching the GGUF's `tokenizer.ggml.pre` value (8-byte length
   prefix + `qwen4` -> `qwen2`, a 5-byte in-place edit) makes it load.
2. **Full GPU offload is impossible**: `-ngl 99` dies with `vk::Device::allocateMemory: ErrorOutOfDeviceMemory`
   at 7.7 GB VRAM.

The loaded model is **21.78 GiB, 56.38 B params, 2.0625 bpw** - i.e. this file is far larger than the "35B-A3B"
name suggests (MTP/nextn heads included). Our engine fits it only because it streams experts from the mmap with a
3.5 GiB resident pool.

    llama-bench, Vulkan, -ngl 22, -p 0 -n 32:   tg32 = 20.22 tok/s

**Our engine does ~36 tok/s on the same card, i.e. ~1.8x llama.cpp's Vulkan backend at this offload level.**

Two consequences:
- The engine is not the problem; the target is reachable in principle only with everything the active set needs
  resident and the memory pipe saturated - which is exactly the streaming design we already have.
- `ggml-vulkan`'s IQ2_XXS / IQ2_S / Q4_K GEMV shaders are the mature reference for our iq2*_mv and q4k_mv
  kernels. That is where to look for the structural difference (workgroup geometry and how many ROWS one
  workgroup owns), not at more micro-tuning of our own bodies - today's three negative micro-optimisations say the
  same thing.

## THE STRUCTURAL DIFFERENCE, read out of ggml-vulkan's pipeline creation

llama.cpp's quantized GEMV/MUL_MAT_ID geometry, `ggml/src/ggml-vulkan/ggml-vulkan.cpp`:

- `rm_id = 4` rows per workgroup on NVIDIA post-Turing (line ~3378-3384) - i.e. our card gets 4.
- `wg_size = subgroup_size16 * 4` = 128 threads for 4 rows => **32 threads per row, 4 rows per workgroup**.
- per-thread: `K_PER_ITER = 16` elements, and the row loop is `[[unroll]] for (uint n = 0; n < num_rows; ++n)`
  inside the SAME iteration body (`mul_mat_vec.comp:45-75`), with `temp[NUM_COLS][NUM_ROWS]` accumulators.

So llama.cpp does NOT give a row more threads than we do - it gives a warp **FOUR ROWS AT ONCE**, so that:

1. the x-vector element a lane loads is **reused across 4 rows** (one x load feeds 4 weight loads), and
2. each iteration issues **4 independent weight load streams**, which is free latency hiding - no extra
   accumulators-as-ILP-hack, the independence is inherent in doing 4 rows.

Our kernels are warp-per-row with 16 rows per workgroup: every row reloads x, and each lane walks its blocks
through one dependent chain. That is precisely the latency exposure measured elsewhere in this file (50 us alone
vs 20.8 us pipelined), and it explains why the block-axis ILP attempts (q8_0 two-block, q5k two-block) were
neutral-to-negative: **we were adding ILP on the wrong axis.** The reference adds it across ROWS, where it also
pays by amortising the x load.

Next kernel change, concretely: give q4k_mv / iq2xs_mv / iq2s_mv N=2..4 rows per warp with
`float acc[N]`, hoisting the x load out of the row loop and keeping the per-row weight loads independent. This is
the same shape as ggml's rm_id=4, not a new invention, and it is gated by `seq:` exactly as every other kernel
change was.

## Reading our own geometry honestly: the row-sharing trick may NOT transfer

Our `q4k_mv` is 16 THREADS per row, 16 rows per 256-thread workgroup (each thread walks 16 elements of each
256-block, `nb` blocks deep). ggml is 32 threads per row, 4 rows per workgroup - and the warp-level win there is
that one x register feeds four rows' weight loads.

But in OUR layout a workgroup already has **16 independent weight streams** in flight (one per row-group), and x
is the SAME vector for every row, so the x loads are L1 hits that all 16 groups coalesce. On that reading our
geometry may already be at least as good as ggml's on the axes ggml optimises, and copying rm_id=4 would just
shrink the block-deep chain per thread from 16 lanes to 32 - which does not shorten the nb-deep dependency at all.

I cannot settle that without a profiler (`ncu`/`nsys` do not attach to this app - recorded earlier), so I am NOT
going to rewrite three hot kernels on it. What the numbers DO single out is a different and better-supported
target:

    q8_0_mv  272 dispatches/token at 14.5 us each = 3.94 ms
    iq2xs_mv 152 at 18.1 = 2.74 ms      iq2s_mv 136 at 17.4 = 2.37 ms

Those launches are 14-18 us apiece on tiny tensors - far too short to be bandwidth-bound - and they add up to
9.05 ms of the 25.2 ms token. That is the case for BATCHING: fewer, larger dispatches over the same bytes, which
is exactly what `gemv_x` already does for experts. Extend that mechanism to groups of dense GEMVs that share an
input (per-layer q/k/v and qkv_gate/beta_alpha), and the win does not depend on any unverified geometry theory.

## THE BAR IS STRATA'S OWN ENGINE ON THIS BOX - 854/113 reproduced here, with --spec 2 and a CPU expert share

Correction to my own framing: llama.cpp was never the reference. The bar (775.12 prefill / 104.70 decode) is
**Qwen4-35B-A3B UD-IQ2_XXS through Strata `generate`**, and it was reproduced on THIS machine (RTX 5050):

    src/brain/GAP-REGISTER.md:2825-2832 (2026-12-09, "Qwen4 Strata warm REPRODUCED firsthand (854/113)")
      build: /tmp/strata-q4lite from Strata HEAD 3c18849d, -DSTRATA_GEOMETRY=q4_lite -DSTRATA_OWN_CPU_QUANT=OFF
      run:   pack /tmp/strata-pack-qwen4, --native TRUNK40 --expert-profile STRP --expert-cache 0
             --spec 2 --prefill 512, 256-token prompt / 32 generated
      RESULT: prefill 853.94 tok/s, decode 113.00 tok/s, TTFT 377.5ms
      experts: 858 streamed by DMA, 2305 resident, 1165 on CPU (share 0.72)

So 113 > 104.7 was achieved on this hardware by the Strata engine, and the difference from our Vulkan runner is
not a kernel-tuning delta. Three pillars, of which we have one:

1. **`--spec 2` speculative verification** - 2+ tokens accepted per weight pass. We have NO speculative path in
   the q4_runner loop (prefill() can batch, and Q4VERIFY was written to measure it, but there is no accept loop
   and the MTP draft path does not execute in the runner).
2. **CPU expert share 0.72** - Strata computes most expert work on the CPU from its RAM copy while the GPU runs
   the dense path. Our Vulkan runner has no CPU compute path at all (only prefetch threads): every expert runs on
   the GPU and competes for the same 384 GB/s bus as the dense weights.
3. **DMA staging + resident cache** - the one pillar we DO have (leg233-236 hot-resident pool, staging delta now
   zero). This is why staging work stopped paying: it was never the missing pillar.

Arithmetic of the gap: 36 raw tok/s x ~2.7 tokens/pass at 75% acceptance (our own measured MTP rank-1 rate,
6/8) is ~97 tok/s, and the CPU expert share adds independent (non-GPU) bandwidth on top. That is how 113 is
reachable - not by making the existing single-token GPU path 3x faster, which is what every kernel optimisation
in this file has been trying to do.

Next concrete step: a k-token verify + accept loop in the q4_runner (prefill() already exists as the batched
forward; the accept/rollback logic and the draft source are the new work), then the CPU expert fallback for
non-resident experts. Both mirror Strata's own design rather than inventing anything.
## Why prefill() cannot be the speculative verify path - measured, with the cost split

Same probe, with and without expert staging:

```
default (staging on):   M=1  3279.6 / 3423.3 ms     M=8  3053.9 / 3728.7 ms  (381.7 ms/token)
Q4SKIPSTAGE=1        :  M=1   815.6 /  814.8 ms     M=8   820.1 /  812.2 ms  (101.5 ms/token)
```

So of the ~3.1 s per prefill() call: **~2.3 s is expert staging and ~0.8 s is fixed setup**, and the marginal
cost of seven extra rows is inside the noise in both configurations.

That is the whole verdict on "use prefill() as the --spec verify":
- a verify of M=2..4 would cost ~800-3000 ms against a 28 ms decode step, i.e. 30-100x worse, and
- the cost does not fall with M until the fixed 0.8 s is amortised over ~32+ rows, at which point the batching
  is no longer speculative decoding but a prefill.

It also explains the earlier leg224/225 result ("prefill verify rejected") in one line: prefill carries an
auxiliary arena, its own expert staging and a fixed setup, none of which the decode path pays.

The viable shape is therefore **a decode-shaped multi-row verify**: run the normal decode tape with M rows per
layer (the GEMV ops become M-row GEMMs against the SAME resident expert pool, same staging path, same tape), and
accept what the draft got right. That is what Strata's --spec 2 does on this box (854/113), and it is the only
version whose fixed cost is zero by construction because it reuses the decode tape rather than standing up a
second execution path.

## The verify cost curve across M, and where our prefill actually sits against 854

Same probe, staging on, one call each:

```
M=1     3279.6 ms   (3279.6 ms/token)
M=8     3053.9 ms   ( 381.7 ms/token)
M=64    1018.4 / 1009.2 ms  (  15.9 / 15.8 ms/token)  ->  63 tok/s
M=256   1434.9 / 1429.1 ms  (   5.6 /  5.6 ms/token)  -> 179 tok/s
```

Two readings that matter:

1. **Speculative decode through prefill() is dead at every M a draft can propose.** Spec needs M=2..4, which is
   the 3 s regime; the curve only becomes competitive at M=64 (15.8 ms/token, cheaper than a 28 ms decode step)
   and by then the "draft" is a chunk of prompt, not a verification. So the verify must be a decode-shaped
   multi-row tape, exactly as concluded above - now with the whole curve on file.
2. **Our prefill is 179 tok/s at M=256 against Strata's 854 on the same box** - a 4.8x gap, alongside the 3.1x
   decode gap. Both bars come from the same engine on the same hardware, and both are wider than any single
   kernel rewrite has moved in this session, which is the strongest argument yet that the difference is
   structural (execution model), not per-kernel efficiency.

## Prefill profile at M=256 (1.43 s = 179 tok/s): no single dominant kernel, the work is spread

`STRATA_VK_TIME_TAPE=1` over one 256-row prefill, top eight pipelines:

```
155.6 ms  10.8%  n=60     qsa_attn
137.6 ms   9.5%  n=192    cm2_iq2xxs_b
111.7 ms   7.7%  n=160    cm2_iq2b
 97.3 ms   6.7%  n=440    cm2_q4k
 96.4 ms   6.7%  n=1812   act_f16t2
 93.2 ms   6.4%  n=764    cm2_q8
 79.5 ms   5.5%  n=324    q8_gemm
 77.8 ms   5.4%  n=96     cm2_iq2s_b
```

The eight together are 849 ms of 1,433 ms. Nothing is a 4.8x smoking gun: the gap to 854 tok/s is spread across
attention (qsa_attn), four different cm2 expert kernels and an activation transpose called 1,812 times. That
pattern - many mid-sized kernels each 5-11% - is what a different execution model fixes and what per-kernel
tuning does not, which is consistent with everything measured in this file today.
