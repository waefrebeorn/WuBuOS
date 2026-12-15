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
