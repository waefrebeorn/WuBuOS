# Model usage — Qwen4-35B-A3B and Inkling-2-Mini (2026-12-16)

Research-backed "how to use them" for the two models in the swarm/serving loop,
the chat templates, and the Strata serve parameters. Sources: the Hugging Face
cards/discussions for `Qwen/Qwen4-35B-A3B` and `thinkingmachines/Inkling-2-Mini`,
the Qwen4/SGLang·vLLM recipes, the Inkling chat template and NVIDIA NIM page, and
this box's local tokenizer/config and the Strata serve server/config.

## Qwen4-35B-A3B (the workhorse)

- **What:** 35B total / 3B active MoE, image-text-to-text, Apache-2.0, served as
  `qwen4-35b-a3b` with official built-in tools. Local config:
  `Qwen4MoeForCausalLM`, `model_type qwen4_moe_text`,
  `max_position_embeddings 1,048,576`. This box's paths:
  - `models/qwen4-35b-iq4xs/UD-IQ4_XS/…-0000{1,2}-of-00002.gguf` (~30 G) —
    Atomic 512k default (`opt/engines/atomic-engine/strata-iq4xs-512k.json`,
    `strata-poly`, cuda, 17 threads, `--max-context 524288`).
  - `models/qwen4-basalt` (NVFP4 `.basalt`, ~33 G) — Basalt cold prefill / long
    prompts (Basalt 256k impossible, closed; use ≤ ~257k).
  - `models/qwen4-35b/…-UD-IQ2_XXS.colibri` (~23 G) — context/session tests only
    (the weakest quant; long thinking/loops and CJK bleed are worse here).
- **Thinking:** ON by default. For tool-only / low-latency requests, disable with
  `chat_template_kwargs: {enable_thinking: false}`. Keep it on for defect analysis
  and multi-step coding; cap it with the server's thinking budget/effort when a
  run loops (a known failure mode: "for long thinking or loops, try better quality
  quants").
- **Sampling (Qwen3.5 recipe; same family):** deterministic tool work
  `temperature 0.7, top_p 0.8`; creative `1.0, top_p 0.95`; `presence_penalty 1.5`,
  `top_k 20`; `max_tokens` 32768 (normal) / 81920 (long). The Strata server maps
  these (temperature/top_p/top_k/min_p/penalties/seed; greedy default; `0` = greedy
  and is not forwarded).
- **Tool calling:** built-in tools; the server picks the parser for the template
  (`parser_for_template`) and has tool-call recovery/undeclared-tool settings.
  vLLM/SGLang recipes use `--tool-call-parser qwen3_coder` + `--enable-auto-tool-choice`
  (our Strata server handles this in-process).
- **Caveats:** CJK bleed (English/Chinese words mixed into Japanese/Chinese answers)
  — reproduced across GPUs/engines/quants; the community `kataguru/
  Qwen4-35B-A3B-No-CJK-Bleed` variant (Apache-2.0) is the fix for BF16/GGUF/FP8/
  AWQ; better quants also reduce it. Long thinking/loops — better quants (IQ4_XS/
  NVFP4) or effort caps. 1M context needs KV q4_0 (~44.5 GiB on a 48 GB card) or
  q8_0 with spill; our 512k uses q4_0 KV in RAM (the prior 512k runs).
- **Template:** the local `tokenizer_config.json` carries a Qwen4 Jinja template
  (compatibility renderer; for exact token ids use the tokenizer's
  `apply_chat_template(tokenize=True)`). It supports the thinking/tool conventions
  above.

## Inkling-2-Mini (the worker)

- **What:** 26B total / 5B active VLM, 1M context, Apache-2.0 (Thinking Machines
  Lab). Local packs: `models/basalt/Inkling-2-Mini-NVFP4-MX8.basalt`,
  `models/strata/Inkling-2-Mini-SQ-15.strata`, `models/inkling-2-mini` (~8.8 G,
  the 8085 worker/quant).
- **Reasoning:** set by `reasoning_effort` (`low`/`high`) in
  `chat_template_kwargs`. **`enable_thinking` has no effect on this model** (NIM
  docs) — don't rely on it. Use `low` for scoped edits/speed, `high` for defect
  analysis. The template emits a "Thinking effort level" token and tool calls in
  `invoke_tool_json` format.
- **Template:** `chat_template.jinja` (role tokens `<|message_user|>` etc.,
  thinking-effort macro, tool invokes). Serve via SGLang/NIM; the Strata server
  exposes reasoning effort/effort position and the template parser.
- **Use:** worker/scoped edits (low effort) and defect analysis (high effort); not
  the default serving model (Atomic IQ4_XS is).

## Engine usage (Strata serve on 8084/8085)

- 8084: Atomic IQ4_XS 512k (`strata-iq4xs-512k.json`) — default for the personal
  API and swarm workers (long context, agentic). 8085: Inkling (start on demand).
- OpenAI-compatible chat completions. Exact keys: top-level `reasoning_effort`
  (Qwen4: `off|low|high|xhigh`; Inkling: `low|high`) and/or
  `chat_template_kwargs.reasoning_effort` / `enable_thinking`; the server falls
  back to the config's `reasoning_effort` for requests that name none (Qwen4: the
  launcher effort via `qwen4_kind.effort_default`; Inkling: its own default).
  `effort_position` is `start` (default) or `end` (needs engine ≥ 0.1.39 /
  `--tail-role-token`; puts a non-default level right before the answer). Tool
  calls: `parser_for_template` + `tool_call_recovery` (default on) and
  `declared_only`. Sampling: temperature/top_p/top_k/min_p/penalties/seed (greedy
  default; `0` = greedy, not forwarded). `HOLD_KEY` is server-internal — never
  send it. `cache_prompt`/prompt reuse (the pinned-prefix question is still open
  for Strata; the known-good config has no `--prompt-cache`). The 512k config does
  not set `reasoning_effort`, so the launcher default applies — set it in the
  config or per request to pick the default thinking level.
- Concurrency 2–3 (one slot; prefill serializes). Never default to llama.cpp.
  Basalt NVFP4 for cold-prefill/long-prompt throughput; seppia last.

## SoloSpec self-drafting (NVIDIA, 2026-12-15) — relevance/gap

NVIDIA's SoloSpec makes a frozen AR model draft a block with a small LoRA on
(bidirectional, one forward pass) and verify it with the LoRA off (causal),
sharing one KV cache; lossless. LoRA 92M-402M; up to 3.7x AR / 1.5x DFlash at
batch 1, 1.3-2.3x tokens accepted vs the fastest drafters, up to 19x fewer
drafter params. Released adapters: Qwen3.8-27B, DiffusionGemma 26B-A4B, Nemotron
3.5 Lightning 30B-A3B; Qwen3.6-35B-A3B, Qwen3.5-9B, Qwen3-8B, Gemma-4, Nemotron
3.5 Super VL, and Inkling-2-Mini (171M two-pass) are "coming soon". Inference:
SGLang, vLLM (Nemotron), a PyTorch reference decoder, and NVIDIA ModelOpt
(PR #3712).

Model zoo (LoRA params / status): Qwen3.8-27B two-pass 92M released, one-pass
402M code-only; Qwen3.6-35B-A3B 260M evaluated (coming soon); Qwen3-8B 123M,
Qwen3.5-9B 33.6M, Gemma-4-31B/26B-A4B, Nemotron-3.5-Super-VL-120B-A12B 818M
evaluated (coming soon); DiffusionGemma-26B-A4B 368M and Nemotron-3.5-Lightning-
30B-A3B 293M released; Inkling-2-Mini 171M evaluated (coming soon; looped MoE).
Serving: SGLang (Qwen3.8 two-pass/one-pass, DiffusionGemma), vLLM (Nemotron
Lightning), PyTorch reference (Qwen3.8/Qwen3-8B training), and the 12-part
ModelOpt recipe series (mode config, draft pass, objective, trainer, Qwen3/
Qwen3.5/Qwen3.5-MoE/Gemma-4 support, tree decoding, re-scorer). NVIDIA's
"agent handoff" docs (BEST_PRACTICES, SGLANG, VLLM) are the integration contract
for adding it to an engine.

Our gap: our serving engine is the custom Strata/Atomic stack, which has no
released SoloSpec path — the released serving engines are SGLang/vLLM (ruled out
on the 8GB 5050 per prior work), and the ModelOpt work is training/eval (PyTorch
reference), not our engine. A Strata port (LoRA toggle/draft-verify/shared KV/
LiteTree acceptance) is a large engine task, not a 210 s one. Our Qwen4-35B-A3B
is not in the adapter list (Qwen3.6-35B-A3B is the close cousin, coming soon),
and Inkling-2-Mini's 171M adapter is evaluated/coming soon — our worker's model.
So: track the Inkling-2-Mini and Qwen3.6-35B-A3B adapters; only pursue a Strata
port if we want self-draft on 8084/8085, and treat it as its own engine task.

### Strata feasibility spike (2026-12-16)

Inspected the serving engine (`src/brain/strata-vk/terminal/serve`):
- It already runs speculative decoding with an external drafter: an MTP sidecar
  (`qwen4_mtp` / `--mtp <MTP.strata> --spec N`) for Qwen4-35B-A3B and Ling-3.2-Air,
  and a DFlash 2 drafter (`dflash2.safetensors`, engine INFO "dspark") for
  Inkling-2-Mini. The verify/accept, slot-prefix and batching machinery exist
  (`test_drafting_retry`, `test_inkling_draft_veto_line`, `test_web_speculation`).
- It has **no LoRA support** (no "lora" in the engine) and **no bidirectional
  mask-token draft** — SoloSpec's new pieces are: load/toggle a LoRA per step,
  and a draft pass that runs the block bidirectionally with mask tokens.
- The verify/accept core is reusable; the new work is LoRA inference/toggle plus
  a mask-token bidirectional drafter (or wiring the SoloSpec PyTorch/SGLang
  drafter as a sidecar), plus the request-control restrictions SoloSpec imposes
  (rejects logit_bias / min_new_tokens / nonzero penalties / repetition_penalty /
  grammars; Qwen two-pass wants min_p=0, top_k 1-64).
Verdict: a real engine feature (LoRA + new drafter mode), not a 210 s task.
Inkling already drafts with DFlash 2, so a SoloSpec 171M LoRA would replace/augment
that drafter; confirmed, 8084's Qwen4-35B-A3B config has no draft keys and there
are no Qwen4 MTP/DFlash2 sidecar weights (only TensorFold harness code), so 8084
runs pure AR. TensorFold does ship a Qwen3.6-35B-A3B MLX 4-bit MTP sidecar
(`TensorFold/Qwen3.6-35B-A3B-MLX-4bit-MTP`, 0.5 GB, HF) but that is a different
checkpoint, and the Qwen4 DFlash2 harness expects a draft head that is not
present — so no Qwen4 drafting weights to export from what is here. The
adapters for our exact models are coming soon (Inkling-2-Mini 171M,
Qwen3.6-35B-A3B 260M); Qwen4-35B-A3B itself is not listed. Track the adapters;
port only if we want self-draft on 8084/8085 as a dedicated engine project.

## Packs and engines (formats/versions)

- Strata 0.2.26+: reads `.strata` packs plus a `.gguf` lookup table (Compact/
  Balanced/Ultra, 23–39.6 GB); serve via `serve/server.py --engine strata
  --config <model>.json`. Our 8084 uses the IQ4_XS GGUF shards with the Strata
  engine (`strata-iq4xs-512k.json`); `models/strata/Inkling-2-Mini-SQ-15.strata`
  is a `.strata` pack.
- Basalt 0.7.x (a Strata fork for Blackwell sm_120/CUDA 13): `.basalt` only — one
  self-contained file (weights, tokenizer, MTP drafter, expert profile, vision
  projector); NVFP4 34.4 GB or MXFP8 61.9 GB; format v2, and a v2 engine refuses
  v1 packs ("basalt version 1, this build reads version 2") — pin the engine to
  the pack format. Serve: `basalt serve --config basalt_config.json` (port 8080),
  config blocks `models` (pack, GPUs, KV format, context), `engine` (resident
  experts, worker pool, speculative window, reserves), `server`.
- Inkling packs: `jesdga/Inkling-2-Mini-Basalt` (.basalt) and
  `strata-engine/Inkling-2-Mini-Strata` (SQ-20, .strata); export the chat template
  (`strata-inkling --export-tokenizer`) and build the serve tokenizer dir with
  `tools/inkling_tokenizer.py --hf-json tokenizer.json --template
  chat_template.jinja --out <dir>`.
- Local: `models/qwen4-basalt` NVFP4 `.basalt` (Basalt 0.7.3),
  `models/strata` SQ-15 `.strata` (Strata), the IQ4_XS GGUF shards for the Strata
  512k config. The 8084 config points at the GGUF shards + the Strata engine, not
  a `.strata` pack — that is the supported GGUF+lookup path.

## Swarm template

`tools/swarm_worktrees.py` now prepends a **MODEL USAGE** block per model from
`tools/swarm_prompt.py` (Qwen4: thinking on/off, sampling, caveats; Inkling:
reasoning_effort, no enable_thinking, tool format), gated by
`tools/test_swarm_prompt.py` (`SWARM_PROMPT_OK`). Task prompts stay model-agnostic;
the runner supplies the usage. See `docs/PERSONAL-API.md` → Swarm dev workflow.
