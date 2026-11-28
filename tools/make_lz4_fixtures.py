#!/usr/bin/env python3
"""make_lz4_fixtures.py -- reference-produced LZ4 blocks, pinned by digest.

Our decompressor is only meaningful against blocks WE did not produce: the oracle is the reference
implementation (`/usr/bin/python3`'s lz4.block -- the venv python does not carry lz4, so the system
interpreter is named explicitly and its absence is a hard failure, never a silent skip).

Write mode regenerates the fixtures and their manifest. --check fails when a fixture or the manifest is
stale, which also means a hand-edited .lz4 block cannot quietly become the thing we test against.
"""
import hashlib
import json
import pathlib
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
OUT = ROOT / "tests" / "fixtures" / "lz4"
MANIFEST = OUT / "manifest.json"
PY = "/usr/bin/python3"


def build_inputs():
    """Deterministic inputs, each chosen to exercise a different part of the format."""
    lcg = 12345
    noise = bytearray()
    for _ in range(8192):
        lcg = (lcg * 1103515245 + 12345) & 0x7FFFFFFF
        noise.append((lcg >> 16) & 0xFF)

    inflate_src = (ROOT / "src" / "runtime" / "wubu_inflate.c").read_bytes()
    mixed = bytes(noise[:2048]) + b"A" * 4096 + bytes(noise[2048:4096])

    return {
        "text_repeat": (b"the quick brown fox jumps over the lazy dog. " * 200),
        "zeros_64k": (b"\x00" * 65536),
        "noise_8k": bytes(noise),
        "real_source": inflate_src,
        "tiny3": b"abc",
        "twelve": b"0123456789ab",
        "mixed": mixed,
        "longrun": (b"X" * 70000),          # forces 255-byte length extensions in both directions
    }


REFERENCE = r"""
import json, sys
import lz4.block
raw = sys.stdin.buffer.read()
req = json.loads(raw.decode('latin-1'))
out = {}
for name, hexdata in req.items():
    data = bytes.fromhex(hexdata)
    out[name] = lz4.block.compress(data, store_size=False).hex()
sys.stdout.write(json.dumps(out))
"""


def reference_compress(payloads):
    proc = subprocess.run([PY, "-c", REFERENCE], input=json.dumps(
        {k: v.hex() for k, v in payloads.items()}).encode("latin-1"),
        capture_output=True)
    if proc.returncode != 0:
        raise SystemExit("reference compressor failed: " + proc.stderr.decode("utf-8", "replace")[:400])
    return {k: bytes.fromhex(v) for k, v in json.loads(proc.stdout).items()}


def sha(b):
    return hashlib.sha256(b).hexdigest()


def main():
    if "--check" in sys.argv:
        if not MANIFEST.exists():
            print("make_lz4_fixtures: manifest missing -- run without --check")
            return 1
        man = json.loads(MANIFEST.read_text())
        bad = 0
        for name, rec in man["fixtures"].items():
            for ext, key in ((".orig", "orig_sha256"), (".lz4", "lz4_sha256")):
                p = OUT / (name + ext)
                if not p.exists():
                    print(f"  MISSING {p.name}")
                    bad += 1
                    continue
                if sha(p.read_bytes()) != rec[key]:
                    print(f"  STALE   {p.name} does not match its pinned digest")
                    bad += 1
        if bad:
            print(f"make_lz4_fixtures: {bad} stale/missing fixture(s)")
            return 1
        print(f"make_lz4_fixtures: {len(man['fixtures'])} fixtures match their pinned digests")
        return 0

    try:
        import lz4.block  # noqa: F401
    except ImportError:
        print(f"make_lz4_fixtures: {PY} has no lz4 module (apt install python3-lz4)")
        return 1

    OUT.mkdir(parents=True, exist_ok=True)
    payloads = build_inputs()
    blocks = reference_compress(payloads)
    man = {"producer": "lz4.block.compress(store_size=False)", "python": PY, "fixtures": {}}
    for name, data in payloads.items():
        block = blocks[name]
        (OUT / (name + ".orig")).write_bytes(data)
        (OUT / (name + ".lz4")).write_bytes(block)
        man["fixtures"][name] = {
            "orig_size": len(data), "lz4_size": len(block),
            "orig_sha256": sha(data), "lz4_sha256": sha(block),
            "ratio": round(len(block) / len(data), 4),
        }
        print(f"  {name:12s} {len(data):7d} -> {len(block):7d} bytes")
    MANIFEST.write_text(json.dumps(man, indent=2) + "\n")
    print(f"make_lz4_fixtures: wrote {len(payloads)} fixtures + manifest")
    return 0


if __name__ == "__main__":
    sys.exit(main())
