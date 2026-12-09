
### 2026-12-09 X post audit: Tencent DFly2 / AngelSpec (user link 2130536939782840805)
- Post (crazyMLguy) claims +81% aggregate throughput vs DSpark at 64K ctx, same per-user speed.
  Image = AngelSpec README header (no numbers in image; numbers live in paper/README tables).
- VERIFIED HERE: repo cloned (Tencent/AngelSpec @9f11dd0, v0.2.0); DFly2 model code present
  (angelspec/models/draft/dfly2.py); package imports under local torch 2.14.1+cu130 (PYTHONPATH).
  arXiv:2611.34776 abstract confirms the claim verbatim: "At high concurrency on DS-V4.1-Flash, at
  matched per-user decode speed, its throughput is 62% and 81% higher on two 64K sets"; tau margin
  3.9-10.5% general, 10.0-31.5% long/agentic vs DFlash/DSpark; index selection made a step early
  still covers ~9/10 of later tokens' picks (index-share validity).
- AUTHOR-CLAIMED ONLY here: the 81% figure needs DS-V4.1-Flash serving at high concurrency on
  multi-GPU vLLM (quickstart = 8 GPUs disaggregated + Mooncake). BLOCKED on this box by scale
  (1x RTX5050 8GB), not code. Training examples (qwen3-8b-dfly etc.) likewise multi-GPU.
- TRANSFER (until built+measured locally): DFly2 needs a natively sparse target with an indexer
  (top-k positions). Inkling2 analog: draft/MTP head reading the target's own ring KV (our CB
  snapshot buffers) at attended positions -- draft cost O(EXT) constant, zero extra KV memory,
  same shape as KV Share + Index Share. Until a draft head is wired to the ring snapshots and
  acceptance measured, speculative-on-Inkling2 stays unbuilt. Qwen4 MTP (Colibri, proven on box:
  2.38 tok/fwd, 75% accept) blocked separately by batched-verify Q4_0 KV divergence.
