#!/usr/bin/env bash
# metal_display_gate.sh -- the metal display leg, proven OUTSIDE the kernel.
#
# One boot, two verdicts:
#   1. FBMAP   -- a 1x1 damage rect presented from a packed client buffer and a
#                 pixel written through a ring-3 mapping of the scanout both land
#                 in the physical frame (read back with pmemsave, NOT by the
#                 kernel: an MMIO window discards writes and lies on readback).
#   2. SCANOUT -- the desktop really is in the frame the display scans out:
#                 >= 90% of pixels painted, >= 64 distinct colours, on two
#                 consecutive reads (a single-buffer scanout can be sampled
#                 mid-repaint -- measured at 26% under load).
#
# Why one boot: each QEMU gate rebuilds the firmware + ESP image and boots it.
# Two gates cost 2.6x the suite (995 s vs 378 s measured); this runs both checks
# against the SAME boot and the same frame.
set -uo pipefail

# --selftest: exercise the dump-wait logic against fake monitors (in-process UNIX
# socket pairs, no QEMU boot). No lock, no build, no ESP. Used by
# tools/verify_metal_dump_ack.sh, which is the pre-flight guard for defect 2.
MODE=${1:-gate}

# ONE QEMU BOOT AT A TIME.
#
# The suite runs this gate alongside test_deskshot and the wemu kernel gates, so
# several emulators boot and hammer the same cores and the same disk. Under -j24
# this gate failed with "no dump: qemu rc=0, temp file absent" -- the guest came
# up but the pmemsave never landed -- and passed immediately when run alone. That
# is contention, not a display defect, and a hardware gate that depends on how
# busy the machine is cannot be trusted either way.
#
# Same pattern the container gates use (CT_GATE_LOCK): take a shared lock, and if
# it cannot be taken within the bound, FAIL with that reason instead of booting
# into a flaky result.
if [ "$MODE" != "--selftest" ]; then
    WUBU_QEMU_LOCK=${WUBU_QEMU_LOCK:-/tmp/wubu-qemu-gates.lock}
    exec 9>"$WUBU_QEMU_LOCK"
    if ! flock -w 900 9; then
        echo "metal gate: could not take the QEMU lock ($WUBU_QEMU_LOCK) within 900 s"
        exit 1
    fi
fi

FW=$(cd "$(dirname "$0")/../src/firmware" && pwd)
ESP=${METAL_ESP:-$FW/build/metal-gate-esp.img}
KELF=$FW/../../src/kernel/kernel.elf
FWF=$FW/wubufw.fd
# A stamp, not just an mtime comparison: an image can be NEWER than the kernel and
# still contain an older one (a rebuild that only touched the firmware, a copy, a
# restored file), and then the gate boots a kernel without the command it is
# testing and reports "no report from the kernel".
STAMP=$ESP.stamp

# THE GATE BOOTS $KELF, SO $KELF MUST BE CURRENT. Nothing checked that: the ESP stamp only
# compares the kernel's size+mtime against the image, and the suite was assumed to build the
# kernel first. It did not -- the gate was booting an image from ten hours earlier whose
# source had since changed (it still printed map=%s while the tree printed map=%u), so every
# result this gate reported was about a kernel nothing had rebuilt. Build it here when a
# source is newer; the stamp check below then decides whether the ESP needs remaking.
# (--selftest boots nothing, so it skips the rebuild and the ESP entirely.)
if [ "$MODE" != "--selftest" ]; then
    NEWER_SRC=$(
        for f in $(find "$FW/../../src/kernel" "$FW/../../include" -name '*.c' -o -name '*.h' 2>/dev/null); do
            [ "$f" -nt "$KELF" ] && echo "$f"
        done | head -3
    )
    if [ -n "$NEWER_SRC" ]; then
        echo "=== kernel.elf is stale, rebuilding (e.g. $(echo "$NEWER_SRC" | head -1)) ==="
        make -s -C "$FW/../.." kernel > /tmp/metal-kernel-build.log 2>&1 \
            || { tail -20 /tmp/metal-kernel-build.log; echo "kernel build FAILED"; exit 1; }
    fi
    WANT="$(stat -c '%s-%Y' "$KELF" 2>/dev/null)-$(stat -c '%s-%Y' "$FWF" 2>/dev/null)"
    if [ -f "$ESP" ] && [ -f "$STAMP" ] && [ "$(cat "$STAMP")" = "$WANT" ]; then
        echo "=== ESP up to date (kernel + firmware unchanged) ==="
    else
        # A nested `make kernel` inside an already-parallel suite is the reason this
        # gate cost 985 s: oversubscribed builds and a serial nested make. The suite
        # builds the kernel first (the target depends on it); only the image is ours.
        echo "=== building firmware + ESP ==="
        SKIP_KERNEL_MAKE=1 bash "$FW/build-esp.sh" "$ESP" > /tmp/metal-build.log 2>&1 \
            || { tail -20 /tmp/metal-build.log; exit 1; }
        printf '%s' "$WANT" > "$STAMP"
    fi
fi

# QEMU takes an exclusive lock on its drive image. A gate that is killed (a
# timeout, a Ctrl-C, a wrapper that stops waiting) leaves QEMU running and holding
# $ESP, and every later run then dies at startup with
#   "Is another process using the image [...]?" -- which the gate reported as a
# failed SCANOUT check. Each run boots its own copy.
if [ "$MODE" != "--selftest" ]; then
    ESP_RUN=/tmp/metal-esp-$$-$(date +%N).img
    cp -f "$ESP" "$ESP_RUN" 2>/dev/null || cp -f "$ESP" "$ESP_RUN"
    trap 'rm -f "$ESP_RUN"' EXIT INT TERM
else
    ESP_RUN=""
fi

python3 - "$MODE" "$FW" "$ESP_RUN" <<'PY'
import os, re, select, socket, subprocess, sys, time

mode = sys.argv[1]
fw = sys.argv[2] if len(sys.argv) > 2 else ''
esp = sys.argv[3] if len(sys.argv) > 3 else ''

# The monitor connection and its path are module-level so that wait_for_dump, the
# --selftest fake-monitor harness, and the real gate all drive the SAME socket.
# The real gate points them at the QEMU monitor after boot; the selftest points
# them at a fake monitor. last_dump records the outcome of the most recent dump
# attempt so the SCANOUT failure can report WHICH reason fired.
s = None
mon = None
last_dump = {'reason': None, 'reply': b'', 'path': None}


def drain(tmo=25.0, until=b'(qemu)'):
    out = b''
    end = time.time() + tmo
    while time.time() < end:
        r, _, _ = select.select([s], [], [], 0.3)
        if not r:
            continue
        c = s.recv(8192)
        if not c:
            break
        out += c
        if until in out:
            break
    return out


def reconnect_monitor():
    """A monitor socket can wedge (a half-read reply, a dropped prompt) while
    the guest stays perfectly healthy. Reopening it costs a connect() and is
    the difference between 'no dump' and a frame."""
    global s
    try:
        s.close()
    except OSError:
        pass
    s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
    s.settimeout(60)
    s.connect(mon)
    drain()


def wait_for_dump(off, n, path, log, ack_budget=25.0, file_budget=60.0, poll=0.5):
    """Pause the guest, pmemsave n bytes at off into path, and wait for the dump.

    pmemsave is synchronous in QEMU: the human-monitor prompt that follows the
    command IS the completion acknowledgement (errors were not reliably returned
    before 1.1), so the '(qemu)' ack is the primary signal -- not the file.

    Returns (data|None, reason), reason one of:
      'ok'                   a complete file landed
      'short'                ack'ed, but the file is shorter than n
      'monitor_ack_missing'  the monitor never answered the pmemsave
      'dump_late_incomplete' ack'ed, but no complete file within the budget

    Appends each monitor reply to log. Always resumes the guest (cont) in a
    finally, so a stopped guest never leaks into the next read.
    """
    try:
        for attempt in range(2):          # initial attempt + one bounded retry
            try:
                # PAUSE THE vCPUs AROUND THE DUMP. pmemsave is executed by QEMU's
                # main loop, and with a TCG guest spinning the main loop may not
                # get scheduled for the whole deadline. `stop` parks the vCPUs,
                # the main loop services the command immediately, `cont` resumes.
                s.sendall(b'stop\n')
                drain(ack_budget)
                s.sendall(f'pmemsave {off} {n} "{path}"\n'.encode())
            except (BrokenPipeError, OSError):
                # Monitor gone. Reconnect once; if it is still gone the ack is
                # missing -- distinct from a late or short dump.
                if attempt == 0:
                    try:
                        reconnect_monitor()
                    except OSError:
                        return None, 'monitor_ack_missing'
                    continue
                return None, 'monitor_ack_missing'
            resp = drain(ack_budget)
            log.append(resp)
            if os.environ.get('METAL_DEBUG_MON'):
                print('    [mon] %r' % resp[-200:])
            if b'(qemu)' not in resp:
                # The monitor never acknowledged the pmemsave. Reconnect once and
                # retry; if it still does not answer, that is the cause.
                if attempt == 0:
                    try:
                        reconnect_monitor()
                    except OSError:
                        return None, 'monitor_ack_missing'
                    continue
                return None, 'monitor_ack_missing'
            # Ack received. Now wait for the file to land, with a deadline.
            end = time.time() + file_budget
            short_data = None
            while time.time() < end:
                if os.path.exists(path):
                    if os.path.getsize(path) >= n:
                        return open(path, 'rb').read(), 'ok'
                    short_data = open(path, 'rb').read()
                time.sleep(poll)
            # Budget expired without a complete file.
            if short_data is not None:
                return short_data, 'short'
            # No file at all: retry once with a fresh pmemsave (ack each time,
            # bounded total budget), then give up with the late/incomplete reason.
            if attempt == 0:
                try:
                    if os.path.exists(path):
                        os.unlink(path)
                except OSError:
                    pass
                continue
            return None, 'dump_late_incomplete'
    finally:
        # Always resume: a stopped guest would make the next read a repeat of this
        # frame and turn the settle check into a no-op.
        try:
            s.sendall(b'cont\n')
            drain(5.0)
        except OSError:
            pass
    return None, 'dump_late_incomplete'


# ---- --selftest: the SAME wait logic against fake monitors ------------------
# No QEMU boot: each case is an in-process UNIX socket pair. The selftest exits 0
# only when BOTH distinct reasons are produced with their markers, and it never
# prints the old ambiguous "no dump" message as the cause.
if mode == '--selftest':
    import threading

    def fake_monitor(sock_path, ack_pmemsave, ready):
        """A fake HMP monitor. Sends the '(qemu)' prompt on connect (so a
        reconnect drains promptly), answers stop/cont/quit, and acks pmemsave
        only when ack_pmemsave is true. NEVER writes the dump file."""
        def handle(c):
            # A send can race the client closing the connection (run_case quits
            # the monitor when the case is done). Swallow a closed pipe so it
            # never prints a thread traceback into the gate's output.
            try:
                c.sendall(b'(qemu) ')
            except OSError:
                return
            buf = b''
            while True:
                try:
                    data = c.recv(4096)
                except OSError:
                    break
                if not data:
                    break
                buf += data
                while b'\n' in buf:
                    line, buf = buf.split(b'\n', 1)
                    cmd = line.strip()
                    if not cmd:
                        continue
                    try:
                        if cmd == b'stop':
                            c.sendall(b'stopped\n(qemu) ')
                        elif cmd.startswith(b'pmemsave'):
                            if ack_pmemsave:
                                c.sendall(b'(qemu) ')
                        else:
                            c.sendall(b'(qemu) ')
                    except OSError:
                        return

        srv = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
        if os.path.exists(sock_path):
            os.unlink(sock_path)
        srv.bind(sock_path)
        srv.listen(8)
        ready.set()
        conns = []
        try:
            while True:
                conn, _ = srv.accept()
                conns.append(conn)
                threading.Thread(target=handle, args=(conn,), daemon=True).start()
        except OSError:
            pass
        finally:
            for c in conns:
                try:
                    c.close()
                except OSError:
                    pass
            try:
                srv.close()
            except OSError:
                pass

    MARKERS = {'dump_late_incomplete': 'SELFTEST_MARKER_LATE_INCOMPLETE',
               'monitor_ack_missing': 'SELFTEST_MARKER_ACK_MISSING'}

    def run_case(name, ack_pmemsave, expect_reason):
        global s, mon
        sock_path = f'/tmp/metal-selftest-{name}-{os.getpid()}.sock'
        dump_path = f'/tmp/metal-selftest-{name}-{os.getpid()}.bin'
        ready = threading.Event()
        threading.Thread(target=fake_monitor, args=(sock_path, ack_pmemsave, ready),
                         daemon=True).start()
        if not ready.wait(5):
            print(f'selftest[{name}]: FAIL (fake monitor did not start)')
            return False
        s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
        s.settimeout(5)
        s.connect(sock_path)
        mon = sock_path
        # Consume the fake monitor's connect prompt before the first read, exactly
        # as the real gate's boot drain() does. Otherwise a leftover '(qemu)' can
        # be mistaken for the pmemsave acknowledgement by the first stop/pmemsave
        # drain, and the never-acked case would be misreported as late/incomplete.
        drain(2.0)
        log = []
        # Short fake deadlines keep the selftest fast; the real gate uses defaults.
        data, reason = wait_for_dump(0x1000, 4096, dump_path, log,
                                     ack_budget=1.0, file_budget=1.0, poll=0.1)
        try:
            s.sendall(b'quit\n')
        except OSError:
            pass
        try:
            s.close()
        except OSError:
            pass
        for pth in (sock_path, dump_path):
            try:
                os.unlink(pth)
            except OSError:
                pass
        print(f'selftest[{name}]: reason={reason} expected={expect_reason}')
        if reason == expect_reason:
            print(f'selftest[{name}]: {MARKERS[expect_reason]}')
            return True
        print(f'selftest[{name}]: FAIL (wrong reason)')
        return False

    ok_late = run_case('late', True, 'dump_late_incomplete')
    ok_noack = run_case('noack', False, 'monitor_ack_missing')

    # The cause reported here is always one of the two distinct reasons above; the
    # old ambiguous "no dump: ... temp file absent" message is never the cause.
    if ok_late and ok_noack:
        print('selftest: PASS (both distinct reasons produced with their markers)')
        sys.exit(0)
    print('selftest: FAIL')
    sys.exit(1)

pid = os.getpid()
mon = f'/tmp/metal-mon-{pid}.sock'
dump = f'/tmp/metal-lfb-{pid}.bin'
for p in (mon,):
    if os.path.exists(p):
        os.unlink(p)

p = subprocess.Popen(
    ['qemu-system-x86_64', '-machine', 'q35', '-bios', 'wubufw.fd',
     '-drive', f'file={esp},format=raw,if=none,id=esp',
     '-device', 'ahci,id=ahci', '-device', 'ide-hd,drive=esp,bus=ahci.0',
     '-m', '512', '-serial', 'stdio',
     '-monitor', f'unix:{mon},server,nowait',
     '-display', 'none', '-no-reboot'],
    cwd=fw, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
    stderr=subprocess.STDOUT, bufsize=0)

buf = b''
fd = p.stdout.fileno()
state = 0
deadline = time.time() + 90
while time.time() < deadline:
    r, _, _ = select.select([fd], [], [], 0.5)
    if r:
        ch = p.stdout.read(1)
        if not ch:
            break
        buf += ch
    if state == 0 and b'WuBuFW>' in buf:
        p.stdin.write(b'exit\n'); p.stdin.flush(); buf = b''; state = 1
    elif state == 1 and b'WuBuOS>' in buf:
        p.stdin.write(b'fbmap\n'); p.stdin.flush(); state = 2
    elif state == 2 and b'bytes=' in buf and b'\n' in buf.split(b'bytes=')[-1]:
        # Wait for the COMPLETE report, not the first newline after the prefix. A serial burst can end
        # mid-line (seen under suite load: "phys=c000000" then a NUL run), and the old condition accepted
        # that fragment as the report and then called it unparseable. The tail field is the terminator.
        break

# A text protocol should not carry NULs: they are a transport artifact (a burst that ends mid-line, or a
# UART read of a not-yet-filled FIFO), not information. Strip them but SAY SO, because if this ever
# happens on every run the writer is broken and the count is the evidence.
nul_count = buf.count(b'\x00')
log = buf.replace(b'\x00', b'').decode('latin-1', 'replace')
if nul_count:
    print(f'  transport: {nul_count} NUL byte(s) stripped from the serial stream')
fail = 0

# Console traffic is a first-class number: a self-improve loop that echoes every
# promotion writes thousands of serial lines, and in TCG each klog_printf polls
# COM1 -- so the flood starves the console task that must answer this gate's
# commands. Print the count so "boot is slow" is attributable, not a mystery.
lines = log.splitlines()
promo = sum(1 for l in lines if 'PROMOTED span' in l)
print(f'  console: {len(lines)} lines to first fbmap reply, {promo} AGI promotion echoes')

# ---- 1. fbmap: pixels the kernel says it wrote ------------------------------
fb_line = [l for l in log.splitlines() if 'fbmap: WROTE' in l]
fbmap_ok = False
phys = pitch = None
probes = []
if not fb_line:
    print('  FBMAP: MISSING (no report from the kernel)')
    print(f'  boot reached: {"console" if b"WuBuOS>" in buf else "firmware shell" if b"WuBuFW>" in buf else "nothing"}')
    for l in log.splitlines()[-8:]:
        if l.strip():
            print('  | ' + l.strip()[:150])
    fail += 1
else:
    print('  ' + fb_line[-1].strip())
    m = re.search(r'phys=([0-9a-f]+) pitch=(\d+) dmg=(\d+):(\d+):([0-9a-f]+) '
                  r'usr=(\d+):(\d+):([0-9a-f]+) map=(\w+) bytes=([0-9a-f]+)',
                  fb_line[-1])
    if not m:
        # The kernel now prints map=1/0, but an older kernel image can still print a string.
        # "(null)" means its formatter received a NULL %s argument, which the ternary cannot
        # produce -- name that rather than calling the report unparseable.
        if 'map=(null)' in fb_line[0]:
            print('  FBMAP: FAIL (kernel printed a NULL string for the map result -- '
                  'probe klog_printf argument handling, not the mapping)')
        else:
            print('  FBMAP: FAIL (unparseable report)')
        fail += 1
    else:
        phys = int(m.group(1), 16)
        pitch = int(m.group(2))
        probes = [('damage present', int(m.group(3)), int(m.group(4)), int(m.group(5), 16)),
                  ('ring-3 mapping', int(m.group(6)), int(m.group(7)), int(m.group(8), 16))]
        # map=1 (numeric, current kernel) or map=ok (older kernel): both mean mapped.
        mapped = m.group(9) in ('1', 'ok')
        if not mapped:
            print('  FBMAP: FAIL (scanout could not be mapped for ring 3)')
            fail += 1

if phys is not None and pitch is not None:
    s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
    s.settimeout(60)          # a saturated host can delay the monitor for tens of seconds
    s.connect(mon)

    # drain() and reconnect_monitor() are module-level now, shared with the
    # --selftest harness; wait_for_dump() holds the stop/pmemsave/ack/poll/resume
    # sequence so the real gate and the selftest run the SAME wait logic.
    def read_at(off, n, path=None):
        if path is None:
            path = f'/tmp/metal-px-{pid}.bin'
        if os.path.exists(path):
            os.unlink(path)
        log = []
        data, reason = wait_for_dump(off, n, path, log)
        # Record the outcome so the SCANOUT failure can report the REAL dump path
        # and WHICH reason fired, instead of the old ambiguous "no dump" message.
        last_dump['reason'] = reason
        last_dump['path'] = path
        last_dump['reply'] = log[-1] if log else b''
        return data

    def qemu_startup_failed():
        """The guest never came up: say why, from QEMU's own output."""
        rc = p.poll()
        if rc is None:
            return False
        txt = buf.decode('latin-1', 'replace')
        print(f'  FAIL: qemu exited at startup (rc={rc})')
        for l in [x for x in txt.splitlines() if x.strip()][-4:]:
            print('  | ' + l.strip()[:160])
        return True

    def guest_died():
        """True when QEMU has exited; prints why, with the serial tail."""
        rc = p.poll()
        if rc is None:
            return False
        print(f'  FAIL: the guest exited (code {rc}) before the check could run')
        tail = buf.decode('latin-1', 'replace').splitlines()[-8:]
        for l in tail:
            if l.strip():
                print('  | ' + l.strip()[:150])
        return True

    # The probe pixels are TRANSIENT: the shell repaints (the buddy animates), so
    # a sample taken a second after the write can legitimately read the live
    # wallpaper instead. Re-run the command and read immediately, a few times --
    # the requirement is "the write lands and is observable", not "persists".
    def run_probes():
        before = len(buf)
        p.stdin.write(b'fbmap\n'); p.stdin.flush()
        got_report = False
        end = time.time() + 3.0
        acc = b''
        while time.time() < end:
            r, _, _ = select.select([fd], [], [], 0.2)
            if r:
                acc += p.stdout.read(1)
                if b'fbmap: WROTE' in acc:
                    got_report = True
                    break
        res = []
        for label, x, y, want in probes:
            b = read_at(phys + y * pitch + x * 4, 4)
            got = None if not b or len(b) < 4 else (b[0] | (b[1] << 8) | (b[2] << 16) | (b[3] << 24))
            res.append((label, x, y, want, got, got == want))
        return got_report, res

    drain()
    fbmap_ok = False
    best = None
    for attempt in range(6):
        reported, res = run_probes()
        best = res
        if reported and all(r[5] for r in res):
            fbmap_ok = True
            break
        time.sleep(0.2)

    for label, x, y, want, got, ok in (best or []):
        print(f'  {label:15s} {x},{y} expect {want:#010x}: '
              f'{"ok" if ok else "MISMATCH (%s)" % (f"{got:#010x}" if got is not None else "no read")}')
    print('  FBMAP:', 'PASS' if fbmap_ok else 'FAIL')
    if not fbmap_ok:
        fail += 1

    # ---- 2. scanout: is the desktop really in the frame? --------------------
    if guest_died():
        fail += 1
        s.close()
        print('test_metal_display:', f'FAIL ({fail} check(s))')
        sys.exit(1)
    w = h = 0
    sizes = re.findall(r'bare-metal display LIVE \((\d+)x(\d+)@(\d+)', log)
    if sizes:
        w, h = int(sizes[-1][0]), int(sizes[-1][1])
    if not w or not h:
        w, h = 1024, 768

    # Poll a 64 KiB window (cheap) until it is painted twice in a row, then take
    # one full frame for the final numbers.
    total = nz = colours = 0
    pct = 0.0
    best_score = 1 << 30
    window = min(65536, w * 4 * 16)

    def window_colours():
        """Distinct colours in the same 64 KiB window.

        Non-black alone accepts a flat fill: the retry once sampled a frame that
        was 100.0% non-black with 4 colours and called it the desktop. A real
        frame has hundreds."""
        w = read_at(phys, 65536)
        if not w:
            return 0
        return len({w[i:i + 3] for i in range(0, len(w) - 3, 4)})

    def window_painted():
        b = read_at(phys, window)
        if not b or len(b) < window:
            return 0.0
        zeros = 0
        for i in range(0, window, 8):
            if b[i:i + 3] == b'\x00\x00\x00':
                zeros += 1
        return 100.0 * (1.0 - zeros / (window // 8))

    started = time.time()
    stable = 0
    # 60 s, not 30: this gate runs inside a -j24 suite, and under that load a
    # QEMU boot + pmemsave can take twice as long -- the failure mode was
    # "SCANOUT: FAIL (frame not readable)" while the same build passed twice in
    # a row standalone. A deadline is a duration, so give it the real one.
    while time.time() - started < 150:
        if p.poll() is not None:
            break
        if window_painted() >= 90.0 and window_colours() >= 16:
            stable += 1
            if stable >= 2:
                break
        else:
            stable = 0
        time.sleep(0.3)

    # The window poll proves the renderer is running; give the frame a moment to
    # finish, then take the best of a few full reads (a mid-repaint sample showed
    # 97.9% against the true ~100%).
    time.sleep(0.8)
    data = None
    # Poll on a SMALL window, then take ONE full frame.
    #
    # This used to take up to five 3 MB pmemsaves to decide whether the frame was
    # finished, and then up to eight more. Under `make -j24` that is ~40 MB of
    # monitor traffic competing with 24 compilers, and a single starved command
    # left no dump at all ("qemu rc=0, temp file absent" on a healthy guest).
    # The top band is enough to tell "still black" from "painted", and it costs
    # 64 KB instead of 3 MB.
    band = min(65536, w * h * 4)
    for _ in range(60):
        probe = read_at(phys, band)
        if probe and len(probe) >= band:
            lit = sum(1 for i in range(0, len(probe), 3 * 64) if probe[i:i + 3] != b'\x00\x00\x00')
            if lit * 100 >= (len(probe) // (3 * 64)) * 40:      # top of the desktop
                break
        time.sleep(0.5)
    # A saturated host (this gate runs inside `make -j24`) can delay the QEMU
    # monitor past its socket timeout, or answer a pmemsave with a short read.
    # Both are the harness losing a race, not a broken scanout, so retry longer
    # and say WHICH one happened -- "frame not readable" alone cost an
    # investigation the first time.
    for _attempt in range(4):
        if data and len(data) >= w * h * 4:
            break
        # The full frame is the REAL LFB dump: write it to the metal-lfb path so
        # the failure report names the dump it actually wanted, not a probe temp.
        data = read_at(phys, w * h * 4, path=dump)
        if data and len(data) >= w * h * 4:
            break
        time.sleep(2)
    if not data or len(data) < w * h * 4:
        rc = p.poll()
        reason = last_dump['reason'] or 'unknown'
        reply = last_dump['reply']
        got = len(data) if data else 0
        # Report the REAL dump path and WHICH reason fired -- never the old
        # ambiguous "no dump: ... temp file absent", which hid whether the monitor
        # acked, the dump was late, or the frame was short.
        print('  SCANOUT: FAIL (dump reason=%s; got %d of %d bytes; dump path=%s;'
              ' qemu rc=%s; last monitor reply=%r)'
              % (reason, got, w * h * 4, dump, rc, reply[-160:]))
        fail += 1
    else:
        def frame_stats(buf):
            seen = set()
            nz = 0
            for i in range(0, len(buf) - 3, 4):
                px = buf[i:i + 3]
                if px != b'\x00\x00\x00':
                    nz += 1
                    if len(seen) < 8000:
                        seen.add(px)
            return nz, len(seen), len(buf) // 4

        # TWO CONSECUTIVE SETTLED FULL FRAMES, or it is not sampled finished.
        #
        # The top-band probe above answers "is the desktop painting", not "has it
        # finished": under `make -j24` a full repaint can be mid-flight with the top
        # band already lit, and one full read then reported 54.1% painted / 3213
        # colours -- a real partial frame, read as a broken scanout. The gate used to
        # take exactly one full frame after the probe.
        #
        # Deadline, not attempt count: a saturated host makes each 3 MB pmemsave
        # slow, so what matters is how long we are willing to wait, not how many
        # tries fit in it.
        best = None
        stable = 0
        # 90 s, not 25: inside the suite the guest is one vCPU competing with 24 compilers
        # and other QEMU boots, and a 25 s deadline expired at 59.9% painted -- a starved
        # guest, not a broken scanout. Each full read costs a 3 MB pmemsave, so poll at 1 s
        # instead of 0.4 s: fewer monitor round-trips leave the guest more CPU to finish.
        deadline = time.time() + 90
        while True:
            nz2, c2, tot = frame_stats(data)
            pct2 = 100.0 * nz2 / max(tot, 1)
            if pct2 >= 90.0 and c2 >= 64:
                stable += 1
                if best is None or pct2 > best[0]:
                    best = (pct2, c2, tot)
                if stable >= 2:
                    break
            else:
                stable = 0
                if best is None or pct2 > best[0]:
                    best = (pct2, c2, tot)
            if time.time() >= deadline:
                break
            more = read_at(phys, w * h * 4, path=dump)
            if more and len(more) >= w * h * 4:
                data = more
            time.sleep(1.0)

        pct, colours, total = best[0], best[1], best[2]
        print(f'  scanout dump: {total} px, non-black {pct:.1f}%, colours {colours}'
              f' ({"settled x2" if stable >= 2 else "NOT settled before deadline"})')
        ok = pct >= 90.0 and colours >= 64 and stable >= 2
        print('  SCANOUT:', 'PASS (the desktop is in the live framebuffer)' if ok
              else 'FAIL (frame empty, flat, or still being repainted)')
        if not ok:
            fail += 1

    # A dead guest makes this the last thing that happens; an unguarded
    # sendall() raised BrokenPipe AFTER both checks printed PASS, so the
    # target "failed" and re-ran the whole boot for nothing.
    try:
        s.sendall(b'quit\n')
    except OSError:
        pass
    s.close()
    time.sleep(1)

p.terminate()
print('test_metal_display:', 'PASS' if fail == 0 else f'FAIL ({fail} check(s))')
sys.exit(0 if fail == 0 else 1)
PY
