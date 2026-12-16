# WuBuOS taskmaster register — 2026-12-16

The single taskmaster view of every gap, reconciled from the three sources:
`os-gaps-2026-11-19.md` (master, 69 audit rounds + 2026-12-16 audits),
`gap-register.md` (2026-08-02 triple-DA hunt), `gap-matrix.md` (current UI
mapping). Status is measured/verified, not opinion. A gap is only OPEN if it
is not landed and not closed-by-code with a passing gate.

## Headline
The Linux/hosted product and the guest/VSL/WEMU stack are strong (test_linux_product,
gui_shot 5 frames, VSL 236/236, WEMU suite, pkgmgr 20/20 with Ed25519/revocation/
sync/TLS). The bare-metal legs are mostly LANDED (L1-L6, L8, L9, L11, L14, L20, L21).
The remaining OPEN work is narrow: a handful of entry points and emulation-fidelity
items, plus one honest UI gap. There is no 100-gap cliff.

## Open gaps (the work)
| ID | Gap | Status | Swarm-friendly (210 s) | Why / next |
|----|-----|--------|------------------------|-----------|
| L10 | No `pkg` CLI / pkgmgr GUI app / `/n/pkg` production publication | OPEN | **partly** — a read-only `pkg list` CLI first | the pkgmgr backend is solid (L2/Ed25519/revocation/sync); only the entry points are unwired. Start with a read-only list CLI, then install/GUI//n/pkg. |
| L7 | CI boot-fault bisection (QEMU 10.2.1 triple-fault @303B vs local 8.2.2) | OPEN | no (needs the QEMU matrix) | tool/CI work, not a 210 s agent leg; coordinator/CI task. |
| L12 | On-metal Win32 import substance (msvcrt/kernel32 console subset as kernel exports) | OPEN | no (subsystem) | needs the PE->kernel-export path; coordinator-long. |
| L15/L17/L19 | VSL/WEMU: sandbox boundary, exec/fetch permissions, real guest page table (vs the current interpreter hooks) | PARTIAL (protection + NX hooks landed) | no (emulator core) | fidelity work in WEMU/VSL; coordinator-long, build on the landed hooks. |
| — | `Win32WebViewHost` (gap-matrix MISSING) | OPEN (honest gap) | no (feature) | either build a bounded webview host or formally decline; decision needed. |
| hygiene | assorted (pointer-as-int, secmon env, flat vbe pitch, etc.) | OPEN/LOW | **yes** | fold into adjacent legs; small scoped fixes. |

## Swarm-friendly vs coordinator-long
- **Swarm (210 s agent + verify + coordinator):** scoped entry points (read-only pkg CLI first),
  hygiene fixes, doc/test gaps, small scoped fixes. Endpoint 8088 (Basalt 512k + DFlash2);
  verify must fail on pristine main; coordinator applies/commits; nothing auto-merges.
- **Coordinator-long (>210 s, not a 210 s agent leg):** L7, L12, L15/L17/L19, the Win32WebViewHost
  feature, and the full L10 install/GUI//n/pkg surface. These need longer runs or manual/coordinator
  work; the 210 s swarm cap is for scoped pieces only.

## Landing log (already in-tree, verified)
L1 virtio-blk persistence, L2 pkgmgr (download+sha256+bookkeeping; closed-by-code 2026-12-16),
L3 desktop PE, L4 GOP fb (+L20 pre-init), L5 virtio-net, L8 rootfs import, L9 /n/guests,
L11 VSL exec engine, L14 WEMU user-mode, L21 WuBuKernel reconciliation (documented boundary),
Ed25519 signatures + revocation/rotation/recovery/feed/sync, TLS CA, SQLi/glob/dep validation,
transaction rollback, VSL arena (MAP_FIXED/hints/munmap/mprotect), WEMU exceptions/IDT/priv/task-gates/iret/LDT/CPL/TSS,
ET_DYN relocations (RELATIVE/COPY/IRELATIVE/DT_NEEDED/symver/TLS/lazy PLT/init-fini), Linux product run.
Defect 1 fixed (d233b6d6); defect 2 closed-by-code (verify_metal_dump_ack.sh PASS, 2026-12-16).

## Discipline
Verify must fail on pristine main and exercise the real path; nothing unrun committed; void rows
marked; docs name paths that exist (test_docs); one owner per concern; reuse (wubu_sha256,
pkg_version_cmp, vmm mapper, fat32 blk_ops, modsym, the pkgmgr backend).
