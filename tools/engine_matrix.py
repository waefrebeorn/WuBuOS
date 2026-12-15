#!/usr/bin/env python3
"""engine_matrix.py -- compact markdown matrix of engine bench results.
Reads docs/bench-results/harness.jsonl and (if present) agentic-session.jsonl,
keeps the latest usable row per engine_tag, prints one markdown row per engine
(fresh prompt/tok-s, branch cached, accuracy hits, agentic turns). Rows whose
tests all errored are skipped. Stdlib only, no network.
Usage: python3 tools/engine_matrix.py [--csv] [--json] [bench-results-dir]
"""
import csv
import json
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
BENCH = ROOT / "docs" / "bench-results"
DASH = "\u2014"

def load_jsonl(path):
    rows = []
    if not path.exists():
        return rows
    with path.open(encoding="utf-8") as fh:
        for line in fh:
            line = line.strip()
            if not line:
                continue
            try:
                rows.append(json.loads(line))
            except json.JSONDecodeError:
                pass  # tolerate torn lines
    return rows

def test_entries(tests):
    """Yield (name, result) for every individual test result in a row."""
    for name, val in tests.items():
        if isinstance(val, list):
            for i, item in enumerate(val):
                yield name + "[" + str(i) + "]", item
        elif isinstance(val, dict):
            yield name, val

def errored(result):
    if not isinstance(result, dict):
        return True
    return result.get("ok") is False or bool(result.get("error"))

def row_usable(row):
    if row.get("ok") is False:
        return False
    entries = list(test_entries(row.get("tests") or {}))
    return bool(entries) and not all(errored(r) for _, r in entries)

def fmt_tok(n):
    if not isinstance(n, (int, float)):
        return DASH
    if n >= 100000:
        return "{:.0f}k".format(n / 1000)
    if n >= 1000:
        return "{:.1f}k".format(n / 1000)
    return str(n)

def harness_metrics(tests):
    out = {}
    fresh = tests.get("fresh")
    if not isinstance(fresh, dict) or errored(fresh):
        fresh = tests.get("long")  # harness rows: long is the fresh run
    if isinstance(fresh, dict) and not errored(fresh):
        out["fresh_tok_s"] = fresh.get("prefill_tok_s")
        out["fresh_prompt"] = fresh.get("prompt_tokens")
    branch = tests.get("branch")
    if isinstance(branch, dict) and not errored(branch):
        out["branch_cached"] = branch.get("cached_tokens")
    acc = tests.get("accuracy")
    if isinstance(acc, list) and acc:
        hits = sum(1 for t in acc if isinstance(t, dict) and t.get("exact"))
        out["acc"] = "{}/{}".format(hits, len(acc))
    return out

def agentic_metrics(row):
    turns = [t for t in row.get("turns") or [] if isinstance(t, dict)]
    if not turns:
        return {}
    ok = sum(1 for t in turns if t.get("ok"))
    peak = max((t.get("prompt_tokens") or 0) for t in turns)
    return {"turns": "{}/{} ok, peak {}".format(ok, len(turns), fmt_tok(peak))}

def main():
    args = sys.argv[1:]
    csv_out = "--csv" in args
    json_out = "--json" in args
    args = [a for a in args if a not in ("--csv", "--json")]
    bench = Path(args[0]) if args else BENCH
    latest = {}  # engine_tag -> (ts, merged metrics)
    for fname in ("harness.jsonl", "agentic-session.jsonl"):
        for row in load_jsonl(bench / fname):
            tag = row.get("engine_tag")
            if not tag:
                continue
            ts = row.get("ts") or ""
            if fname.startswith("agentic"):
                turns = [t for t in row.get("turns") or [] if isinstance(t, dict)]
                if not turns or all(errored(t) for t in turns):
                    continue  # all agentic turns errored
                metrics = agentic_metrics(row)
            else:
                if not row_usable(row):
                    continue
                metrics = harness_metrics(row.get("tests") or {})
            prev_ts, prev_m = latest.get(tag, ("", {}))
            if ts >= prev_ts:
                latest[tag] = (ts, {**prev_m, **metrics})
    rows = []
    for tag in sorted(latest):
        ts, m = latest[tag]
        fresh_s = m.get("fresh_tok_s")
        cells = [tag, "{:.1f}".format(fresh_s) if isinstance(fresh_s, (int, float)) else DASH,
                 fmt_tok(m.get("fresh_prompt")), fmt_tok(m.get("branch_cached")),
                 m.get("acc", DASH), m.get("turns", DASH), ts[:10] or DASH]
        rows.append(cells)
    if json_out:
        out = []
        for cells in rows:
            out.append({"engine_tag": cells[0], "fresh_tok_s": cells[1], "fresh_prompt": cells[2],
                        "branch_cached": cells[3], "acc": cells[4], "agentic": cells[5], "ts": cells[6]})
        print(json.dumps({"engines": out}))
        return
    if csv_out:
        w = csv.writer(sys.stdout)
        w.writerow(["engine_tag", "fresh tok/s", "fresh prompt", "branch cached", "acc", "agentic", "ts"])
        w.writerows(rows)
        return
    print("| engine_tag | fresh tok/s | fresh prompt | branch cached | acc | agentic | ts |")
    print("|---|---:|---:|---:|---:|---|---|")
    for cells in rows:
        print("| " + " | ".join(cells) + " |")

if __name__ == "__main__":
    main()
