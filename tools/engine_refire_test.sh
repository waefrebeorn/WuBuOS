#!/usr/bin/env bash
# engine_refire_test.sh - prompt-cache refire benchmark against a llama.cpp-compatible server.
# Simulates agentic swarming: requests share a long prefix (128k tokens by default); the first
# pays full prefill, later ones should reuse the cached KV (TTFT collapse). Last request branches
# off the shared prefix with a different tail.
#
# Usage: engine_refire_test.sh [port] [prefix_tokens] [tail_tokens] [n_gen]
# Assumes llama-server is already listening on 127.0.0.1:$port.
set -uo pipefail
PORT="${1:-18080}"; PREF="${2:-131072}"; TAIL="${3:-512}"; NGEN="${4:-8}"
URL="http://127.0.0.1:$PORT"
TMP=$(mktemp -d); trap 'rm -rf "$TMP"' EXIT

/usr/bin/python3 - "$PREF" "$TAIL" "$NGEN" "$TMP" <<'PY'
import json,sys,os
pref=int(sys.argv[1]); tail=int(sys.argv[2]); ngen=int(sys.argv[3]); tmp=sys.argv[4]
p=[(i*7919)%150000 for i in range(pref)]
t1=[(i*104729)%150000+7 for i in range(tail)]
t2=[(i*15485863)%150000+11 for i in range(tail)]
def body(ids): return json.dumps({"prompt":ids,"n_predict":ngen,"cache_prompt":True,"temperature":0})
for name, ids in (("first",p+t1),("repeat",p+t1),("branch",p+t2)):
    open(os.path.join(tmp,name+".req"),"w").write(body(ids))
PY

for name in first repeat branch; do
  echo "--- $name"
  curl -s "$URL/completion" -H 'Content-Type: application/json' --data-binary @"$TMP/$name.req" > "$TMP/$name.json"
  /usr/bin/python3 - "$TMP/$name.json" "$name" <<'PY'
import json,sys
try:
    d=json.load(open(sys.argv[1]))
except Exception as e:
    print(sys.argv[2], "parse error", e, open(sys.argv[1]).read()[:200]); sys.exit(0)
t=d.get('timings',{})
print("%-8s prompt_n=%s prompt_ms=%.1f prompt_tps=%.1f predicted_n=%s predicted_tps=%.2f" % (
  sys.argv[2], t.get('prompt_n'), t.get('prompt_ms',0), t.get('prompt_per_second') or 0,
  t.get('predicted_n'), t.get('predicted_per_second') or 0))
PY
done
