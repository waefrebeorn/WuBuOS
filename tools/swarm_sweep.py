#!/usr/bin/env python3
"""Max-swarm sweep: N concurrent requests over a shared prompt, Atomic/Strata HTTP server.

Usage: swarm_sweep.py <port> [prefix_unit_repeats] [concurrency list] [rounds] [completion_tokens]
Appends one JSONL row per (concurrency, round) to docs/bench-results/swarm-sweep.jsonl.
"""
import concurrent.futures as cf, json, os, sys, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import engine_harness as H

port = int(sys.argv[1]) if len(sys.argv) > 1 else 8080
reps = int(sys.argv[2]) if len(sys.argv) > 2 else 200
concs = [int(x) for x in (sys.argv[3].split(",") if len(sys.argv) > 3 else ["1", "2", "4", "8", "12", "16"])]
rounds = int(sys.argv[4]) if len(sys.argv) > 4 else 2
gen = int(sys.argv[5]) if len(sys.argv) > 5 else 32
model = "qwen4-35b-a3b"
prompt = H.UNIT * reps + "\nReply with one word: OK"
out = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "docs", "bench-results", "swarm-sweep.jsonl")

def one(i):
    t0 = time.time()
    r = H.ask(f"http://127.0.0.1:{port}/v1", model, prompt, max_tokens=gen)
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
        row = {"ts": time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime()), "port": port, "concurrency": c,
               "round": rd, "wall_s": round(wall, 3), "prompt_tokens": ptok, "completion_tokens": ctok,
               "cached_tokens": cached, "aggregate_tok_s": round(ctok / wall, 1),
               "mean_s": round(wall / c, 3),
               "ttft_min": min(r["elapsed_s"] for r in res), "ttft_max": max(r["elapsed_s"] for r in res),
               "errors": sum(1 for r in res if r.get("error"))}
        rows.append(row)
        print(json.dumps(row), flush=True)

with open(out, "a") as f:
    for r in rows:
        f.write(json.dumps(r) + "\n")
print("rows", len(rows), "->", out)
