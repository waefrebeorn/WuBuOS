# Inference engine catalog — 2026 sweep (Qwen4-35B-A3B, 8 GB sm_120 laptop, 93 GB RAM)

Method: Kevin-Bacon multi-hop — seed = Qwen4-35B-A3B day-0 support (vLLM blog, SGLang cookbook),[23][24]
hop to GitHub star-ranked search across inference/serving/MoE/long-context queries, hop again through
README cross-references into ancestors, forks and sibling engines (PolyStrata → Atomic Engine;
Niko1221/Strata → strata-poly; seppia → MFlashKV fork; RedKnot → DeepInfer), and finally the kernel /
serving-infrastructure layer. Ledger: `.engine-sweep-ledger.json` (ids below are from it).

## Tier A — targets our exact box (8 GB NVIDIA sm_120, Qwen4-35B-A3B, local API)

- **Atomic Engine** — open-source inference engine whose *primary development target is a single 8 GB
  CUDA GPU*, with Qwen4-35B-A3B as "the primary integration and optimization target"; adaptive expert
  placement (GPU → CPU → SSD), BasinKV QSA, embedded MTP and DFlash2, `strata-poly --serve` with
  OpenAI- and Anthropic-compatible endpoints (127.0.0.1:8080/v1).[16] It is a fork of PolyStrata,[16][19]
  builds from source with `-DSTRATA_ENABLE_CUDA=ON -DSTRATA_BUILD_POLY=ON`.[16]
- **PolyStrata** — runs large models on a normal PC; its README shows Qwen3.6-35B-A3B UD-Q3_K_M at
  106 tok/s "on a laptop with an 8 GB card" driving Claude Code, and 8 GB RTX 5060 measurements; it is
  the upstream of Atomic Engine.[19]
- **Basalt** — local inference engine explicitly for Qwen4-35B-A3B on *NVIDIA Blackwell (sm_120) on
  Linux x64*, keeping MoE experts in system RAM (optionally more GPUs), OpenAI + Anthropic API;
  source build `cmake --preset release -DBASALT_MODELS=qwen4exp`; per-model pack
  `Qwen4-35B-A3B-NVFP4.basalt`.[4]
- **Strata (Niko1221)** — the upstream project of our local `strata` binary; Qwen4-35B-A3B packs on HF;
  v0.2.28 release; the Qwen4-lab 4090-laptop recipe runs `--spec 2` + MTP ablations and a 100k-token
  retrieval run (798 tok/s prefill, 125.39 s TTFT at 131,072-token limit).[1][11]
- **seppia** — bare-metal C++20/CUDA engine for Qwen4-35B-A3B (GGUF, safetensors, EXL3) and
  Inkling-2-Mini, prebuilt Linux/Windows fatbins for sm_86/sm_89/**sm_120** (`cu134`/`cu128`),
  `seppia serve` with OpenAI `/v1/chat/completions` + `/v1/responses`; 1M context is targeted at one
  24 GiB GPU (RTX 4090: 20.6 GiB VRAM) — heavier VRAM envelope than our 8 GB, but sm_120-supported.[18][20]
- **AirLLM** — layer-streaming engine with Qwen4Exp support: Qwen3.8-Flash-Next (125B,
  `Qwen4ExpForConditionalGeneration`) runs in 5.95 GB VRAM measured on one RTX 3090; single-4GB-GPU
  class.[15]

## Tier B — strong engines needing a compatibility check or adaptation

- **colibri** — runs Qwen4-35B-A3B (and Qwen3.8-Flash-Next, Qwen3.6, OLMoE); reads published GGUF
  files as-is, on CPU, any GPU via Vulkan and NVIDIA via CUDA; keeps active part in RAM and streams
  experts from disk; needs ≥8 GB RAM.[2]
- **DwarfStar (antirez/ds4)** — native engine for DeepSeek V4/V4.1, Qwen3.8 Flash Next and
  Qwen4-35B-A3B (text+images) on Metal, CUDA and ROCm; CUDA's main goal is DGX Spark; SSD streaming
  and built-in HTTP server.[13]
- **Magnitude** — spreads models across GPU, RAM and SSD; "built for concurrent agents: flexing KV
  memory and shared prefix caches"; Linux x64 .deb/.rpm and CLI installer.[3]
- **Lucebox** — agent-oriented prefix cache (up to 92.2% hit rate on AgentX), KVFlash paging of KV to
  system memory (decode flat 64K→256K), OpenAI/Anthropic APIs; HIP-first for RDNA, plus a CUDA build
  for NVIDIA from Volta onward (CI on DGX Spark).[6]
- **KTransformers** — CPU–GPU heterogeneous MoE framework; Qwen4-35B-A3B BF16/FP8 expert support in
  PR #2335.[21]
- **vLLM** — day-0 Qwen4-35B-A3B support (vLLM ≥ 0.36 nightly, `vllm/vllm-openai:qwen4` image): 1M
  context on one GPU, only the 10 QSA layers keep KV (NVFP4 ~8 GiB per 1M tokens),
  `--enable-prefix-caching`, built-in MTP; FP8 checkpoint 39.7 GB + 20.5 GB PLE.[22][23]
- **SGLang** — day-0 Qwen4 cookbook; experimental paged-experts mode
  (`--enable-paged-experts --paged-experts-num-resident N --paged-experts-host-memory-gb N
  --ple-offload-embedding --disable-shared-experts-fusion --disable-radix-cache
  --moe-runner-backend marlin --speculative-algorithm NEXTN`), 16 GB-GPU recipe with 32/256 experts
  resident per layer measured 98-99 tok/s decode on an RTX PRO 6000.[24][36]
- **TensorFold** — Zig native engine (Metal, CUDA, HIP), Linux NVIDIA needs glibc ≥2.28, driver
  R580+, CUDA 13.0; model coverage of Qwen4 not confirmed.[9]
- **mistral.rs** — Rust engine: paged attention default on supported models, prefix caching, MoE
  optimizations on GB10/B200/H100, GGUF loading, OpenAI + Anthropic APIs; Qwen4 support not listed.[5]
- **RedKnot** — long-context serving: Head-Aware KV Reuse + SegPagedAttention (DeepInfer-based, with
  a vLLM adaptation branch); benchmarks at 8×H200 / B300 scale.[7][29]
- **TokenSpeed** — "speed-of-light" agentic engine with C++ control plane and pluggable kernel
  subsystem; datacenter Blackwell targets (GB300, NVFP4).[8]
- **PegaInfer** — Rust + CUDA, prebuilt binary for compute 8.x–12.x, model-owned kernels; Qwen3-first.[26]
- **uzu** — Apple Silicon only (Qwen4-35B-A3B benchmarks on M4/M5 Max).[25]
- **openset-llm** — CPU-only server for 8 GB RAM boxes.[27]
- **MNN** — Alibaba's mobile/edge inference engine.[28]
- **oMLX** — Apple Silicon server with hot/SSD KV cache tiers.[38]
- **hipfire** — RDNA-native Rust engine.[39]
- **Citron** — Ruby inference engine for long-context/agentic Qwen4-35B-A3B on one Radeon RX 7900 XTX
  (Vulkan, 256K window; 4,556 tok/s prefill / 180 tok/s decode at 65k prompt; DFlash2 up to 303 tok/s).[10]
- **TITAN LAYER** — 787-run Qwen4-35B-A3B tuning report on RX 7800 XT (llama.cpp b13016 underneath —
  demoted engine, useful as a KV/ncmoe settings reference).[12]
- **Shimmy** — Rust/WGPU GGUF inference server, OpenAI-compatible (MoE coverage marked unexposed).[14]
- **Atomic Chat** — desktop app + `atomic-chat-core` manager for engines (llama.cpp, atomic-engine,
  vLLM, SGLang, TensorRT-LLM...), OpenAI server at localhost:1337/v1.[17]

## Kernel & serving-infrastructure layer (the "kernel designs")

- **FlashInfer** — kernel library for LLM serving (attention, sparse, sampling).[32]
- **OmniServe / QServe** — W4A8KV4 quantization + system co-design for LLM serving (MLSys'25).[33]
- **TensorRT-LLM** — NVIDIA's high-throughput serving stack.[34]
- **DeepInfer** — DeepSeek's inference engine; baseline for RedKnot.[29]
- **ExLlamaV3** — EXL3 quant + engine (seppia reads EXL3 natively).[37][18]
- **LLMLingua** — prompt compression for inference speedup.[31]
- **Awesome-LLM-Inference** — curated paper/code index (Flash-Attention, Paged-Attention, ...).[30]
- **llama.cpp** — the old default; user-demoted ("stinky like CPU"), kept installed, not a candidate.[35]

## Why my earlier list was myopic

I had only followed the Qwen4 model-card links (vLLM, SGLang, KTransformers, llama.cpp). The
star-ranked GitHub hop found a second generation of 8 GB-class MoE engines (Atomic Engine, PolyStrata,
Basalt, colibri, seppia, DwarfStar, Magnitude, Lucebox) that explicitly target Qwen4-35B-A3B on
consumer GPUs and system-RAM/SSD expert offload — exactly the profile of this box.

## Next test queue on this box

1. Atomic Engine source build (CUDA 13, sm_120) — `strata-poly --serve` at 32k/128k context.
2. Basalt (`qwen4exp` preset, NVFP4 pack, experts in RAM, sm_120).
3. PolyStrata (8 GB-card path) if it lists Qwen4-35B-A3B.
4. vLLM nightly (venv installing now) — FP8 checkpoint with CPU offload; prefix-cache refire test.
5. seppia sm_120 fatbin — test with a lower quant and 8k-32k context (24 GiB is its comfort zone).
6. KTransformers and SGLang paged-experts — heavier installs, later.

## Sources

[1] https://github.com/Niko1221/Strata — Strata
[2] https://github.com/JustVugg/colibri — colibri
[3] https://github.com/magnitudedev/magnitude — Magnitude
[4] https://github.com/jesdga95/basalt — Basalt
[5] https://github.com/EricLBuehler/mistral.rs — mistral.rs
[6] https://github.com/Luce-Org/lucebox — Lucebox
[7] https://github.com/rednote-machine-learning/RedKnot — RedKnot
[8] https://github.com/lightseekorg/tokenspeed — TokenSpeed
[9] https://github.com/ashhart/TensorFold — TensorFold
[10] https://github.com/kazuho/citron — Citron
[11] https://github.com/liuzl/qwen4-lab — Qwen4 Local Inference Lab
[12] https://github.com/elouardighi/titan-layer — TITAN LAYER
[13] https://github.com/antirez/ds4 — DwarfStar (ds4)
[14] https://github.com/Michael-A-Kuykendall/shimmy — Shimmy
[15] https://github.com/lyogavin/airllm — AirLLM
[16] https://github.com/AtomicBot-ai/atomic-engine — Atomic Engine
[17] https://github.com/AtomicBot-ai/Atomic-Chat — Atomic Chat
[18] https://github.com/sfumato-ai/seppia — seppia
[19] https://github.com/simplexai-labs/PolyStrata — PolyStrata
[20] https://github.com/leinasi2014/170hx-seppia-mflashkv-qwen4 — 170HX-Seppia-MFlashKV-Qwen4
[21] https://github.com/kvcache-ai/ktransformers — KTransformers
[22] https://github.com/vllm-project/vllm — vLLM
[23] https://vllm.ai/blog/2026-12-04-qwen4-35b-a3b — vLLM Qwen4 day-0 blog
[24] https://docs.sglang.io/cookbook/autoregressive/Qwen/Qwen4-35B-A3B — SGLang Qwen4 cookbook
[25] https://github.com/trymirai/uzu — uzu
[26] https://github.com/pegainfer-project/pegainfer — PegaInfer
[27] https://github.com/opensetlabs/openset-llm — openset-llm
[28] https://github.com/alibaba/MNN — MNN
[29] https://github.com/deepseek-ai/DeepInfer — DeepInfer
[30] https://github.com/xlite-dev/Awesome-LLM-Inference — Awesome-LLM-Inference
[31] https://github.com/microsoft/LLMLingua — LLMLingua
[32] https://github.com/flashinfer-ai/flashinfer — FlashInfer
[33] https://github.com/mit-han-lab/omniserve — OmniServe (QServe)
[34] https://github.com/NVIDIA/TensorRT-LLM — TensorRT-LLM
[35] https://github.com/ggml-org/llama.cpp — llama.cpp (user-demoted)
[36] https://github.com/sgl-project/sglang — SGLang
[37] https://github.com/turboderp-org/exllamav3 — ExLlamaV3
[38] https://github.com/jundot/omlx — oMLX (Apple)
[39] https://github.com/warpfront/hipfire — hipfire

## Standing goal — all engines, all sources, offline token fallback (user, 2026-12-15)

Mirror **every** engine's source into `~/opt/engines/` (shallow full trees + `MANIFEST.tsv`) so the
whole corpus can be read to improve wubuwizard and nothing is a black box. End state: at least one
local engine serving an OpenAI-compatible API on this box (Atomic Engine / Basalt / strata / vLLM /
seppia) wired into Hermes as a custom provider — so when cloud API tokens run out, the wizard keeps
generating on infinite free offline tokens, potentially with the engine running itself in a loop.
Clone driver: `~/opt/engines/clone_all_engines.sh`.

## Source mirror (2026-12-15)

`~/opt/engines/` holds 39 shallow-cloned engine/kernel repos (6.7 GB) with `MANIFEST.tsv`
(`~/wubuos/tools/engines-manifest.tsv`, commit of each tree). One repo from the sweep was not
clonable: `Travellerr0x/qwen4-35b-8gb-vram` (GitHub returns not found); `hipfire` cloned but has no
readable HEAD. Everything else (Atomic Engine, PolyStrata, Basalt, seppia, colibri, ds4, Lucebox,
Magnitude, KTransformers, vLLM, SGLang, TensorFold, mistral.rs, RedKnot, TokenSpeed, PegaInfer, uzu,
openset-llm, MNN, oMLX, Citron, Shimmy, TITAN LAYER, qwen4-lab, Atomic-Chat(-core), the seppia
MFlashKV fork, FlashInfer, TensorRT-LLM, DeepInfer, ExLlamaV3, OmniServe, LLMLingua,
Awesome-LLM-Inference, turboquant/PrismML forks, Strata, llama.cpp) is on disk for reading and
building.
