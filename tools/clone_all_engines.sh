#!/usr/bin/env bash
# clone_all_engines.sh - mirror the 2026 engine sweep source into ~/opt/engines/ for study + build.
# Shallow (--depth 1) full source trees; writes MANIFEST.tsv (repo, commit, MB).
set -uo pipefail
ROOT="$HOME/opt/engines"; mkdir -p "$ROOT"; cd "$ROOT"
REPOS=(
  # Tier A - 8 GB / Qwen4-35B-A3B targets
  Niko1221/Strata simplexai-labs/PolyStrata jesdga95/basalt sfumato-ai/seppia lyogavin/airllm
  AtomicBot-ai/atomic-engine
  # Tier B - strong engines / long-context / agents
  JustVugg/colibri antirez/ds4 magnitudedev/magnitude Luce-Org/lucebox kvcache-ai/ktransformers
  vllm-project/vllm sgl-project/sglang ashhart/TensorFold EricLBuehler/mistral.rs
  rednote-machine-learning/RedKnot lightseekorg/tokenspeed pegainfer-project/pegainfer
  trymirai/uzu opensetlabs/openset-llm alibaba/MNN jundot/omlx warpfront/hipfire kazuho/citron
  Michael-A-Kuykendall/shimmy elouardighi/titan-layer liuzl/qwen4-lab
  AtomicBot-ai/Atomic-Chat AtomicBot-ai/atomic-chat-core
  leinasi2014/170hx-seppia-mflashkv-qwen4 Travellerr0x/qwen4-35b-8gb-vram
  # kernel / infra layer
  flashinfer-ai/flashinfer mit-han-lab/omniserve NVIDIA/TensorRT-LLM deepseek-ai/DeepInfer
  turboderp-org/exllamav3 xlite-dev/Awesome-LLM-Inference microsoft/LLMLingua
  # forks / references seen in hops
  AtomicBot-ai/atomic-llama-cpp-turboquant PrismML-Eng/llama.cpp
)
for r in "${REPOS[@]}"; do
  d="$ROOT/${r##*/}"
  if [ -d "$d/.git" ]; then echo "have  $r"; continue; fi
  if [ -e "$d" ]; then d="$ROOT/$(echo "$r" | tr '/' '_')"; fi
  echo "clone $r"
  if timeout 300 git clone -q --depth 1 "https://github.com/$r" "$d" 2>/tmp/clone_$$.err; then
    :
  else
    echo "FAIL  $r: $(tail -1 /tmp/clone_$$.err 2>/dev/null)"
  fi
done
# manifest
{
  printf "repo\tcommit\tMB\tpath\n"
  for g in "$ROOT"/*/.git; do
    p="${g%/.git}"; n="$(basename "$p")"
    c="$(git -C "$p" rev-parse --short HEAD 2>/dev/null)"
    s="$(du -sm "$p" 2>/dev/null | cut -f1)"
    printf "%s\t%s\t%s\t%s\n" "$n" "$c" "$s" "$p"
  done
} > "$ROOT/MANIFEST.tsv"
echo "TOTAL_REPOS=$(($(wc -l < "$ROOT/MANIFEST.tsv")-1)) TOTAL_MB=$(du -sm "$ROOT" | cut -f1)"
