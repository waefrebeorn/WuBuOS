#!/usr/bin/env bash
# T2 behavior gate: WuBuNOS HolyC -> ELF -> WEMU interpreter (Windows runner)
# -> assert stdout + exit. Includes a negative control. Uses RELATIVE paths
# (the WuBuNOS emitter can't open MSYS /c/... absolute paths).
set -u
cd /c/Users/eman5/WuBu/repos/WuBuOS || exit 1
EMIT=../WuBuNOS/tools/holyd_emit_elf.exe
RUNNER=build/wemu_win_runner.exe
WORK=build/hc
mkdir -p "$WORK"
pass=0; fail=0

true_chk=$(python3 -c 'print(sum(b for b in b"WUbuOS full app test")+sum(range(1,51)))')
want_out="CHK=$true_chk"

emit_run() { # $1=src $2=elf -> "OUT<TAB>RC"
  "$EMIT" "$1" "$2" >/dev/null 2>&1 || { printf 'COMPILE_FAIL\t125\n'; return; }
  local out rc
  out=$("$RUNNER" "$2" 2>/dev/null | tr -d '\r\n'); rc=$?
  printf '%s\t%s\n' "$out" "$rc"
}

res=$(emit_run "$WORK/app_full.hc" "$WORK/app_full.elf")
out=${res%$'\t'*}; rc=${res#*$'\t'}
if [ "$out" = "$want_out" ] && [ "$rc" = "0" ]; then
  echo "GATE[app_full]: PASS  out='$out' exit=$rc"; pass=$((pass+1))
else
  echo "GATE[app_full]: FAIL  out='$out' exit=$rc want out='$want_out' exit=0"; fail=$((fail+1))
fi

res=$(emit_run "$WORK/app_neg.hc" "$WORK/app_neg.elf")
out=${res%$'\t'*}; rc=${res#*$'\t'}
if [ "$out" != "$want_out" ]; then
  echo "GATE[app_neg]: PASS (negative correctly rejected: out='$out' != '$want_out')"; pass=$((pass+1))
else
  echo "GATE[app_neg]: FAIL (negative wrongly matched!)"; fail=$((fail+1))
fi

echo "=== $pass passed, $fail failed ==="
[ "$fail" -eq 0 ]
