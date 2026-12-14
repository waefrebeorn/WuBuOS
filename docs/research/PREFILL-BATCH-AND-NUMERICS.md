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

## First bisect: the M-dependence is MODULAR - and 128-alignment is BAD

Direct test of the alignment hypothesis (synthetic stream, relRMS vs sequential
decode, both passes):

| M | M mod 128 | exact (PF_GEMV) relRMS | exact flips | coopmat relRMS | coopmat flips |
|---|---|---|---|---|---|
| 128 | 0 | 1.48e-01 | 1/128 | 1.48e-01 | 22/128 |
| 384 | 0 | 1.48e-01 | 20/384 | 1.48e-01 | 53/384 |
| 300 | 44 | **5.70e-06** | **0/300** | 2.19e-01 | 61/300 |
| 400 | 16 | **5.70e-06** | **0/400** | 2.19e-01 | 76/400 |

(The earlier M=256 note in this file read "M=256 is the accurate one" from token
0 and 1 alone - that was wrong, and this table corrects it: M=256's exact pass
was 1.5e-01 with 11 argmax flips, i.e. the same failure as 128 and 384.)

So the hypothesis is INVERTED: it is not "unaligned M falls back to a noisy
path", it is "**M % 128 == 0 engages something that corrupts even the exact
replay path**". Unaligned M is bit-clean (5.7e-06, zero flips). And the corruption
is identical in both passes (1.48e-01 twice), which means `PF_GEMV=1` does not
reach whatever runs at aligned M - the error source is upstream of the cm2 GEMM
selection and is gated on shape, not on the env knob.

Candidates, in order of suspicion:
1. `pf_headlog` / lm_head cm2 Q5_K at `M % 128 == 0 && ROWS % 64 == 0` (line
   2097) - the only aligned-M path with no `PF_GEMV` guard at all. leg204 already
   records a bug of exactly this shape: "single cm2_q5k dispatch spanning pieces
   binds piece0 only, rows >= piece0_rows lost (zero runs 136..255)".
2. A chunked prefill path keyed on 128-token chunks (a chunk-boundary bug would
   be invisible at M=300/400 and systematic at M=128/384).
3. line 1209's F16 special case, which is the one cm2 gate written as a negation.

The relRMS being equal in both passes argues the corruption is in a stage the
exact replay does not cover at all, not in the GEMM.

Next: bisect the per-stage relRMS at M=256 (the harness already prints it per
token; it needs it per stage) to find which kernel introduces the divergence,
then either fix that kernel at large M or route those stages to the exact path
and keep the coopmat path for the ones that stay clean.

## Bisect part 3: the error has a **row-15 cliff**

Per-token relRMS of the exact path at M=128 (first 100 tokens):

    5e-05 1e-04 8e-05 8e-05 7e-05 9e-05 9e-05 8e-05 1e-04 1e-04 9e-05 1e-04
    1e-04 1e-04 1e-04 | 1e-02 5e-03 3e-03 3e-03 3e-03 2e-03 1e-03 1e-03 ...

Tokens 0-14 are ~1e-04. From **token 15 onward** everything sits at ~1e-03 with
periodic 1e-02 spikes. A cliff at row 15 means a 16-row tile boundary: rows that
fit in the first tile take one path, rows after it take another. A ~1e-03
relative error is the signature of **bf16 activation staging** (`act_f16t` /
`act_f16t2`, 8-bit mantissa ~ 0.4%), not of a mis-indexed GEMM (which gives O(1)
errors or zeros). Only 1 token of 128 flips argmax, and the harness puts the
argmax tolerance at "all but at most one", which is why M=8 kept passing.

So the honest status of the "corruption" is split in two:
1. rows >= 16: ~1e-03 `bf16`-class staging error, probably by design (llama.cpp
   stages activations in f16 for the coopmat path too) but never measured before.
2. a minority of tokens with 1e-02..1.5e-01 spikes and argmax flips - those are
   the actual defect and they are what to chase.

Related upstream reading: llama.cpp #12316 (coopmat `loadstride_a`/`loadstride_b`
can be computed as 0 -> wrong tile loads), #11284 (coopmat2 validation: f32 types
loaded straight into coop matrices "happens to work but is technically wrong"),
#12258/#12273 (tile sizes and N padding).

Next: dump relRMS per *layer* for one bad token (the runner has per-layer hooks
in the trace) to see whether the spike enters at the first layer (staging) or
compounds (accumulation), and check whether `act_f16t2` is even needed when the
activations are already f16-clean.

## Bisect part 4: the spikes cluster in tokens 100-112, and every one keeps its argmax

Exact path, M=128, every token above 5e-03 relRMS:

    tok15 1.36e-02   tok30 1.44e-02   tok63 1.37e-02
    tok100 2.54e-02  tok102 2.03e-02  tok106 **1.48e-01**  tok107 4.59e-02
    tok108 4.75e-02  tok109 1.71e-02  tok110 5.04e-02  tok111 5.25e-02  tok112 5.56e-02

Two shapes, both diagnostic:
- isolated single tokens at 15/30/63 (one every ~16 rows -> the tile boundary again)
- a **contiguous run 100-112** at 2-15e-02, worst at tok106.

A contiguous degenerate run is not tile-boundary arithmetic - it is a *content*
event: tokens 100-112 of `310 + (i*37)%1000` are 310+3700..310+4144 mod 1000,
i.e. the sequence hits a region where the **expert routing is highly concentrated**
(few experts, many rows each), which is exactly when a grouped/MoE GEMM path with
a per-expert row cap or slot aliasing misbehaves. So hypothesis 2 for the spikes:
expert slot capacity per (layer, expert) - not the pool (that is constant at 2001
slots) but the per-expert row grouping in the grouped GEMM.

Decisive for the next run: `tok106` keeps the right argmax (pf=229 dec=229) while
being 15% off in the stream, so the error is in the *magnitude* of a few channels,
not a permutation - compare tok106's stream against decode channel by channel and
the offending tensor will be one whose scale is group-level (an expert down-proj
or a per-group RMS), not a whole-matrix GEMM.

Status: no fix applied. Everything above is measurement, and the prefill bar (890
tok/s at M=1024) still carries a 1e-03..1.5e-01 residual-stream error against the
exact path, so it is not yet a number to ship.

## Bisect part 5: the grouped MoE path is NOT the source - it is attention tiling

Ran M=128 exact with `Q4CM2GU_OFF=1 Q4CM2IQ=1` (grouped-expert GEMM and its iq2
variant both off). Result vs baseline: **identical to the last digit** - same
1.48e-01 max, same single argmax flip, same >5e-03 token list
(15,16,30,48,63,100,102,106..112). So hypothesis 2 is refuted: the spikes are not
per-expert row grouping, not slot aliasing, and neither knob reaches the code
that is wrong.

With PF_GEMV, Q4CM2GU_OFF and Q4CM2IQ all three ruled out, the error survives
every GEMM-path switch, so it lives in the one stage that *always* differs between
prefill and decode: **attention**. And the token profile says the same thing in
its own language: tok0 is 4.7e-05 (attends to 1 key), tokens 0-14 are 1e-04
(one 16-key tile), and the cliff lands exactly at **tok15 - the first token that
spans two 16-key tiles**. The contiguous 100-112 run lands on a kv-tile group
boundary (112 = 7x16). A bf16/低精度 score accumulation across KV tiles produces
exactly this: clean inside one tile, ~1e-03 across two, spikes where several
tiles must be combined.

So the ordering to chase is now: prefill attention (`qsa_attn_g`), not the MoE,
not the GEMMs, not activation staging. The test that settles it: run M=128 with
the decode-form attention (per-token) substituted for the tiled prefill attention
and see whether the profile collapses to 1e-05 everywhere; equivalently, sweep the
KV tile size and watch the cliff move off token 15.

Correction to part 3: "16-row tile" there was read as a GEMM batch tile. It is
the same number but the boundary is in the KEY dimension, which is why every GEMM
knob left it untouched.

## Bisect part 6: FOUND - the C=16 chunked delta rule, not attention, not GEMM

Read the two candidates end to end instead of guessing:

- `qsa_attn_g.comp` accumulates in **f32** over **256-position** blocks with an
  online-softmax rescale. At M=128 the whole prefill is ONE block, so attention
  cannot produce a 16-boundary or a cross-tile drift. Attention is cleared.
- `gdn_step.comp` line 30: `const uint C = 16u;`, line 61: `for (t0 = 0; t0 < ntok;
  t0 += C)`, and the recurrent state is carried in SSBO **between chunks**
  (`S = g_C*S + sum_s exp(G_C-G_s) * U_s (x) k_s`, lines 145-155).

That is the cliff, exactly:
- decode: ntok = 1 -> one chunk, no carry at all -> bit-exact baseline
- prefill: ntok = 128 -> 8 chunks, 7 state carries
- tokens 0-15 = chunk 0, no carry yet -> 1e-04
- token 15 = chunk 0 done, chunk 1 begins -> the cliff
- tokens 100-112 = chunks 6-7, where the carried state is oldest and the gate
  decay term `g_C` has been applied the most times -> the 2-15e-02 spikes
- PF_GEMV / Q4CM2GU_OFF / Q4CM2IQ change nothing because the chunking is in the
  delta-rule algebra, not in a GEMM

So "prefill is 10x noisier than decode" is the **chunked delta-rule
reformulation** (a different, algebraically-equivalent summation order over 16
tokens) versus decode's plain sequential recurrence. The plateau ~1e-3 is f32
rounding in that reformulation and is expected; the 1.48e-01 outlier at tok106 is
NOT explained by it and still needs a look.

Test that closes it, no GPU sweeps needed: a standalone `gdn_step` test (the
mk_gdn_test pattern) that runs ntok=64 through the C=16 kernel and through a
C=1 sequential loop, comparing against a float64 host model of the recurrence.
If the C=16 kernel tracks the host model to ~1e-6 then the reformulation is sound
and the residual is f32 order-of-summation; if it does not, the chunk algebra has
a real defect and tok106 is the witness.

## Bisect part 7: the spikes follow the CONTENT, not the index

Added `Q4PF_SEED` so the synthetic stream can be varied, then ran M=128 exact
twice. Spike sets (>5e-03):

    seed 0   : 15 16 20 21 22 23 24 25 26 27 28 29 ...   (110 tokens)
    seed 401 : 37 38 40 41 54 59 60 61 62 63 64 65 ...   ( 74 tokens)

The spike *locations move with the token stream*. There is no fixed-offset
indexing defect (that would sit at the same indices in both runs). Both runs
still begin spiking at the first token after chunk 0 (15 and 37 respectively), so
the chunk boundary is where the divergence can start, and after that it is the
magnitude of the carried delta state - content dependent - that decides how large
it gets. That is consistent with the C=16 reformulation and with nothing else we
have tested: every GEMM knob is inert, attention is f32 single-block at M<=256,
and the expert pool and grouped MoE are ruled out.

Also worth recording: 110 of 128 tokens exceed 5e-03 on seed 0 once the stream is
taken mod 1000 (the original stream ran to 1309 and produced only 12). Prefill
noise is therefore stream-dependent and was previously under-sampled by a lucky
token pattern - one more reason the M=8 gate never saw any of this.

Remaining unknown: whether tok106's 1.48e-01 (seed 0, original stream) is the tail
of that distribution or a second, distinct defect. The gdn_step closure test
(chunked vs C=1 vs float64 host model) answers it and is specced above.

## Bisect part 8: chunk carry REFUTED - the error is length-compounding, not per-chunk

Shard prediction: if the C=16 chunk *carry* were the source, M=17 - exactly two
chunks, one carry - would already show the spike at token 16.

Measured, M=17 exact path:

    tok13 4.72e-06 | tok14 5.04e-06 | tok15 5.70e-06 | tok16 4.52e-06

Token 16, the first token of the second chunk, is **clean to 4.5e-06**. One and
two chunks are bit-level exact, so the chunk state carry itself is sound and the
algebra around it is right. Part 6/7's conclusion is withdrawn.

What the whole series actually looks like:

| M | chunks | exact-path max relRMS |
|---|---|---|
| 16 | 1 | 5.7e-06 |
| 17 | 2 | 5.7e-06 |
| 64 | 4 | 1.4e-02 |
| 128 | 8 | 1.5e-01 |

Monotone in M (and in chunk count) once past two chunks, which is a **compounding**
signature, not a boundary signature: something that scales with sequence length.
The remaining candidates, all length-scaling and none of them touched by any knob
tried so far: the KV cache precision (a quantised K/V would grow error with the
number of keys summed), the KV position/index arithmetic past some capacity
stride, and attention's online-softmax running max across the sequence.

Next measurement that separates them (cheap, no code): M=32 and M=48 against
M=33/M=49 - if the error steps at multiples of the KV stride rather than smoothly
in M, it is the KV path; if it grows smoothly, it is accumulation.

---

# FOUND AND CONFIRMED: prefill flash attention is broken for M % 64 == 0

The boundary is purely modular, not a size threshold:

| M  | 63 | **64** | 65 | 128 | 256 | 32 | 33 | 48 | 49 | 16 | 17 |
|----|----|----|----|-----|-----|----|----|----|----|----|----|
| max relRMS | 6.7e-06 | **1.49e-01** | 6.7e-06 | 1.5e-01 | 1.5e-01 | 6.7e-06 | 6.7e-06 | 6.7e-06 | 6.7e-06 | 5.7e-06 | 5.7e-06 |

63 clean, 64 broken, 65 clean. The gate is one line, `q4_runner.cpp:1823`:

```cpp
const bool fa_ok = !std::getenv("Q4FA_OFF") && (M % 64u) == 0 && (fa_kv % 32u) == 0;
```

`fa_ok` selects the flash-attention path. Every broken M in this whole file is a
multiple of 64; every clean M is not. **Confirmed by isolation:**

    M=64  FA on  : max relRMS 1.49e-01, 46 spiky tokens
    M=64  FA off : max relRMS 6.68e-06, 0 spiky tokens

So the prefill flash-attention kernel corrupts the residual stream; the per-token
attention fallback is exact. This also explains why `PF_GEMV`, `Q4CM2GU_OFF`,
`Q4CM2IQ` were all inert (they gate GEMMs, this is attention), and why the M=8
gate never caught it (8 % 64 != 0 -> FA never engaged), and why the M=17/32/49
runs were spotless (never engaged).

Consequences for the numbers in this file:
- 890/892 tok/s at M=1024 was measured **on the broken path** (1024 % 64 == 0).
- With `Q4FA_OFF=1`, i.e. numerically correct: **780.6 tok/s** at M=1024, same
  final argmax (last=1198). The 775 tok/s bar is cleared *correctly*, by 0.7%.
- The fast number is not a lie about speed, it is a lie about correctness: FA is
  worth ~14% of prefill speed and currently cannot be trusted.

Next: fix the FA kernel for the M % 64 == 0 shape (the tiling/masking path it
takes only on that alignment), then re-run this table with FA on and require
6.7e-06 across {63,64,65,128,1024}. Until then `Q4FA_OFF=1` is the correct
configuration and 780.6 tok/s is the honest prefill figure.

## FA follow-up: the mask is fine, the 16-row M-tile in fa_cm2 is not

At M=64 with FA on, tokens 0-14 are clean (4.7e-05 .. 9.7e-05) and the first
spike is **tok15** - the same 16-row boundary seen everywhere else in this file.

That rules out the obvious mask bug. `q4_runner.cpp:1833` builds a causal f16 mask
`mp[t*fa_kv + j] = (j <= pos0 + t) ? 0 : 0xfc00`; if the mask were ignored or
strided wrong, **token 0** would be the worst token in the batch, because it is
the one that must not see 63 future keys. Token 0 is 4.7e-05. The mask lands.

So the error enters at row 15 -> the M dimension is tiled in 16s inside `fa_cm2`
and something goes wrong once a second M-tile exists: either the per-tile online
softmax rescale (max/sum carry between M tiles) or the cooperative-matrix load of
the mask/A tile for tile>0. Note the mask cache is keyed on `fa_kv` only, not on
pos0, which cannot explain a per-row cliff but is a latent bug worth fixing
regardless.

Important framing correction: `fa_ok` requires `M % 64 == 0`, so **FA is only ever
executed on aligned shapes**. There is no evidence that FA is correct at any other
M - it simply never runs there. "Broken for M % 64 == 0" means "broken", full stop.

Next: read `fa_cm2.comp` for the M-tile loop (16 rows) and check the running
( max, sum ) carry across tiles; the pattern to look for is a rescale applied per
tile but accumulated per block.

## FA root cause candidate: it is the SUBGROUP row split, not a tile loop

`fa_cm2` is llama.cpp's coopmat2 flash attention with spec constants
{WGS, Br, Bc, HSK, HSV, Clamp, D_split} and the runner sets
`fac.u(0,128); fac.u(1,64); fac.u(2,64)` - i.e. **WGS=128, Br=64, Bc=64** for
HD=128 (Bc=32 only when HD>=256).

With Br=64 rows and 128 threads = 4 subgroups of 32, each subgroup owns **16 rows**
of the cooperative matrix. The first divergence is at tok15/16 - exactly the
**subgroup 0 -> subgroup 1 boundary** - and the spiky set is 15,16,20,21,22,...,
i.e. everything from subgroup 1 onward. Rows 0-14, all inside subgroup 0, are
clean (4.7e-05).

So the FA defect is in the per-subgroup row handling: most likely the row offset
handed to `sliceTensorLayoutNV(tensorLayoutQ, i*Br, Br, 0, HSK_pad)` /
`coopMatLoadTensorNV` for subgroups past the first, or the rowmax/rescale that
each subgroup performs on its own 16 rows. That is a far smaller search space than
"the tile loop", and it explains every observed number:
- any M % 64 == 0 -> one 64-row tile with 4 subgroups -> corrupted
- M % 64 != 0 -> `fa_ok` false -> per-token attention -> exact

Immediate cheap check that would confirm it without reading the kernel: set
`FA_BC=32` (halves the KV tile, keeps Br=64). If the cliff stays at 15/16 the row
split is confirmed as the variable; if it moves, it is the KV dimension after all.

## FA: the aligned-stride trick is applied to our mask stride, which is 1

`fa_cm2.comp:102-111`:

```glsl
// hint to the compiler that strides are aligned for the aligned variant
if (Clamp != gl_CooperativeMatrixClampModeConstantNV) {
    q_stride &= ~7; k_stride &= ~7; v_stride &= ~7; m_stride &= ~7;
}
```

`&= ~7` is a *promise* that the stride is already a multiple of 8 - it rounds
down silently. The runner passes `fac.u(5, 0)` for Clamp (0 = aligned variant), so
this branch is taken, and it inspects these pushed strides
(`q4_runner.cpp:1846-1850`):

    Q:    V(NH*HD), V(HD*4), V(0)     -> 512, 512, 0     (multiples of 8, fine)
    K/V:  V(NKV*HD/4), V(HD*4), V(0)  -> 512, 512, 0     (fine)
    mask: V(M), V(1), V(1)            -> 64, 1, 1        <-- 1 & ~7 == 0

The mask stride of **1** becomes **0** under `&= ~7`. A zero row stride makes every
row read the same mask row. That is a concrete, one-line-class defect, and it is
the only pushed stride in this call that is not already 8-aligned.

This is a hypothesis, not a confirmed cause: a stride-0 mask should break row 0
too, and row 0 is clean (4.7e-05). Two ways it resolves, both cheap to test:
1. if the mask is f16 and the stride must be in bytes, ours is wrong by 2x
   regardless of the `&= ~7` (64 elements vs 128 bytes) - test by passing
   `V(M*2)` and `V(2u)` and seeing whether the cliff moves;
2. if the mask path is only used for the Clamp=Constant variant, then our Clamp=0
   selection is itself the bug: build with `fac.u(5, 1)` and compare.

Both are single env/constant changes, no kernel rewrite. Whichever one closes
{63,64,65} to 6.7e-06 keeps FA's ~14% and makes 892 tok/s legitimate.

### Mask-stride test: REJECTED, the stride was already right

Passing the mask stride as bytes (V(M), V(2), V(2)) made it strictly worse -
max relRMS 1.14e+00 with **all 64 tokens** spiky (first=0), versus 1.49e-01 and 46
spikes for stride=1. So 1 element is the correct unit, the `&= ~7` on a stride of 1
is not what breaks rows, and that hypothesis is dead. Reverted, rebuilt, tree
clean. The FA defect remains localized to the per-subgroup row handling in the
16-row dimension (confirmed independently by FA_BC=32 having zero effect).

## Upstream match: llama.cpp #11268 -> fixed by #11281 ("non-contiguous inputs")

Searched the exact symptom and found the upstream original of this bug class:

- **Issue #11268** "Vulkan: Enabling Coopmat2 Flash Attention leads to incoherent
  output" - opened by 0cc4m on an **RTX 3090, NV_coopmat2** (same vendor path and
  same coopmat2 shader family we ported). Symptom: enabling FA makes output
  incoherent; disabling it is fine. That is our result exactly: FA on 1.49e-01,
  FA off 6.68e-06.
- **Closed by PR #11281**, jeffbolznv, "vulkan: fix coopmat2 flash attention for
  **non-contiguous inputs**".

Suspicion with a concrete fingerprint: our `fa_cm2.comp` sets only ONE tensor
stride per matrix -

    tensorLayoutQ = setTensorLayoutStrideNV(tensorLayoutQ, q_stride, 1);
    tensorLayoutK = setTensorLayoutStrideNV(tensorLayoutK, k_stride, 1);
    tensorLayoutV = setTensorLayoutStrideNV(tensorLayoutV, v_stride, 1);

i.e. stride index 1 only, which is the pre-#11281 pattern; the fix is about the
other dimensions' strides. If our port is from a revision before that fix (or the
port kept only the dim-1 stride), non-contiguous Q/K/V/mask produce wrong rows -
which is what we measure, and why the error is confined to rows past the first
subgroup rather than being uniform.

Next concrete check: diff our `fa_cm2.comp` against llama.cpp's
`flash_attn_cm2.comp` at a revision AFTER #11281 and port the stride handling.

### #11281 lead RETRACTED - upstream master sets stride index 1 only too

Fetched `flash_attn_cm2.comp` from ggml-org/llama.cpp master (680 lines) and diffed
the stride setup: upstream lines 365-367 are

    setTensorLayoutStrideNV(tensorLayoutQ, q_stride, 1);   // K, V likewise

i.e. **identical to ours**. Setting only stride index 1 is the current, correct
pattern, so the pre-#11281 hypothesis is dead and #11281 is not our bug.

What the diff did surface is bigger: **upstream is 680 lines, our port is 347**.
Upstream carries a whole additional path we do not have -
`data_qf32` with `row_tok(r)` / `row_head(r)` scalar accessors (line 277), a GQA
row-split (`GQA_TOK`, `gqa_iq1*p.nb01*4` folded into `q_offset` at line 372,
`m_offset` at 406), and a second output-offset form at 607/610/667. Qwen4-35B-A3B
is GQA 2:1 (NVH=32, NKH=16), so a port that dropped the GQA-split path is exactly
where rows past the first subgroup would go wrong.

Our `fa_cm2.comp` does reference `p.gqa_ratio` (156, 176, 336) but keeps a single
`q_offset = iq2*p.nb02 + iq3*p.nb03` with no gqa term, and folds rows through
`sliceTensorLayoutNV(..., i*Br, Br, ...)` instead of upstream's per-row helpers.
Whether that is equivalent is now THE question, and it needs a real line-by-line
diff of 347 vs 680 lines - not an eyeball at the end of a context window.

## FA defect #1 with a mechanism: the GQA store has no row-block term

`fa_cm2.comp:71-78`

```glsl
D_TYPE perElemOpGqaStore(const in uint32_t r, const in uint32_t c, const in D_TYPE elem,
                         const in uint32_t o_offset, const in uint32_t iq2, const in uint32_t N)
{
    if (r < N && c < HSV) {
        uint32_t offset = (iq2 + r) * HSV + c;   // <-- no i*Br
        data_o[o_offset + offset] = D_TYPE(elem);
    }
    return elem;
}
```

The GQA branch (`p.gqa_ratio > 1`, and Qwen4-35B-A3B is GQA 2:1: NVH=32, NKH=16)
stores tile row `r` at `(iq2 + r)` with **no row-block offset**, while the
non-GQA branch three lines below does it correctly through
`sliceTensorLayoutNV(tensorLayoutD, i * Br, Br, iq2, N, 0, HSV_pad)` (line 345).

Consequence: FA cannot be correct for any `M > Br` (Br=64), i.e. every M >= 128 is
wrong no matter what - consistent with M=128 (1.5e-01) and M=256 (1.5e-01) both
being bad. At M=64 there is exactly one block (i=0), so this particular defect is
benign there, which means the tok15 cliff at M=64 is a **second, separate** defect
that still lives in the 333 lines we are missing relative to upstream (347 vs 680).

Status: two bugs on the FA prompt-path, one with a proven mechanism (fix is
mechanical: add `i * Br` to the row term, or route GQA through the same
sliceTensorLayout path), one still unidentified inside the missing half of the
shader. Fix #1 first and re-run the {63,64,65,128,1024} table - if 128 and 256 go
clean while 64 still spikes at 15, that cleanly separates them.

## GQA-store "mechanism" RETRACTED by the data; a stronger structural fact found instead

Tested my own claim against logs already on disk instead of patching on belief. If
`perElemOpGqaStore` really wrote block 1's rows over block 0's (no `i*Br`), the M=128
run would show tokens 64-127 as uninitialised garbage - NaN, or orders of magnitude
worse - because nothing would ever have written those output rows.

Measured (per-token relRMS from the M=128 and M=64 runs):

    M=128  tokens 0-63    : mean 2.83e-02, max 1.49e-01
    M=128  tokens 64-127  : mean 4.00e-02, max 8.99e-02
    M=64   tokens 0-63    : mean 2.83e-02, max 1.49e-01

Tokens 64-127 are the **same order of magnitude** as 0-63, no garbage signature, so
the store-collision theory is dead. `iq2` evidently already carries the block
offset. Defect #1 is retracted.

What the numbers DO establish, and it is the most useful fact of the series:

**the first 64 tokens produce bit-identical errors in the M=64 and M=128 runs**
(mean 2.83e-02, max 1.49e-01 in both). The per-token error depends only on the row
and its own causal prefix, not on how many tokens follow it in the batch. That rules
out every batch-tail, padding and store-index class of bug and confines the defect
to **per-row numerics inside the 64-row tile** - exactly the per-subgroup row
handling the FA_BC=32 null result already pointed at.

Remaining untested via env: clamping mode. The runner builds fa_cm2 with
`fac.u(5, 0)` (Clamp=0, "aligned"), and the shader takes the `&= ~7` stride branch
only when Clamp != Constant. Building with `fac.u(5, 1)` is a one-line change and is
the last cheap discriminator between "aligned-variant numerics" and "gqa/mask path".

## Fifth null: clamp mode is not it either. New suspect: GQA disables mask bounds

Added `FA_CLAMP` (was hardcoded `fac.u(5, 0)`) and ran M=64 both ways:

    clamp=0 : max 1.49e-01, 46 spikes, first 15,16,20,21,22,23
    clamp=1 : max 1.49e-01, 46 spikes, first 15,16,20,21,22,23   <- identical

So the aligned-stride branch, the stride promise, and the clamp variant are all
exonerated. The env knob stays (defaults to 0) for future sweeps.

Live suspect, found while there - both are `gqa_ratio > 1` special cases:

    fa_cm2.comp:156  bool nem1_bounds_check = !(p.gqa_ratio > 1) && (p.nem1 % Br) != 0;
    fa_cm2.comp:176  uint32_t m_height = p.gqa_ratio > 1 ? ~0 : p.nem1;

For a GQA model - Qwen4-35B-A3B is 2:1 - **both the mask bounds check and the mask
height are disabled**, on the assumption that N is always a multiple of Br. It is
(T=64 here), so this is not obviously wrong, but it means every out-of-range mask
read is unchecked garbage rather than zero, and the rows it would hit are precisely
the tail rows of each 16-row subgroup. Worth testing before anything else: build
with `m_height = p.nem1` unconditionally and see whether the tok15 cliff moves.

Running tally of FA suspects killed by measurement, so none is retried: KV tile
(FA_BC), mask stride units, stride index-1 pattern vs upstream, store row-block
term, clamp mode. All five dead.

## Sixth null (a REAL one this time) + the shader-rebuild trap that makes fakes

Tested the `m_height` suspect properly. Rebuilding only the runner does **not**
recompile the shader: `CMakeLists.txt` has no rule for `.comp -> .spv`, the only
mention is a comment. My first attempt at this test therefore ran the OLD SPIR-V
(`fa_cm2.spv` mtime 16:35 the previous day) and produced a meaningless "null".

With the shader genuinely rebuilt (mtime 04:55:20, size 28456 vs 28652) and
`m_height = p.nem1` forced unconditionally:

    max 1.49e-01, 46 spikes, first 15,16,20,21,22,23   <- identical to before

So the GQA mask-bounds shortcut is exonerated too. Reverted to upstream's
`gqa_ratio > 1 ? ~0 : p.nem1` and recompiled (28652 bytes, matching original).

### The trap, recorded because it has almost certainly burned this project before

Every `.spv` in this tree is compiled by hand. The command is documented at the top
of each shader; for fa_cm2:

    glslangValidator -V --target-env vulkan1.3 -DACC_TYPE=float -DACC_TYPEV4=vec4 \
      -DDATA_A_F32=1 -DQ_TYPE=float -DD_TYPE=float -DDEQUANTFUNC=dequantFuncF32 \
      -DBLOCK_SIZE=4 fa_cm2.comp -o fa_cm2.spv

`cmake --build` will silently succeed and the runner will load yesterday's SPIR-V.
A shader experiment is not run until `ls -la` shows a new .spv mtime. Any past
conclusion drawn from a shader edit without that check is suspect; the ones in this
file drawn from *runner-side* spec constants (FA_BC, FA_CLAMP, Q4FA_OFF) are fine,
because those are passed at pipeline creation.

Six FA suspects now dead by measurement: KV tile, mask stride units, stride index-1
vs upstream, store row-block term, clamp mode, GQA mask bounds/height.

## The port is 40 upstream commits behind - here is the list

Pulled the real commit history for `flash_attn_cm2.comp` from the GitHub API. Our
header says the port is the "PR **#10206** era, ollama v0.13.4 vendored set", and
#10206 (2024-12-05) is the **initial** coopmat2 FA commit. Everything since is
missing. The correctness-relevant ones, oldest first:

| date | PR | what it fixed |
|---|---|---|
| 2025-01-18 | **#11281** | coopmat2 FA for **non-contiguous** inputs |
| 2025-01-20 | **#11284** | coopmat2 **validation failures** (bad loads) |
| 2025-04-06 | #12776 | NaN: use -FLT_MAX/2 not -inf  *— we have this* |
| 2025-04-09 | #12783 | fp16 for the P*V multiply |
| 2025-04-12 | **#12853** | **rewrite the mask-stride logic**, aligned mask loads |
| 2025-07-01 | #14449 | FA batch and broadcast |
| 2025-08-24 | #15537 | any multiple-of-8 head size |
| 2025-10-03 | **#16316** | **bounds check against nem1**, stop relying on GGML_KQ_MASK_PAD |
| 2025-11-30 | **#17606** | mask load into a **shadowed** `mv` (declared `mv, mvmax` together) *— we already have the fix* |
| 2026-01-21 | **#18938** | **GQA/split_k with small batches** |
| 2026-02-06 | #19376 | fp16 accumulators for the final result |
| 2026-02-06 | #19309 | mask/softcap enables as spec constants |
| 2026-11-30 | #30190 | fold verify tokens and GQA heads into one FA row tile |

Three of these are unambiguously row/correctness bugs of the class we measure
(#12853 mask stride, #16316 nem1 bounds, #18938 GQA small batches), and we have
none of them. The mask-bounds area in particular is exactly where six local
hypotheses died.

### Decision

Stop tuning a 347-line divergent half-copy against a 680-line reference that has had
40 correctness commits. **Replace `fa_cm2.comp` with upstream master's
`flash_attn_cm2.comp`** and adapt our seven spec constants (WGS/Br/Bc/HSK/HSV/Clamp/
D_split) and the push-constant layout to ggml's current
`vk_flash_attn_push_constants`. That is reuse over reimplementation - the same rule
that says never keep a second copy of anything.

Fallback if the port is too large for one leg: keep Q4FA_OFF=1 (780.6 tok/s, correct)
and land the upstream shader behind an env flag, gated on the {63,64,65,128,1024}
table, before it becomes default.

## FOUND the missing commit: #18938 "support FA GQA/split_k with small batches"

Fetched the #18938 diff (33f890e57). Its `flash_attn_cm2.comp` hunk is four offset
lines, every one of which adds a `gqa_iq1` row term:

```diff
-    uint32_t q_offset = iq2*p.nb02+iq3*p.nb03;
+    uint32_t q_offset = gqa_iq1*p.nb01*4/*sizeof(float)*/ + iq2*p.nb02+iq3*p.nb03;
-    uint32_t m_offset = 0;
+    uint32_t m_offset = gqa_iq1*KV * 2 /*sizeof(float16_t)*/;
-        m_offset = ((iq3 % p.nem3) * p.nem2 + (iq2 % p.nem2)) * ... ;
+        m_offset += ((iq3 % p.nem3) * p.nem2 + (iq2 % p.nem2)) * ... ;
-    uint32_t o_offset = HSV * p.ne1 * (split_k_index + iq3 * p.k_num);
+    uint32_t o_offset = HSV * p.ne1 * (split_k_index + p.k_num * (gqa_iq1 + p.ne2 * iq3));
-    uint32_t o_offset = iq3*p.ne2*p.ne1*HSV;
+    uint32_t o_offset = gqa_iq1*p.ne1*HSV + iq3*p.ne2*p.ne1*HSV;
```

Our file is the **pre-patch text on all four**, verified by line number:

    fa_cm2.comp:119  q_offset = iq2*p.nb02+iq3*p.nb03;          pre-#18938
    fa_cm2.comp:146  m_offset = 0;                               pre-#18938
    fa_cm2.comp:148  m_offset = ((iq3 % p.nem3) * ...           pre-#18938 ('=' not '+=')
    fa_cm2.comp:333  o_offset = iq3*p.ne2*p.ne1*HSV;             pre-#18938

And `gqa_iq1` does not exist anywhere in our tree - not in `fa_cm2.comp`, not in the
vendored `flash_attn_base.glsl` (which also has no `GQA_TOK`). So our port predates
the entire GQA-row-mapping feature, not just the offsets.

That is the bug. Qwen4-35B-A3B is GQA 2:1 (NVH=32, NKH=16), which is exactly the
configuration #18938 exists to fix - query rows beyond the first GQA group are
loaded and stored at the wrong row offsets, while the first group is right. It
explains why rows 0-14 are clean and everything after degrades, why the error is
independent of the batch tail, and why six local hypotheses (KV tile, mask stride,
stride dim, store block, clamp, mask bounds) all came back identical: the offsets
were wrong *before* any of those mechanisms got a say.

### Fix path

Port `gqa_iq1` + the four hunks, which means taking upstream's
`flash_attn_base.glsl` `init_indices()` (where `gqa_iq1`/`GQA_TOK` are defined)
alongside the `fa_cm2.comp` offsets. That is a real port, not a one-liner - and it
is the first time this session the target is code known to be correct upstream.
Gate on {63,64,65,128,1024} with FA on, require 6.7e-06, then take the ~14%.

## #18938 claim RETRACTED (seventh): the dispatch proves gqa_iq1 is unused in our call

Read the actual grid for the fa_cm2 dispatch, `q4_runner.cpp:1852`:

    d.grid[0] = (M + fa_br - 1) / fa_br;   d.grid[1] = NH;

grid.x = ceil(M/Br) = **1** at M=64, grid.y = NH = 32 heads. So one workgroup owns
one head and a 64-token row tile, and the 64 rows arrive through
`sliceTensorLayoutNV(tensorLayoutQ, i * Br, Br, ...)` with i=0. In upstream, `gqa_iq1`
is `gl_WorkGroupID.x` and is only used when the dispatch splits (token, head) pairs
across workgroups (`qrow = gqa_ratio > 1 ? gqa_iq1 : i*Br`). Our dispatch never
takes that mode, so **#18938's four hunks are the right diff for a different
dispatch model** - not our bug. The confirmation I offered last turn (swapped
ne1/ne2) was reading push fields as ggml dimension semantics without checking the
grid, which is the same mistake in a new costume.

Also fetched upstream's `flash_attn_base.glsl` (347 lines) against our vendored
copy (220): upstream defines `GQA_TOK` as spec constant **17** and the
`row_tok`/`row_head` helpers at 246-292. Our copy has none of it.

### Standing conclusion after seven retractions

Reading cannot settle this. The port is a reduced, hand-edited snapshot (347 vs 680
shader lines, 220 vs 347 base lines) missing a feature set that upstream added over
two years, and every one of my localised theories - seven now - has died against
measurement or against the dispatch facts. Port upstream's `flash_attn_cm2.comp` +
`flash_attn_base.glsl` + the spec-constant 17 (`GQA_TOK`) and push layout, behind
`Q4FA_UPSTREAM=1`, and gate on {63,64,65,128,1024}. Stop theorising about which
line in the half-copy is wrong.

## Port contract for fa_upstream (fetched and pinned, not yet ported)

`tools/fetch_fa_upstream.sh` (in the engine repo) pins ggml
`c17655bcec2c6449a66f945aa88243a1e8cee0d3` - 2026-12-02, "add support for kv rows to
Flash Attention (#33172)", the last commit touching `flash_attn_cm2.comp` as of
2026-12-14 - and fetches the reference text into `shaders/q4/upstream/`
(git-ignored; reproducible by SHA, not by "master"). Verified present:

    flash_attn_cm2.comp        680 lines
    flash_attn_base.glsl       346 lines
    types.glsl                1130 lines
    dequant_funcs_cm2.glsl    1508 lines
    ggml-vulkan.cpp          18797 lines  (for the push layout)

Against ours: fa_cm2 347, base 220, types 1478, dequant 734.

**Spec constants:** upstream declares up to **`constant_id = 17`** (`GQA_TOK`);
ours stop at **6**. So the port needs an 18-entry `vk::Constants`, not 7.

**Push constants (from `ggml_vulkan.cpp:9936`, 31 fields):**

    N, KV,
    ne1, ne2, ne3, neq2, nek1, nek2, nek3, nev2, nev3, nem1, nem2, nem3,
    q_stride, nbq2, nbq3,
    k_stride, nbk2, nbk3,
    v_stride, nbv2, nbv3,
    scale, max_bias, logit_softcap,
    mask_n_head_log2, m0, m1,
    gqa_ratio, split_kv, split_k

Order matters and differs from ours; our current dispatch interleaves the strides.
This list is the thing to code against, and it is why the port is a real port.

**Gate:** `Q4FA_UPSTREAM=1` selects the ported pipeline; it becomes default only when
{63, 64, 65, 128, 1024} all read 6.7e-06 with FA enabled. `Q4FA_OFF=1` (780.6 tok/s)
stays the correct default until then.

## Compile probe: the upstream shader needs its own include set, and 1 define

Ran the pinned upstream `flash_attn_cm2.comp` through glslang against the fetched
include set. Each failure named exactly one missing file, so the dependency chain is
now known rather than guessed:

    1. #include without the extension  -> ggml's generator PREPENDS
       `#extension GL_GOOGLE_include_directive : enable`; our tree declares it in
       the source, upstream does not. fetch script now emits a `_probe.comp` with it.
    2. types.glsl -> OK (upstream's, not ours)
    3. flash_attn_base.glsl:114 needs **fa_types.glsl** (45 lines)
    4. fa_types.glsl:4 needs **ggml_type_ids.glsl** (34 lines, defines GGML_TYPE_*)
    5. dequant_funcs_cm2.glsl pulls **dequant_funcs.glsl** (783 lines)
    6. remaining error: `flash_attn_base.glsl:342`, `O_TYPEV4` undeclared in
       `gqaStore(... const in O_TYPEV4 elems, ...)`.

Point 6 is the only open item and it is a generator define, not a code problem:
ggml's shader generator supplies `O_TYPEV4` for the f32-output variant (our compile
line supplies D_TYPEV4 and DATA_A_F32 but not O_TYPEV4; passing `-DO_TYPEV4=vec4`
directly collided with fa_types.glsl's own O_TYPE define, so the correct route is to
let fa_types.glsl define it and find which guard selects the vec4 form).

**Cost estimate is therefore concrete: 7 files, ~25k lines of reference, 1 unresolved
define.** No semantic incompatibility with our engine was found - the upstream shader
does not care that we run it from a hand-rolled runner. That is a port, and a
bounded one.

`tools/fetch_fa_upstream.sh` now fetches all 7 files, generates the probe copy, and
prints the exact glslang line.

## The repo .comp is generator-processed - and our variant only needs the F32 case

Chased the last two errors to the bottom. `O_TYPEV4` resolves via
`flash_attn_base.glsl:117-122`, which maps it to `FLOAT_TYPEV4` - a **generator
define** we were not passing (`-DFLOAT_TYPE=float -DFLOAT_TYPEV4=vec4` fixes it).

What remains is `faDecodeK`:

    switch (FaTypeK) {
      case GGML_TYPE_F32:  ... dequantFuncF32 ...
      case GGML_TYPE_Q4_0: ... Q4_0 ...
      ...
      case GGML_TYPE_IQ4_NL: return dequantFuncIQ4_NL(decodeBufIQ4_NL(bl_in), ...);
      case GGML_TYPE_Q1_0:  ...
    }

`decodeBufIQ4_NL` is guarded in `dequant_funcs_cm2.glsl` behind `DATA_A_IQ4_NL`, so
with the F32-only define set the case is unbuildable. Defining `DATA_A_IQ4_NL` in
turn breaks `types.glsl:225` (`QUANT_K` redefined) - a single-variant macro.

So **the checked-in `.comp` is not directly compilable**: `vulkan-shaders-gen` emits
the switch with only the case lines for the variant being built. Fetching and
copying the file is therefore not enough; the port has to reproduce the generator's
edit, not just its output.

That is easy for us, and specific: **our engine runs f32 Q/K/V** (`DATA_A_F32=1`,
f32 KV cache), so the ported `faDecodeK` needs only `case GGML_TYPE_F32:` - the
other seven case lines get deleted. Six lines of trimming, not a generator.

### Port checklist, now complete and each item verified

1. fetch 7 reference files by SHA      - done, `tools/fetch_fa_upstream.sh`
2. prepend `GL_GOOGLE_include_directive` - done in the generated `_probe.comp`
3. defines: `ACC_TYPE/V4, D_TYPE/V4, Q_TYPE, FLOAT_TYPE/V4, DEQUANTFUNC,
   BLOCK_SIZE=4, DATA_A_F32` - all confirmed needed, all now known
4. trim `faDecodeK` to the F32 case
5. 18 spec constants (upstream uses `constant_id` up to 17) instead of our 7
6. 31-field push struct in ggml's order, not our interleaved order
7. gate `Q4FA_UPSTREAM=1` on {63,64,65,128,1024} at 6.7e-06 before default

## MILESTONE: the ported upstream shader BUILDS

`tools/build_fa_upstream.sh` reproduces it end to end:

    fa_up.comp 656 lines
    fa_up.spv  58600 bytes   (vendor: NVIDIA; entry main; local_size set by spec 0)

Two compile-enforced edits beyond the include chain, both recorded because they are
not optional:

- **the decode helpers must return the coop-matrix component type** -
  `float16_t faDecodeK` / `f16vec4 faDecodeKVector` are rejected with "decodeFunc
  return type must be the cooperative matrix component type (scalar)" when
  ACC_TYPE=float. Retyped to `float` / `vec4`.
- **the switch must be trimmed to `GGML_TYPE_F32`** for the same reason as before:
  the other cases reference decoders gated behind mutually-exclusive `DATA_A_*`
  macros.

So there is now a real, reproducible, compilable upstream flash-attention shader in
this tree. What is left is *host* work, not shader work: wire it behind
`Q4FA_UPSTREAM=1` with 18 spec constants and ggml's 31-field push order, then gate.

Tracked in git (`shaders/q4/upstream/fa_up.comp`, `fa_up.spv`); the 25k lines of
reference around them stay ignored and are refetched by SHA.

## The 18 spec constants, read off the built shader

| id | name | default | meaning |
|---|---|---|---|
| 0 | WorkGroupSize | 128 | local size (we pass 128) |
| 1 | Br | 1 | rows per tile — we pass 64 |
| 2 | Bc | 32 | keys per tile — 64 at HD=128, 32 at HD>=256 |
| 3 | HSK | 32 | K head size (we pass HD=128) |
| 4 | HSV | 32 | V head size (we pass HD=128) |
| 5 | Clamp | 0 | 0 = aligned variant |
| 6 | D_split | 16 | split-K heads |
| 7 | row_split | 1 | **new vs our 7-constant set** |
| 8 | SubGroupSize | 32 | **new** — must match the device subgroup size (32) |
| 9 | SHMEM_STAGING | 0 | **new** — shared-memory staging of K/V |
| 10 | Flags | 0 | **new** |
| 11 | LIMIT_OCCUPANCY_SHMEM | 0 | **new** — occupancy cap from shmem budget |
| 12 | FaTypeK | 0 | **new** — GGML type id of K; 0 = F32 |
| 13 | FaTypeV | 0 | **new** — 0 = F32 |
| 14 | FaBlockBytesK | 2 | **new** — 2 bytes/elem for F32... note: F32 is 4 |
| 15 | FaBlockBytesV | 2 | **new** |
| 16 | BiasBins | 0 | **new** — compact bias (Inkling), 0 = off |
| 17 | GQA_TOK | 1 | **new** — GQA tokens per row tile |

So the host side needs 18 values, eleven of which did not exist in our 7-constant
pipeline. `SubGroupSize` must come from the device (we already query
subgroupSizeControl), `FaTypeK/V` + `FaBlockBytes*` must describe our f32 KV cache
(0 and **4**, not the shader's 2-byte default - the default is for f16 KV and would
mis-decode), and `GQA_TOK=1` keeps the non-collapsed row model that matches our
grid (grid.x over Br blocks, grid.y over heads).

That last point is the reconciliation of the earlier #18938 retraction: with
GQA_TOK=1 upstream takes the `qrow = i * Br` path, the same row model our dispatch
already uses, so the port does not change our grid.

## Authoritative push order, read off the GLSL (33 fields, not 31)

`flash_attn_base.glsl:47-78` is the push block the shader actually reads. The C++
struct earlier gave 31 names; the GLSL declares **33**, and the GLSL is what binds:

    N, KV,
    ne1, ne2, ne3,
    neq2, n_kv_cache, nek2, nek3, nev2, nev3,
    nem1, nem2, nem3,
    nb01, nb02, nb03,
    nb11, nb12, nb13,
    nb21, nb22, nb23,
    scale(f), max_bias(f), logit_softcap(f),
    mask_n_head_log2, m0(f), m1(f),
    gqa_ratio, split_kv, k_num

Two differences from the C++ struct worth flagging so nobody "fixes" the GLSL to
match the host: the GLSL calls the K-cache head count **`n_kv_cache`** where C++ says
`nek1`, and the last field is **`k_num`** where C++ says `split_k`. Both are the same
quantities; the GLSL file is the binding truth.

Our current dispatch passes 30 values in an order interleaved with strides
(`(M), (fa_kv), (NH),(M),(1), ... (NH*HD),(HD*4),(0), ...`), so the wiring is not a
reordering of our existing argument list - it is a new argument list written against
this block. That, plus the 18 spec constants (eleven new, two with wrong-for-us
defaults), is the whole remaining host task:

    Constants u(0..17): 128, 64, Bc, HD, HD, 0, 16, 1, subgroup(32), 0,
                        0, 0, /*FaTypeK*/0, /*FaTypeV*/0, /*blkBytesK*/4,
                        /*blkBytesV*/4, 0, /*GQA_TOK*/1
    push 33 fields in the GLSL order above
    bind buffers in the shader's binding order (Q, K, V, mask, S, O/OV4, MO, KI)
    gate Q4FA_UPSTREAM=1 on {63,64,65,128,1024} at 6.7e-06 before default

Note the binding count: the upstream base declares **8** buffer bindings (V and OV4
alias binding 5, MO is 6, KI is 7), where our current call passes 6. The runner's
`names[]`/arg count must match or the pipeline fails to create - which is a loud
failure, not a silent one, so at least that class is self-revealing.

## Dispatch attempt: blocked on the graph's pipeline registry, not on the shader

Wrote the 33-field push and 8 bindings, ran M=64 with `Q4FA_UPSTREAM=1`, and it
aborted **loudly**:

    strata-vk: run_graph: dispatch of unbound pipeline: fa_up

Diagnosis: `run_graph` resolves recorded dispatches against the name registry built
from `names[]` at compile time (`for (auto* n : names) if (n != "fa_cm2")
pipe[n] = ctx.pipeline(lib, n);`). `fa_up.spv` is loaded by an explicit
`ctx.pipeline(lib, "fa_up", fac18)` outside that list, so the pipeline object exists
and its spec constants validate, but the graph has no entry for the name.

Fix is one line in the registry, not a shader change:

    names[] += "fa_up"        (or register it in the same map run_graph consults)

Everything else about the attempt is already known-good: the 18-constant block is
accepted, the 8 binding indices are read off the shader (0 Q/QF32, 1 K, 2 V, 3 M/MA,
4 S, 5 O/OV4, 6 MO, 7 KI), and the 33-field values are written down at the dispatch
site. The gated dispatch was reverted so no broken path is left in the tree; the
pipeline creation stayed (it is verified) and `full40` is green again at
`token 310 -> argmax 279`.

Note for the next leg: the failure mode here is a clean abort with a named pipeline,
which is the good kind. The bad kind would be a silently mis-bound push that still
produces plausible attention.

## Unbound pipeline, second attempt: the name list is not the registry the graph uses

Registered `fa_up` in `names[]` (line 244) and excluded it from the spec-less creation
loop (line 247), rebuilt, and dispatched again. Same abort:

    strata-vk: run_graph: dispatch of unbound pipeline: fa_up

Both default and `Q4FA_UPSTREAM=1` runs still pass `full40` (decode never dispatches
FA), and the creation message still prints - so the pipeline object exists in `pipe`
and the graph still cannot find it. Conclusion: `run_graph` validates dispatches
against a **separate** registry from the `pipe` map the runner populates (the name
list feeds pipeline *compilation*, not the graph's bound-pipeline table).

That is a vk_rt internal (`Context::run_graph` around vk_rt.cpp:3045, `record_graph`
3087), and it is where the next leg starts - read how the graph records and binds
pipelines by name, then register `fa_up` the same way `fa_cm2` is registered. Nothing
about the ported shader, its spec constants, its bindings or the 33-field push is in
question: all four have been read off the shader and two of them verified by the
driver already.

Gated dispatch reverted again so no broken path remains. `full40` green on both the
default and `Q4FA_UPSTREAM=1` runs.

## fa_up NaN: the ne* fields are NOT the cause (fixed from ggml's own asserts, no change)

Read the semantics off the pinned `ggml-vulkan.cpp` instead of guessing, from asserts
the upstream code itself makes at :9370-9392:

    GGML_ASSERT(neq0 == HSK);          -> ne0 = head size
    GGML_ASSERT(neq1 == N);            -> ne1 = TOKEN count, not head count
    GGML_ASSERT(nev1 == nek1);         -> K and V agree on dim1
    qk_ratio = neq2 / nek2;            -> neq2 = q-heads, nek2 = KV-heads
    workgroups_x = neq1; workgroups_y = neq2;

so ggml's tensor order for this op is `[head_size, tokens, heads, batch]`. Corrected
the push to `N=M, KV=fa_kv, ne1=M, ne2=NH, ne3=1, neq2=NH, n_kv_cache=fa_kv,
nek2=NKV, nek3=1, nev2=NKV, nev3=1, nem1=M, nem2=1, nem3=1`.

Result: **still NaN on all 64 tokens** (`relRMS=nan nonfinite=8192 argmax pf=0`,
identical to before the fix). So the ne* block is not the cause, and neither is the
field count, the descriptor count, the spec constants or the module registration - all
five of those have been independently cleared.

What that leaves, in order of suspicion now that the metadata is right:

1. **strides** - `nb01..nb03` are the only push values still filled by analogy to
   `fa_cm2` rather than read off ggml's own `nb[1]/4` assignment for a heads-major Q;
2. **scale** - we pass 1/16.0f; `QSCALE` in this engine is 0.08838834764831845, i.e.
   1/sqrt(128), not 1/16. A wrong scale cannot make NaN, but it is wrong, and it is
   the kind of wrong that silently costs accuracy once NaN is fixed;
3. **mask buffer shape** - `nem1=M` assumes the f16 mask is `[KV, M]`; the fa_cm2 mask
   is built in 256-position blocks, and `n_kv_cache=fa_kv` must agree with that layout;
4. **bindings 8-9 (BT/BI)** - passed as dummies with `BiasBins=0`; if the shader reads
   `data_bias_idx` unconditionally the dummy is garbage. Cheap test: pass zeroed
   dedicated buffers instead of aliases.

Point 2 is a genuine defect I introduced, not a hypothesis: `1.0f/16.0f` is not this
model's attention scale.

## Two real defects fixed; NaN persists -> the store/read path, most likely KI

Both of these were wrong and are now right, independent of the NaN question:

- **scale**: was `1.0f/16.0f`. This engine's `QSCALE` is `0.08838834764831845`
  (= 1/sqrt(128)). Fixed.
- **`mask_n_head_log2`**: was `(1u << 16) | nh_pow2`, i.e. a large non-zero value.
  `flash_attn_base.glsl:152-157` shows what that field really is:

      n_head_log2 = mask_n_head_log2 & N_LOG2_MASK;
      base = h < n_head_log2 ? m0 : m1;
      exph = h < n_head_log2 ? h+1 : 2*(h-n_head_log2)+1;
      return pow(base, exph);          // ALiBi slope

  It is the **ALiBi head threshold**, and ggml sets it to `max_bias > 0 ? n_head : 0`.
  This model has no ALiBi, so it must be **0**; a non-zero value engages the slope path
  with m0/m1 and multiplies scores by `pow(1.0, exph)` per head class. Fixed to 0.

Result after both: **still NaN on all 64 tokens.** So neither explains it, but both were
genuine wrongness that would have cost accuracy once the NaN was gone.

New lead, and it is the strongest yet: `flash_attn_base.glsl:246` computes

    kv_indices_base = ((iq3 % p.nem3 * p.nem2) + (iq2 % p.nem2) * p.nem1 + qrow) * p.split_kv

and reads KV rows through the **KI buffer (binding 9)** when the split/gather path is
used. We bind KI to an alias of `pf_attnout` - arbitrary floats interpreted as row
indices, i.e. out-of-range reads, which is exactly what NaN-on-every-row looks like.
Decisive cheap test: allocate a dedicated **zeroed** int32 KI buffer (all rows -> 0).
If the NaN disappears, KI is being dereferenced and the next fix is to fill it
properly (or pass `k_num=0`/`split_kv=0` so the path is not taken at all).

That test needs a buffer allocation and a rebuild, which is where the next leg starts.

## RETRACTION: "NaN on all tokens" was the wrong line - fa_up output is FINITE and argmax-correct

The log carries **two** metrics per token and I read the wrong one:

    tok0[gemv]: relRMS=nan  nonfinite=8192 argmax pf=0    dec=279     <- gemv reference compare
    tok0     : relRMS=0.284 max|d|=9.19  nonfinite=0 argmax pf=279 dec=279   <- the real output

So the ported shader's output is **finite, argmax-correct** (279 == 279 at tok0, 198 ==
198 at tok63), at `relRMS=0.284`. The NaN is confined to the `[gemv]` comparison line.
Two commits (`278001c` correction, `9e5095f`, `02edfed`) state "NaN on all tokens" -
that is wrong and this entry supersedes them. The `[gemv]` metric needs a buffer the
fa_up path does not fill, which is a harness question, not a shader question.

Also confirmed by the same run: **KI (binding 9) IS dereferenced.** Zeroing it moved
tok0 from 0.171 to 0.284 and tok63 from 0.141 to 0.264 - the shader reads the KV-index
buffer, so aliasing it to `pf_attnout` was feeding it garbage. Zeroed dedicated buffers
are now bound for KI/BT/BI.

Where that leaves the port: dispatching, constants accepted, 10 descriptors filled,
push semantic field order right (`ne*` from ggml's asserts), scale and ALiBi threshold
correct, indices no longer garbage - output finite and top-1-equivalent, off by
relRMS 0.284 from the reference. The remaining error is numerical, not structural,
which is a very different (and much smaller) problem than the one inherited from
`fa_cm2` (1.49e-01 with 46 spiky tokens and a structural cause).

Next, in order: (1) resolve what `[gemv]` compares so the gate reads the right line;
(2) drive 0.284 down with nb01/nb02 strides read off ggml's nb[1]/4 rather than by
analogy; (3) only then time it.

## What the two metrics actually are (`tests/q4_runner_test.cpp:80-112`)

    pass 1  setenv("PF_GEMV","1"); prefill(); unsetenv  -> "tokN[gemv]:"  logic exactness
            tol 1e-4, requires argmax EXACT for every token
    pass 2  coopmat GEMM                                -> "tokN:"        accuracy bound

So `tokN[gemv]` is the **PF_GEMV forced-GEMV logic-exactness pass**, and its NaN is not
"the shader produced NaN" - it is that pass's streams being uninitialised: `nonfinite=8192`
on every token is exactly one token's worth of `HID=8192` floats, i.e. the whole snapshot
was never written.

That makes the next question precise instead of exploratory: **why does the fa_up
dispatch write nothing in the PF_GEMV pass while writing fine in the coopmat pass?**
Candidates, in order:

1. `PF_GEMV=1` changes the K/V cache residency or size for that pass, so `fa_kv`/`fa_kv`
   -derived push values differ from the pass that built the mask (`pf_famask_kv` is
   cached across passes and only rebuilt when `fa_kv` changes - a stale-mask trap that
   is now in play across two passes with different state);
2. the `faki` static buffer is sized from `M` on first use and reused, fine here, but
   BT/BI now point at the same zeroed block as KI and the bias path may read past it;
3. O is `writeonly`; if the pipeline's descriptor for binding 5 was created in a pass
   whose buffer was later replaced, the store lands nowhere visible.

Nothing here is shader work. It is all host state across two passes - and the
`pf_famask_kv` cache is the one that has already been identified as latent and is now
demonstrably exercised twice with different cache state.

## PF_GEMV does not disable attention (rules out "the pass skipped our kernel")

`grep PF_GEMV src/q4_runner.cpp` shows it only gates the cm2/GEMM matmul paths
(:1222 `cm2_on && ... && !getenv("PF_GEMV")`, :1229 `use_gemm`, :1250-1305 the per-type
cm2 dispatch conditions, :1460, :1584). Nothing in the attention path consults it, so
pass 1 does reach the `fa_up` dispatch. The unwritten snapshot is therefore not
"attention was skipped" - it is either (a) the store landing in a buffer the pass-1
comparison does not read, or (b) the store predicated off by a push value that differs
between passes.

(a) is testable without touching the shader: print the buffer handle and byte size that
`pf_attnout` has at dispatch time in each pass, and the handle `pf_streams_ptr()` walks.
If they differ between pass 1 and pass 2, that is the whole bug. If they are identical,
the store itself is predicated off and the next suspect is `nem1`(=M) against a pass
whose `M` is the number of *decode* steps replayed rather than the prefill batch.

Recorded because it converts "why is pass 1 NaN" into a one-print experiment with a
binary outcome, instead of another colour of the same guess.

## (a) ruled out by measurement: every buffer is correctly sized, and identical in both passes

    fa_up: M=64 o=1048576 bytes need=1048576 nn=16384 q=1048576 k=8388608 m=8192

o == need exactly (M*NH*HD*4 = 1 MiB), q = 1 MiB, k = 8 MiB, mask = 8192 = M*fa_kv*2.
Printed three times with identical values, so the store target is right and does not
change between passes. Mechanism (a) - "store lands somewhere the comparison does not
read" - is dead.

That leaves (b) as the only surviving mechanism, with a specific and plausible form:
**`PF_GEMV=1` stages K/V differently from the coopmat path.** Pass 1 exists to replay
GEMV inside `gemm_b`; if that replay writes the K/V cache in a different layout (or
leaves it in the decode layout), then the attention kernel reads K/V with the wrong
stride *in pass 1 only* - NaN scores, NaN output, while pass 2 with the coopmat staging
is finite (relRMS 0.284). That is consistent with everything measured: same buffers,
same push, different result per pass.

If that is right, `tokN[gemv]` is **not a valid metric for the coopmat FA path at all** -
it measures a pass whose K/V staging the coopmat kernel is not meant to read - and the
port should be gated on pass 2. It also explains why the fa_cm2 era treated the
[gemv] line as authoritative and kept seeing structural nonsense.

Verify before relying on it: instrument the K/V cache layout/size at dispatch in each
pass. If they differ, the conclusion stands and the gate moves to pass 2.

## Strategic call: park fa_up, go back to decode

Facts, all measured:

- prefill with the current default (`Q4FA_OFF=1`) is **780.6 tok/s**, above the 775 bar.
- the FA path is worth **~14%** (892 vs 780 at M=1024) and its output was structurally
  corrupt (`fa_cm2`), which is why it is off by default.
- the ported replacement now builds, loads, dispatches, is finite and top-1-equivalent in
  the coopmat pass at relRMS 0.284, and is NaN in the PF_GEMV pass - same buffers, same
  push, so its layout assumption matches coopmat staging and not gemv staging.
- decode is **33-35 tok/s against a demonstrated 104.7** - a **3x** gap, not 14%.

So the remaining prefill work is worth at most 112 tok/s of headroom that already clears
the bar, while decode is 70 tok/s short. Working on fa_up further is the lower-value
path even though it is the one with an open thread.

Decision: `fa_up` stays parked behind `Q4FA_UPSTREAM=1` (it cannot regress anything -
default is `Q4FA_OFF=1`), its remaining defect is documented precisely enough to resume
in one experiment, and effort returns to decode. Resuming fa_up later requires only:
instrument K/V staging per pass, then read `nb01..nb03` off ggml's `nb[1]/4`.

This is the same judgement as retiring the megakernel and the `q4k_mv3` group-of-16: a
thread is not worth more of the session because it is interesting.
