#!/usr/bin/env python3
"""engine_harness.py - standardized agentic-serving benchmark for any OpenAI-compatible engine.

Runs the same suite against whatever serves on --base-url (default http://127.0.0.1:8084/v1):
  1. accuracy   : fixed greedy prompts (answers stored for cross-engine comparison; deterministic)
  2. short      : 512-token prompt, 64 decode  -> ttft, prefill tok/s, decode tok/s
  3. long       : ~20k-token prompt, 32 decode -> ttft, prefill tok/s, decode tok/s
  4. refire     : same 20k prompt twice          -> cached_tokens + second TTFT
  5. branch     : 20k shared prefix + 512 new    -> cached prefix reuse + new tail cost
  6. swarm      : 4 concurrent 4k prompts sharing a prefix -> wall time, ttft per request, tok/s
Writes one JSON summary per run to --out (jsonl).

Usage: engine_harness.py [--base-url URL] [--model NAME] [--out PATH] [--tag TAG] [--session ID]
"""
import argparse, json, time, urllib.request, urllib.error, concurrent.futures, datetime, os, sys

UNIT = ("The quick brown fox jumps over the lazy dog and keeps running through the meadow. "
        "In the quiet valley the river drew a slow silver line between the reeds. ")
ACC = [
    ("Reply with exactly: HARNESS OK", "HARNESS OK"),
    ("What is 17 + 25? Reply with only the number.", "42"),
    ("What is the capital of France? Reply with only the city name.", "Paris"),
    ("Write the reverse of the word 'straw'. Reply with only that word.", "warts"),
    ("How many letters are in the word 'seven'? Reply with only the number.", "5"),
]

DEFAULT_TIMEOUT = 900  # seconds: 524k prefill can exceed 10 min on 8 GB VRAM

def post(base, body, timeout=None):
    timeout = timeout or DEFAULT_TIMEOUT
    req = urllib.request.Request(base.rstrip("/") + "/chat/completions",
                                 data=json.dumps(body).encode(),
                                 headers={"Content-Type": "application/json"})
    t0 = time.time()
    try:
        r = json.loads(urllib.request.urlopen(req, timeout=timeout).read())
        return {"ok": True, "elapsed": time.time() - t0, "resp": r}
    except urllib.error.HTTPError as e:
        return {"ok": False, "elapsed": time.time() - t0, "error": f"HTTP {e.code}: {e.read()[:200].decode('utf-8', 'replace')}"}
    except Exception as e:
        return {"ok": False, "elapsed": time.time() - t0, "error": str(e)}

def ask(base, model, prompt, max_tokens=64, temperature=0.0, session=None, timeout=None):
    body = {"model": model, "messages": [{"role": "user", "content": prompt}],
            "max_tokens": max_tokens, "temperature": temperature}
    if session is not None:
        body["session_id"] = session  # per-conversation cache hint (e.g. Basalt)
    r = post(base, body, timeout=timeout)
    if not r["ok"]:
        return r
    resp = r["resp"]
    ch = (resp.get("choices") or [{}])[0]
    msg = ch.get("message") or {}
    u = resp.get("usage") or {}
    return {
        "ok": True, "elapsed": r["elapsed"],
        "content": (msg.get("content") or "").strip(),
        "reasoning": (msg.get("reasoning_content") or "")[:400],
        "prompt_tokens": u.get("prompt_tokens"),
        "completion_tokens": u.get("completion_tokens"),
        "cached_tokens": (u.get("prompt_tokens_details") or {}).get("cached_tokens") or 0,
        "finish": ch.get("finish_reason"),
    }

def summarize(label, r, prompt_tokens=None):
    if not r.get("ok"):
        return {"test": label, "ok": False, "error": r.get("error")}
    pt = r.get("prompt_tokens") or prompt_tokens or 0
    ct = r.get("completion_tokens") or 0
    e = r["elapsed"]
    return {"test": label, "ok": True, "elapsed_s": round(e, 2),
            "prompt_tokens": pt, "completion_tokens": ct, "cached_tokens": r.get("cached_tokens", 0),
            "prefill_tok_s": round((pt - r.get("cached_tokens", 0)) / e, 1) if e > 0 else None,
            "total_tok_s": round((pt + ct) / e, 1) if e > 0 else None}

def main():
    global DEFAULT_TIMEOUT
    ap = argparse.ArgumentParser()
    ap.add_argument("--base-url", default="http://127.0.0.1:8084/v1")
    ap.add_argument("--model", default="qwen4-35b-a3b")
    ap.add_argument("--out", default=os.path.expanduser("~/wubuos/docs/bench-results/harness.jsonl"))
    ap.add_argument("--tag", default="engine")
    ap.add_argument("--session", default=None,
                    help="session ID sent as extra body field 'session_id' (per-conversation caches, e.g. Basalt)")
    ap.add_argument("--long-chars", type=int, default=20000 * 5)  # ~20k tokens
    ap.add_argument("--timeout", type=int, default=None,
                    help="HTTP timeout in seconds (default 900; 524k prefill needs it)")
    a = ap.parse_args()
    DEFAULT_TIMEOUT = a.timeout or DEFAULT_TIMEOUT
    base, model = a.base_url, a.model
    out = {"ts": datetime.datetime.now(datetime.UTC).strftime("%Y-%m-%dT%H:%M:%SZ"),
           "engine_tag": a.tag, "base_url": base, "model": model, "tests": {}}
    if a.session is not None:
        out["session_id"] = a.session

    # 1. accuracy
    acc = []
    for prompt, expect in ACC:
        r = ask(base, model, prompt, max_tokens=128, session=a.session)
        if r.get("ok"):
            got = r["content"]
            acc.append({"prompt": prompt, "expect": expect, "got": got[:120],
                        "exact": got.strip().lower() == expect.lower(), "reasoning": bool(r.get("reasoning")),
                        "elapsed_s": round(r["elapsed"], 2)})
        else:
            acc.append({"prompt": prompt, "expect": expect, "ok": False, "error": r.get("error")})
    out["tests"]["accuracy"] = acc

    # 2. short
    short = summarize("short", ask(base, model, UNIT * 14 + "\nReply with one word: OK", 64, session=a.session))
    out["tests"]["short"] = short

    # 3. long
    longp = UNIT * (a.long_chars // len(UNIT)) + "\nReply with one word: DONE"
    rlong = ask(base, model, longp, 32, session=a.session)
    out["tests"]["long"] = summarize("long", rlong)

    # 4. refire (same prompt twice)
    rrep = ask(base, model, longp, 32, session=a.session)
    out["tests"]["refire"] = summarize("refire", rrep)

    # 5. branch (shared prefix + new tail)
    # truncate base prompt by its tail so prefix is identical
    shared = UNIT * (a.long_chars // len(UNIT))
    rb = ask(base, model, shared + "\nNow reply with one word: BRANCH", 32, session=a.session)
    out["tests"]["branch"] = summarize("branch", rb)

    # 6. swarm: 4 concurrent requests sharing a ~4k-token prefix
    swarm_prompt = UNIT * 200 + "\nReply with one word: OK"
    t0 = time.time()
    with concurrent.futures.ThreadPoolExecutor(max_workers=4) as ex:
        futs = [ex.submit(ask, base, model, swarm_prompt, 32, session=a.session) for _ in range(4)]
        results = [f.result() for f in futs]
    wall = time.time() - t0
    swarm = [summarize(f"swarm{i}", r) for i, r in enumerate(results)]
    out["tests"]["swarm"] = {"wall_s": round(wall, 2), "requests": swarm}

    out_dir = os.path.dirname(a.out)
    if out_dir:
        os.makedirs(out_dir, exist_ok=True)
    with open(a.out, "a") as fh:
        fh.write(json.dumps(out) + "\n")
    print(json.dumps(out, indent=1)[:4000])

if __name__ == "__main__":
    main()
