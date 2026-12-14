# PLE precision is a free quality lever (and ours is coarser than the tweet's)

Source: @unbug, 2026-12-13 -
https://x.com/unbug/status/2132095348621611519
"the best way to improve Qwen4-35B-A3B's quality without losing speed isn't
enabling Loop. It's switching PLE from Q8 to BF16. The level of detail is just
perfect."

Why this is credible: PLE is `per_layer_token_embd.weight`, a 150M-row lookup
table read once per layer per token. Per token that is 30 rows. Precision on it
costs a lookup's worth of bytes, not a GEMM's, so raising it cannot move decode
tok/s materially - exactly the claim "without losing speed".

Our tree (src/q4_runner.cpp, graph mode leg163): the table is read RAW from the
GGUF, chunked into host-resident pieces because "single SSBO binding >
maxStorageBufferRange reads garbage", with the block stride computed as

    rowb = (dims[0] / 32) * 18      // 18 bytes per 32 values

18 bytes / 32 values = 2-byte scale + 16 bytes of nibbles = **Q4_0-class**, i.e.
coarser than the Q8 the tweet moved away from. So the lever exists here too and
should be worth more than it is there.

Cheapest form of the experiment: keep the chunked host-resident read path, but
dequantize each chunk to BF16 once at load (the 1.21 GiB chunk becomes ~4.1 GiB
in host RAM for the same row count, or keep Q4_0 chunks in RAM and expand the
one selected row per layer per token in `ple_embed` - 128 values, trivial).
Compare on `full40` argmax + a longer generation, and on decode tok/s, which
should be unchanged.

Not yet run. Flagged the moment the link arrived, with the code path identified,
because it is a quality win on a path that costs 7 KB/token against a 1.7 GB/token
budget.
