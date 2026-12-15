# t4b-mega-code-plan

Query: Answer directly, no tools: do not read files, do not run commands, do not
use code execution. Propose a MEGA CODE orchestration plan for a local Hermes2 
agent swarm (all agents on the same local Qwen4 endpoint, shared skills) that 
codes and verifies WuBuOS changes. Cover task granularity, a strict report 
contract, the verification gate before any commit, how to prevent conflicting 
edits (git worktrees / file ownership), and how to measure swarm throughput. Be 
concise (under 500 words).

────────────────────────────────────────
The user is asking for a plan, no tools needed. Answer directly, under 500 words.
∴ Thought for 0s
────────────────────────────────────────

────────────────────────────────────────
☤ Hermes
MEGA CODE orchestration plan — local Hermes2 swarm on one Qwen4 endpoint1. TopologyOne orchestrator (me) + N coder agents (delegate_task children), all pointed at the same local Qwen4 endpoint, sharing ~/.hermes2 skills via symlink. Orchestrator never writes code; it decomposes, dispatches, verifies, commits.2. Task granularity- One task = one concern, one leaf file or one subsystem seam (matches the angel-coder law: no monoliths). Target 50–300 lines of diff per task.- Each task ships with: exact file paths, the gate command that proves it, and a "do not touch" list.- Split before dispatch: if a task needs two files edited in different subsystems, it's two tasks.- Cap concurrency at ~4–6 coders (shared laptop, -j6 suite discipline); queue the rest.3. Strict report contract (every child must return){  task_id, files_changed[], diff_summary,  gate_command, gate_output_verbatim, exit_code,  lines_added/removed, assumptions[], blockers[]}No prose summaries. A child claiming success without verbatim gate output is treated as failed.4. Verification gate before any commit- Orchestrator re-runs the gate itself in the worktree (never trusts child self-report).- Gates per task type: build green → targeted test → make -k -j24 test for cross-cutting changes → make test_docs if docs touched.- Triple-DA on numeric/parity work. Zombie sweep (ps Z-state) before commit.- Only then: commit in the worktree, merge to main, push, verify local==origin.5. Conflict prevention- Git worktrees: one worktree per coder, branch swarm/<task_id>. No two tasks may own the same file — the orchestrator assigns file ownership up front from a manifest; overlapping ownership means the tasks get serialized, not parallelized.- Shared headers are owned by exactly one task; others depend on it landing first (dependency-ordered waves).- Submodules (src/brain, gui/wet, etc.) are off-limits unless a task explicitly owns them.6. Throughput measurement- Metrics per wave: tasks dispatched, tasks passing gate first try, retries, wall time, lines merged, gate-fail taxonomy (build/test/docs).- Track tokens-per-merged-line on the local endpoint vs. the gate pass rate — a swarm that's fast but fails gates is negative throughput.- Log to a CSV in the workspace; compare waves to baseline (solo commits).7. Kill criteriaTwo consecutive gate failures on the same task → escalate to orchestrator for redesign, not retry loops. Timebox spikes; outcome-first, batched gates.
────────────────────────────────────────

Resume this session with:
  hermes --resume local-e7f17b3768d0172dbd0e8feb797691642ceefba46f9b5a3725376d200e2c8c56

Session:        local-e7f17b3768d0172dbd0e8feb797691642ceefba46f9b5a3725376d200e2c8c56
Duration:       2m 40s
Messages:       2 (1 user, 0 tool calls)

