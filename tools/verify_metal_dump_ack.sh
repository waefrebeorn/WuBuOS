#!/usr/bin/env bash
# verify_metal_dump_ack.sh -- the pre-flight guard for defect 2 in
# docs/compendium/04-roadmap/open-defects-display.md:
# "test_metal_display loses its pmemsave dump under suite load".
#
# The gate used to report "SCANOUT: FAIL (no dump: qemu rc=0, temp file absent)"
# -- one ambiguous message that could not tell whether the monitor never acked
# the pmemsave, the dump was late/incomplete, or the frame was genuinely short.
# The fix refactors the dump-wait into wait_for_dump(), which returns a DISTINCT
# reason, and adds a --selftest mode that exercises that SAME logic against fake
# monitors (in-process UNIX socket pairs, no QEMU boot, no lock, no build).
#
# This guard runs the gate's --selftest and requires BOTH distinct reasons to be
# produced, each with its marker:
#   SELFTEST_MARKER_LATE_INCOMPLETE  -- pmemsave acked, no complete file landed
#   SELFTEST_MARKER_ACK_MISSING      -- the monitor never acked the pmemsave
# and it requires the old ambiguous "no dump: ... temp file absent" message NOT
# to be the reported cause.
#
# On an UNMODIFIED tree the gate has no --selftest: it ignores the flag, takes
# the QEMU lock and starts a kernel rebuild, so neither marker is ever produced
# and this guard FAILS. That is the pre-flight requirement -- the guard only
# passes once the gate can actually distinguish the two failure causes.
set -u

ROOT=$(cd "$(dirname "$0")/.." && pwd)
cd "$ROOT" || exit 1

GATE=tools/metal_display_gate.sh
if [ ! -f "$GATE" ]; then
    echo "[verify_metal_dump_ack] FAIL: missing $GATE" >&2
    exit 1
fi

# The gate's --selftest boots nothing and needs no lock/build, so it is fast.
# The timeout bounds a tree that ignores --selftest (pristine) and would
# otherwise sit on the QEMU lock or run a kernel rebuild.
OUT=$(timeout 90 bash "$GATE" --selftest 2>&1)
RC=$?

echo "$OUT"

# Both distinct reasons must be present, each with its marker.
late=0
ack=0
grep -q 'SELFTEST_MARKER_LATE_INCOMPLETE' <<<"$OUT" && late=1
grep -q 'SELFTEST_MARKER_ACK_MISSING' <<<"$OUT" && ack=1

# The old ambiguous message must NOT be the reported cause. The selftest never
# prints it; a tree that regressed to the ambiguous "no dump: qemu rc=..., temp
# file absent" cause would print it here.
ambiguous=0
grep -qE 'no dump: qemu rc=.*temp file' <<<"$OUT" && ambiguous=1

if [ "$late" -eq 1 ] && [ "$ack" -eq 1 ] && [ "$ambiguous" -eq 0 ]; then
    echo "[verify_metal_dump_ack] PASS: both distinct dump reasons produced" >&2
    echo "[verify_metal_dump_ack]       (late/incomplete + ack-missing); ambiguous 'no dump' cause absent" >&2
    exit 0
fi

echo "[verify_metal_dump_ack] FAIL: the dump-wait reasons are not distinct (gate rc=$RC)" >&2
[ "$late" -eq 0 ] && echo "[verify_metal_dump_ack]       missing SELFTEST_MARKER_LATE_INCOMPLETE (acked-but-no-file reason)" >&2
[ "$ack" -eq 0 ] && echo "[verify_metal_dump_ack]       missing SELFTEST_MARKER_ACK_MISSING (never-acked reason)" >&2
[ "$ambiguous" -eq 1 ] && echo "[verify_metal_dump_ack]       the ambiguous 'no dump' message is still the reported cause" >&2
exit 1