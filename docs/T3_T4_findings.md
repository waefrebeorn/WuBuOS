# WuBuNOS -> WEMU on Windows: T3/T4 COMPLETE (2026-12-16)

## ALL T4 GAPS FIXED + INDEPENDENTLY VERIFIED (zero regressions)
Guards: checksum exit 67; tools/wemu_gate_t2.sh -> 2 passed 0 failed.
- G4 helper emission (ELF link mode, holyd_emit_elf.c) -- RECUR-OK, g4/g4b-g4f/g4edge OK.
- G2 index side-effect (holyd_codegen_expr.c push rax/pop rdi) -- g2f/g2g correct.
- G3 strinit (holyd_codegen_stmt.c rep movsb) -- g3helper ABC/XY/XYZ/A correct.
- G1 FP add (holyd_codegen_expr.c restored expr_is_f64/expr_static_type) -- fp2 FP1/FP2-OK, gap_hunt FP-OK.
- D1/p20 direct-call FP operand (parallel signature table: holyd_types.h HDGen sig_*, holyd_codegen_expr.c gen_fn_sig + call cases, tools/holyd_emit_elf.c build_func_sigs before codegen) -- d1 D1-VAR-OK/D1-DIRECT-OK.

## Verified (independent re-checks after each subagent)
- checksum 67; gate 2/0; fp2 FP1-OK/FP2-OK; gap_hunt FP-OK/RECUR-OK; d1 D1-VAR/D1-DIRECT OK; g2f/g2g/g3helper/g4/g4edge correct.
- D1 subagent regression diff: 31/47 identical, 16 differ = only synthetic d1* tests; boot/single-function byte-identical.

## Harness artifacts (NOT code gaps -- division works)
- fp2 BIGDIV-BAD / gap_hunt I64DIV-BAD: flawed q*7+r reconstruct / integer harness. 64-bit division verified correct (i64c direct q==176366841446 OK).

## Pre-existing separate (not regressions)
- Global INITIALIZERS (int g=42; char *msg="...") not applied (pre-pass reserves .data, skips init store) -- separate change.
- Synthetic 20-40-helper stress: specific counts (5/29/30/31/40) runner "failed to load" -- runner-side loader quirk (N=5+1 unused fn loads; call patches verify correct by disasm), not codegen.
- Recursive double-returning helper in function position >=3 of a multi-function image: ELF fails to load (pos4) / faults after main (pos3); OLD tool also fails those; with helper early/2nd it runs. Pre-existing edge.

## Environment
- WuBuNOS emit tool ../WuBuNOS/tools/holyd_emit_elf.exe (rebuilt; write stubs + link mode + FP + sig-table). WEMU runner WuBuOS/build/wemu_win_runner.exe (interpreter).
- WuBuNOS emitter can't open MSYS /c/... absolute paths -- use relative from WuBuOS cwd.
- MinGW objdump can't parse minimal WuBuNOS ELF; use ndisasm from entry 0x400078 / LOAD offset 0 vaddr 0x400000.
