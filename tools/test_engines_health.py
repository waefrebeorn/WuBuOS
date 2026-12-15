#!/usr/bin/env python3
"""Self-contained gate for tools/engines_health.py -- plain asserts, no pytest.

Runs the real script as a subprocess (stdlib only):
  1. --check-url against a closed local port: the tool must still exit 0
     (a health probe reports, it does not crash) and its stdout must parse
     as JSON with "ok": false.
  2. --help: exits 0 and prints usage text.

The closed port is obtained by binding 127.0.0.1:0, reading the ephemeral
port, and closing the socket -- nothing is listening on it, so the probe
gets connection-refused. We re-verify the port is closed right before the
run so the gate is deterministic.

Exit 0 = ALL PASS; any failure raises AssertionError with a diagnostic.
"""
import json
import os
import socket
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
SCRIPT = os.path.join(HERE, "engines_health.py")


def run(args, timeout=60):
    """Run engines_health.py with args; return CompletedProcess (text mode)."""
    assert os.path.exists(SCRIPT), f"missing script: {SCRIPT}"
    return subprocess.run(
        [sys.executable, SCRIPT] + args,
        capture_output=True, text=True, timeout=timeout,
    )


def closed_port():
    """Return an ephemeral port on 127.0.0.1 that nothing is listening on."""
    s = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    s.bind(("127.0.0.1", 0))
    port = s.getsockname()[1]
    s.close()
    # Determinism guard: confirm the port really is closed (connect refused).
    probe = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    probe.settimeout(2)
    try:
        probe.connect(("127.0.0.1", port))
    except (ConnectionRefusedError, OSError):
        return port  # closed as intended
    finally:
        probe.close()
    raise AssertionError(
        f"port {port} on 127.0.0.1 is unexpectedly open; cannot test closed-port path"
    )


# --- 1. --check-url against a closed port ----------------------------------
port = closed_port()
url = f"http://127.0.0.1:{port}/"
p = run(["--check-url", url])
assert p.returncode == 0, (
    f"--check-url {url} exited {p.returncode}; stderr: {p.stderr.strip()!r}"
)
try:
    data = json.loads(p.stdout)
except ValueError as e:
    raise AssertionError(
        f"--check-url output is not valid JSON: {e}\n"
        f"first 200 chars: {p.stdout[:200]!r}"
    ) from e
assert isinstance(data, dict), (
    f"--check-url JSON parsed to {type(data).__name__}, want object: {data!r}"
)
assert "ok" in data, f"--check-url JSON missing key 'ok': {data!r}"
assert data["ok"] is False, (
    f"--check-url against closed port {url} reported ok={data['ok']!r}, want False"
)

# --- 2. --help --------------------------------------------------------------
p = run(["--help"])
assert p.returncode == 0, (
    f"--help exited {p.returncode}; stderr: {p.stderr.strip()!r}"
)
assert p.stdout.strip(), "--help printed no usage text"

print(f"test_engines_health: ALL PASS (closed port {port} -> ok:false, exit 0)")