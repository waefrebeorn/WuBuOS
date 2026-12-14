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
