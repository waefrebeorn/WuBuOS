#!/usr/bin/env python3
"""MEGA CODE worker: one git worktree per task, isolated edits, deterministic verify, no auto-merge.

Usage: swarm_worktrees.py <tasks.json> [concurrency] [base_url] [agent_cmd]
tasks.json entry: {"name": "...", "prompt": "...", "owned": ["path/glob"], "verify": "cmd"}
Creates ../wubuos-wt/<name> worktrees on branch swarm/<name> from the repo's main,
runs the agent with cwd in the worktree, runs verify, saves the patch to ~/swarm-out/<name>.patch,
and logs to docs/bench-results/swarm-worktrees.jsonl. Merges are left to the coordinator.
"""
import concurrent.futures as cf, json, os, shlex, subprocess, sys, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from swarm_prompt import model_usage_note

repo = os.path.expanduser("/home/wubu/wubuos")
wt_root = os.path.expanduser("/home/wubu/wubuos-wt")
outdir = os.path.expanduser("~/swarm-out")
os.makedirs(outdir, exist_ok=True)
_raw = json.load(open(sys.argv[1]))
# Accept either a bare task list or {"tasks": [...]}; fail clearly on anything else.
tasks = _raw["tasks"] if isinstance(_raw, dict) and "tasks" in _raw else _raw
if not isinstance(tasks, list) or not all(isinstance(t, dict) and "name" in t for t in tasks):
    sys.exit("tasks.json must be a list of {name,prompt,owned,verify} objects (or {'tasks': [...]})")
conc = int(sys.argv[2]) if len(sys.argv) > 2 else 2
base = sys.argv[3] if len(sys.argv) > 3 else "http://127.0.0.1:8084/v1"
agent_cmd = sys.argv[4] if len(sys.argv) > 4 else None
log = os.path.join(repo, "docs/bench-results/swarm-worktrees.jsonl")
main = subprocess.run(["git", "-C", repo, "rev-parse", "main"], capture_output=True, text=True).stdout.strip()

AGENT_TIMEOUT = int(os.environ.get("SWARM_AGENT_TIMEOUT", "900"))      # 15 min per agent after budget fix
VERIFY_TIMEOUT = int(os.environ.get("SWARM_VERIFY_TIMEOUT", "600"))    # 10 min per verify after budget fix


def sh(cmd, cwd=None, timeout=900):
    return subprocess.run(cmd, shell=True, cwd=cwd, capture_output=True, text=True, timeout=timeout)

RETRY = int(os.environ.get("SWARM_RETRY", "0"))

def run(t):
    name = t["name"]; wt = os.path.join(wt_root, name)
    setup = (
        f"git -C {repo} worktree remove --force {wt} 2>/dev/null; "
        f"git -C {repo} branch -D swarm/{name} 2>/dev/null; "
        f"git -C {repo} worktree prune; rm -rf {wt}; "
        f"git -C {repo} worktree add -b swarm/{name} {wt} {main}"
    )
    base_prompt = (f"Working copy (edit only these files, relative to this directory): {wt}\n"
            + "Do not edit /home/wubu/wubuos directly; your changes live in this worktree.\n\n" + t["prompt"])
    if t.get("owned"):
        base_prompt += f"\n\nYou may only edit these paths: {', '.join(t['owned'])}. Do not touch anything else."
    base_prompt = model_usage_note(agent_cmd) + "\n\n" + base_prompt
    if agent_cmd:
        cmd_template = agent_cmd
    else:
        cmd_template = f"hermes2 chat -q {{prompt}} --oneshot --base-url {{base}} --format text --run-budget 840 --max-turns 1000"
    def build_prompt(attempt, reason):
        pr = base_prompt
        if attempt > 0:
            pr += (f"\n\nPrevious attempt failed (attempt {attempt} of {1+RETRY}). Reason: {reason}. "
                   f"The worktree is fresh; try a different approach.")
        return pr
    last_row = None; last_reason = "unknown"
    for attempt in range(1 + RETRY):
        sh(setup)  # fresh worktree every attempt
        if attempt == 0 and t.get("verify"):
            pre = sh(t["verify"], cwd=wt)
            if pre.returncode == 0:
                row = {"ts": time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime()), "name": name,
                       "agent_exit": None, "agent_s": 0.0, "verify_exit": 1,
                       "verify_out": "PREFLIGHT_FAIL: verify passes on the pristine worktree (task already satisfied on main)",
                       "diff_stat": "", "patch": f"~/swarm-out/{name}.patch", "retries": 0}
                print(json.dumps(row), flush=True)
                with open(log, "a") as fh: fh.write(json.dumps(row) + "\n")
                return row
        cmd = cmd_template.format(prompt=shlex.quote(json.dumps(build_prompt(attempt, last_reason))), base=shlex.quote(base))
        t0 = time.time()
        ag = sh(cmd, cwd=wt, timeout=AGENT_TIMEOUT)
        dt = time.time() - t0
        ver = sh(t.get("verify", "true"), cwd=wt, timeout=VERIFY_TIMEOUT) if t.get("verify") else None
        sh(f"git -C {wt} add -A", cwd=wt)
        patch = sh(f"git -C {wt} diff --cached --binary > {outdir}/{name}.patch; git -C {wt} diff --cached --stat", cwd=wt)
        patch_path = f"{outdir}/{name}.patch"
        patch_bytes = os.path.getsize(patch_path) if os.path.exists(patch_path) else 0
        row = {"ts": time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime()), "name": name,
               "agent_exit": ag.returncode, "agent_s": round(dt, 1), "retries": attempt,
               "patch": f"~/swarm-out/{name}.patch"}
        if patch_bytes == 0:
            row.update({"verify_exit": 1, "verify_out": "EMPTY_PATCH: no changes produced (task may already be satisfied on main)",
                        "diff_stat": ""})
            last_reason = "EMPTY_PATCH: no changes"
        else:
            row.update({"verify_exit": ver.returncode if ver else None,
                        "verify_out": (ver.stdout + ver.stderr)[-400:] if ver else "",
                        "diff_stat": patch.stdout.strip()[:400]})
            if row["verify_exit"] == 0:
                print(json.dumps(row), flush=True)
                with open(log, "a") as f: f.write(json.dumps(row) + "\n")
                return row
            last_reason = f"verify_exit={row['verify_exit']}"
        last_row = row
    # exhausted
    if last_row is None:
        last_row = {"ts": time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime()), "name": name,
                    "agent_exit": None, "agent_s": 0.0, "retries": RETRY, "verify_exit": 1,
                    "verify_out": f"RETRY_EXHAUSTED: no attempt produced a passing patch (last reason: {last_reason})",
                    "diff_stat": "", "patch": f"~/swarm-out/{name}.patch"}
    else:
        last_row["verify_out"] = (last_row.get("verify_out","") + f" [RETRY_EXHAUSTED after {RETRY} retries]")[-400:]
    print(json.dumps(last_row), flush=True)
    with open(log, "a") as f: f.write(json.dumps(last_row) + "\n")
    return last_row

with cf.ThreadPoolExecutor(max_workers=conc) as ex:
    list(ex.map(run, tasks))
print("done ->", log)
