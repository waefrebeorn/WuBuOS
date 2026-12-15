# CURRENT TRUTH (updated leg269) - read this first

Decode: **35-36 tok/s**, golden `seq` exact, `full40 -> 279`, 0 zombies. Bar (Strata, this box): 104.70 quoted /
113.00 reproduced with `--spec 2` + 0.72 CPU expert share - neither exists in our runner yet.

What is proven:
- K-row Q4_K kernels are bit-exact per row (max rel 0) but cost 0.82x/row (K=4) / 0.77x/row (K=8); break-even for
  spec decode is <=0.67x/row, so K sharing alone does not pay. All ALU/ILP/workgroup micro-levers are measured
  negative (unpack +2-3%, fp16 0%, ilp4 -11%, t32 -31%). q4k_mv sits at ~43% of 384 GB/s roofline.
- Prefill-shaped verification cannot work: M=4 costs 168 ms/token vs 28 ms/token serial decode.
- CPU expert share verified in pieces: CPU Q4_K decode matches GPU (4.7e-6), AVX2 module `cpu_q4k_mv` matches
  GPU (1.2e-5) at 53-56 GB/s (75 GB/s host ceiling, 24 threads). Routed expert tensors are IQ2_XXS (type 16,
  66 B) / IQ2_S (type 22, 82 B) - CPU decoders for those are the next kernel work.
- Tree cleanup (leg263-269): rejected experiment shaders deleted, shader audit tool added (99 shaders, 0 dead),
  all 76 env vars hoisted into src/env_flags.h (zero getenv calls left in q4_runner.cpp).

Next steps, in order: (1) RunnerConfig struct on top of env_flags.h + delete dead flags; (2) split q4_runner.cpp
by concern; (3) CPU IQ2_XXS/IQ2_S decoder + host expert pool wiring (design below); (4) consolidate the history
below into one page.

WRAP-UP (leg287, usable point):
- Decode 34-36.5 tok/s (N=32/48), golden `seq` exact, `full40 -> 279`, 0 zombies, working tree clean.
- Landed this stretch: rejected experiment shaders removed + tools/audit_shaders.py (99 shaders, 0 dead);
  all 76 env flags hoisted to src/env_flags.h + RunnerConfig (cfg.f_*, zero getenv in q4_runner.cpp);
  shared host decoders src/cpu_q4k.{h,c} (53 GB/s) and src/cpu_iq2.{h,c} (24.5 GB/s exact, 34.4 GB/s int8
  with x quantised once/layer, parity 2.7e-6); q4k_mvk8/K-row benches (K rows 0.77-0.82x/row, not enough for
  spec decode); q8_0_mv_w2 small-row kernel (rows<=128, 2 rows/WG) = the landed GPU speedup (~+3%).
- Reverted/unfinished: q8_0_mv_multi (needs dense tensors in one arena buffer - dev[name] is per-tensor),
  split-K for 256/512-row q8 (neutral, interrupted A/B), int8 IQ2_XXS slow-path (diagnosed, fixed via
  once-per-layer quantise). All notes in this file.
- For AGI training: the usable assets are the C11 host kernels (cpu_q4k, cpu_iq2) with parity gates, the
  env_flags/RunnerConfig table (the full behavioural surface in one header), the shader audit tool, and the
  CURRENT TRUTH summary above. wubuwizard/strata-vk is at a clean commit (36d89e7aa) on fork wubu-vk.

---
# Design: decode-shaped M-row verify (the speculative-decode path to Strata's bar)

Status: DESIGN, not implemented. Everything below is grounded in measurements recorded in
`DECODE-DISPATCH-BOUND.md`; the numbers quoted here were taken on this box (RTX 5050 Laptop, 8 GB, 384 GB/s).

## Why this and not prefill()

Strata reaches **113 tok/s decode / 854 prefill** on this same machine with `--spec 2`
(`src/brain/GAP-REGISTER.md:2825`, reproduced 2026-12-09). Our Vulkan runner is at **36 decode / 179 prefill
(M=256)**. The measured verify-cost curve at `Q4VERIFY_STANDALONE`:

    M=1    3279.6 ms      M=8   3053.9 ms (381.7 ms/token)
    M=64   1018.4 ms (15.8 ms/token)      M=256 1434.9 ms (5.6 ms/token)

`Q4SKIPSTAGE=1` splits the M=1 cost into **~2.3 s expert staging + ~0.8 s fixed setup**, and the marginal cost of
extra rows is inside the noise. Spec needs M=2..4, which is exactly the 3 s regime, so `prefill()` can never be
the verify. The verify must run on the **decode tape**: same resident pool, same staging path, no second arena.

## The shape

`step_impl()` (src/q4_runner.cpp:819) currently advances exactly one token. The multi-row version must:

1. take M tokens (draft proposals + the true last token),
2. run every per-layer op with M rows instead of 1,
3. return M argmaxes so the caller can accept the longest matching prefix.

Per-op mapping, using what is already in the file:

| decode op (M=1) | M-row form | exists as |
| --- | --- | --- |
| `gemv()` dense projections | `gemm_b()` with M rows (`src/q4_runner.cpp:1571`) | yes, used by prefill |
| `moe_route` | same kernel, M rows, row-major logits | kernel already takes rows |
| `gemv_x()` expert gate/up/down | unchanged: it already batches experts; needs M row-offsets | partly |
| `hc_*` chain | elementwise over rows, stride M | trivial |
| head + argmax | per-row argmax, keep all M | `pf_argmax` pattern |

The tape is recorded once per (M, pool state) in `leg163`'s replay model — the existing code re-records on shape
change, so M=2..4 should be recorded at startup rather than per token.

## Acceptance criteria

1. `full40: token 310 -> argmax 279` for M=1 with the multi-row code path compiled in and disabled (no regression).
2. `seq:` identical for a speculative run whose draft always equals the trunk (i.e. M rows all correct).
3. Economics, interleaved same-call, hot set on, N=48: M=2 verify must cost **< 2x** a single decode step
   (i.e. < ~56 ms/pass) for any gain; at our measured 75% MTP rank-1 acceptance, M=2 then yields
   `36 * 1.75 / 2 ... ` -> target **>= 55 tok/s**, M=4 target **>= 75 tok/s**, both short of 113 without the CPU
   expert share.
4. No regression in `pool` hit rate (98.8%) and staging delta stays zero with the hot set.

## Pitfalls already paid for in this session

- **Shader builds:** `glslangValidator -V --target-env vulkan1.3 <k>.comp -o <k>.spv`. Plain `-V` emits SPIR-V
  1.0, reflection reports `declared=0`, and the engine core-dumps at pipeline creation. Never diagnose that as a
  shader-logic bug.
- **Run shader-loading tests from `engine/vulkan`**, not `~/svkbuild` (paths are cwd-relative).
- **Measurement:** only interleaved, same-call comparisons count on this laptop; the same config has moved
  35.9 -> 33.8 in eight minutes. A delta that changes with a debug flag is a sync bug.
- **Barriers:** the expert FFN `silu_mul -> gemv -> wacc` is a real RAW chain; barrier elision is capped at +2.9%.
- **Do not re-try** (all measured negative here): blanket `Q4NOBAR`, wide loads on `q4k_mv`, 2-block ILP on
  `q8_0_mv` (-2%) and on `q5k_logits` (-2%), `Q4QFUSE`, `Q4IDOT` (also numerically wrong, seq diverges at token 5).

## Second pillar, after this one

Strata's CPU expert share (0.72 of expert work, `GAP-REGISTER.md:2830`) is independent bandwidth the GPU path
cannot have: our runner has no CPU compute path at all, only prefetch threads. On a 384 GB/s laptop bus this is
the other half of the 3.1x.

## Measured: the prefill path is not merely fixed-cost-bound at small M, its GPU work inflates

`Q4SKIPSTAGE=1` (no expert staging) + `STRATA_VK_TIME_TAPE=1`, M=8 verify passes:

    vstd: M=8  rep=0 1460.77 ms (182.60 ms/token)   [first call, cold]
    vstd: M=8  rep=1  677.17 ms ( 84.65 ms/token)
    vstd: M=8  rep=0/1  684.02 / 686.81 ms (85.5-85.9 ms/token)
    strata-vk: dispatch GPU time by kernel (total 657.7 ms)

So ~657 ms of that 686 ms is **real GPU time**, not host overhead: 82 ms of GPU work per row at M=8, against
2.4 ms per row at M=256 from the same path (620 ms of GPU work for 256 rows). Eight rows through the prefill
kernels cost **more GPU time (657 ms) than eight serial decode steps would (8 x 28 = 224 ms)**.

That is the same failure mode the speculative-decoding literature warns about: arXiv:2607.17283 ("Lossless but
Not Free") finds that on a quantized Metal backend the verifier "executes 'parallel' verification serially" and
that three of its five configurations *decelerate* - "speculative decoding pays off only when verification is
genuinely batch-parallel and the draft/target latency gap is real". Our prefill kernels are tiled for wide rows
and are worse than serial at narrow M, so verification through them cannot pay at any K.

References that fix the shape of the correct implementation:
- arXiv:2607.17283 - verification must be genuinely batch-parallel; per-token framework overhead in the draft
  loop and batch-scaling of the verifier are what flip spec between speedup and slowdown.
- thegustafson.com/blog/speculative-decoding - verification is "almost free" because the weights are already
  loaded; arithmetic intensity rises to k FLOPs/byte, still memory-bound.
- astralord.github.io - the pass stays memory-bound until n reaches the ops:byte ratio (~31 for our 12 TFLOP/s
  class FP32 against 384 GB/s), so K=2..8 is inside the free regime *if* the kernel is written that way.
- AWS Neuron vLLM design - speedup ~ (1 + K*alpha) / (1 + K*draft_overhead).

So the target is a decode-tape kernel that loads each weight block ONCE per dispatch and applies it to K rows
(K=2..8, well under the ~31 crossover), rather than running K narrow passes through prefill's wide-row tiling.

## The free regime is already proven in our own tree - prefill is 11.7x better per row than decode

Two numbers from the same engine, same weights, same machine:

    decode (M=1, GEMV path)   28.0 ms per row    = 36 tok/s
    prefill M=256 (GEMM path)  2.4 ms per row    = 179 tok/s (620 ms of GPU work / 256 rows)

That is a **11.7x lower cost per row** when one weight read serves 256 rows, and it is exactly the regime the
literature describes (weights already loaded, arithmetic intensity k FLOPs/byte, still memory-bound). So the
K-row kernel contract is not a hypothesis about our hardware - our prefill path already implements it and
demonstrates it.

What breaks at small K is **tiling granularity, not the algorithm**: the prefill kernels are tiled so that work
per row is amortised across a wide M (95%+ efficiency at 256 rows), and at M=8 the fixed tiling dominates and
the path degrades below serial (657 ms of GPU for 8 rows). The fix is therefore narrow and specific:

- grid dimension must scale with rows and output tile, not assume a wide M,
- one block header load per dispatch shared by the K rows (acc[K], x addressed by row stride),
- K bounded by the ~31 ops:byte crossover (so 2..8, never 16+ which is where prefill's own tiling wins).

That is the whole kernel contract. Everything else - routing per row, KV per position, expert selection per
row - is integration on the existing decode tape, which already re-records on shape change.

## MEASURED: the K-row kernel works - four rows cost +2% over one

`q4k_mvk4_bench` implements the contract (header + scale_min unpacked once per 256-weight block, four activation
rows fed from that one unpack, all four x loads in the same k iteration). Benchmark form reads the same x for all
four rows and stores only row 0, so it does the full four-row arithmetic while staying parity-checkable:

    parity:  seq CLEAN, full40 -> 279      (row 0 bit-identical to q4k_mv_ilp)
    N=48 interleaved, same call:
             K=1 default   35.8 / 36.0 tok/s
             K=4 rows      35.1 / 35.2 tok/s     => +2% wall time for 4x the arithmetic

q4k_mv is 5.09 ms/token at K=1, so four rows are ~5.2 ms for four tokens = **~1.3 ms/token, a 3.9x cut in
weight-traffic cost per token**. The verifier exists and is proven on this hardware; the literature's free regime
is real in our engine at the small K spec decode uses.

Remaining work is mechanical, not speculative: apply the same transformation to `iq2xs_mv`, `iq2s_mv`, `q8_0_mv`,
`q6k_mv3` and the expert path (`gemv_x`), then run the decode tape at M=4 with a real 4-row x buffer and an
accept/rollback loop.

## K=4 measured on three hot kernels: four rows cost 1.02x / 1.04x / 1.035x one row

Bench forms share one x across the four rows and store only row 0, so row 0 stays bit-identical while the GPU
executes four rows of arithmetic. Compiler elimination checked at the artifact level (SPIR-V float ops, base -> K=4):

    q4k_mv_ilp 17 -> 43        q8_0_mv 9 -> 21        iq2xs_mv 15 -> 39

so the extra arithmetic is really emitted, not folded away. N=48, interleaved, two rounds, hot set, pool 3584/KEEP64:

    base 36.0 / 36.1
    q4k K=4     35.1 / 35.2   -> 1.02x  (3.9x per-row cut)
    q8_0 K=4    34.5 / 34.7   -> 1.04x  (3.8x)
    iq2xs K=4   35.7 / 34.1   -> 1.035x (3.9x)
    parity: full40 -> 279, seq token-identical on all three

K=4 does not speed up one token; it makes four tokens cost one token plus 2-4%. At ~2.7 accepted tokens that is
~2.6x effective decode (~94 tok/s) against the 104.70 quoted / 113.00 reproduced bar.

Remaining work is integration, not research: `Runner::gemv` still issues one dispatch per token in a loop
(src/q4_runner.cpp:1625), so batching tokens per dispatch is the same edit for prefill and for the verifier, then the
accept/rollback loop makes the 2.6x real.

## Where the M=4 cost really is: small-M GEMMs, not the gemv loop (leg248/249)

Attempted the batched mv hook in `Runner::gemm_b` (`Q4BATCH4=1`, dispatch `q4k_mvk4` over four stacked x rows).

    vstd M=4  Q4BATCH4=0  675.56 / 674.74 ms      Q4BATCH4=1  675.81 / 674.30 ms   -> identical
    tape      q4k_mvk4 absent; q4k_gemm 880 disp / 130 ms, q4k_mv_ilp 440 disp / 49 ms

Type-4 dense at M>1 leaves `gemm_b`'s per-token gemv loop entirely and runs the GEMM path, so the hook got zero
dispatches. Removed (never leave dead code behind a flag); `q4k_mvk4.comp` stays registered as the real K-row asset.

M=4 prefill tape, top entries: q8_gemm 108.8 ms / 1088 disp, q6_gemm 77.8 / 280, q4k_gemm 65.9 / 440,
act_f16t2 43.7 / 320, q4k_mv_ilp 38.3 / 220, q5_gemm 35.2 / 4, q6k_mv3 30.2 / 140, q8_0_mv 28.4 / 544,
silu_mul 27.7 / 480 — ~655 ms of GPU time in total, i.e. a prefill-shaped verifier is 6x worse per token than
serial decode (168 vs 28 ms/token). The verifier has to be decode-shaped, and its kernels are the mv_* family
(25.21 ms/token), where K=4 was measured at 1.02-1.04x for four rows.

Note: measurements taken while `Q4SKIPSTAGE=1` was still exported in the terminal shell produced a phantom
"0.7 tok/s + all-279 seq" regression and a false M=16 argmax=198. Unsetting it restores 35.9 tok/s and the exact
golden seq with the same binary. Never export Q4*/STRATA* across calls.

## Prefill per-row cost never beats decode per-token (so the verifier cannot be prefill-shaped)

vstd sweep, clean env (Q4HOTLOAD/hot 64, pool 3501), rep=1, two independent blocks:
    block 1:  M=4 667 ms (166.8/tok)   M=16 826 ms (51.6)   M=64 3471 ms (54.2)   M=128 4248 ms (33.2)
    block 2:  M=4 2979 ms (744.8/tok)  M=16 3995 ms (249.7) M=64 4407 ms (68.9)   M=128 4514 ms (35.3)

Order effects between blocks are large (pool/arena warming), but the trend inside each block holds: the best
per-token prefill cost is ~33 ms/token at M=128, i.e. never cheaper than one serial decode step (28 ms/token,
which runs off the 98.8%-hit resident pool). `PF_GEMV=1` (forcing the mv path at M=4) is 3.4x slower
(2270 vs 673 ms), so the small-M GEMM path is already the right prefill shape — it just cannot substitute for a
verifier. K=4 row verification belongs on the decode tape.

Remaining work: give the seven decode-tape kernels a K-row dimension (x row stride, four accumulators, y row
stride) and run `step_impl` for K rows per token; then accept/rollback; then the CPU expert share.

## RETRACTION (leg250): the 1.02x K=4 figure was a bench artifact

The in-engine bench forms gave all four rows the SAME x, so the four dot products were identical expressions and
the compiler folded them. Re-measured with tests/q4k_mvk4_bench.cpp - four DISTINCT x rows, four output rows,
per-row parity, steady-state timing:

    rows=2048  n_in=8192  single 0.059 ms/row (160.8 GB/s)   K=4 0.182 ms/four = 0.045 ms/row (207.7 GB/s)  3.10x
    rows=12288 n_in=2048  single 0.081 ms/row (174.3 GB/s)   K=4 0.259 ms/four = 0.065 ms/row (218.2 GB/s)  3.19x
    rows=4096  n_in=4096  single 0.054 ms/row (175.3 GB/s)   K=4 0.170 ms/four = 0.043 ms/row (221.5 GB/s)  3.16x
    parity: max rel 0.000e+00 (bit-identical per row)

So four rows cost ~3.15x one row = 0.79x per row (a 21% per-row cut), not 1.02x. At 2.7 accepted tokens per
4-row pass the verifier costs 3.15 units to produce 2.7 tokens = 1.17 units/token vs 1.00 for serial decode:
**a net loss**. Speculative decode on this kernel is not profitable until per-row cost drops below ~0.67x, i.e.
until the kernel is bandwidth-bound rather than latency/ALU bound (175-220 GB/s of 384 available). That is now
the target: cut the per-block unpack/ALU cost (nibble unpack, dp4a-style dot) so K rows share the weight stream
for free, instead of the ALU repeating per row.

## K rows saturate; next lever is ALU (leg251/252) + peer references

    q4k_mv_lut (packed-byte unpack unpackUnorm4x8*255, branchless h shift): +2-3% only (176.8->181.8 L2, 42.4->43.4% DRAM)
    K=4 0.818x/row (180.8 GB/s)   K=8 0.767x/row (207.1 GB/s)   both bit-exact

Row sharing fills the single-row latency gaps (160 GB/s of 384) and then hits the dequant+dot ALU wall: total time
scales ~1:1 with arithmetic (8 rows = 6.14x one). Spec decode needs <0.67x/row; K sharing tops out at 0.77x, so it
cannot pay on its own. What is left is cutting ops per element.

Peer references for that: ggml PR #10296 / #12505 (jeffbolznv) "Optimize the Q4_K shader to vectorize most loads and
reduce the number of bit twiddling instructions"; PR #34159 (Taser-Tater) does the nibble dot on packed words
in place and shares one activation load across two rows (+11-13% on M2 Max). Next experiments in order:
1. half2/fp16 dot path for q4k_mv (RTX 5050 FP16 is 2x FP32) with the golden-seq parity gate.
2. vectorized load pattern per PR #12505 (fewer bit-twiddling ops per block).
3. re-run the K=4/K=8 break-even after either lands; target is <=0.67x/row.

## leg253: fp16 dot path is neutral

`q4k_mv_f16` (f16vec4 nibble unpack + half dot, fp32 accumulate): 38.0% vs 38.6% of 384 GB/s (alternating repeats,
nmats=4). The conversion of x to f16 eats what the cheaper multiply saves. Not promoted. Next candidate from the
peer refs: the load-pattern vectorization of ggml PR #12505, and checking whether the single-row kernel is limited
by the 16-thread-per-row reduction rather than the dot (16 threads x 16 elems, 3 shared-memory reductions per row).

## leg254: 4-block ILP is slower

`q4k_mv_ilp4` (four blocks in flight, 8 accumulators): 38.1% of 384 GB/s vs 42.7% for q4k_mv_ilp (two blocks). Register pressure costs more than the extra MLP. Two blocks is the optimum; do not unroll further. ALU/dot/unroll/row-sharing levers are all exhausted for this kernel shape.

## leg255: 32 threads per row is slower

`q4k_mv_t32` (one warp per row, 8 rows/WG, each lane owns a k-pair): 26.5% of 384 GB/s vs 38.6% for the 16-thread default. Half the bytes in flight per thread plus a 5-step reduction outweigh the shorter per-thread chain. 16 threads/row stays. Workgroup-shape lever closed.

## leg256: CPU expert-share ceiling on this box (research: ADAOFFLOAD arXiv:2611.10219, OSDI26 CPU-GPU hybrid, arXiv:2612.10247)

Peer work confirms hybrid CPU-GPU MoE is the lever for models that do not fit VRAM (ADAOFFLOAD: CPU compute and
expert transfers share host memory bandwidth; arXiv:2612.10247: one CPU hand-off per MoE layer on Intel GPUs;
OSDI26 hybrid design reports 1200 tok/s prefill on dual-socket + consumer GPUs).

Measured ceiling here with tools/bench_cpu_expert.c (2 GiB Q4_K-layout buffer, 24 threads, OpenMP):
    raw host read      75.2 GB/s
    scalar dequant+dot 17.3 GB/s  (25% of the ceiling, compute-bound, vectorizable)

So a CPU expert share could add up to ~75 GB/s of independent bandwidth (scalar now 17 GB/s; AVX2 VNNI/pshufb
nibble unpack should get 40-60 GB/s) on top of the GPU's ~165 GB/s effective. Next: vectorized CPU dequant kernel
+ routing the non-pooled experts to it, then re-measure decode.

## leg257: AVX2 CPU expert dequant is viable

tools/bench_cpu_expert.c AVX2 path (nibble split + 8-wide int->float + FMA, x pre-split into lo/hi): 56.4 GB/s and 100 GMAC/s, 75% of the 75.5 GB/s raw host read ceiling (scalar was 17.3 GB/s). A CPU expert share can add ~56 GB/s of genuinely independent bandwidth next to the GPU path; the work is to route non-pooled experts through a host thread pool.

## leg258: CPU expert share - design note from peer reading

References: ggml `ggml-cpu-quants.c` `ggml_vec_dot_q4_K_q8_K` (the canonical AVX2 Q4_K dot: activations are
quantized to q8_K once per 256-element block, then integer dot products via `maddubs`/`madd` instead of float),
and arXiv:2608.23841 (single-token decode on CPUs is memory-bandwidth bound: ~1 TFLOP/s compute but ~50 GB/s of
main memory - our measured 75.5 GB/s ceiling and 56.4 GB/s float AVX2 path agree with that).

Design for the share (next session):
1. In the MoE layer, split the KUSE routed experts: the first m on GPU (pool/arena as today), the rest on a
   persistent OpenMP/pthread pool (8-12 threads, pinned to the E-cores or to physical cores not used by GPU prep).
2. Host side needs: x for the layer (2048 floats - one D2H copy, or keep a host shadow), the expert weights
   directly from the GGUF mmap (already resident in host memory - no copy), and a small H2D of the per-expert
   partial outputs to add into the GPU's gu/down accumulation buffer (a `scatter_add` or a 1-dispatch elementwise
   add of m x 2048 floats).
3. Use the q8_K trick to move the CPU kernel from 56.4 GB/s (float AVX2) toward the 75 GB/s ceiling: quantize the
   256-block of x once, then integer dot (maddubs + madd) per nibble pair.
4. Parity gate: same seeded decode with share=0 and share>0 must produce the same argmax sequence on the golden
   seq; bit-exactness is not expected (fp vs int dot), so the gate is argmax parity + logit delta bound.
5. Measure: decode tok/s vs share count 0/1/2/3 experts per layer (out of 8), interleaved.

## leg259: CPU Q4_K decode matches the GPU kernel

tests/q4k_cpu_parity.cpp decodes Q4_K blocks on the host (d/dmin fp16, 6-bit scale_min unpack, 32-element sub-blocks from qs[g*32+r] low/high nibbles) and compares against q4k_mv_ilp on the same random blocks: MATCH, max rel 4.7e-6, 0/64 rows over 1e-4. The CPU-side block format is now verified independently of the shader, which is the prerequisite for the host expert share.

## leg260: real-layout CPU Q4_K at 53-56 GB/s (AVX2), parity 3.3e-7

tools/bench_real_cpu.c uses the REAL block layout (qs[g*32+r] low/high nibble = sub-blocks 2g/2g+1, 6-bit scale_min, fp16 d/dmin) and vectorizes: AVX2 53-56 GB/s vs scalar 12-13 GB/s, avx2-vs-scalar max rel 3.3e-7. So the CPU expert share can run at ~70% of the 75 GB/s host bandwidth ceiling on real Q4_K blocks - the arithmetic side is done, only routing/plumbing remains.

## leg261: cpu_q4k module in the tree

src/cpu_q4k.{h,c}: cpu_q4k_row / cpu_q4k_mv (scalar + AVX2 real-layout block dot). The parity test now runs the AVX2 module against GPU q4k_mv_ilp (64 rows x 512): MATCH, max rel 1.2e-5. The host expert kernel is a reusable, gated module in the tree; only the routing/merge plumbing remains.

## leg262: correction to the CPU-share plan - expert weights are IQ2, not Q4_K

Reading the MoE block in q4_runner.cpp (around :1195-1230, :1360-1410): the routed expert tensors are
`ffn_gate_exps` / `ffn_up_exps` at **type 16 (IQ2_XXS, 66 B / 256 weights)** and `ffn_down_exps` at type 22
(IQ2_S, 82 B) / 18 - the Q4_K-coded paths (`q4k_mv`, cpu_q4k) are the dense projections, not the experts.
So the CPU expert share needs CPU decoders for IQ2_XXS and IQ2_S (grid 512x8 + ksigns LUTs; the tables already
exist in shaders/q4/iq2xs_mv.comp and in wubuwizard gguf_reader.c / dequant_iq2_xxs.c - reuse, do not rewrite).
cpu_q4k.{h,c} stays as the dense-CPU module and the template for those two kernels.

## leg278: next step for the host IQ2_XXS kernel - int8 maddubs path

Current: 24.5 GB/s AVX2 (33% of 75 GB/s ceiling), ops per 8-weight chunk = cvtepu8_epi32, cvtepi32_ps, xor(sign
LUT), mul(dbv), fma. The float conversions are the remaining cost. Plan (same shape as ggml q8_K):
1. quantise the 256-float x block to int8 with one scale s (max|x|/127) per block, once per token;
2. pack the 4 grid entries of a 32-group into one 32-byte vector (u8 magnitudes, <=43 so they fit);
3. sign: _mm256_sign_epi8(xq, signvec) with signvec from a 256x8 byte LUT of +/-1 (the SIGNMASK table's byte twin);
4. p16 = _mm256_maddubs_epi16(grid32, xs32); p32 = _mm256_madd_epi16(p16, ones); accumulate int32 per group;
   at block end multiply by (dbv * s).
That is ~3 ops per 8 weights with no int->float conversion; expect 45-60 GB/s.
IMPORTANT: this is an approximate (int8) path, so it must NOT replace cpu_iq2xxs_block - the parity tests
(iq2xxs_mv/gu/gemm at 1e-4) use the exact scalar/float reference. Add it as cpu_iq2xxs_row_i8 and gate the
share on argmax/seq parity instead of bit parity.


## leg279: int8 maddubs attempt FAILED (reverted) - do the per-group diagnostic first

Attempted cpu_iq2xxs_row_i8: quantise x per 256-block to int8 (scalar lrintf loop), SIGNB[256][8] (+/-1 byte
LUT), _mm256_sign_epi8(xq, sv), maddubs(grid32, xsgn), madd(..., ones), fmadd by dbv. Result: 1.5 GB/s and
rel err 0.45 vs the exact path - wrong and slow, reverted. Data kept only as numbers here.

Diagnostic to run before the next attempt (one block, fixed bytes):
1. build a block where d=1.0 (0x3C00) and for ib=0 set aux8={0,1,2,3}, aux1 scale nibble = 0, sign patterns = 0;
2. print, per group ib and per l, the exact scalar contribution and the int8 contribution
   (float(cvtepi32_ps(p32)[lane]) * dbv * s) - the first lane that differs localises the bug: if l=0 matches
   and l>0 not -> the 4-entry packing order (set_m128i / unpacklo_epi64) is wrong; if all l match but ib>0
   fails -> aux/qx offset per group; if all match with clean data but not with random bytes -> saturation or
   aux8 out of range.
3. only then re-measure GB/s (the scalar quantise loop alone will cap throughput - quantise x once per layer
   in the real share, and vectorise it or the 24.5 GB/s exact path stays faster).

## leg280: int8 diagnostic - the maths is RIGHT; the slow part was the scalar quantise loop

/tmp/diag_i8.c (includes cpu_iq2.c, clean block d=1.0, aux8={0,1,2,3}, x=(i%7)-3) reproduces the int8 path per
group against the exact scalar:
    exact l0..l3: -3.000  -10.750  -3.125   4.375
    int8  l0..l3: -3.000  -10.792  -3.100   4.341
So the grid packing (set_m128i / unpacklo_epi64), sign_epi8, maddubs+madd and the dbv*s scaling are all correct.
The earlier rel err 0.45 was catastrophic cancellation on random near-zero dots (|dot| << sum|terms|), not a bug;
use a scale-relative error (|a-b| / sum|terms|) for the accuracy gate. The 1.5 GB/s was the scalar lrintf
quantise loop running per block per row - quantise x once per layer (or vectorise with cvtps_epi32 + packs) and
the int8 kernel should beat the 24.5 GB/s exact path.

## leg282: exact hook points for the CPU expert share in the arena MoE path

From q4_runner.cpp (~1355-1412, arena_on branch, the default):
- x for the layer: `mixed` (NE floats, host-visible - mixed.as<float>() is used for tracing already).
- expert ids: `idxbuf` (device u32[KUSE]); the routed ids are also in host `eidx_buf[KUSE]` when read back (see
  non-arena path `eidx = eidx_buf`; the arena path uses idxbuf on-device only -> for the share, read idxbuf once
  per layer (KUSE*4 bytes BAR read is already done in the non-arena path, so no new cost).
- weights: `shard_base[tg_all->shard] + tg_all->file_off + e * ebg` (and tu, td) is the exact host address of
  expert e's gate/up/down bytes in the GGUF mmap (same arithmetic the staging memcpy uses at 1350-1360).
  Sizes per expert: ebg/ebu/ebd = nbytes/NEXP. Types: tg/tu = 16 (IQ2_XXS, 66 B/256), td = 22/18 (IQ2_S/..).
- dims: FF = ffn intermediate (rows of gate/up per expert, cols = NE), NE = hidden.
- GPU results land in `eg` (gate, then silu_mul overwrites it with silu(gate)*up), `eu` (up), `edn`
  (down output rows for the KUSE experts at s*NE), then the weighted sum into `block`.
Hook plan (minimum-risk first version):
1. pick last m experts (s = KUSE-m .. KUSE-1) for CPU; GPU still computes all (no routing change yet);
2. CPU: for each of those s: qg = cpu_iq2xxs_row_i8q(gate_e, qx, sc, NE) (FF rows), qu likewise (FF rows),
   g = silu(qg)*qu elementwise, then down = sum over FF of down_e[NE rows] . g (type 22/18 needs cpu_iq2s
   decoder - IQ2_S 82 B blocks, or reuse the IQ2_XS decoder for type 18/22);
3. compare CPU down rows vs GPU edn rows for the same s (the parity check that validates the whole path);
4. only then: skip GPU for those s (guard the gemv_x calls to KUSE-m) and let CPU write edn directly,
   gating on golden seq / full40 and sweeping m = 0..3 interleaved.
Prereq still missing: a host decoder for the down type (22 = IQ2_S 82 B, 18 = IQ2_3_XXS 98 B - check td_all->type
at runtime with a one-line log).
