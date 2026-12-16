# Drafters survey (2026-12-16)

Every speculative-decoding drafter found by HuggingFace search (terms: mtp,
dflash, dflash2, draft, drafter, speculative, eagle, eagle3, medusa, lookahead,
solospec, self-spec) plus model-specific results for our models, checked against
what the local engines can actually load. Sizes are on-disk drafter weights
unless noted.

## Our models

| Drafter family | Repo(s) | Base | Format / size | Local engine fit |
|---|---|---|---|---|
| DFlash2 | RadixArk/Qwen4-35B-A3B-Dflash2, incoai/Qwen4-35B-A3B-DFlash2 | Qwen4-35B-A3B | safetensors ~790 MB | Strata Qwen4 path is **MTP only** (qwen4_kind.py); DFlash2 is Inkling-only (inkling_kind.py; server.py: "Qwen and every other engine: never"). TensorFold has qwen4_dflash2 harnesses -> use TensorFold, not Strata 8084, or port. |
| DFlash2 (GGUF) | gufo-org/Qwen4-35B-A3B-DFlash2-GGUF (BF16 801 MB / Q4_K_M 240 MB), anik-jha/...-16GB-DFlash-GGUF (helper BF16 801 MB + ngram table) | Qwen4-35B-A3B | GGUF | Same engine-fit caveat; GGUF drafter loading differs by engine. |
| SoloSpec | SharkQuant/Swift-Qwen4-35B-A3B-SoloSpec | Qwen4-35B-A3B | LoRA 520 MB + LiteTree heads 4.5 MB x2 + solospec_config | Needs the engine LoRA + LiteTree/SoloSpec port (not present). Community adapter, 2026-12-15. |
| MTP | mlx-community/Qwen4-35B-A3B-oQ4e/oQ6e/oQ8e-mtp, Jundot/...-oQ3h/oQ4h/oQ6h-mtp, ...-ngram-mtp | Qwen4-35B-A3B | full-model quant (35 GB), MLX/oQ | Not a small sidecar; Strata wants an MTP.strata sidecar, so these full models are not directly loadable as a drafter. |
| MTP (full model) | unsloth/Qwen3.6-35B-A3B-MTP-GGUF (many quants) | Qwen3.6-35B-A3B | GGUF full model | Different model; full weights, not a sidecar. |
| EAGLE3 | zenith1232/qwen36-eagle3-drafter-v5 (2 GB), Tengyunw/qwen3_30b_moe_eagle3, AngelSlim/Qwen3-*_eagle3 | Qwen3.6 / Qwen3 | safetensors ~2 GB / smaller | Qwen3.6 only; not Qwen4. |
| DFlash2 | incoai/Inkling-2-Mini-DFlash2 (+ sglang script) | Inkling-2-Mini | safetensors ~990 MB | **This is the 8085 drafter** — Inkling's engine path is DFlash2. |
| self-spec draft | tarat122/inkling-selfspec-p1-draft (61.8 MB adapter), tarat122/inkling-selfspec-kv-bridge | Inkling-2-Mini | LoRA/adapter 62 MB | Small Inkling draft adapter; usable via the SoloSpec/LoRA path or a drafter hook. |
| SoloSpec (NVIDIA) | nvidia/Qwen3.8-27B-SoloSpec, nvidia/diffusiongemma-26B-A4B-it-NVFP4-SoloSpec, nvidia/NVIDIA-Nemotron-3.5-Lightning-30B-A3B-SoloSpec | Qwen3.8 / DiffusionGemma / Nemotron | released adapters | Not our models. Inkling-2-Mini 171M / Qwen3.6-35B-A3B 260M still coming soon. |
| SoloSpec (community) | SharkQuant/Swift-Qwen4-35B-A3B-SoloSpec | Qwen4-35B-A3B | see above | The community Qwen4 SoloSpec adapter; needs the LoRA/LiteTree port. |
| EAGLE3 (general) | yuhuili/EAGLE3-* (Llama/Qwen2.5), lmsys/sglang-EAGLE3-*, nvidia/gpt-oss-120b-Eagle3-v3 | Llama / Qwen2.5 / gpt-oss | various | Not our models; reference only. |
| Medusa / lookahead | FasterDecoding/medusa-*, LBK95/Llama-2-*-Lookahead* | Vicuna/Mistral/Llama2 | various | Legacy; not our models. |

## Engine compatibility (checked in `src/brain/strata-vk/terminal/serve`)

- **Strata Qwen4-35B-A3B = MTP only.** `qwen4_kind.py` wires `qwen4_mtp` /
  `--mtp <MTP.strata> --spec N`; there is no DFlash2 path for Qwen4.
- **Strata DFlash2 = Inkling only.** `inkling_kind.py` says DFlash2 is "the one
  drafter" for Inkling; `server.py` comments "Qwen and every other engine: never"
  for the DSpark/DFlash slot-0 path. Hy4 mentions dflash2 as a Qwen-style option,
  but Qwen4 itself is MTP.
- So the RadixArk/incoai Qwen4 DFlash2 (790 MB) is real but **not loadable by
  Strata 8084**; TensorFold's qwen4_dflash2 harnesses are the engine that can use
  it. The Inkling DFlash2 (incoai 990 MB) is the working 8085 drafter.
- SoloSpec (any) needs LoRA loading/toggle + the mask-token/LiteTree draft + the
  request-control restrictions — the engine port from the earlier spike.

## Next steps

1. 8085 (Inkling): incoai/Inkling-2-Mini-DFlash2 is the drafter; bring 8085 up
   when the GPU is free (co-residency with 8084 is the blocker, not the drafter).
2. 8084 (Qwen4): TensorFold Qwen4 DFlash2 harness, or the SoloSpec LoRA/LiteTree
   port (community adapter SharkQuant/Swift exists); the MTP.strata sidecar would
   need a small head we don't have (the MLX/oQ repos are full models).
3. Track the NVIDIA SoloSpec Inkling-2-Mini 171M and Qwen3.6-35B-A3B 260M
   adapters (still coming soon) and any NVIDIA Qwen4-35B-A3B release.

## Verification run (2026-12-16, bounded window with 8084 stopped)

Basalt 0.7.3 Inkling-2-Mini 96k with `STRATA_INK_DFLASH2=/home/wubu/models/inkling-2-mini/drafter/dflash2.safetensors`
(551 MB) loaded in 16 s and the drafter ran: log `acc=36%` then `acc=68%`,
`tg=189 52.6t/s` for a 256-token generation (prefill included), `hit=74.8%`.
With 8084 up, the same config OOMs `loading the head` (32k/400MiB too), so the
Inkling DFlash2 path is verified but needs the GPU exclusive to 8084. 8084 was
restarted and is back to 200. The transient unit name (not a unit file) is why
`systemctl restart atomic-512k-restore51` initially said "not found" — it is
recreated with `systemd-run --user --unit=...`.
