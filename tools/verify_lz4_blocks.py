#!/usr/bin/env python3
"""verify_lz4_blocks.py -- the OTHER direction of the LZ4 oracle.

wubu_lz4_test writes the blocks our encoder produced into $TMPDIR/lz4_ours. This script decompresses
each of them with the reference implementation and compares the result to the original fixture.

Our decoder agreeing with our encoder proves nothing -- a shared misreading of the offset bytes or the
length nibble round-trips perfectly. The reference decoder is the only thing that can say our OUTPUT is
a legal LZ4 block.

Run with /usr/bin/python3: the project venv does not carry lz4, and silently skipping the oracle would
turn this gate into decoration.
"""
import pathlib
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
FIX = ROOT / "tests" / "fixtures" / "lz4"


def main():
    if len(sys.argv) < 2:
        print("usage: verify_lz4_blocks.py <dir of our blocks>")
        return 2
    try:
        import lz4.block
    except ImportError:
        print("verify_lz4_blocks: no lz4 module in this interpreter (use /usr/bin/python3)")
        return 1

    ours = pathlib.Path(sys.argv[1])
    blocks = sorted(ours.glob("*.lz4"))
    if not blocks:
        print(f"verify_lz4_blocks: no blocks in {ours} -- the encoder produced nothing to verify")
        return 1

    bad = 0
    for blk in blocks:
        name = blk.stem
        orig_path = FIX / (name + ".orig")
        if not orig_path.exists():
            print(f"  {name}: no original fixture to compare against")
            bad += 1
            continue
        orig = orig_path.read_bytes()
        raw = blk.read_bytes()
        # A block carries no output size, so the caller supplies it: that is the format, and the exact
        # size is what makes a truncated or over-long decode detectable here.
        try:
            out = lz4.block.decompress(raw, uncompressed_size=len(orig))
        except Exception as exc:  # the reference's own refusal is a failure of OUR encoder
            print(f"  {name}: reference refused our block: {exc}")
            bad += 1
            continue
        if out != orig:
            print(f"  {name}: reference decoded {len(out)} bytes that differ from the original")
            bad += 1
        else:
            print(f"  {name}: reference decoded our block correctly ({len(raw)} -> {len(out)})")

    if bad:
        print(f"verify_lz4_blocks: {bad} of {len(blocks)} block(s) rejected or wrong")
        return 1
    print(f"verify_lz4_blocks: {len(blocks)} of {len(blocks)} blocks decode correctly in the reference")
    return 0


if __name__ == "__main__":
    sys.exit(main())
