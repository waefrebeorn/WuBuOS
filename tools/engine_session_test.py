#!/usr/bin/env python3
"""Basalt conversation-cache test: same session_id vs new session for a branch.

Usage: engine_session_test.py <base_url> <tag> <target_tokens> [gen] [--json]
Sends: fresh (session S), branch with same session S, branch with a new session N.
Appends a row to docs/bench-results/harness.jsonl.
"""
import json, os, sys, time, uuid, urllib.request
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import engine_harness as H

args = sys.argv[1:]
json_out = "--json" in args
quiet = "--quiet" in args or "--terse" in args
ttft = "--ttft" in args
args = [a for a in args if a not in ("--json", "--quiet", "--terse", "--ttft")]
base, tag, target = args[0], args[1], int(args[2])
gen = int(args[3]) if len(args) > 3 else 16
base = base.rstrip("/")  # (a) avoid a doubled slash when base ends with '/'
reps = max(1, round(target / 33.07))
prompt = H.UNIT * reps + "\nReply with one word: OK"

def ask(p, sid):
    body = json.dumps({"model": "qwen4-35b-a3b", "messages": [{"role": "user", "content": p}],
                      "max_tokens": gen, "session_id": sid}).encode()
    req = urllib.request.Request(base + "/chat/completions", data=body,
                                headers={"Content-Type": "application/json"})
    t0 = time.time()
    try:
        with urllib.request.urlopen(req, timeout=600) as r:
            d = json.load(r)
    except Exception as e:  # (b) never raise; record the failure as a row instead
        return {"ok": False, "elapsed_s": round(time.time() - t0, 2),
                "prompt_tokens": 0, "completion_tokens": 0, "cached_tokens": 0,
                "content": "", "error": f"{type(e).__name__}: {e}"}
    dt = time.time() - t0
    u = d.get("usage") or {}  # (d) missing usage -> zeros
    choices = d.get("choices") or []
    msg = (choices[0].get("message") or {}) if choices else {}
    content = msg.get("content") or ""  # (d) content None -> ""
    return {"ok": True, "elapsed_s": round(dt, 2),
            "prompt_tokens": u.get("prompt_tokens", 0),
            "completion_tokens": u.get("completion_tokens", 0),
            "cached_tokens": (u.get("prompt_tokens_details") or {}).get("cached_tokens") or 0,
            "content": content[:40]}

# (c) unique session IDs per run (time + uuid) so a second run is not
# contaminated by a persistent session cache on the server.
_run = f"{int(time.time())}-{uuid.uuid4().hex[:8]}"
S, N = f"session-test-{_run}-s", f"session-test-{_run}-n"
fresh = ask(prompt, S)
if ttft:
    tt = H.ttft_stream(base, "qwen4-35b-a3b", prompt, session=S)
    fresh["ttft_s"] = round(tt["ttft_s"], 3) if tt.get("ok") else None
    if not tt.get("ok"):
        fresh["ttft_error"] = tt.get("error")
branch_same = ask(prompt + " (branch id 0)", S)
branch_new = ask(prompt + " (branch id 0)", N)
tests = {"fresh_session": fresh, "branch_same_session": branch_same,
         "branch_new_session": branch_new, "prompt_reps": reps}
for k in ("fresh_session", "branch_same_session", "branch_new_session"):
    t = tests[k]
    t["prefill_tok_s"] = round((t["prompt_tokens"] - t["cached_tokens"]) / t["elapsed_s"], 1) \
        if t.get("ok") and t["elapsed_s"] else None
row = {"ts": time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime()), "engine_tag": tag, "base_url": base,
       "model": "qwen4-35b-a3b",
       "ok": all(tests[k].get("ok") for k in
                 ("fresh_session", "branch_same_session", "branch_new_session")),
       "tests": tests}
out = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "docs", "bench-results", "harness.jsonl")
os.makedirs(os.path.dirname(out), exist_ok=True)  # (e) ensure the output dir exists
with open(out, "a") as f: f.write(json.dumps(row) + "\n")
if not quiet:
    print(json.dumps(row, indent=1))
if json_out:
    print(json.dumps(row))
