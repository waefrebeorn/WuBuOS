#!/usr/bin/env python3
"""engines_health.py -- probe one URL, print a single-line JSON health record.

Usage: python3 tools/engines_health.py --check-url URL [--timeout SECONDS]

Prints exactly one line: {"url", "ok", "status", "error"}
  ok      true only when the URL answered with an HTTP status < 400
  status  HTTP status code, or null when the URL never answered
  error   failure description, or null on success
An unreachable URL yields ok:false and exit 0 -- this tool never raises.
Stdlib only.
"""
import argparse
import json
import sys
import urllib.error
import urllib.request


def check_url(url, timeout):
    """Probe url; return the health record dict. Never raises."""
    try:
        req = urllib.request.Request(url, method="GET")
        with urllib.request.urlopen(req, timeout=timeout) as resp:
            status = resp.getcode()
            return {"url": url, "ok": status < 400, "status": status, "error": None}
    except urllib.error.HTTPError as exc:
        return {"url": url, "ok": False, "status": exc.code,
                "error": f"HTTP {exc.code} {exc.reason}"}
    except Exception as exc:  # unreachable, DNS failure, timeout, bad URL, ...
        return {"url": url, "ok": False, "status": None, "error": str(exc)}


def main():
    ap = argparse.ArgumentParser(description="Probe one URL; print one line of JSON.")
    ap.add_argument("--check-url", required=True, metavar="URL", help="URL to probe")
    ap.add_argument("--timeout", type=float, default=5.0, metavar="SECONDS",
                    help="per-request timeout (default: 5.0)")
    args = ap.parse_args()
    result = check_url(args.check_url, args.timeout)
    print(json.dumps(result, separators=(",", ":")))
    return 0


if __name__ == "__main__":
    sys.exit(main())
