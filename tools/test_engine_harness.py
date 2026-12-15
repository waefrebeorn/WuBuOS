#!/usr/bin/env python3
"""test_engine_harness.py - plain-assert self-test for engine_harness.py (no pytest).

Checks:
  1. TOK_PER_UNIT_EST == 33.07
  2. UNIT is a non-empty string
  3. the request helpers against a closed local port return ok False with an
     'error' key and do not raise:
       - post()        (the shared request helper used by ask())
       - ttft_stream() (the streaming helper, http.client based)

Usage:
  python3 tools/test_engine_harness.py   (exit 0 = all pass, 1 = any failure)
"""
import socket
import sys
import traceback
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import engine_harness as eh


def closed_port_base():
    """Reserve a free port, close the listener, return a base URL pointing at it.

    Nothing listens on the port afterwards, so any connect gets ECONNREFUSED.
    """
    s = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    s.bind(("127.0.0.1", 0))
    port = s.getsockname()[1]
    s.close()
    return f"http://127.0.0.1:{port}/v1"


def check_constants():
    assert eh.TOK_PER_UNIT_EST == 33.07, \
        f"TOK_PER_UNIT_EST is {eh.TOK_PER_UNIT_EST!r}, expected 33.07"
    assert isinstance(eh.UNIT, str), f"UNIT is {type(eh.UNIT).__name__}, expected str"
    assert len(eh.UNIT) > 0, "UNIT is an empty string"


def check_closed_port_result(name, result):
    """A helper result against a closed port must be ok False + 'error', never a raise."""
    assert isinstance(result, dict), f"{name} returned {type(result).__name__}, expected dict"
    assert result.get("ok") is False, f"{name} ok={result.get('ok')!r}, expected False"
    assert "error" in result, f"{name} result has no 'error' key: {result!r}"
    assert isinstance(result["error"], str) and result["error"], \
        f"{name} 'error' is empty or not a string: {result['error']!r}"


def check_post(base):
    try:
        r = eh.post(base, {"model": "m", "messages": [{"role": "user", "content": "hi"}]},
                    timeout=5)
    except Exception:
        raise AssertionError(f"post() raised instead of returning an error result:\n"
                             f"{traceback.format_exc()}")
    check_closed_port_result("post", r)


def check_ttft_stream(base):
    try:
        r = eh.ttft_stream(base, "m", "hi", timeout=5)
    except Exception:
        raise AssertionError(f"ttft_stream() raised instead of returning an error result:\n"
                             f"{traceback.format_exc()}")
    check_closed_port_result("ttft_stream", r)


def main():
    base = closed_port_base()
    checks = [
        ("constants", check_constants),
        ("post-closed-port", lambda: check_post(base)),
        ("ttft_stream-closed-port", lambda: check_ttft_stream(base)),
    ]
    failures = []
    for name, fn in checks:
        try:
            fn()
            print(f"PASS {name}")
        except AssertionError as e:
            failures.append(name)
            print(f"FAIL {name}: {e}")
    if failures:
        print(f"\n{len(failures)} check(s) failed: {', '.join(failures)}")
        return 1
    print("\nALL CHECKS PASSED")
    return 0


if __name__ == "__main__":
    sys.exit(main())
