# WuBuOS / wubuwizard — how work flows (plain)

This is the human-readable version. No gate jargon below unless it helps you see progress.

## What we're building
- **WuBuOS** — the operating system (C11, hosted on Linux here; bare-metal display is a separate path).
- **wubuwizard** — the brain / AGI (inference engine: `tools/infer/infer_unified.c`, `gen_text*` binaries).
- **The swarm** — parallel agents that each do a small, verifiable piece of coding on the local
  free model endpoint. A coordinator applies + verifies + commits; nothing auto-merges.

## The four checks (what they actually do)
1. **Full test suite** (`make test`) — builds and runs every `test_*` binary plus the gate
   scripts. Red means something is broken or unbuilt. This is the main "is the OS healthy" check.
2. **Linux product gate** (`make test_linux_product`) — builds/runs the Linux-hosted product
   path. Confirms the product works on this machine, not just the kernel tests.
3. **Owned-surface manifest** (`make test_owned_surface`) — a generated list of what we own vs
   vendor. If you edit a build recipe, this list goes stale and this check fails until you
   regenerate it. It's a freshness guard, not a feature test.
4. **Docs honesty** (`make test_docs`) — checks that paths named in docs actually exist, so a
   doc can't claim a file that isn't there.

Smaller targeted gates (hosted-TLS fail-closed, Ed25519 ladder, etc.) run inside the full suite.
They are not separate work items — they are how "fail closed" and "ladder" get verified.

## Current red (13 failing test targets) — the real work
Each is a concrete bug, not a flaky check:

| Target | Cause | Class |
|---|---|---|
| test_hosted_hw | link missing `wubu_drm_probe.c` (wubu_dri_path) | link |
| test_wet_applet | implicit `wet_applet_error` (missing declaration/include) | compile |
| test_era_apps | implicit `vbe_fill_rect_rounded`/`vbe_rect` | compile |
| test_tutorial, test_vws_designer | implicit `wm_tick`/`getenv` | compile |
| test_gui_fluent | implicit `strcasecmp`/`getpid` in `wubu_exec_dos.c` | compile |
| test_apps, test_ns_worldspace | pkgmgr Ed25519 verify fails / no trust anchor (fail closed) | runtime |
| test_gate_reachability | orphan `test_compositor_standalone` in baseline | gate |
| check_vendor, test_drm_direct | build/verify failure (deeper) | build |

## The plan (in order)
1. Fix the link + compile failures above (quick, verifiable per-target).
2. Fix the pkgmgr Ed25519 / trust-anchor runtime failures (test_apps, test_ns_worldspace).
3. Fix `test_gate_reachability` orphan + `check_vendor` + `test_drm_direct`.
4. Fix the wubuwizard inference engine (`infer_unified` / `gen_text`) — see GAP-REGISTER.
5. Only then: new gap work (L10 pkg entry points, L7 CR bisection, L12 on-metal Win32, etc.)
   via the swarm, 210 s per agent, coordinator verifies + commits.

## Swarm rules (why it stays accurate)
- Each agent ≤ 210 s; verify ≤ 300 s. Bigger work is done directly/by the coordinator.
- Every change must fail on the pristine baseline first (no "it passes because it was already broken").
- Empty patch or no-run = failure. Never commit a hypothesis as a finding.
- Paired waves: both engine twins run against the same clean baseline before merging.
