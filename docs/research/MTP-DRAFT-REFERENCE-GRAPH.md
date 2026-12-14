# MTP draft block: the reference graph, read not guessed (2026-12-14)

Source: llama.cpp `src/models/qwen3next.cpp` (ggml-org/llama.cpp master), read directly.

## load_block_mtp

```cpp
auto load_block_mtp = [&](int il) {
    // MTP head is identical to the trunk block (full attention + FFN)
    load_block_trunk(il, mtp_flags);
    layer.nextn.eh_proj = create_tensor(..., { 2 * n_embd, n_embd }, ...);
    layer.nextn.enorm   = create_tensor(..., { n_embd }, ...);
    layer.nextn.hnorm   = create_tensor(..., { n_embd }, ...);
    layer.nextn.embed_tokens     = ... | TENSOR_NOT_REQUIRED;
    layer.nextn.shared_head_head = ... | TENSOR_NOT_REQUIRED;
    layer.nextn.shared_head_norm = ... | TENSOR_NOT_REQUIRED;
};
```

Two things this settles:

1. **The MTP block is a full trunk block.** Running it through the full-attention path is correct, not an
   approximation. `graph_mtp` asserts `n_layer_nextn == 1`.
2. **There is NO indexer in this model file** - `qwen3next.cpp` contains the string "indexer" zero times.
   The `indexer.q_proj/k_proj` (type 30) in our blk.40 header belongs to a different architecture variant and
   is not on the MTP path.

## graph_mtp input chain (verbatim order)

```
tok_embd = get_rows(embed_tokens ? embed_tokens : model.tok_embd, tokens)
h_norm   = RMSNorm(h_embd, nextn.hnorm)          // h_embd = trunk hidden state input
e_norm   = RMSNorm(tok_embd, nextn.enorm)
concat   = ggml_concat(e_norm, h_norm, dim=0)     // [e_norm ; h_norm]
cur      = eh_proj @ concat
inpSA    = cur
cur      = RMSNorm(cur, attn_norm)
[Qcur_full, Kcur, Vcur] = build_qkv(layer, cur, n_embd_head * 2, n_head, ...)
Qcur     = view_3d(Qcur_full, stride = n_embd_head * 2)   // q and gate interleaved per head
```

`n_embd_head * 2` with a strided view is the **gated attention** layout: q_proj emits [q | gate] per head and
the gate multiplies the attention output. A block run with a plain-q interpretation reads half the rows and
produces plausible-shaped, wrong output.

## Shape check against our GGUF (parsed, not assumed)

```
blk.3.attn_q.weight      dims=[2048, 8192] type=14   (trunk full-attention layer)
blk.40.attn_q.weight     dims=[2048, 8192] type=12   (draft block)
blk.3.attn_k.weight      dims=[2048, 512]  type=14
blk.40.attn_k.weight     dims=[2048, 512]  type=12
blk.3.attn_output.weight dims=[4096, 2048] type=14
blk.40.attn_output.weight dims=[4096, 2048] type=12
```

The draft block's attention is **shape-identical to a trunk full-attention layer**, so the trunk's
full-attention shader applies unchanged - and whatever gated-q handling the trunk layers have, the draft
block needs the same. This killed the "indexer variant" hypothesis: there is nothing structurally different
in the attention tensors.

## What this leaves

Measured with the full chain wired (`Q4MTP_DRAFT=1`, n=16 greedy): **rank-1 0/16**, with a repeated
`draft=2020` / `draft=220` attractor - the same value the engine produced when the draft MoE had no Q4_K
path at all. So the block's routed-expert stage is the last unverified link: attention shapes match the
trunk, the input chain is verified per-stream, and a dead MoE would leave the residual as the whole signal.

Next: instrument the draft layer's MoE (expert count, pool hits/misses, and whether `il = n_layer` indexes
the arena/pool tables legally), not re-derive the attention.

## ORACLE VERDICT: the input chain is right, the block's head geometry is wrong (measured)

`Q4MTP_DUMP=/tmp/vk.D.f32` writes our eh_proj output (the draft block's input, D). Feeding that exact file
to the C lineage tool (`q4_layer_run`, the code path that measured 67% acceptance):

```
input: /tmp/vk.D.f32 n=8192 wide=1 rms=0.536247 max=9.125538 first=-0.805882
layer 40: FULL ATTENTION  hd=256 n_head=16 n_kv=2 rope_dim=64
MTP head: argmax=279 logit=15.303466
MTP top5: 279(15.303) 6684(12.273) 7642(12.112) 220(12.027) 381(11.831)
```

Two conclusions, both from a real run:

1. **The Vulkan input chain is correct.** The C tool consumed our dump byte-for-byte (same rms, same max,
   same first element) and produced 279 - the trunk's own next token - at rank 1. Stages 1-3 are validated
   against an independent implementation, not just self-consistent.
2. **The Vulkan draft block returns 6684, which is the C reference's RANK 2** (12.273 vs 15.303). Off by
   ~3 logits, not garbage. That is the signature of a near-correct block with one geometry error.

And the oracle states the geometry outright: **`hd=256 n_head=16 n_kv=2 rope_dim=64`** for layer 40, versus
the trunk's 32 heads / 16 KV heads / hd=128. Both configurations flatten to the same attn_q width
(16*256*2 == 32*128*2 == 8192) and the same attn_k width only if you know which is which (2*256 = 512,
whereas the trunk config would need 16*128 = 2048) - so shape inspection alone could not catch it, and
running the block through the trunk's head count does.

Next: parameterise the attention geometry per layer (draft block: n_head=16, n_kv=2, hd=256, rope_dim=64)
and re-gate on rank. The oracle top5 gives the exact target: 279 rank 1, 6684 rank 2, 7642 rank 3.

## Cost of a draft in the Vulkan engine — measured, and it is the logits pass

Segment profile over 8 decode steps with the draft enabled (`Q4RUN_PROFILE=1`):

```
dense       344.7 ms  6864 disp
expert      411.5 ms  6482 disp
mtp           6.3 ms   240 disp     <- the draft BLOCK itself: 0.79 ms per token
tail         63.7 ms    98 disp
```

Wall clock, 31 tokens: 30.2 tok/s without the draft, 26.7 tok/s with it - a **+13.2% wall cost, 4.35 ms per
token**, while the block accounts for only 0.79 ms of that. The missing ~3.5 ms is the draft's **own
q5k_logits pass**: `output.weight` is `[2048, 248320]` Q5_K = ~350 MB, and a draft needs its own argmax, so it
reads the entire LM head a second time. That is unavoidable per draft token - it is the dominant draft cost,
not the block.

Arithmetic this implies for a k-draft chain (verify = 1 trunk pass ≈ 24 ms, acceptance p per step):

```
k=1: 24 + 4.3  = 28.3 ms for 1 + p tokens
k=3: 24 + 12.9 = 36.9 ms for 1 + p + p^2 + p^3 tokens
p=0.75:  k=1 -> 1.75 tok / 28.3 ms = 62 tok/s
         k=3 -> 2.73 tok / 36.9 ms = 74 tok/s
```

So the draft only pays once the chain is real and the verify is ONE pass over k tokens. Two concrete
prerequisites, neither of which exists yet:

1. **A M=k verify pass.** Today decode is M=1; accepting k drafts needs the trunk to forward k tokens in one
   pass (prefill-style) and return k sets of logits.
2. **`kcache[nlay]` reset per chain.** The draft block currently accumulates its own KV across decode steps,
   so draft t attends to every earlier draft's stale KV. Correctness of a chain, not just speed.

Measured acceptance so far is one step deep: 6/8 rank-1. The p^2/p^3 terms in that table are a projection from
p=0.75, not measured - the chain has to exist before those numbers mean anything.

## prefill() as a verify pass: cost is FIXED, not per-token — and it is ~28x a decode pass

`Q4VERIFY=1,4,8` runs each M twice and prints the per-token cost:

```
M=1 rep=1  ms=673.97  (674.0 ms/token)   argmax=198
M=4 rep=1  ms=685.84  (171.5 ms/token)   argmax=220
M=8 rep=1  ms=695.60  ( 86.9 ms/token)   argmax=198
```

So batching DOES work (M=8 costs the same as M=1), but the fixed cost is ~680 ms against **24 ms for a decode
pass** - 28x. Verification cannot ride on `prefill()` while that overhead exists. The "+1 trunk pass" line in
the chain arithmetic earlier assumed 24 ms; the real number for this path is 680 ms, which would make a chain
25x slower than plain decode.

Kernel tape during the same run (aggregate, whole run incl. two prefill calls) - where the time is:

```
52.2 ms 15.6% n=544  q8_gemm
38.4 ms 11.5% n=140  q6_gemm
32.0 ms  9.6% n=220  q4k_gemm
26.5 ms  7.9% n=143  q4k_mv
23.9 ms  7.1% n= 70  q6k_mv3
20.0 ms  6.0% n=273  q8_0_mv
19.6 ms  5.8% n=160  act_f16t2
17.6 ms  5.2% n=  2  q5_gemm      <- the 350 MB logits projection, twice
```

The top kernels sum to ~230 ms of the 676 ms, so ~450 ms is outside the kernels: staging / submit / drain in
the pf path. That is the thing to profile next, not the GEMMs.

Decision: do NOT wire prefill-based verification. Either the pf path's fixed overhead comes down to decode-pass
territory, or the decode path grows an M=k mode. Both are measurable; the pf path is now the cheaper lead
because the overhead is a constant, not a scaling law.
