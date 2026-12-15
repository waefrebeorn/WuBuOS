# Engine long-context assessment (512k config, 128k focus)

Box: RTX 5050 Laptop 8 GB (sm_120), 93 GB RAM, 24 threads. Model: `Qwen4-35B-A3B-UD-IQ2_XXS`
(2 shards, 21.8 GB). GGUF metadata: `context_length = 1,048,576` (1M native), 41 blocks,
2 KV heads, key/value length 256 → **1,024 B/token/layer int8, ~576 B/cell q4_0** →
q4_0 KV ≈ 11 GB at 512k, fp16 ≈ 43 GB at 512k. RAM is 93 GB, VRAM 8 GB: long-context KV must
live in host RAM (llama.cpp `-nkvo 1`, strata `--kv-resident`).

Harness: `~/wubuos/tools/engine_longctx_bench.sh` → appends one JSON line per run to
`~/wubuos/docs/bench-results/longctx-runs.jsonl`.

## Results (2026-12-15)

| engine | prompt ctx | prefill tok/s | decode tok/s | notes |
|---|---|---|---|---|
| llama.cpp CUDA fdbe493 | 512 | 638.33 | 20.79 | `-ngl 99 -ncmoe 40 -t 20 -fa on -ctk q4_0 -ctv q4_0 -nkvo 1` |
| llama.cpp CUDA fdbe493 | 131,072 | 630.97 | 21.85 | same flags; KV in RAM |
| strata CUDA 0.1.75.2 | 16 | 75.15 | 73.59 | tiny prompt, startup-dominated |
| strata CUDA 0.1.75.2 | 131,071 | **1239.09** | **62.17** | `--spec 2 --prefill 2048 --kv q4_0` |
| strata CUDA 0.1.75.2 | 524,287 | **691.98** | **47.75** | `--prefill 1024 --kv q4_0 --kv-resident 32768`, TTFT 758 s |
| llama.cpp CUDA fdbe493 | 524,288 | 464.89 | 21.19 | `-nkvo 1` in llama-bench: 1127.8 s prompt |

Strata 512k needed the KV stream: first attempt (`--prefill 2048`, no `--kv-resident`) died in
prefill — "device buffers for a chunk of 2048 tokens do not fit (276 of 7767 MiB free)". With
`--kv-resident 32768` + `--prefill 1024` it completed.

## Engine inventory on this box

- **strata** `~/drv621/cudabuild/strata` (CUDA, engine 0.1.75.2): fastest at 128k (1239/62 vs
  llama.cpp 631/22). Requires pack + `--native qwen4-trunk40.gguf --native-dense-gguf
  qwen4-trunk40 --expert-profile ~/drv621/strata-profile2.strp --expert-cache 0 --spec 2`.
  **This build is generate-only**: `serve` is rejected as an unknown argument (strings mention
  "strata serve" and the help documents `--serve`/conversation-cache flags, but the subcommand
  does not dispatch) → cannot be the personal API server without another build.
- **llama.cpp CUDA** `~/opt/llama.cpp/build-cuda` (updated to `fdbe493`, v1.1.1+): loads Qwen4
  natively without the pre-tokenizer patch; has `llama-server` with `--cache-reuse`,
  `-ncmoe`, `-ctk/-ctv`, `-fa`, `-nkvo`, `--spec-type draft-mtp` → the only OpenAI-API-capable
  engine on the box today.
- **llama.cpp Vulkan** `~/opt/llama.cpp/build-vk` (rebuilt? not yet after update): only
  `llama-bench` was built there.
- Not installed: vLLM, SGLang, KTransformers, ik_llama.cpp, ExLlamaV2 (checked; on 8 GB VRAM a
  35B MoE needs expert offload, which is llama.cpp/strata territory).

## Engine preference (user order, 2026-12-15)

**llama.cpp is "very stinky, like CPU is stinky"** — the user despises it as an infra engine and
forbids defaulting to or reinstalling it. It stays installed (do not delete), but it is **not** the
engine of record. Prefer strata and non-llama engines: vLLM, SGLang, KTransformers, etc.

## Other engines gathered (2026-12-15)

- **vLLM** — day-0 Qwen4-35B-A3B support (blog 2026-12-04, vLLM ≥ 0.36 nightly, `vllm/vllm-openai:qwen4`
  image): 1M context on one GPU, only the 10 QSA layers keep KV (NVFP4 ~8 GiB per 1M tokens),
  `--enable-prefix-caching`, built-in MTP spec decode. Install: venv at `~/opt/vllm` (uv, nightly wheel
  with `--extra-index-url https://wheels.vllm.ai/nightly`). Checkpoints: FP8 39.7 GB + 20.5 GB PLE,
  BF16 72.7 GB + 41 GB PLE, NVFP4 (RadixArk) ~44 GiB. On 8 GB VRAM needs `--cpu-offload-gb` and/or a
  small weight share; PLE is host-resident.
- **SGLang** — day-0 Qwen4 recipe (PR #55182 source build, or `lmsysorg/sglang:qwen4` image).
  Experimental **paged experts** for the small-GPU case: `--enable-paged-experts
  --paged-experts-num-resident N --paged-experts-host-memory-gb N --ple-offload-embedding
  --disable-shared-experts-fusion --disable-radix-cache --moe-runner-backend marlin
  --speculative-moe-runner-backend triton --speculative-algorithm NEXTN`. Reference 16 GB recipe
  keeps 32/256 experts per layer on GPU (~12.25 GiB GPU, 98-99 tok/s decode on RTX PRO 6000);
  for 8 GB lower `--paged-experts-num-resident` (experimental, unvalidated on 8 GB).
- **KTransformers** — CPU-GPU heterogeneous MoE framework; Qwen4-35B-A3B BF16/FP8 expert support in
  PR #2335 (kvcache-ai/ktransformers). `pip install ktransformers` (0.6.2.post4).
- **strata** (`~/drv621/cudabuild/strata`) — fastest measured here; generate-only build.
- llama.cpp — deprecated by user preference (keep installed, do not default to it).

## Hermes configuration (512k API / 50% compaction)

- `model_overrides.custom:local-qwen4.qwen4-35b-a3b.context_window = 524288` (set, verified).
- `compression.threshold = 0.5`, `threshold_tokens = null` → compaction point = 0.5 × 524288 =
  **262,144 tokens nominal (256k); the measured 256k prompt was 261,620.**
- Personal API plan: `llama-server -m M1 -ngl 99 -ncmoe 40 -c 524288 -ctk q4_0 -ctv q4_0 -fa on
  -nkvo 1 --cache-reuse 256 --host 127.0.0.1 --port 8080 -t 20 --alias qwen4-35b-a3b` as
  custom provider `local-qwen4`.

## Open / next

- llama.cpp 512k numbers (in flight).
- Cache refire test: same ~128k prefix twice against llama-server `--cache-reuse` (expect TTFT
  collapse on second call); strata has no serve mode here so it cannot be tested for refire.
- Optionally rebuild `build-vk` at fdbe493 for Vulkan comparison.

## Atomic Engine (strata-poly) — built and measured on this box (2026-12-15)

Source `~/opt/engines/atomic-engine` commit `a4b32a8`; built with CUDA 13.5 (`/usr/local/cuda-13.5/bin/nvcc`),
`cmake -S engine -B build/qwen4-cuda -G Ninja -DCMAKE_CUDA_ARCHITECTURES=120 -DSTRATA_ENABLE_CUDA=ON -DSTRATA_BUILD_POLY=ON`,
target `strata-poly` (92 MB). Runs the existing unsloth UD-IQ2_XXS GGUF directly (2 shards, `--shard`).

- 8k ctx smoke: 16-token prompt → 64.3 tok/s prefill, **62.76 tok/s** decode; 4912/10496 routed experts in
  4.2 GiB VRAM, 6700 experts in 6.0 GiB pinned RAM; BasinKV MTP window=auto max=4.
- 32k ctx (32768 tokens): prefill **1471.9 tok/s**, decode **54.42 tok/s** (93.9% experts from VRAM,
  CPU experts 0.0 ms/token).
- `--serve` on the native worker is a stdin-driven worker protocol (prints `READY 33792 stop`), not HTTP;
  HTTP OpenAI/Anthropic endpoints come from the Python `terminal/serve/server.py --engine strata --config <json>`
  layer (venv at `~/opt/engines/atomic-engine/terminal/.venv` ready with requirements).

## Atomic Engine HTTP server + prompt-cache refire (2026-12-15)

`terminal/serve/server.py --engine strata --config ~/opt/engines/atomic-engine/strata.json --port 8080 --no-api-key`
serves OpenAI `/v1/chat/completions` + Anthropic `/v1/messages` for model `qwen4-35b-a3b`
(context 33792). `/v1/models` reports loaded; tokenizer from `tools/strata_tokenizer.py` (248,320 vocab).

- 20,429-token prompt (first call): 16.44 s → ~1243 tok/s prefill, `completion_tokens` 8-13.
- Same prompt repeated (prompt cache): **0.27 s**, `prompt_tokens_details.cached_tokens = 20428`
  — prompt-cache refire works (60x TTFT collapse). Reply `OK` (Qwen4 thinking enabled, reasoning_content present).
- Hermes2 (local-only, `model.provider: custom`, `base_url http://127.0.0.1:8080/v1`,
  `default qwen4-35b-a3b`) completed `hermes2 chat -q "Reply with exactly: HERMES2 LOCAL OK"`
  through this server (23 s) — the local token-maxing loop is live.

## Standardized harness (engine_harness.py) — first engine: Atomic Engine strata-poly HTTP (2026-12-15)

`~/wubuos/tools/engine_harness.py --base-url http://127.0.0.1:8080/v1 --model qwen4-35b-a3b --tag <engine>`
covers: 5 greedy accuracy prompts, short 512-tok prompt, long ~21k prompt, same-prompt refire,
shared-prefix branch, 4-way concurrent swarm with shared prefix. Results append to
`docs/bench-results/harness.jsonl`.

Atomic Engine (strata-poly HTTP, ctx 33792), tag `atomic-engine-strata-poly`:
- accuracy 5/5 exact (`HARNESS OK`, `42`, `Paris`, `warts`, `5`) — note "Warts" capitalised on reverse test;
  comparison is case-insensitive.
- short (491 pt): 2.03 s, 13 ct → 241.8 prefill tok/s (includes cold graph).
- long (21,314 pt): **17.65 s** → **1207.6 prefill tok/s**, 13 ct.
- refire: **0.46 s**, cached_tokens 21,313 → ~46,578 total tok/s effective.
- branch (21,316 pt, 16,384 cached): 6.47 s → 761.8 prefill tok/s on the new tail.
- swarm (4 concurrent 6,629-pt prompts, shared prefix): wall **5.28 s**; first request 4,096 cached,
  three followers 6,628 cached (0.2 tok/s new prefill), ~1,258–1,502 total tok/s each.

Research leads for the agentic serving design (to test next against the harness):
- prefix-cache eviction beyond LRU for agents — RR-Evict (arXiv 2609.32278v1)
- conversation-level disaggregated scheduling for agentic serving (arXiv 2606.01839v1)
- PrefillShare shared prefill module for KV reuse in multi-LLM disaggregated serving (arXiv 2602.12029)
- AgentSpec speculative decoding for batch inference of LLM agents (arXiv 2608.24004)
- When Does Disaggregation Pay? simulation study (arXiv 2608.03741)

## seppia v0.6.4 — same harness, same box (2026-12-15)

Prebuilt `seppia-linux-x86_64-cu134.tar.gz` at `~/opt/engines/seppia-bin/` (590 MB). It rejects
IQ2_XXS GGUFs (`unsupported ggml_type 16`); downloaded unsloth UD-IQ4_XS (20.52+11.52 GB) to
`~/models/qwen4-35b-iq4xs/UD-IQ4_XS/`.
Launch that worked: `seppia serve <shard1> --vram-budget 8gb --quant kv=seal2 --no-embed-host
--ctx 32768 --port 8080 --model-id qwen4-35b-a3b` (ready 11.3 s; moe-cache 64/256 slots x 31
layers = 3.15 GiB VRAM, 16.38 GiB pinned host, moe-host 9/40 layers).
- `--embed-host` (default on) fails at load with `MoE offload needs ... pinned host RAM` — use
  `--no-embed-host` on 8 GB. Launched from the Hermes terminal background scope it also failed
  with "only 1792 MiB pinned host RAM is available (pin limit 2048 MiB, available RAM 3855.9 MiB)";
  `systemd-run --user --unit=seppia-server --setenv=LD_LIBRARY_PATH=...` starts it cleanly.

Harness tag `seppia-v0.6.4`:
- accuracy 5/5 exact.
- short (491 pt): 1.7 s → 288.9 tok/s; long (21,314 pt): 23.23 s → **917.6 prefill tok/s**.
- refire: **0.36 s**, cached 21,314 (all); branch (shared prefix + new tail): 23.38 s, cached 0
  → no partial-prefix reuse, 911.5 tok/s (full recompute).
- swarm 4 concurrent 6,629-pt prompts: wall **9.13 s**; first 0 cached (8.06 s), followers cached
  6,629 but queued ~8-9 s (appears serialized).
- Vs Atomic Engine: Atomic faster on long prefill (1207.6 vs 917.6 tok/s), partial-prefix branch
  (6.47 s with 16,384 cached vs 23.38 s full recompute) and swarm wall (5.28 s); seppia slightly
  faster on refire (0.36 vs 0.46 s) and short prompt (289 vs 242 tok/s). Both 5/5 accuracy.

## Same-DNA control (both engines on UD-IQ4_XS, ctx 32768) — 2026-12-15

Per the user's Plato's-cave point: an engine is a wrapper/quant around the same model DNA
(weights + tokenizer + semantics). Earlier rows compared Atomic on UD-IQ2_XXS vs seppia on
UD-IQ4_XS, confounding engine with quant. `strata-iq4xs.json` re-runs Atomic on the same UD-IQ4_XS
files as seppia (`--tag atomic-engine-iq4xs`), same 32k ctx, same harness:

| test | Atomic (IQ4_XS) | seppia (IQ4_XS) | note |
|---|---|---|---|
| accuracy | 5/5 | 5/5 | same answers (warts/5/42/Paris/HARNESS OK) |
| short 491 pt | 3.29 s (149 tok/s) | 1.70 s (289 tok/s) | seppia faster small prompt |
| long 21,314 pt | 19.42 s (1097.4 tok/s) | 23.23 s (917.6) | Atomic +20% prefill, same weights |
| refire same prompt | 0.28 s (21313 cached) | 0.36 s (21314 cached) | both collapse TTFT |
| branch shared prefix | 8.57 s (16384 cached) | 23.38 s (0 cached) | serving layer: Atomic reuses partial prefix, seppia full recompute |
| 4-way swarm wall | 7.61 s | 9.13 s | Atomic followers 6628 cached |

Takeaway: engine delta is real but smaller than the confounded cross-quant comparison (Atomic
IQ2 1207 vs seppia IQ4 918 = 1.32x; same-quant 1097 vs 918 = 1.20x). Quant chose ~10% of the
prefill gap; the wrapper/serving layer (partial-prefix cache + concurrent prefix reuse) chose the
rest and the branch/swarm gap is entirely serving design, not weights.

## Plato's key (user insight, 2026-12-15)

Every engine here runs the same model DNA — the Qwen4-35B-A3B weights, tokenizer and semantics;
an engine is a wrapper (kernels, KV format, serving layer) and a quant is a blur of that DNA.
Method rule that follows: **hold the DNA fixed to judge a wrapper** (same GGUF/checkpoint for all
engines; same prompt bytes; same ctx), and judge a quant separately by

- exact-token agreement vs the same checkpoint on another engine (greedy),
- accuracy prompts (harness 5/5),
- perplexity (seppia `ppl`; engines that expose it) — the crisp reference is the BF16/FP8 card.
Violating this confounds engine-with-quant and inflates the winner (leg298: Atomic-IQ2 vs
seppia-IQ4 = 1.32x vs same-IQ4 = 1.20x; the branch/swarm gap was 100% serving layer).

## Basalt v0.7.3 + Inkling 2 Mini NVFP4-MX8 pack — 2026-12-15

Pack `~/models/basalt/Inkling-2-Mini-NVFP4-MX8.basalt` (19.6 GiB). Config needs the engine block
`{"resident-experts": true, "mmap-experts": true, "vram-reserve-mib": 700}`, kv int8, ctx 32768.
Loaded 17.0 GiB total (2.7 GPU + 14.3 RAM), **slots 1 × up to 32768 ctx, others queue**.
Must be started via `systemd-run --user` (a terminal background scope caps RAM ~4 GB and fails
with "RAM ran out loading"; the user-session service loads fine).

Harness tag `basalt-inkling-mini` (server 8081, model id qwen4-35b-a3b):
- accuracy 5/5 exact (HARNESS OK / 42 / Paris / warts / 5).
- short 498 pt: 1.85 s (269.3 prefill tok/s); long 21,953 pt: 12.43 s → **1766.5 prefill tok/s** (fastest prefill so far; Atomic 1097, seppia 918).
- refire 0.71 s (21,952 cached); branch (shared prefix + unique tail): 12.52 s, **0 cached** → no partial-prefix reuse.
- swarm 4 × 6821 pt: wall 7.35 s; first 0 cached (6.04 s), followers 6821 cached.

Max-swarm read-out: Basalt is single-slot (queueing, no batching); Atomic serializes prefill under
concurrency (branch c=1→16: aggregate prefill ~240-250 tok/s, wall 14.4→139.5 s); cached-prefix
aggregate is flat ~70 tok/s from c=1 to c=16 (Atomic). Concurrency is not the lever — continuous
batching is (vLLM/SGLang), which this disk-constrained box can't host (FP8 checkpoint ~63 GB).

Inkling 2 Small (Thinking Machines, 594B total / 17B active, 1M ctx): GGUF IQ1_S 129.7 GB, Q4_K_M
369 GB — infeasible here (83 GB free); the local sibling **Inkling 2 Mini** is the test bed.

## Basalt batching + DSpark draft on Inkling 2 Mini — 2026-12-15

- `--max-running 4` and `8` give `slots 4/8 × up to 32768 ctx` but the harness swarm wall gets
  **worse** (25.3 s / 25.4 s vs 7.35 s single slot) and branch stays 0 cached; the batch path
  adds formation cost with no prefill gain here. Keep **1 slot** for this box.
- DSpark drafter (pack ships `dspark.gguf`): 512-token generation with default spec 8 = 8.2 s
  vs `--spec 1` = 9.1 s → **~10 % decode win** (62 vs 56 tok/s). Docs also note copy-prompt
  drafting (2,405-token copy prompt) is 13 % faster. So the "draft idea" is real on Inkling Mini.

## Basalt v0.7.3 Qwen4-35B-A3B NVFP4 pack — 2026-12-15

Pack `~/models/qwen4-basalt/Qwen4-35B-A3B-NVFP4.basalt` (33 GiB). Config: engine vram-reserve-mib
700, kv int8, ctx 32768, 1 slot. Loaded 19.6 GiB (5.6 GPU + 14.0 RAM).

Harness tag `basalt-qwen4-pack` (same prompts/harness as the IQ4_XS rows):
- accuracy 5/5; short 491 pt: 0.43 s (1140.4 prefill tok/s); long 21,314 pt: 4.75 s → **4483.2 prefill tok/s**;
- refire 0.15 s (21,310 cached); branch: 4.79 s, **0 cached** (full recompute, but 4446.6 tok/s);
- swarm 4 × 6629 pt: wall **1.84 s** (first 1.49 s uncached, followers 6625/6628 cached).

Qwen4 leaderboard (32k ctx, same harness): prefill 4483 (Basalt NVFP4 pack) > 1766 (Inkling Mini,
different model) > 1097 (Atomic IQ4_XXS) > 918 (seppia IQ4_XXS). Branch partial-prefix reuse:
Atomic 8.57 s / 16384 cached > Basalt 4.79 s / 0 cached (fast recompute) > seppia 23.38 s / 0.
Swarm wall: Basalt 1.84 s < Atomic 7.61 s < seppia 9.13 s.
Caveat (Plato's key): the Basalt Qwen4 row bundles its NVFP4 pack + kernel stack with the wrapper,
so it is not a same-DNA engine-only delta; the earlier IQ4_XS control isolated wrapper ~20 %.

## 128k context (130,808-token prompts) — Basalt Qwen4 NVFP4 pack vs Atomic IQ4_XS — 2026-12-15

`engine_ctx_test.py` (fresh / refire / branch, 16-token gen). Basalt on 8082 (q4_0 KV, ctx 131072,
1 slot) vs Atomic IQ4_XS on 8083 (ctx 131072):

| | Basalt (NVFP4 pack) | Atomic (IQ4_XS) |
|---|---|---|
| fresh prefill | 41.22 s → **3173.4 tok/s** | 109.03 s → 1199.7 tok/s |
| refire | 0.16 s (130,804 cached) | 0.44 s (130,807 cached) |
| branch (shared prefix + tail) | 41.34 s, **0 cached** (full recompute) | **23.48 s, 106,496 cached** (89 % prefix reuse) → 1035.7 tok/s on the new 24k |

Read: Basalt is 2.6× faster on a cold 128k prompt; Atomic pays 109 s cold but its partial-prefix
cache turns a branch into a 23.5 s recompute of only the new tail (106k cached). For agentic
swarming (shared conversation prefixes, new tails) that caching is the difference; Basalt needs
better prefix reuse (or more slots) to compete there. Note Atomic CLI on IQ2_XXS measured 1239.09
tok/s at 128k earlier — consistent with the HTTP IQ4_XS 1199.7.

## Cache topology: Basalt per-conversation vs Atomic global prefix tree — 2026-12-15

Basalt v0.7.3 docs: `session-headers` + request body `session_id` pick the slot/conversation;
`prompt-cache` (default 6 conversation checkpoints, ~118 MB RAM each) and `conversation-cache-mib`
(parked conversations, page-locked). So Basalt caches **per conversation**: a branch sent as a new
session has nothing to reuse (0 cached), while the same `session_id` continuing a conversation
should hit. Atomic keeps a server-side prefix tree across all requests (branch 89 % cached at 128k).
That is the architectural reason for the branch numbers, not a speed difference.

Atomic 512k accepted: `/v1/models` reports max_model_len 524288 on port 8084 (IQ4_XS, ctx 524288);
256k test complete: measured 261,620-token prompt (nominal 262,144) — fresh 274.62 s → 952.7 tok/s,
refire 0.41 s (261,619 cached), branch 66.33 s (208,896 cached, 80 %); see the section below.

## 256k context (261,620-token prompt) — Atomic IQ4_XS, ctx 524288 — 2026-12-15

`engine_ctx_test.py` on 8084 (max_model_len 524288, 1 slot):
- fresh: 274.62 s → **952.7 tok/s** prefill (scales down from 1199.7 @128k)
- refire: 0.41 s (261,619 cached)
- branch: 66.33 s, **208,896 cached (80 %)** → 795.0 tok/s on the new 52k tail
Contrast: Basalt's cache is per-conversation (a `session_id` picks the slot, so a branch sent as a
new session reuses nothing), while Atomic's server-side prefix tree is shared across all requests —
the architectural reason for the 80 % branch hit, not a speed difference.
So the 512k claim is loadable and the prefix tree holds 80 % of a 256k branch; a full 512k fresh
prompt would be ~9-10 min at this rate. Keep the 512k endpoint for the nightly harness.

## Opensky (saadkamal/opensky) design notes for the WuBuOS wizard/AGI — 2026-12-15

Read from its engineering blog (saadkamal.github.io/opensky/inside-opensky/) and repo (MIT,
v0.6.2/0.6.3). Takeaways for the wizard:
- **Deterministic command layer before the model**: typed/local commands go through a command
  parser to structured actions (e.g. `{"action":"scroll","dy":600}`) with zero screenshots; only
  vision-dependent requests ("point to the mute button") take a screenshot. Warm local scroll
  369 ms vs 1.77 s for Qwen4-35B pointing — the parser, not a bigger model, is the latency win.
- One normalized coordinate space (0,0)-(1000,1000) mapped to the display with OS scaling;
  per-platform native input (Koffi / xdotool / Hyprland grim+compositor).
- **UI occlusion**: hide the input bar if it overlaps the target, restore without stealing focus
  (35 ms trade) — the bar once covered the button being clicked.
- **Cancellation token**: session counter checked after every wait; late screenshots/tool results
  from superseded turns are discarded (Stop cannot undo a keystroke that already landed).
- **Action batch validation**: max 8 actions per batch, unknown actions/out-of-range coords
  rejected before execution; a valid coordinate can still hit the wrong control.
- **Fresh screen state with tool results**: include the new image in the tool result (a stale frame
  once made the model say "yellow").
- Model split: small vision model for pointing (Qwen3-VL 2B, 1.14 s, 7/7) vs larger model for
  reasoning; memory-saver mode quantizes KV and releases the model on disconnect.

## 512k end-to-end (524,288 window) — Atomic IQ4_XS, 8084 — 2026-12-15

`engine_ctx_test.py` with target 524288 (15,854 reps, measured 523,211 prompt tokens):

- fresh: 656.2 s → **788.0 tok/s** prefill (first attempt was client-cut at the old 600 s
  timeout with `ok:false, "timed out"` — a harness limit, not a server failure; default raised
  to 900 s and `--timeout` added)
- refire: 0.42 s, **523,210 cached (99.99 %)** — the prefix tree holds the whole window
- branch: 175.89 s, 413,696 cached (79 %) → 622.7 tok/s on the new ~109k tail

The 512k window is loadable and servable; a full cold prefill is ~11 min, which is exactly why
the 50 % (256k) compaction point matters for agentic turns: a compacted context reuses ~80-90 %
of its prefix on follow-up turns instead of re-prefilling 512k.

## Inkling 2 Mini on Atomic Engine — 8085 — 2026-12-15

Inkling-2-Mini-UD-IQ2_XXS.gguf, tokenizer built with terminal/tools/strata_tokenizer.py
(vocab 200058, round trip 0 failed), max-context 65536, Atomic strata-poly CUDA. 8084 was
stopped first: the IQ4_XS 512k server holds 7.48 GiB VRAM, leaving no room for Inkling's
dense weights ("no VRAM for the dense weights (864 MiB)").

- accuracy 4/5 — the miss is "Write the reverse of the word 'straw'": the model reasoned it
  correctly (w a r t s) but returned no clean final word; the other 4 prompts pass
- short 498 tok / 1.49 s; long 21,953 tok → **1010.1 tok/s** prefill; branch 20,480 cached
  (**93 %**); swarm wall 5.4 s (4-way)
Basalt + Inkling Mini (NVFP4-MX8, 32k) for contrast: 5/5, long 1701.7 tok/s cold, branch 0
cached (per-conversation session cache), swarm 7.35 s.
Read: Atomic gives the prefix tree (93 % branch) and a lower swarm wall; Basalt gives ~1.7× cold
prefill and 5/5 on the strict reverse prompt. Use Atomic for agentic reuse, Basalt for cold
prefill / strict accuracy; both fit 8 GB with expert offload.

## Basalt Qwen4 NVFP4 at 128k, and the 256k ceiling — 8081 — 2026-12-15

Configs `basalt_qwen4_128k.json` / `basalt_qwen4_256k.json` (NVFP4 pack, kv int8, 1 slot).
8084 was stopped first — it holds 7.48 GiB VRAM and Basalt needs the card.

128k (130,808 tok): fresh 40.9 s → **3198.2 tok/s**; refire 0.14 s (130,804 cached);
branch 31.56 s, **0 cached**, 4144.9 tok/s on the full re-prefill. With kv-pool true
the same pack: fresh 40.93 s → 3195.9 tok/s, refire 0.14 s/130,804, branch still
31.65 s/**0** — kv-pool does not enable prefix reuse for this pack (reuse is
pack-specific; the Inkling pack reuses, this one does not).

Research (Basalt changelog, read online 2026-12-15): 0.7.0 (2026-12-05) states
"vLLM-style prefix caching by block hash is not in yet"; 0.7.3 (2026-12-10) adds the
Qwen4-35B-A3B peer card, MXFP8 experts and NVFP4 K/V; older notes describe a conversation
radix tree and session affinity (0.5.0) — which is why an identical prompt refires fully
cached while a shared prefix with a new tail does not.

256k ceiling: the default KV pool caps at 261,708 cells (max-context 270000/300000 report the
same cap; 262144 reports 257,583), so the 261,620-token prompt + generation is rejected:
"request exceeds the context window ... elastic KV: 261708 cells". Every pool-size path is rejected as non-boolean: per-model `kv-pool`, `engine.kv-pool`, and
`--kv-pool 300000`/`300k`/`full` on the CLI ("unexpected '300000'"). The 262,144-context
class therefore ships with a 261,708-cell pool.
Boundary probes (re-measured 2026-12-15 across max-context 258k–300k): the pool scales
with max-context but caps at 261,708 cells — 262,144 → 257,583 (a 257,495-token prompt
is rejected), 270,000/300,000 → 261,708 — and every kv-pool size path is rejected as
non-boolean. The 261,620-token compaction prompt is rejected even with max_tokens 1 at
300,000/kv-pool true (fixed ~90-token overhead: 261,620+1+90 > 261,708; 88 cells spare).
Usable ceiling ≈261.5k prompt tokens, ~0.6k short of the compaction point. 256k is
Atomic-only here.

Matrix (Qwen4, same harness):
- 128k cold: Basalt 3198.2 tok/s (40.9 s) vs Atomic 1199.7 (109.0 s) → Basalt 2.7×
- 128k branch: Atomic 23.48 s with 106,496 cached (89 %) vs Basalt 31.56 s with 0
- 256k cold: Atomic 952.7 (274.6 s); Basalt blocked by the pool ceiling above
Read: Basalt wins cold prefill ~2.7× at 128k; Atomic wins branch wall time via the prefix tree.
For agentic multi-turn/compacted contexts, Atomic; for single long prompts, Basalt.

## Basalt Inkling Mini: 128k blocked, 96k measured — 8081 — 2026-12-15

Config `basalt_inkling_96k.json` (NVFP4-MX8, max-context 98,304). 128k (131,072) refuses to
load: "inkling2: spill plan: even with every expert in RAM the card is 631 MiB short
(--max-context 131072); --max-context 98304 fits".

96k measured with a 97,704-token prompt (target 95,000 → 97,704 tokens; the ctx test's
98,304 target becomes 101,104 and is rejected by the 98,304 cap):

- fresh 82.44 s → **1185.2 tok/s**; refire 0.25 s/97,703 cached; branch 0.37 s/97,703
  cached (prefix reuse measured for this pack — the Qwen4 128k pack stays 0 even with
  kv-pool true: 3195.9 tok/s, branch 31.65 s/0).

Read: Inkling Mini on Basalt is the fastest cold prefill of the small model at 96k, but
reuse is pack-specific and 128k is out of VRAM; Atomic stays the multi-turn engine.

## Inkling Mini on Atomic at 128k — 8085 — 2026-12-15

Config `strata-inkling-128k.json` (IQ2_XXS GGUF, max-context 131,072; 8084 stopped first —
the Qwen4 512k server holds 7.48 GiB). Ctx test, 130,582-token prompt: fresh 179.43 s →
**727.7 tok/s**; refire 0.51 s/130,581 cached; branch 0.59 s/130,581 cached (**99.99 %** —
the strata prefix tree). Harness at 21,953 tokens: long 1002.4 tok/s; swarm 4-way 5.46 s
(6,821 cached per request).

Accuracy 5/5 with a 512-token budget. The first run at a 128-token budget scored 4/5: the
reverse-'straw' prompt ended `finish_reason=length` with empty content — the model burns
~240 tokens in self-correcting reasoning before the answer, so the budget truncated it
before content. Fixed in `engine_harness.py` (ACC_MAX_TOKENS=512, commit c2991d7e); the
128-budget row stays in the ledger as the truncation record. Qwen4 512k is 5/5 under the
same budget.

Read: Atomic gives Inkling Mini full prefix reuse at 128k (branch ~100 %, 0.59 s) and
727.7 tok/s cold — the small-model long-context engine. Basalt's Inkling pack reuses too
but is capped at 96k by VRAM (631 MiB spill at 128k).

256k boundary: with max-context 262,144 the server starts and serves the 21,953-token
harness (5/5, 1005.9 tok/s, swarm 5.41 s) but rejects a ~259k prompt with HTTP 400
"not enough VRAM to grow the attention cache" — the practical ceiling sits between
131k and 259k for this model/config; a `--kv q8_0 --kv-resident 32768` retry did not
bring the server up (not a measured result).
## Agentic session + 50% compaction loop — 8084 (personal API) — 2026-12-15

`tools/engine_agentic_session_test.py` (new): turn A = 199,655-token spec with code1; turn B
re-sends the history plus a 150k spec with code2; turn C asks for a <600-word summary keeping
both codes; turn D answers from the summary alone.

| turn | prompt | cached | completion | elapsed | codes |
|---|---|---|---|---|---|
| A long | 199,655 | 0 | 27 | 199.49 s | 1/0 |
| B long+history | 349,400 | 199,654 (57.1 %) | 47 | 192.43 s | 2/2 |
| C compaction summary | 349,446 | 349,399 (99.99 %) | 693 | 12.41 s | 2/2 (summary) |
| D post-compaction | 532 | 0 | 36 | 1.32 s | 2/2 (from summary) |

Read: the 512k-capable server carries a ~350k agentic loop; turn B re-prefills only the new
~150k (57.1 % prefix reuse); the compaction summary shares B's whole prefix, so compaction
costs only the 693-token summary (12.41 s); the post-compaction answer is 1.32 s and correct
from the summary alone. Peak ~350k, under the 512k cap. Smoke runs caught a test bug (both
specs were labeled "reservation code", so the model truthfully said there was no shipping
code) — fixed with per-label notes; smoke 4/4 after.
### 500k peak (same tool, 2026-12-15)

| turn | prompt | cached | completion | elapsed | codes |
|---|---|---|---|---|---|
| A | 249,551 | 65,536* | 21 | 267.49 s | 1/0 |
| B | 499,088 | 249,550 (50.0 %) | 127 | 359.63 s | 2/2 |
| C | 499,134 | 499,087 (99.99 %) | 670 | 13.0 s | 2/2 (summary) |
| D | 520 | 0 | 45 | 1.38 s | 2/2 (from summary) |

* A carried a 65,536-token warm prefix from a first attempt killed mid-turn; the
  loop numbers that matter (B 50.0 % → C 99.99 % → D 1.38 s) are unaffected.
  Peak ~499k, under the 512k cap; compaction costs only the 670-token summary (13.0 s).
## Other engines ruled out on 8 GB (research, 2026-12-15)

- **vLLM**: Qwen4-35B-A3B day-0 (vLLM blog 2026-12-04; recipes.vllm.ai defaults
  8×B300 FP8). 1M context on one GPU by keeping the 20B N-gram embeddings off-GPU and
  KV only in the 10 QSA layers (~8 GiB per 1M tokens NVFP4). But weights are 44 GiB
  NVFP4 / 72.7 GB BF16 + PLE — far over 8 GB VRAM; CPU offload makes decode
  PCIe-bound. Not a serving path here; the 1M claim assumes B300-class memory.
- **SGLang**: day-0 Qwen4 recipe (PR #55182 / `lmsysorg/sglang:qwen4` image), paged
  experts for small GPUs — same weight-size wall; not measured.
- **Basalt 0.7.3** (2026-12-10) is the latest release; paged KV pool / ring attention
  are PRs (#999–#1016), not shipped — the 261,708-cell cap is upstream, not config.
## Concurrency: 4 parallel agentic sessions on 8084 — 2026-12-15

Two variants (20k/10k specs, 4 sessions each, single 8084 slot); rows in
`docs/bench-results/concurrency.jsonl`:

- Identical prompts (same spec/codes): after the first session, A/B/C served from the
  prefix cache (A cached 20,035; B 30,058; C 30,104); new tokens per session
  0.5–31k; per-turn 10–46 s; all 4/4 sessions correct.
- Distinct prompts (unique code suffixes, 20–23k specs): partial hits only (16–20k
  from the shorter specs' shared UNIT text); new tokens 28–49k per session;
  per-session cumulative elapsed 102–184 s (A 16–43 s, vs ~20 s solo); all 4/4
  correct.

Read: correctness holds at 4-way concurrency. Identical prompts are nearly free via
the prefix tree (one prefill); distinct agents pay serialized prefill on the single
slot (~2× solo latency at the front, cumulative ~2–3× solo per session). For swarm
throughput: share prefixes (common system/spec scaffolding) or run multiple servers
(VRAM-limited to one 512k server here).
