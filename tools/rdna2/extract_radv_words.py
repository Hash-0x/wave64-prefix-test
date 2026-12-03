"""Rebuild a binary from RADV's encoded Assembly representation."""
import argparse
from pathlib import Path
import re
import struct
import sys


def extract(text):
    words = []
    previous = None
    for line in text.rstrip("\0\n").splitlines():
        if not line.strip() or re.fullmatch(r"BB\d+:", line.strip()):
            continue
        repeat = re.fullmatch(r"\s*\(then repeated (\d+) times\)\s*", line)
        if repeat:
            n = int(repeat[1])
            if not previous or not 1 <= n <= 256:
                raise ValueError("unexpected ACO repetition")
            words.extend(previous * n)
            continue
        m = re.fullmatch(r"\s*[^;]+;\s*([0-9a-fA-F]{8}(?:\s+[0-9a-fA-F]{8})*)\s*", line)
        if not m:
            raise ValueError("expected an Assembly row with encoded words")
        previous = [int(w, 16) for w in m[1].split()]
        words.extend(previous)
    if not words or len(words) > 32768:
        raise ValueError("unexpected RADV instruction count")
    return struct.pack(f"<{len(words)}I", *words)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("assembly", type=Path)
    parser.add_argument("binary", type=Path)
    args = parser.parse_args()
    try:
        args.binary.write_bytes(extract(args.assembly.read_text()))
    except (OSError, ValueError) as exc:
        print(f"RADV: {exc}", file=sys.stderr)
        sys.exit(2)
