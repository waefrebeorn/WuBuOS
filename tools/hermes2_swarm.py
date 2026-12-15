#!/usr/bin/env python3
"""Local agent swarm: run Hermes2 one-shot tasks in parallel against the local endpoint.

Usage: hermes2_swarm.py <tasks.json> [concurrency] [base_url]
tasks.json: [{"name": "...", "prompt": "..."}, ...]
Writes ~/swarm-out/<name>.md and appends docs/bench-results/hermes2-swarm.jsonl rows.
"""
import concurrent.futures as cf, json, os, subprocess, sys, time

tasks_path = sys.argv[1]
conc = int(sys.argv[2]) if len(sys.argv) > 2 else 2
base = sys.argv[3] if len(sys.argv) > 3 else "http://127.0.0.1:8084/v1"
tasks = json.load(open(tasks_path))
outdir = os.path.expanduser("~/swarm-out")
os.makedirs(outdir, exist_ok=True)
log = os.path.expanduser("~/wubuos/docs/bench-results/hermes2-swarm.jsonl")

def run(t):
    t0 = time.time()
    try:
        p = subprocess.run(["hermes2", "chat", "-q", t["prompt"], "--oneshot",
                            "--base-url", base, "--format", "text"],
                           capture_output=True, text=True, timeout=3600)
        body = p.stdout if p.returncode == 0 else f"EXIT {p.returncode}\nSTDOUT:\n{p.stdout}\nSTDERR:\n{p.stderr}"
    except subprocess.TimeoutExpired:
        body, p = "TIMEOUT", None
    dt = time.time() - t0
    path = os.path.join(outdir, f"{t['name']}.md")
    with open(path, "w") as f:
        f.write(f"# {t['name']}\n\n{body}\n")
    row = {"ts": time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime()), "name": t["name"],
           "elapsed_s": round(dt, 1), "chars": len(body), "out": path}
    print(json.dumps(row), flush=True)
    return row

with cf.ThreadPoolExecutor(max_workers=conc) as ex:
    rows = list(ex.map(run, tasks))
with open(log, "a") as f:
    for r in rows: f.write(json.dumps(r) + "\n")
print("done", len(rows), "->", log)
