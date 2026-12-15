#!/usr/bin/env bash
# llama_server_qwen4_api.sh - personal API for Qwen4-35B-A3B on the 8 GB RTX 5050 (93 GB RAM).
# 512k context claim: -c 524288, q4_0 KV kept in host RAM (-nkvo 1), MoE experts on CPU with a
# GPU expert cache (--moe-cache-mib), prompt cache + KV reuse for swarming refires.
#
# Usage: llama_server_qwen4_api.sh [port] [ctx] [moe_cache_mib] [cpu_share]
set -euo pipefail
M1="$HOME/models/qwen4-35b/Qwen4-35B-A3B-UD-IQ2_XXS-00001-of-00002.gguf"
PORT="${1:-8080}"; CTX="${2:-524288}"; MOE_MIB="${3:-3072}"; SHARE="${4:-0.5}"
exec "$HOME/opt/llama.cpp/build-cuda/bin/llama-server" \
  -m "$M1" -ngl 99 -ncmoe 40 -t 20 -fa on \
  -ctk q4_0 -ctv q4_0 -nkvo \
  -c "$CTX" \
  --moe-cache-mib "$MOE_MIB" --moe-cache-cpu-share "$SHARE" \
  --cache-prompt --cache-reuse 256 --kv-unified \
  --ctx-checkpoints 64 --checkpoint-min-step 4096 \
  --host 127.0.0.1 --port "$PORT" --alias qwen4-35b-a3b
