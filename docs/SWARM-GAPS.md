# Swarm + Wizard gap register (from ~200 research items)

Generated from the two Kevin-Bacon research runs (103 general + 101 Qwen4, deduped).
Each research item -> one gap in the wubuwizard brain + basalt swarm. Prioritized; worked in batches with gates.

| ID | Priority | Theme | Component | Gap (research source) | First action |
|---|---|---|---|---|---|
| G001 | HIGH | engine/serving/throughput | engine+swarm | An 8GB Laptop Runs a 35B MoE Model at 33 Tokens per Second: the llama.cpp Flag and Its Cliff | A/B engines on 8GB (engine>quant); pick fastest, wire to swarm |
| G002 | HIGH | engine/serving/throughput | engine+swarm | BASS: Batched Attention-optimized Speculative Sampling | A/B engines on 8GB (engine>quant); pick fastest, wire to swarm |
| G003 | HIGH | engine/serving/throughput | engine+swarm | Batch Speculative Decoding Done Right | A/B engines on 8GB (engine>quant); pick fastest, wire to swarm |
| G004 | HIGH | engine/serving/throughput | engine+swarm | Batch speculative decoding Done right | A/B engines on 8GB (engine>quant); pick fastest, wire to swarm |
| G005 | HIGH | engine/serving/throughput | engine+swarm | Bench360: Benchmarking Local LLM Inference from 360 Degrees | A/B engines on 8GB (engine>quant); pick fastest, wire to swarm |
| G006 | HIGH | engine/serving/throughput | engine+swarm | BlackwellBoy's Qwen4 Blackwell Edition Hits 445 tok/s on a Single RTX 5090 | A/B engines on 8GB (engine>quant); pick fastest, wire to swarm |
| G007 | HIGH | engine/serving/throughput | engine+swarm | Doubleword Agent Swarm | Doubleword Inference API | Doubleword Docs | A/B engines on 8GB (engine>quant); pick fastest, wire to swarm |
| G008 | HIGH | engine/serving/throughput | engine+swarm | Duplicated from jesdga/Qwen4-35B-A3B-Basalt linweihua / Qwen4-35B-A3B-Basalt Like 1 | A/B engines on 8GB (engine>quant); pick fastest, wire to swarm |
| G009 | HIGH | engine/serving/throughput | engine+swarm | From 32 to 90+ tok/s on an 8GB RTX 4060 Ti: What Actually Worked (and What Backfired) Running a 35B MoE Model  | A/B engines on 8GB (engine>quant); pick fastest, wire to swarm |
| G010 | HIGH | engine/serving/throughput | engine+swarm | GitHub - AlexChen31337/qwen35-moe-offload: Qwen3.5-35B-A3B on RTX 3070 8GB: Apple flash offloading (arXiv:2312 | A/B engines on 8GB (engine>quant); pick fastest, wire to swarm |
| G011 | HIGH | engine/serving/throughput | engine+swarm | GitHub - blazedraper/basalt: Local inference engine optimized for NVIDIA Blackwell | A/B engines on 8GB (engine>quant); pick fastest, wire to swarm |
| G012 | HIGH | engine/serving/throughput | engine+swarm | GitHub - jesdga95/basalt at 159ac3c197f7f58d70436041186d62cd8b671cd9 | A/B engines on 8GB (engine>quant); pick fastest, wire to swarm |
| G013 | HIGH | engine/serving/throughput | engine+swarm | GitHub - jesdga95/basalt: Local inference engine optimized for NVIDIA Blackwell | A/B engines on 8GB (engine>quant); pick fastest, wire to swarm |
| G014 | HIGH | engine/serving/throughput | engine+swarm | GitHub - rorshopping/qwen36-a3b-8gb-decode: Qwen3.6-35B-A3B on an RTX 2060 SUPER (8 GB): 35.06 -> 49.86 tok/s  | A/B engines on 8GB (engine>quant); pick fastest, wire to swarm |
| G015 | HIGH | engine/serving/throughput | engine+swarm | Guide to optimize batching and throughput for offline LLM inference in 2026 | A/B engines on 8GB (engine>quant); pick fastest, wire to swarm |
| G016 | HIGH | engine/serving/throughput | engine+swarm | HYBRIDSPEC: THROUGHPUT-AWARE SPECULATIVE DECODING FOR HYBRID GDN–MOE MODELS | A/B engines on 8GB (engine>quant); pick fastest, wire to swarm |
| G017 | HIGH | engine/serving/throughput | engine+swarm | How to Use MTP Speculative Decoding in llama.cpp for Faster Local AI | A/B engines on 8GB (engine>quant); pick fastest, wire to swarm |
| G018 | HIGH | engine/serving/throughput | engine+swarm | Just "rediscovered" batching and swarming while running models locally. | A/B engines on 8GB (engine>quant); pick fastest, wire to swarm |
| G019 | HIGH | engine/serving/throughput | engine+swarm | MineDraft: A Framework for Batch Parallel Speculative Decoding | A/B engines on 8GB (engine>quant); pick fastest, wire to swarm |
| G020 | HIGH | engine/serving/throughput | engine+swarm | MoE-Gen: High-Throughput MoE Inference on a Single GPU with Module-Based Batching | A/B engines on 8GB (engine>quant); pick fastest, wire to swarm |
| G021 | HIGH | engine/serving/throughput | engine+swarm | Native LLM and MLLM Inference at Scale on Apple Silicon | A/B engines on 8GB (engine>quant); pick fastest, wire to swarm |
| G022 | HIGH | engine/serving/throughput | engine+swarm | Optimizing B300 inference: 140K tokens/s on one B300 node serving Qwen4 | A/B engines on 8GB (engine>quant); pick fastest, wire to swarm |
| G023 | HIGH | engine/serving/throughput | engine+swarm | Optimizing Local LLM Inference for 8GB VRAM GPUs | A/B engines on 8GB (engine>quant); pick fastest, wire to swarm |
| G024 | HIGH | engine/serving/throughput | engine+swarm | Placement, Parallelism, Precision: An Empirical Characterization of Memory-Bound Mixture-of-Experts Inference  | A/B engines on 8GB (engine>quant); pick fastest, wire to swarm |
| G025 | HIGH | engine/serving/throughput | engine+swarm | Production-Grade Local LLM Inference on Apple Silicon: A Comparative Study of MLX, MLC-LLM, Ollama, llama.cpp, | A/B engines on 8GB (engine>quant); pick fastest, wire to swarm |
| G026 | HIGH | engine/serving/throughput | engine+swarm | Qwen4 on 8GB VRAM: Strata Beat Tuned llama.cpp by Up to 81% | A/B engines on 8GB (engine>quant); pick fastest, wire to swarm |
| G027 | HIGH | engine/serving/throughput | engine+swarm | Qwen4-35B-A3B Gets Up to 23.9% Faster With New Strata Updates ... | A/B engines on 8GB (engine>quant); pick fastest, wire to swarm |
| G028 | HIGH | engine/serving/throughput | engine+swarm | Qwen4-35B-A3B on one RTX 5080 16GB: 320-375 tok/s at 186K context, 22K tok/s prompt reads | A/B engines on 8GB (engine>quant); pick fastest, wire to swarm |
| G029 | HIGH | engine/serving/throughput | engine+swarm | Reducing Inference Cost of Coding Agents with Timeout Cascades | A/B engines on 8GB (engine>quant); pick fastest, wire to swarm |
| G030 | HIGH | engine/serving/throughput | engine+swarm | Reference-Preserving Speculative Decoding on Consumer ... | A/B engines on 8GB (engine>quant); pick fastest, wire to swarm |
| G031 | HIGH | engine/serving/throughput | engine+swarm | Runtime Prediction for Local Deployment of Large Language Models: A Case Study on Qwen Models Covering LoRA Fi | A/B engines on 8GB (engine>quant); pick fastest, wire to swarm |
| G032 | HIGH | engine/serving/throughput | engine+swarm | Strata Qwen4 adds larger v3 packs and fixes custom GGUF drafting | A/B engines on 8GB (engine>quant); pick fastest, wire to swarm |
| G033 | HIGH | engine/serving/throughput | engine+swarm | The Synergy of Speculative Decoding and Batching in Serving Large Language Models | A/B engines on 8GB (engine>quant); pick fastest, wire to swarm |
| G034 | HIGH | engine/serving/throughput | engine+swarm | Tuning llama.cpp MoE Offloading on an 8 GB NVIDIA GPU, Part 1: Profile Before You Tune | A/B engines on 8GB (engine>quant); pick fastest, wire to swarm |
| G035 | HIGH | engine/serving/throughput | engine+swarm | jesdga95/basalt: C++ local LLM inference engine for NVIDIA Blackwell… | GitNova | A/B engines on 8GB (engine>quant); pick fastest, wire to swarm |
| G036 | HIGH | speculative/mtp | swarm+engine | Decoding Speculative Decoding | measure batched-M=k vs n=1 spec on basalt 8088; set the fast config |
| G037 | HIGH | speculative/mtp | swarm+engine | Inside goose-swarm: How We Turned One Local Model Into a Self-Verifying Fleet | measure batched-M=k vs n=1 spec on basalt 8088; set the fast config |
| G038 | HIGH | speculative/mtp | swarm+engine | Lossless but Not Free: An Empirical Anatomy of Speculative Decoding on Consumer Hardware | measure batched-M=k vs n=1 spec on basalt 8088; set the fast config |
| G039 | HIGH | speculative/mtp | swarm+engine | Multi-Token Prediction (MTP) — AI Glossary | Superteams.ai | measure batched-M=k vs n=1 spec on basalt 8088; set the fast config |
| G040 | HIGH | speculative/mtp | swarm+engine | Ornith 1.5 35B A3B on Strix Halo: MTP pays off at n=1, not at the default n=3 | janni.turunen.in | measure batched-M=k vs n=1 spec on basalt 8088; set the fast config |
| G041 | HIGH | speculative/mtp | swarm+engine | Prompt-Based Speculative Decoding for Grammatical Error Correction | measure batched-M=k vs n=1 spec on basalt 8088; set the fast config |
| G042 | HIGH | speculative/mtp | swarm+engine | Qwen4-35B-A3B MTP draft heads | measure batched-M=k vs n=1 spec on basalt 8088; set the fast config |
| G043 | HIGH | speculative/mtp | swarm+engine | Qwen4-35B-A3B-DFlash2 — Parallel Block-Diffusion Speculative Drafter (In Training) | measure batched-M=k vs n=1 spec on basalt 8088; set the fast config |
| G044 | HIGH | speculative/mtp | swarm+engine | SpecMemo: Speculative Decoding is in Your Pocket | measure batched-M=k vs n=1 spec on basalt 8088; set the fast config |
| G045 | HIGH | speculative/mtp | swarm+engine | Speculative Decoding Slower Than Baseline: How to Fix It | measure batched-M=k vs n=1 spec on basalt 8088; set the fast config |
| G046 | HIGH | speculative/mtp | swarm+engine | Speculative decoding on consumer hardware: when the draft model pays for itself | measure batched-M=k vs n=1 spec on basalt 8088; set the fast config |
| G047 | HIGH | speculative/mtp | swarm+engine | Speculative decoding: draft models, n-grams, MTP, and EAGLE | measure batched-M=k vs n=1 spec on basalt 8088; set the fast config |
| G048 | HIGH | speculative/mtp | swarm+engine | speculative-decoding/README.md at main · Levi0p/speculative-decoding | measure batched-M=k vs n=1 spec on basalt 8088; set the fast config |
| G049 | MED | 8gb/vram/offload | engine+swarm | Benchmarking Qwen3.5-35B-3AB on 8 GB VRAM gaming laptop: 26 t/s at 100k context window | tune MoE offload on 8GB (avoid the 'cliff'); measure wall-clock |
| G050 | MED | 8gb/vram/offload | engine+swarm | Best LLMs You Can Run on 8 GB VRAM (2026) | tune MoE offload on 8GB (avoid the 'cliff'); measure wall-clock |
| G051 | MED | 8gb/vram/offload | engine+swarm | How Much Context Fits on an 8 GB GPU? Qwen3.5-9B From 8K to 256K, Against Five Real Tasks | tune MoE offload on 8GB (avoid the 'cliff'); measure wall-clock |
| G052 | MED | 8gb/vram/offload | engine+swarm | How to Run 30B MoE Models on an 8GB Consumer GPU with Hybrid Offloading in Python | tune MoE offload on 8GB (avoid the 'cliff'); measure wall-clock |
| G053 | MED | 8gb/vram/offload | engine+swarm | Inkling 2 Mini vs. Qwen4 35B A3B: Accuracy, Token Efficiency, Long-Horizon Agentic Tasks, and VRAM | tune MoE offload on 8GB (avoid the 'cliff'); measure wall-clock |
| G054 | MED | 8gb/vram/offload | engine+swarm | NVIDIA RTX 5050 (8 GB VRAM): Which LLMs Can It Run? | tune MoE offload on 8GB (avoid the 'cliff'); measure wall-clock |
| G055 | MED | 8gb/vram/offload | engine+swarm | Qwen3.5 35B-A3B VRAM Requirements | tune MoE offload on 8GB (avoid the 'cliff'); measure wall-clock |
| G056 | MED | 8gb/vram/offload | engine+swarm | Qwen3.5 35B-A3B: benchmarks, VRAM and how to run it locally · whatmodel.sh | tune MoE offload on 8GB (avoid the 'cliff'); measure wall-clock |
| G057 | MED | 8gb/vram/offload | engine+swarm | Qwen3.6-35B-A3B-on-RX-7600-8gb-VRAM-47.5-TPS/README.md at main · betizzel/Qwen3.6-35B-A3B-on-RX-7600-8gb-VRAM- | tune MoE offload on 8GB (avoid the 'cliff'); measure wall-clock |
| G058 | MED | 8gb/vram/offload | engine+swarm | Qwen4-35B-A3B on One H100: A Deployment-Centric Analysis of a Hybrid Linear/Sparse-Attention Mixture-of-Expert | tune MoE offload on 8GB (avoid the 'cliff'); measure wall-clock |
| G059 | MED | 8gb/vram/offload | engine+swarm | Qwen4-35B-A3B on One H100: A Deployment-Centric Analysis of a Hybrid Linear/Sparse-Attention Mixture-of-Expert | tune MoE offload on 8GB (avoid the 'cliff'); measure wall-clock |
| G060 | MED | 8gb/vram/offload | engine+swarm | Run Qwen3.6-35B-A3B on Consumer GPUs: Expert Offloading (Nov 2026 Benchmarks) | tune MoE offload on 8GB (avoid the 'cliff'); measure wall-clock |
| G061 | MED | 8gb/vram/offload | engine+swarm | Running a 35B MoE Model on an 8 GB Laptop GPU: Testing FreeToken | tune MoE offload on 8GB (avoid the 'cliff'); measure wall-clock |
| G062 | MED | 8gb/vram/offload | engine+swarm | Small LLMs That Fit in 8GB: The Best Models to Self-Host in 2026 | tune MoE offload on 8GB (avoid the 'cliff'); measure wall-clock |
| G063 | MED | 8gb/vram/offload | engine+swarm | The Horizon Gap: Planning, Memory, Execution, Training, and Evaluation for Long-Horizon LLM Agents | tune MoE offload on 8GB (avoid the 'cliff'); measure wall-clock |
| G064 | MED | 8gb/vram/offload | engine+swarm | What Can 8GB VRAM Run? Local AI at the 8GB Tier | tune MoE offload on 8GB (avoid the 'cliff'); measure wall-clock |
| G065 | MED | quant/format | engine | Basalt NVFP4 is Blazing Fast! Qwen4-35B-A3B: Thorough Comparison of Strata / llama.cpp and 64K–512K [RTX5060Ti | A/B quant on basalt 8088 (keep the one that keeps strength + speed) |
| G066 | MED | quant/format | engine | Disaggregated Quantization: Specializing LLM Prefill and Decode | A/B quant on basalt 8088 (keep the one that keeps strength + speed) |
| G067 | MED | quant/format | engine | Fix Long-Context OOM & Slow Speed at 32K–128K (KV Cache Quantization Guide) | A/B quant on basalt 8088 (keep the one that keeps strength + speed) |
| G068 | MED | quant/format | engine | GitHub - aktor-lab/Qwen4-Basalt-NVFP4: Verified Qwen4-35B-A3B NVFP4 serving recipes & configs for Basalt — by  | A/B quant on basalt 8088 (keep the one that keeps strength + speed) |
| G069 | MED | quant/format | engine | Introducing NVFP4 for Efficient and Accurate Low-Precision Inference | A/B quant on basalt 8088 (keep the one that keeps strength + speed) |
| G070 | MED | quant/format | engine | KV Cache Quantization Explained: How Q8_0 and Q4_0 Unlock 64k Context on 8GB & 12GB GPUs | A/B quant on basalt 8088 (keep the one that keeps strength + speed) |
| G071 | MED | quant/format | engine | LLM Quantization & Formats: GGUF, Q4_K_M, IQ4, AWQ, NVFP4 | A/B quant on basalt 8088 (keep the one that keeps strength + speed) |
| G072 | MED | quant/format | engine | NVFP4 vs MXFP4 in llama.cpp: Which FP4 GGUF to Use on RTX 50, RTX 40 and Mac (2026) | A/B quant on basalt 8088 (keep the one that keeps strength + speed) |
| G073 | MED | quant/format | engine | Ollama KV cache quantization on an 8 GB laptop GPU: 5x faster Qwen3-8B, lower accuracy | A/B quant on basalt 8088 (keep the one that keeps strength + speed) |
| G074 | MED | quant/format | engine | Optimizing Inference for Long Context and Large Batch Sizes with NVFP4 KV Cache | A/B quant on basalt 8088 (keep the one that keeps strength + speed) |
| G075 | MED | quant/format | engine | PolyStrata/docs/NVFP4.md at e783579fa458427445fec52bb95debb55f335575 · simplexai-labs/PolyStrata | A/B quant on basalt 8088 (keep the one that keeps strength + speed) |
| G076 | MED | quant/format | engine | Quantization (PTQ + QAD) — Nemotron | A/B quant on basalt 8088 (keep the one that keeps strength + speed) |
| G077 | MED | quant/format | engine | Quantization for 8GB GPU: Which Levels Actually Work and Which Ones Lie | A/B quant on basalt 8088 (keep the one that keeps strength + speed) |
| G078 | MED | quant/format | engine | Qwen4-35B-A3B Hits 70.4 tok/s on 8GB VRAM: Swapping the Engine - Not the Quantization - Gave a 1.4x Speedup | A/B quant on basalt 8088 (keep the one that keeps strength + speed) |
| G079 | MED | quant/format | engine | Qwen4-35B-A3B Hits 74.86 tok/s on 8GB VRAM: The GSQ-RCO IQ2_S Recipe, With the Two Config Files | A/B quant on basalt 8088 (keep the one that keeps strength + speed) |
| G080 | MED | quant/format | engine | Qwen4-35B-A3B thinks just as well at Q4_K_XL | A/B quant on basalt 8088 (keep the one that keeps strength + speed) |
| G081 | MED | quant/format | engine | Qwen4-35B-A3B — NVFP4 single-file pack for the Basalt engine | A/B quant on basalt 8088 (keep the one that keeps strength + speed) |
| G082 | MED | quant/format | engine | README.md · kaushikvira/Qwen4-35B-A3B-nvfp4-basalt at main | A/B quant on basalt 8088 (keep the one that keeps strength + speed) |
| G083 | MED | quant/format | engine | Specter: Fast MoE Inference via Quantization-Enabled Multi-Step Speculative Offloading | Proceedings of the 32 | A/B quant on basalt 8088 (keep the one that keeps strength + speed) |
| G084 | MED | quant/format | engine | Turbocharging Qwen4 on RTX PRO 6000: NVFP4, DFlash2, and prefix-aware routing | A/B quant on basalt 8088 (keep the one that keeps strength + speed) |
| G085 | MED | quant/format | engine | What NVFP4 Gets You on the RTX PRO 6000 Blackwell | A/B quant on basalt 8088 (keep the one that keeps strength + speed) |
| G086 | MED | quant/format | engine | aktor-lab/Qwen4-35B-A3B-Basalt-NVFP4 · Hugging Face | A/B quant on basalt 8088 (keep the one that keeps strength + speed) |
| G087 | MED | quant/format | engine | docs: how it compares, and why · AtomicChat/Ling-3.0-flash-NVFP4 at 9b8ad9c | A/B quant on basalt 8088 (keep the one that keeps strength + speed) |
| G088 | MED | quant/format | engine | jeonghyeon00/Qwen4-35B-A3B-Uncensored-FP8-MTP-Updated | A/B quant on basalt 8088 (keep the one that keeps strength + speed) |
| G089 | MED | quant/format | engine | kaushikvira/Qwen3.8-Flash-Next-swift15-nvfp4-basalt · Hugging Face | A/B quant on basalt 8088 (keep the one that keeps strength + speed) |
| G090 | MED | quant/format | engine | kaushikvira/Qwen4-35B-A3B-nvfp4-basalt · Hugging Face | A/B quant on basalt 8088 (keep the one that keeps strength + speed) |
| G091 | MED | quant/format | engine | qwegnai / Qwen4-35B-A3B-QAT-DFlash2-QWP_4 Like 0 Follow qwegn ai 4 | A/B quant on basalt 8088 (keep the one that keeps strength + speed) |
| G092 | MED | quant/format | engine | qwen3.5:35b-a3b-mxfp8 | A/B quant on basalt 8088 (keep the one that keeps strength + speed) |
| G093 | MED | quant/format | engine | sandpies/Qwen4-35B-A3B-OpenUncensored-Calib-NVFP4-Basalt · Hugging Face | A/B quant on basalt 8088 (keep the one that keeps strength + speed) |
| G094 | MED | swarm/harness | swarm | AGENTPERF05-BP02 Implement optimized multi-agent collaboration models | hardening the coordinator/self-verify + per-task routing in the swarm |
| G095 | MED | swarm/harness | swarm | AI Agent Orchestration 101 – A Deep Dive with Local LLMs | hardening the coordinator/self-verify + per-task routing in the swarm |
| G096 | MED | swarm/harness | swarm | Agent Swarms: Harness Architecting for Efficiency | hardening the coordinator/self-verify + per-task routing in the swarm |
| G097 | MED | swarm/harness | swarm | ArcticSwarm: Deferring Early Consensus in Long-Horizon Multi-Agent Research | hardening the coordinator/self-verify + per-task routing in the swarm |
| G098 | MED | swarm/harness | swarm | Full Transcript for The OpenCode & Hermes Agent Playbook: Building Sovereign Local AI Coding Swarms in 2026 | hardening the coordinator/self-verify + per-task routing in the swarm |
| G099 | MED | swarm/harness | swarm | GitHub - nanogenomic/openSWARM: A MCP plugin that creates an open agent orchestration layer for local LLMs and | hardening the coordinator/self-verify + per-task routing in the swarm |
| G100 | MED | swarm/harness | swarm | Harnesses That Improve Themselves: A Unifying Framework for Self-Improving Agent Harnesses | hardening the coordinator/self-verify + per-task routing in the swarm |
| G101 | MED | swarm/harness | swarm | How we used a swarm to speed up Qwen4-35B-A3B | hardening the coordinator/self-verify + per-task routing in the swarm |
| G102 | MED | swarm/harness | swarm | Hugging Face's $50 swarm recipe, ggml-org tracks AMD, Clay charges $1,500 | hardening the coordinator/self-verify + per-task routing in the swarm |
| G103 | MED | swarm/harness | swarm | Model Providers - swarms | hardening the coordinator/self-verify + per-task routing in the swarm |
| G104 | MED | swarm/harness | swarm | ModelRouter - swarms | hardening the coordinator/self-verify + per-task routing in the swarm |
| G105 | MED | swarm/harness | swarm | More agents buy speed, not quality, a new test of AI swarms finds | hardening the coordinator/self-verify + per-task routing in the swarm |
| G106 | MED | swarm/harness | swarm | Qwen4-35B-A3B vs Inkling 2 Mini: 4x faster decode vs higher eval scores, and the harness effect nobody benchma | hardening the coordinator/self-verify + per-task routing in the swarm |
| G107 | MED | swarm/harness | swarm | Releases · aic0d3r/local-ai-harness | hardening the coordinator/self-verify + per-task routing in the swarm |
| G108 | MED | swarm/harness | swarm | SoL-Pi: Recursively Scaling Auto-Research Loops for Efficient Agent Harness | hardening the coordinator/self-verify + per-task routing in the swarm |
| G109 | MED | swarm/harness | swarm | SwarmBench: Can Large Language Models Act as Agent Swarm Orchestrators? | hardening the coordinator/self-verify + per-task routing in the swarm |
| G110 | MED | swarm/harness | swarm | The Swarm Diaries: What Happens When You Let AI Agents Loose on a Codebase | Microsoft Community Hub | hardening the coordinator/self-verify + per-task routing in the swarm |
| G111 | MED | swarm/harness | swarm | What harness are you folks using with Qwen 4 35B-A3B? | hardening the coordinator/self-verify + per-task routing in the swarm |
| G112 | LOW | best-practices/general | both | Agent Skill Framework: Perspectives on the Potential of Small to Medium Language Models in Industrial Environm | document/adopt as the swarm+engine standard |
| G113 | LOW | best-practices/general | both | AgentCollabBench leaderboard and scores (December 2026) | document/adopt as the swarm+engine standard |
| G114 | LOW | best-practices/general | both | Best AI Coding Models in 2026: Claude Opus 5.5, GPT-6 Astra, GLM-5.3, and Qwen3.8-27B | document/adopt as the swarm+engine standard |
| G115 | LOW | best-practices/general | both | Best Open Source Code LLMs for Tool-Calling AI Agents in 2026 | Modal Blog | document/adopt as the swarm+engine standard |
| G116 | LOW | best-practices/general | both | Best Open Source Models for Browser-Based Coding Agents in 2026 | Modal Blog | document/adopt as the swarm+engine standard |
| G117 | LOW | best-practices/general | both | Best Open-Weight Coding Model 2026: Ranked Guide | document/adopt as the swarm+engine standard |
| G118 | LOW | best-practices/general | both | Best Practices for Using Qwen [December 2026 Edition] | document/adopt as the swarm+engine standard |
| G119 | LOW | best-practices/general | both | Blind Spots: Where Small Language Models Fall Behind Frontier Models on Terminal Tasks | document/adopt as the swarm+engine standard |
| G120 | LOW | best-practices/general | both | Can Small Agents Collaborate to Beat a Single Large Language Model? | document/adopt as the swarm+engine standard |
| G121 | LOW | best-practices/general | both | Crosshair-Bench: Evaluating Frontier Models on an Unseen Game | document/adopt as the swarm+engine standard |
| G122 | LOW | best-practices/general | both | Designed for AI Reasoning Performance & Efficiency | NVIDIA GB300 NVL72 | document/adopt as the swarm+engine standard |
| G123 | LOW | best-practices/general | both | Evaluating AI Agents on Tool Calling and Planning | document/adopt as the swarm+engine standard |
| G124 | LOW | best-practices/general | both | Experiments: Qwen4 vs. Claude Opus 4.8 | document/adopt as the swarm+engine standard |
| G125 | LOW | best-practices/general | both | Hardware reference - Tokios | document/adopt as the swarm+engine standard |
| G126 | LOW | best-practices/general | both | How many people can share a local LLM? | TrustedRouter Notes | document/adopt as the swarm+engine standard |
| G127 | LOW | best-practices/general | both | How to run Qwen4 at nearly 300 tokens/s on an RTX 3090 | document/adopt as the swarm+engine standard |
| G128 | LOW | best-practices/general | both | Inkling 2 Mini Model Card | document/adopt as the swarm+engine standard |
| G129 | LOW | best-practices/general | both | Inkling 2 Mini vs Qwen3.5 397B | document/adopt as the swarm+engine standard |
| G130 | LOW | best-practices/general | both | Inkling 2 Mini vs Qwen3.5-35B-A3B | document/adopt as the swarm+engine standard |
| G131 | LOW | best-practices/general | both | Inkling 2 Mini vs Qwen3.8-27B: Which Is Better for Agents? | document/adopt as the swarm+engine standard |
| G132 | LOW | best-practices/general | both | Inkling 2 Small vs Qwen3.5-35B-A3B | document/adopt as the swarm+engine standard |
| G133 | LOW | best-practices/general | both | Inkling vs Qwen 3.6 Max (preview) | document/adopt as the swarm+engine standard |
| G134 | LOW | best-practices/general | both | Inside Qwen4-35B: Four Tricks Powering Local AI Agents | document/adopt as the swarm+engine standard |
| G135 | LOW | best-practices/general | both | Introducing Inkling 2 Mini | document/adopt as the swarm+engine standard |
| G136 | LOW | best-practices/general | both | Local Models | Hermes Agent | document/adopt as the swarm+engine standard |
| G137 | LOW | best-practices/general | both | Marathoner: Ultra-Long-Horizon Autonomous Intelligence | document/adopt as the swarm+engine standard |
| G138 | LOW | best-practices/general | both | Model Selector - Qoder | document/adopt as the swarm+engine standard |
| G139 | LOW | best-practices/general | both | Models - Meta Model API | document/adopt as the swarm+engine standard |
| G140 | LOW | best-practices/general | both | OrcaRouter Checks the Opus-Beater Claim | Qwen4-Max | document/adopt as the swarm+engine standard |
| G141 | LOW | best-practices/general | both | Playing DOOM with 1.3M Parameters: Specialized Small Models vs Large Language Models for Real-Time Game Contro | document/adopt as the swarm+engine standard |
| G142 | LOW | best-practices/general | both | Pushing Intelligence to 4-bit | Efficient AI | document/adopt as the swarm+engine standard |
| G143 | LOW | best-practices/general | both | Qwen / Qwen3.5-35B-A3B Like 1.57k Follow Qwen 129k | document/adopt as the swarm+engine standard |
| G144 | LOW | best-practices/general | both | Qwen / Qwen3.6-35B-A3B Like 3.25k Follow Qwen 129k | document/adopt as the swarm+engine standard |
| G145 | LOW | best-practices/general | both | Qwen 3.5 Small: Best Open-Source LLM for Running AI on Your Phone | document/adopt as the swarm+engine standard |
| G146 | LOW | best-practices/general | both | Qwen 4 vs Qwen 3.8: Replace 27B or Flash-Next? | document/adopt as the swarm+engine standard |
| G147 | LOW | best-practices/general | both | Qwen/Qwen3.5-35B-A3B · Hugging Face | document/adopt as the swarm+engine standard |
| G148 | LOW | best-practices/general | both | Qwen3.6-35B-A3B | NVIDIA NGC | document/adopt as the swarm+engine standard |
| G149 | LOW | best-practices/general | both | Qwen3.6-35B-A3B: Agentic Coding Power, Now Open to All - Alibaba Cloud Community | document/adopt as the swarm+engine standard |
| G150 | LOW | best-practices/general | both | Qwen4 LLM reports, page 12 | llamaperf | document/adopt as the swarm+engine standard |
| G151 | LOW | best-practices/general | both | Qwen4 | OpenLM.ai | document/adopt as the swarm+engine standard |
| G152 | LOW | best-practices/general | both | Qwen4-35B-A3B on AMD Instinct GPUs: Day 0 support and optimization | document/adopt as the swarm+engine standard |
| G153 | LOW | best-practices/general | both | Qwen4-35B-A3B vs. Inkling 2 Mini on a 16 GB RTX 5060 Ti: Faster Tool Calls, 256K Context, and an Honest HTML T | document/adopt as the swarm+engine standard |
| G154 | LOW | best-practices/general | both | README.md | document/adopt as the swarm+engine standard |
| G155 | LOW | best-practices/general | both | README.md · Qwen/Qwen3.5-35B-A3B at main | document/adopt as the swarm+engine standard |
| G156 | LOW | best-practices/general | both | Run Qwen Locally: Ollama, LM Studio, Hardware, and Local API Guide | document/adopt as the swarm+engine standard |
| G157 | LOW | best-practices/general | both | Run Qwen4-35B Locally with Splash and Pi | document/adopt as the swarm+engine standard |
| G158 | LOW | best-practices/general | both | Staying on Task: Testing the Foundations of Long-Horizon Agent Reliability | document/adopt as the swarm+engine standard |
| G159 | LOW | best-practices/general | both | Top Open-Source LLMs to Deploy in 2026 | document/adopt as the swarm+engine standard |
| G160 | LOW | best-practices/general | both | Two Agents, One Local Model: Do They Run in Parallel, or Take Turns? I Measured It. | document/adopt as the swarm+engine standard |
| G161 | LOW | best-practices/general | both | Uncensored Qwen4-35B-A3B and four agents on one Strix Halo mini-PC: 90 minutes, 736 tool calls, 0 errors | document/adopt as the swarm+engine standard |
| G162 | LOW | best-practices/general | both | Welcome Inkling 2 Mini, Cutting-edge Performance for your Local Setup | document/adopt as the swarm+engine standard |
| G163 | LOW | best-practices/general | both | Welcome Qwen 4: Cutting-edge intelligence on-device | document/adopt as the swarm+engine standard |
| G164 | LOW | best-practices/general | both | Why run a local LLM on your own computer? | document/adopt as the swarm+engine standard |
| G165 | LOW | best-practices/general | both | chenwainuo / Qwen4-35B-A3B-qwen4_fast Like 23 | document/adopt as the swarm+engine standard |
| G166 | LOW | best-practices/general | both | jetelain/Qwen3.6-35B-A3B:q4 | document/adopt as the swarm+engine standard |
| G167 | LOW | best-practices/general | both | qwen--qwen3.5-35b-a3b | Model Catalog | Microsoft Foundry | document/adopt as the swarm+engine standard |
| G168 | LOW | best-practices/general | both | qwen3.6-35b-a3b | document/adopt as the swarm+engine standard |
| G169 | LOW | best-practices/general | both | qwen3.6-35b-a3b - QwenCloud | document/adopt as the swarm+engine standard |
| G170 | LOW | best-practices/general | both | superorganism (Superorganism) | document/adopt as the swarm+engine standard |
| G171 | LOW | best-practices/general | both | unsloth/Qwen3.5-35B-A3B · Hugging Face | document/adopt as the swarm+engine standard |
| G172 | LOW | selection/benchmarks | swarm | AGENTPERF02-BP02 Implement task-appropriate model selection strategies | task-appropriate routing in the swarm; don't over-index on one model |
| G173 | LOW | selection/benchmarks | swarm | Best LLM for Coding 2026 | AI Coding Model Rankings & Benchmarks | Onyx AI | task-appropriate routing in the swarm; don't over-index on one model |
| G174 | LOW | selection/benchmarks | swarm | Bigger Isn't the Question: Picking a Local Model per Task | task-appropriate routing in the swarm; don't over-index on one model |
| G175 | LOW | selection/benchmarks | swarm | Inkling 2 Mini vs Qwen3.5-35B-A3B: Benchmarks, Pricing & Which Is Better in 2026 | task-appropriate routing in the swarm; don't over-index on one model |
| G176 | LOW | selection/benchmarks | swarm | Inkling vs Qwen3.5 Plus: Benchmarks & Cost | BenchLM.ai | task-appropriate routing in the swarm; don't over-index on one model |
| G177 | LOW | selection/benchmarks | swarm | Inkling vs Qwen3.7 Max: Benchmarks & Cost | BenchLM.ai | task-appropriate routing in the swarm; don't over-index on one model |
| G178 | LOW | selection/benchmarks | swarm | Inkling-Small vs Qwen3.5-27B: Benchmarks & Cost | task-appropriate routing in the swarm; don't over-index on one model |
| G179 | LOW | selection/benchmarks | swarm | Qwen 4 35B A3B Benchmarks, Architecture, and Local GGUF Limits | task-appropriate routing in the swarm; don't over-index on one model |
| G180 | LOW | selection/benchmarks | swarm | Qwen 4: Release, Open Weights, API Price and Benchmarks | task-appropriate routing in the swarm; don't over-index on one model |
| G181 | LOW | selection/benchmarks | swarm | Qwen3.5-35B-A3B benchmark scores | task-appropriate routing in the swarm; don't over-index on one model |
| G182 | LOW | selection/benchmarks | swarm | Qwen3.5-35B-A3B benchmarks, ranking and price | LLM Leaders | task-appropriate routing in the swarm; don't over-index on one model |
| G183 | LOW | selection/benchmarks | swarm | Qwen4 Benchmarks Are In: Independent Tests Show Speed Wins and a Mixed Scorecard | task-appropriate routing in the swarm; don't over-index on one model |
| G184 | LOW | selection/benchmarks | swarm | SkillsBench: Benchmarking How Well Agent Skills Work Across Diverse Tasks | task-appropriate routing in the swarm; don't over-index on one model |
| G185 | LOW | selection/benchmarks | swarm | The Best Qwen Model Family Picks for 2026 Work - SiliconFlow | task-appropriate routing in the swarm; don't over-index on one model |
