#!/usr/bin/env python3
"""Long-context test: fresh prefill, refire (cache), branch (partial prefix).

Usage: engine_ctx_test.py <base_url> <tag> <target_tokens> [gen] [--model NAME]
Prompt = UNIT repeated (~33.07 tok/UNIT), then: fresh, same prompt again, shared prefix + unique tail.
Appends a row to docs/bench-results/harness.jsonl.
"""
import argparse, json, os, sys, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import engine_harness as H

# Tokens per H.UNIT repetition. ESTIMATE ONLY: this figure sizes the prompt
# until the engine reports prompt_tokens; once the engine reports real
# prompt_tokens, that count supersedes this estimate.
TOK_PER_UNIT_EST = H.TOK_PER_UNIT_EST

ap = argparse.ArgumentParser(description="Long-context fresh/refire/branch test")
ap.add_argument("base_url")
ap.add_argument("tag")
ap.add_argument("target_tokens", type=int)
ap.add_argument("gen", nargs="?", type=int, default=16)
ap.add_argument("--model", default="qwen4-35b-a3b")
ap.add_argument("--json", action="store_true", help="print the row as a single-line JSON object")
ap.add_argument("--ttft", action="store_true", help="also measure time to first streamed token for the first turn")
ap.add_argument("--terse", action="store_true", help="suppress the pretty-printed row; --json still prints the single-line JSON")
a = ap.parse_args()
base, tag, target, gen, model = a.base_url, a.tag, a.target_tokens, a.gen, a.model

reps = max(1, round(target / TOK_PER_UNIT_EST))
prompt = H.UNIT * reps + "\nReply with one word: OK"

def run(p, gt):
    t0 = time.time(); r = H.ask(base, model, p, max_tokens=gt); dt = time.time() - t0
    return {"elapsed_s": round(dt, 2), "prompt_tokens": r.get("prompt_tokens"),
            "completion_tokens": r.get("completion_tokens"), "cached_tokens": r.get("cached_tokens", 0),
            "ok": r.get("ok"), "error": r.get("error")}

fresh = run(prompt, gen)
if a.ttft:
    tt = H.ttft_stream(base, model, prompt)
    fresh["ttft_s"] = round(tt["ttft_s"], 3) if tt.get("ok") else None
    if not tt.get("ok"):
        fresh["ttft_error"] = tt.get("error")
refire = run(prompt, gen)
branch = run(prompt + " (branch id 0)", gen)
row = {"ts": time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime()), "engine_tag": tag, "base_url": base,
       "model": model, "tests": {"fresh": fresh, "refire": refire, "branch": branch,
       "prompt_reps": reps}}
for k in ("fresh", "refire", "branch"):
    t = row["tests"][k]
    # Skip the arithmetic when the request failed (ok=False) or the engine
    # reported no usage (prompt_tokens/cached_tokens is None): subtracting
    # None would raise TypeError. The row is still written with ok=False.
    if t.get("ok") and t.get("prompt_tokens") is not None and t.get("cached_tokens") is not None:
        t["prefill_tok_s"] = round((t["prompt_tokens"] - t["cached_tokens"]) / t["elapsed_s"], 1) if t["elapsed_s"] else None
    else:
        t["prefill_tok_s"] = None
out = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "docs", "bench-results", "harness.jsonl")
os.makedirs(os.path.dirname(out), exist_ok=True)
with open(out, "a") as f: f.write(json.dumps(row) + "\n")
if not a.terse:
    print(json.dumps(row, indent=1))
if a.json:
    print(json.dumps(row))