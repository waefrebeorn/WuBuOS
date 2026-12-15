#!/usr/bin/env python3
"""Max-swarm sweep v2: cached-prefix decode throughput and shared-prefix branch sweep.

Usage: swarm_sweep2.py <port> <mode:cached|branch> [prompt_repeats] [concs] [rounds] [gen]
cached : identical prompt (fully cached) -> queueing/decode at high concurrency
branch : shared prompt + unique tail per request -> partial-prefix reuse under concurrency
Appends to docs/bench-results/swarm-sweep.jsonl.
"""
import concurrent.futures as cf, json, os, sys, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import engine_harness as H

port = int(sys.argv[1]); mode = sys.argv[2]
reps = int(sys.argv[3]) if len(sys.argv) > 3 else 200
concs = [int(x) for x in (sys.argv[4].split(",") if len(sys.argv) > 4 else ["1", "4", "8", "16"])]
rounds = int(sys.argv[5]) if len(sys.argv) > 5 else 1
gen = int(sys.argv[6]) if len(sys.argv) > 6 else 256
model = "qwen4-35b-a3b"
base = H.UNIT * reps + "\nReply with one word: OK"
out = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "docs", "bench-results", "swarm-sweep.jsonl")

def one(i):
    p = base if mode == "cached" else base + f" (branch id {i})"
    t0 = time.time()
    r = H.ask(f"http://127.0.0.1:{port}/v1", model, p, max_tokens=gen)
    dt = time.time() - t0
    return {"i": i, "elapsed_s": round(dt, 3), "prompt_tokens": r.get("prompt_tokens"),
            "completion_tokens": r.get("completion_tokens"), "cached_tokens": r.get("cached_tokens", 0),
            "error": r.get("error")}

rows = []
for c in concs:
    for rd in range(rounds):
        t0 = time.time()
        with cf.ThreadPoolExecutor(max_workers=c) as ex:
            res = list(ex.map(one, range(c)))
        wall = time.time() - t0
        ptok = sum(r["prompt_tokens"] or 0 for r in res)
        ctok = sum(r["completion_tokens"] or 0 for r in res)
        cached = sum(r["cached_tokens"] or 0 for r in res)
        row = {"ts": time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime()), "port": port, "mode": mode,
               "concurrency": c, "round": rd, "wall_s": round(wall, 3), "prompt_tokens": ptok,
               "completion_tokens": ctok, "cached_tokens": cached,
               "aggregate_tok_s": round(ctok / wall, 1),
               "prefill_tok_s": round((ptok - cached) / max(1e-9, wall), 1),
               "ttft_min": min(r["elapsed_s"] for r in res), "ttft_max": max(r["elapsed_s"] for r in res),
               "errors": sum(1 for r in res if r.get("error"))}
        rows.append(row); print(json.dumps(row), flush=True)

with open(out, "a") as f:
    for r in rows: f.write(json.dumps(r) + "\n")
print("rows", len(rows))
