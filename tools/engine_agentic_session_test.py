#!/usr/bin/env python3
"""engine_agentic_session_test.py - multi-turn agentic session on one OpenAI-compatible endpoint.

Simulates the personal-API loop: a long turn, a longer turn that re-sends the history
(prefix reuse), a compaction summary request (shares the whole prefix with the previous
turn), then an answer from the summary alone. Records one JSON row per run.

Usage:
  engine_agentic_session_test.py [--base-url URL] [--model NAME] [--tag TAG]
      [--a-tokens 200000] [--b-tokens 150000] [--out PATH]
"""
import argparse, json, sys, time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from engine_harness import UNIT, TOK_PER_UNIT_EST, post  # reuse the shared prompt unit/post

CODE1 = "RESV-7K2Q"
CODE2 = "SHIP-3M8X"
SYSTEM = "You are a precise agent. Answer with the requested values only."


def spec(target, code, label="reservation"):
    """Deterministic long prompt with an embedded, uniquely checkable code."""
    reps = max(1, round(target / TOK_PER_UNIT_EST))
    return UNIT * reps + f"\n\n{label.title()} note: the {label} code is {code}.\n"


def ask(base, model, messages, max_tokens=256, timeout=900):
    body = {"model": model, "messages": messages, "max_tokens": max_tokens, "temperature": 0.0}
    t0 = time.time()
    r = post(base, body, timeout=timeout)
    if not r.get("ok"):
        return {"ok": False, "error": r.get("error"), "elapsed": round(time.time() - t0, 2)}
    resp = r["resp"]
    ch = (resp.get("choices") or [{}])[0]
    msg = ch.get("message") or {}
    u = resp.get("usage") or {}
    return {
        "ok": True,
        "elapsed": round(r["elapsed"], 2),
        "content": (msg.get("content") or "").strip(),
        "reasoning": (msg.get("reasoning_content") or "")[-400:],
        "prompt_tokens": u.get("prompt_tokens"),
        "completion_tokens": u.get("completion_tokens"),
        "cached_tokens": (u.get("prompt_tokens_details") or {}).get("cached_tokens") or 0,
        "finish": ch.get("finish_reason"),
    }


def has_codes(text):
    t = (text or "").lower()
    return CODE1.lower() in t, CODE2.lower() in t


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--base-url", default="http://127.0.0.1:8084/v1")
    ap.add_argument("--model", default="qwen4-35b-a3b")
    ap.add_argument("--tag", default="agentic-session")
    ap.add_argument("--a-tokens", type=int, default=200000)
    ap.add_argument("--b-tokens", type=int, default=150000)
    ap.add_argument("--out", default="docs/bench-results/agentic-session.jsonl")
    ap.add_argument("--code-suffix", default="",
                  help="append to both codes so parallel sessions have distinct prompts")
    a = ap.parse_args()
    global CODE1, CODE2
    if a.code_suffix:
        CODE1 = CODE1 + a.code_suffix
        CODE2 = CODE2 + a.code_suffix
    base = a.base_url.rstrip("/")
    rows = []

    def rec(turn, r, expect_codes=True):
        text = r.get("content") or r.get("reasoning") or ""
        c1, c2 = has_codes(text)
        rows.append({
            "turn": turn, "ok": r.get("ok"), "elapsed_s": r.get("elapsed"),
            "prompt_tokens": r.get("prompt_tokens"), "cached_tokens": r.get("cached_tokens"),
            "completion_tokens": r.get("completion_tokens"), "finish": r.get("finish"),
            "code1": c1, "code2": c2, "error": r.get("error"),
        })
        print(f"turn {turn}: ok={r.get('ok')} prompt={r.get('prompt_tokens')} cached={r.get('cached_tokens')} "
              f"completion={r.get('completion_tokens')} elapsed={r.get('elapsed')} finish={r.get('finish')} "
              f"codes=({c1},{c2})" + (f" err={str(r.get('error'))[:120]}" if r.get("error") else ""))

    # A: first long turn
    u1 = {"role": "user", "content": spec(a.a_tokens, CODE1, "reservation")
          + "\n\nQuestion: what is the reservation code? Reply with only the code."}
    r1 = ask(base, a.model, [{"role": "system", "content": SYSTEM}, u1])
    rec("A-long", r1)
    a1 = {"role": "assistant", "content": r1.get("content") or r1.get("reasoning") or ""}

    # B: second long turn; the history carries A's prompt as a prefix
    u2 = {"role": "user", "content": spec(a.b_tokens, CODE2, "shipping")
          + "\n\nQuestion: list both codes, one per line, in this order: reservation code, then shipping code."}
    r2 = ask(base, a.model, [{"role": "system", "content": SYSTEM}, u1, a1, u2])
    rec("B-long-history", r2)
    a2 = {"role": "assistant", "content": r2.get("content") or r2.get("reasoning") or ""}

    # C: compaction summary - shares B's whole prompt as prefix
    u3 = {"role": "user", "content": "Summarize this conversation in under 600 words, keeping both codes exactly as written."}
    r3 = ask(base, a.model, [{"role": "system", "content": SYSTEM}, u1, a1, u2, a2, u3], max_tokens=900)
    rec("C-compaction-summary", r3, expect_codes=False)
    summary = (r3.get("content") or r3.get("reasoning") or "").strip()

    # D: post-compaction answer from the summary alone
    u4 = {"role": "user", "content": f"Conversation summary:\n{summary}\n\n"
          "Using the summary, answer: what are the two codes? Reply with both."}
    r4 = ask(base, a.model, [{"role": "system", "content": SYSTEM}, {"role": "user", "content": u4["content"]}], max_tokens=256)
    rec("D-post-compaction", r4)

    row = {
        "ts": time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime()),
        "engine_tag": a.tag, "base_url": base, "model": a.model,
        "args": {"a_tokens": a.a_tokens, "b_tokens": a.b_tokens},
        "turns": rows,
    }
    out = Path(a.out)
    out.parent.mkdir(parents=True, exist_ok=True)
    with out.open("a") as f:
        f.write(json.dumps(row) + "\n")
    print("wrote", out)


if __name__ == "__main__":
    main()