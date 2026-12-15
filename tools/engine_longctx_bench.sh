#!/usr/bin/env bash
# engine_longctx_bench.sh - long-context engine assessment for the personal API box (Qwen4-35B-A3B, 8 GB RTX 5050, 93 GB RAM).
# Engines: llama.cpp (CUDA / Vulkan builds) and strata (CUDA). Focus: 128k context (swarming/compaction),
# plus 512k configuration checks. Cache refire = repeated request with shared prefix (llama-server --cache-reuse,
# strata --conversation-cache* / --prompt-cache).
#
# Usage: engine_longctx_bench.sh [--json] [--terse] <llama-bench|strata> <ctx> [depth] [gen]
# --json: print a single-line JSON summary object to stdout (same data as the normal output); default output unchanged.
# --terse: suppress progress output (tee/echo) while keeping --json intact; default output unchanged.
# Results append to ~/wubuos/docs/bench-results/longctx-runs.jsonl (one JSON line per run).
set -uo pipefail
M1="$HOME/models/qwen4-35b/Qwen4-35B-A3B-UD-IQ2_XXS-00001-of-00002.gguf"
M2="$HOME/models/qwen4-35b/Qwen4-35B-A3B-UD-IQ2_XXS-00002-of-00002.gguf"
LC="$HOME/opt/llama.cpp"
OUT="$HOME/wubuos/docs/bench-results/longctx-runs.jsonl"
mkdir -p "$(dirname "$OUT")"
JSON_MODE=0; TERSE=0; POS=()
export TERSE
for a in "$@"; do
  if [ "$a" = "--json" ]; then JSON_MODE=1;
  elif [ "$a" = "--terse" ]; then TERSE=1;
  else POS+=("$a"); fi
done
ENG="${POS[0]:-llama-bench}"; CTX="${POS[1]:-131072}"; DEPTH="${POS[2]:-0}"; GEN="${POS[3]:-32}"

ts() { date -u +%Y-%m-%dT%H:%M:%SZ; }

case "$ENG" in
  llama-bench)
    # -ncmoe 40 keeps all routed experts on the CPU (21.8 GB model, 8 GB VRAM: dense layers on GPU only).
    # KV in q4_0 + flash-attn: ~10.5 GiB at 512k, ~2.6 GiB at 128k. -nkvo 1 keeps KV in system RAM.
    BIN="$LC/build-cuda/bin/llama-bench"; [ "${LLAMA_BUILD:-cuda}" = vulkan ] && BIN="$LC/build-vk/bin/llama-bench"
    if [ "$JSON_MODE" = 1 ] || [ "$TERSE" = 1 ]; then
      "$BIN" -m "$M1" -ngl 99 -ncmoe 40 -t 20 -r 1 -fa on -ctk q4_0 -ctv q4_0 -nkvo 1 \
             -p "$CTX" -d "$DEPTH" -n "$GEN" -o json 2>/tmp/lbench.err > /tmp/lbench.out
    else
      "$BIN" -m "$M1" -ngl 99 -ncmoe 40 -t 20 -r 1 -fa on -ctk q4_0 -ctv q4_0 -nkvo 1 \
             -p "$CTX" -d "$DEPTH" -n "$GEN" -o json 2>/tmp/lbench.err | tee /tmp/lbench.out
    fi
    python3 - "$OUT" "$(ts)" "$CTX" "$DEPTH" "$GEN" "$JSON_MODE" <<'PY'
import json,sys,os
out,ts,ctx,depth,gen,json_mode=sys.argv[1:7]
json_mode = json_mode == "1"
engine="llama.cpp-"+("vulkan" if os.environ.get("LLAMA_BUILD")=="vulkan" else "cuda")
try:
    d=json.load(open('/tmp/lbench.out'))
except Exception as e:
    if json_mode:
        print(json.dumps({"ts":ts,"engine":engine,"ctx":int(ctx),"depth":int(depth),"n_gen":int(gen),"error":str(e)}))
    elif os.environ.get("TERSE") != "1":
        print('no json:',e)
    sys.exit(0)
rec={"ts":ts,"engine":engine,"ctx":int(ctx),"depth":int(depth),"n_gen":int(gen),"runs":d}
open(out,'a').write(json.dumps(rec)+"\n")
if json_mode:
    summary=dict(rec); summary["appended"]=out
    print(json.dumps(summary))
elif os.environ.get("TERSE") != "1":
    print("appended",out)
PY
    ;;
  strata)
    # strata generate: prefill chunk + decode via --max-context; kv q4_0 for 512k; ple shard required.
    # tokens-file: deterministic comma list of length $CTX (ids < 200000).
    TF="/tmp/strata_tokens_${CTX}.txt"
    [ -s "$TF" ] || python3 -c "print(' '.join(str((i*7919)%150000+i%1000) for i in range($CTX)))" > "$TF"
    ~/drv621/cudabuild/strata generate --pack ~/drv621/strata-pack-qwen4 --tokens-file "$TF" \
        --ple-gguf "$M2" --native --max-context "$CTX" --kv q4_0 --kv-resident 20480 --kv-grow \
        --prefill 2048 --spec 2 --max-new "$GEN" > /tmp/strata.out 2>/tmp/strata.err
    tail -6 /tmp/strata.out >> "$OUT.strata.txt"
    if [ "$JSON_MODE" = 1 ]; then
      python3 - "$(ts)" "$CTX" "$DEPTH" "$GEN" <<'PY'
import json,sys
ts,ctx,depth,gen=sys.argv[1:5]
print(json.dumps({"ts":ts,"engine":"strata","ctx":int(ctx),"depth":int(depth),"n_gen":int(gen),
                  "status":"done","stdout":"/tmp/strata.out",
                  "message":"strata done (see /tmp/strata.out)"}))
PY
    elif [ "$TERSE" = 0 ]; then
      echo "strata done (see /tmp/strata.out)"
    fi
    ;;
  *)
    if [ "$JSON_MODE" = 1 ]; then
      python3 -c 'import json,sys; print(json.dumps({"error":"unknown engine "+sys.argv[1]}))' "$ENG"
    elif [ "$TERSE" = 0 ]; then
      echo "unknown engine $ENG"
    fi
    exit 2;;
esac
