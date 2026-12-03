#!/usr/bin/env python3
"""Translate a bounded gfx1030 fragment, not a complete code object."""
import argparse
from pathlib import Path
import struct
import sys

WAVE_SIZE = 64
MAX_WORDS = 32


def translate(blob):
    if not blob or len(blob) % 4 or len(blob) > 4 * MAX_WORDS:
        raise ValueError(f"expected 1–{MAX_WORDS} little-endian 32-bit words")
    words = struct.unpack(f"<{len(blob) // 4}I", blob)
    vectors, scalars = {0}, set()  # only v0 is initialized by the harness
    shared, code = [], []
    pc = 0

    def assign(prefix, initialized, index, expression):
        declaration = "" if index in initialized else "uint "
        code.append(f"    {declaration}{prefix}{index} = {expression};")
        initialized.add(index)

    def fail(reason):
        raise ValueError(f"byte 0x{pc * 4:02x}: {reason}")

    while pc < len(words):
        word = words[pc]
        if word == 0xBF810000:  # s_endpgm, no modifier
            if pc != len(words) - 1:
                fail("trailing words after s_endpgm")
            if 1 not in vectors:
                fail("fragment did not write the output register v1")
            break
        if word & 0xFFFFFF00 == 0xD7600000:  # v_readlane_b32, no modifiers
            if pc + 1 == len(words):
                fail("truncated v_readlane_b32")
            dst = word & 0xFF
            src_word = words[pc + 1]
            src = (src_word & 0x1FF) - 256
            lane = ((src_word >> 9) & 0x1FF) - 128
            if dst > 15 or src_word >> 18 or src not in vectors or not 0 <= lane < WAVE_SIZE:
                fail("unsupported v_readlane_b32 operands (need s0–s15, defined VGPR and lane 0–63)")
            # A different scratch array per instruction avoids a second barrier
            # to keep a later write from racing the previous read.
            scratch = f"lanes_{pc}"
            shared.append(f"groupshared uint {scratch}[{WAVE_SIZE}];")
            code.extend((
                f"    {scratch}[lane] = v{src};",
                "    GroupMemoryBarrierWithGroupSync();",
            ))
            assign("s", scalars, dst, f"{scratch}[{lane}]")
            pc += 2
            continue
        if word & 0xFE000000 == 0x4A000000:  # v_add_nc_u32_e32
            dst = (word >> 17) & 0xFF
            src1 = (word >> 9) & 0xFF
            src0 = word & 0x1FF
            if src0 in scalars:
                lhs = f"s{src0}"
            elif src0 - 256 in vectors:
                lhs = f"v{src0 - 256}"
            else:
                fail("unsupported or uninitialized v_add_nc_u32_e32 first source")
            if src1 not in vectors:
                fail("uninitialized v_add_nc_u32_e32 second source")
            assign("v", vectors, dst, f"{lhs} + v{src1}")
            pc += 1
            continue
        fail(f"unsupported instruction 0x{word:08x}")
    else:
        fail("missing s_endpgm")

    return "\n".join([
        "// Generated from a synthetic gfx1030 fragment; all 64 logical lanes active.",
        "StructuredBuffer<uint> input_values : register(t0);",
        "RWStructuredBuffer<uint4> output_values : register(u0);",
        *shared,
        "",
        f"[numthreads({WAVE_SIZE}, 1, 1)]",
        "void main(uint3 dispatch_id : SV_DispatchThreadID, uint lane : SV_GroupIndex) {",
        "    uint v0 = input_values[dispatch_id.x];",
        *code,
        f"    output_values[dispatch_id.x] = uint4(v1, lane, {WAVE_SIZE}u, 0xC0DEu);",
        "}",
        "",
    ])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("input", type=Path, help="raw gfx1030 .text bytes (not ELF or DXIL)")
    parser.add_argument("output", type=Path, help="destination .hlsl")
    args = parser.parse_args()
    try:
        with args.input.open("rb") as source:
            code = translate(source.read(4 * MAX_WORDS + 1))
        if args.input.resolve() == args.output.resolve():
            raise ValueError("input and output must be different files")
        args.output.write_text(code, encoding="utf-8")
    except (OSError, ValueError) as exc:
        print(f"RDNA 2: {exc}", file=sys.stderr)
        return 2
    return 0


if __name__ == "__main__":
    sys.exit(main())
