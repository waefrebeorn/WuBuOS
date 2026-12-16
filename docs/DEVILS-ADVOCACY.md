# Devil's-advocacy review — documentation & gap claims — 2026-12-16

Purpose: stress every claim in the paperwork. A claim is only real if re-verified
on the CURRENT tree. This is the adversarial read, not a restatement.

## Stale / drifted (found by checking, now fixed)
- `SYSTEM-INVENTORY.md` said "8084 up (Atomic)" AND "Swarm endpoint ... 8088"
  (self-contradiction). Truth: 8088 Basalt up; 8084/8085 down. Fixed (line 39).
- `SYSTEM-INVENTORY` head `d233b6d6` → now `93a16602` (taskmaster register).
  Fixed (head line, repo table).
- `SYSTEM-INVENTORY` "Defect 2 ... next swarm task" → defect 2 is CLOSED-BY-CODE
  (`verify_metal_dump_ack.sh` PASS, 2026-12-16). Fixed (action list).
- Ledger counts drifted (doc: harness 27 / swarm-worktrees 60 / total 194;
  actual: harness 29 / swarm-worktrees 73 / agentic-session 3 / concurrency 8).
  Fixed (count, not assumed).

## Claims that need re-verification on the current tree (devil's advocate)
- The os-gaps "landed" rows (L1-L14, L20, L21, Ed25519/revocation/feed/sync, VSL
  arena, WEMU exceptions/IDT/priv/task-gates/iret/LDT/CPL/TSS, ET_DYN relocations)
  were landed/verified at earlier commits. This head (93a16602) adds only the
  taskmaster register doc (no code), so the code claims should hold — but a
  `make -k -j24 test` + `make test_linux_product` at the CURRENT head is the
  ratchet that proves it, not the historical logs. Recommended before the next
  swarm wave.
- `gap-register.md` is 2026-08-02 and all `[x]` — historical; do not re-run its
  claims as current.
- `gap-matrix.md` is current: 41/42 have an owner, 1 MISSING (`Win32WebViewHost`),
  8 N/A. The MISSING is an honest gap, not an oversight.

## Failed / inconclusive this session (do not count as success)
- `pkg-list-cli` wave (L10 read-only CLI): runner rc 1, NO ledger row, NO patch,
  left a stale worktree (now cleaned). The verify's heredoc/`make` likely broke
  it, or the agent exceeded the budget. No code landed; L10 remains open.
  Retry with a simpler scope or do it manually.

## Unverified / blocked (from SWARM-GAP-CHECK, still true)
- Pinned prefix (`strata_prefix` reuse): unresolved; needs 8084 exclusive
  (co-residency blocked while 8088 is primary).
- Inkling 256k practical boundary (between 131k and 259k); repeats/variance for
  key timings; token/cost accounting; the nightly cron fire (now manually run
  end-to-end, rc 0, 2026-12-16 — that item is closer to closed).

## Rules this review enforces
- No doc claims a state that the tree/services don't show.
- "Landed" needs a current-head re-ratchet, not just a historical log.
- Void/failed legs are logged, never counted.
- A gap is OPEN only if not landed and not closed-by-code with a passing gate.
