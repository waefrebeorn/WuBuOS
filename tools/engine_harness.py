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
import argparse, concurrent.futures, datetime, http.client, json, os, re, sys, time
import urllib.error, urllib.request
from urllib.parse import urlparse

UNIT = ("The quick brown fox jumps over the lazy dog and keeps running through the meadow. "
        "In the quiet valley the river drew a slow silver line between the reeds. ")
# Tokens per UNIT repetition. ESTIMATE ONLY: sizes prompts until the engine reports
# prompt_tokens; the engine's count supersedes it.
TOK_PER_UNIT_EST = 33.07
ACC = [
    ("Reply with exactly: HARNESS OK", "HARNESS OK"),
    ("What is 17 + 25? Reply with only the number.", "42"),
    ("What is the capital of France? Reply with only the city name.", "Paris"),
    ("Write the reverse of the word 'straw'. Reply with only that word.", "warts"),
    ("How many letters are in the word 'seven'? Reply with only the number.", "5"),
]
# Verbose-reasoning models (e.g. Inkling Mini on Atomic) burn the whole decode
# budget in self-correcting reasoning and never reach content: at 128 tokens the
# reverse-'straw' prompt ended finish_reason=length with content ''. 512 lets the
# answer land while keeping the other four at ~1 s.
ACC_MAX_TOKENS = 512

DEFAULT_TIMEOUT = 900  # seconds: 524k prefill can exceed 10 min on 8 GB VRAM

def post(base, body, timeout=None):
    timeout = timeout or DEFAULT_TIMEOUT
    last = {"ok": False, "elapsed": 0.0, "error": "no attempt"}
    for attempt in range(3):
        req = urllib.request.Request(base.rstrip("/") + "/chat/completions",
                                     data=json.dumps(body).encode(),
                                     headers={"Content-Type": "application/json"})
        t0 = time.time()
        try:
            r = json.loads(urllib.request.urlopen(req, timeout=timeout).read())
            if not isinstance(r, dict):
                return {"ok": False, "elapsed": time.time() - t0, "error": "non-dict JSON response"}
            return {"ok": True, "elapsed": time.time() - t0, "resp": r}
        except urllib.error.HTTPError as e:
            last = {"ok": False, "elapsed": time.time() - t0,
                    "error": f"HTTP {e.code}: {e.read()[:200].decode('utf-8', 'replace')}"}
            if e.code not in (429, 502, 503, 504) or attempt == 2:
                return last
        except Exception as e:
            last = {"ok": False, "elapsed": time.time() - t0, "error": str(e)}
            if attempt == 2:
                return last
        time.sleep(0.5 * (attempt + 1))
    return last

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
        "reasoning": (msg.get("reasoning_content") or "")[-400:],
        "prompt_tokens": u.get("prompt_tokens"),
        "completion_tokens": u.get("completion_tokens"),
        "cached_tokens": (u.get("prompt_tokens_details") or {}).get("cached_tokens") or 0,
        "finish": ch.get("finish_reason"),
    }

def ttft_stream(base, model, prompt, timeout=None, session=None):
    """Time to the first streamed content/reasoning chunk (seconds)."""
    timeout = timeout or DEFAULT_TIMEOUT
    u = urlparse(base)
    conn = http.client.HTTPConnection(u.hostname, u.port or 80, timeout=timeout)
    body = {"model": model, "messages": [{"role": "user", "content": prompt}],
            "max_tokens": 64, "temperature": 0.0, "stream": True}
    if session is not None:
        body["session_id"] = session
    t0 = time.time()
    try:
        conn.request("POST", u.path.rstrip("/") + "/chat/completions", body=json.dumps(body),
                     headers={"Content-Type": "application/json"})
        resp = conn.getresponse()
        if resp.status != 200:
            return {"ok": False, "error": f"HTTP {resp.status}"}
        for raw in resp:
            line = raw.decode("utf-8", "replace").strip()
            if not line.startswith("data:"):
                continue
            payload = line[5:].strip()
            if payload == "[DONE]":
                break
            try:
                chunk = json.loads(payload)
            except json.JSONDecodeError:
                continue
            delta = ((chunk.get("choices") or [{}])[0].get("delta") or {})
            if delta.get("content") or delta.get("reasoning_content"):
                return {"ok": True, "ttft_s": time.time() - t0}
        return {"ok": False, "error": "no first chunk"}
    except Exception as e:
        return {"ok": False, "error": str(e)}
    finally:
        conn.close()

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
    ap.add_argument("--ttft", action="store_true",
                    help="also measure cold TTFT/decode for the short prompt via streaming")
    ap.add_argument("--json", action="store_true",
                    help="also print the full summary as a single-line JSON object to stdout")
    ap.add_argument("--quiet", action="store_true",
                    help="suppress progress output (the pretty-printed summary); --json still prints the single-line JSON")
    ap.add_argument("--terse", action="store_true",
                    help="alias for --quiet: suppress the pretty-printed summary; --json still prints the single-line JSON")
    ap.add_argument("--dry-run", action="store_true",
                    help="print the checks/tests this harness would run against the engine and exit 0 without contacting the model")
    a = ap.parse_args()
    DEFAULT_TIMEOUT = a.timeout or DEFAULT_TIMEOUT
    base, model = a.base_url, a.model

    if a.dry_run:
        def est(n):  # estimated tokens for n UNIT repetitions (engine count supersedes)
            return round(n * TOK_PER_UNIT_EST)
        units_long = a.long_chars // len(UNIT)
        print("engine_harness dry-run: no requests are made; the following checks would run")
        print(f"  engine      : {model} @ {base}")
        print(f"  tag         : {a.tag}")
        print(f"  timeout     : {DEFAULT_TIMEOUT}s per request")
        print(f"  session     : {a.session if a.session is not None else '(none)'}")
        print(f"  summary out : {a.out} (not written during dry-run)")
        print(f"  1. accuracy  : {len(ACC)} fixed greedy prompts, max_tokens={ACC_MAX_TOKENS}, exact-match check (reasoning tail accepted)")
        for p, e in ACC:
            print(f"       - prompt {p!r} -> expect {e!r}")
        print(f"  2. short     : prompt ~{est(14)} tok (14 units) + one-word reply, decode 64 tok -> ttft, prefill/decode tok/s"
              + ("; plus cold TTFT streaming probe on a distinct same-length prompt (--ttft)" if a.ttft else ""))
        print(f"  3. long      : prompt ~{est(units_long)} tok ({a.long_chars} chars), decode 32 tok -> prefill tok/s")
        print(f"  4. refire    : same long prompt sent a second time -> cached_tokens + repeat cost")
        print(f"  5. branch    : shared ~{est(units_long)} tok prefix + new tail, decode 32 tok -> prefix reuse + tail cost")
        print(f"  6. swarm     : 4 concurrent prompts ~{est(200)} tok sharing a prefix -> wall time, per-request ttft, tok/s")
        sys.exit(0)

    out = {"ts": datetime.datetime.now(datetime.UTC).strftime("%Y-%m-%dT%H:%M:%SZ"),
           "engine_tag": a.tag, "base_url": base, "model": model, "tests": {}}
    if a.session is not None:
        out["session_id"] = a.session

    # 1. accuracy
    acc = []
    for prompt, expect in ACC:
        r = ask(base, model, prompt, max_tokens=ACC_MAX_TOKENS, session=a.session)
        if r.get("ok"):
            got = r["content"]
            src = "content"
            if not got:
                # Reasoning-first models may leave content empty and put the
                # answer in reasoning_content; accept it when the expected
                # token appears in the tail of the reasoning, and label it.
                rag = r.get("reasoning") or ""
                if re.search(rf"\b{re.escape(expect)}\b", rag[-400:]):
                    got, src = expect, "reasoning"
            acc.append({"prompt": prompt, "expect": expect, "got": got[:120],
                        "exact": got.strip().lower() == expect.lower(), "source": src,
                        "reasoning": bool(r.get("reasoning")),
                        "reasoning_text": (r.get("reasoning") or "")[:200],
                        "finish": r.get("finish"),
                        "completion_tokens": r.get("completion_tokens"),
                        "elapsed_s": round(r["elapsed"], 2)})
        else:
            acc.append({"prompt": prompt, "expect": expect, "ok": False, "error": r.get("error")})
    out["tests"]["accuracy"] = acc

    # 2. short (optional cold TTFT probe on a distinct same-length prompt)
    probe = UNIT * 14 + "\nReply with one word: PROBE"
    tt = ttft_stream(base, model, probe, session=a.session) if a.ttft else {"ok": False}
    short = summarize("short", ask(base, model, UNIT * 14 + "\nReply with one word: OK", 64, session=a.session))
    if a.ttft:
        if tt.get("ok"):
            short["ttft_s"] = round(tt["ttft_s"], 3)
            short["decode_tok_s"] = round(short["completion_tokens"] / max(1e-9, short["elapsed_s"] - tt["ttft_s"]), 1)
        else:
            short["ttft_s"] = None
            short["ttft_error"] = tt.get("error")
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
    if not (a.quiet or a.terse):
        print(json.dumps(out, indent=1)[:4000])
    if a.json:
        print(json.dumps(out))

if __name__ == "__main__":
    main()
