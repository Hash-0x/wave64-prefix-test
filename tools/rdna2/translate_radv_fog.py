#!/usr/bin/env python3
"""Lift the bounded vkQuake RADV/NAVI21 basic_notex fragment ABI."""
import argparse
from pathlib import Path
import struct
import sys


def translate(blob):
    if not blob or len(blob) % 4 or len(blob) > 256:
        raise ValueError("expected bounded RADV fragment machine code")
    words = struct.unpack(f"<{len(blob) // 4}I", blob)
    # From the captured pipeline's ACO/NIR interface: attr0 is RGBA
    # vertex colour, attr1.x is w, s2..s4 are fog colour and s5 density.
    regs = {0: ("bary", "i"), 1: ("bary", "j")}
    scalar = {2: "fog_color.r", 3: "fog_color.g", 4: "fog_color.b", 5: "fog_density"}
    code = []
    exported = False
    m0 = False
    pc = 0

    def fail(reason):
        raise ValueError(f"RADV fog byte 0x{start * 4:02x}: {reason}")

    def take():
        nonlocal pc
        if pc >= len(words):
            fail("truncated fragment instruction")
        word = words[pc]
        pc += 1
        return word

    def reg(i):
        if i not in regs:
            fail("uninitialized VGPR")
        return regs[i]

    def assign(dst, ty, expr):
        if dst >= 32:
            fail("VGPR destination outside this profile")
        result = f"t{start}"
        code.append(f"    {'precise ' if ty == 'float' else ''}{ty} {result} = {expr};")
        regs[dst] = (ty, result)

    def fp(field, literal=None):
        if field in scalar:
            return scalar[field]
        if field == 255 and literal is not None:
            return f"asfloat(0x{literal:08x}u)"
        if 256 <= field < 288:
            ty, expr = reg(field - 256)
            if ty == "float":
                return expr
        fail("unsupported or non-floating-point operand")

    def v(i):
        return fp(256 + i)

    def bits(i):
        ty, expr = reg(i)
        if ty != "uint":
            fail("export register is not a packed pair of half-floats")
        return expr

    while pc < len(words):
        start = pc
        word = take()
        if word == 0xBF810000:
            if not exported or pc != len(words):
                fail("expected one terminal export")
            break
        if exported:
            fail("unexpected instruction after export")
        if word == 0xBEFC0306 and not m0:
            m0 = True
        elif word & 0xFC000000 == 0xC8000000:
            dst, phase = (word >> 18) & 255, (word >> 16) & 3
            attr, channel, src = (word >> 10) & 63, (word >> 8) & 3, word & 255
            if (not m0 or dst >= 32 or attr not in (0, 1) or (attr == 1 and channel != 0)):
                fail("unknown interpolation attribute")
            if phase == 0 and reg(src) == ("bary", "i"):
                regs[dst] = ("partial", (attr, channel))
            elif phase == 1 and reg(src) == ("bary", "j") and reg(dst) == ("partial", (attr, channel)):
                regs[dst] = ("float", "input.color." + "rgba"[channel] if attr == 0 else "input.fog")
            else:
                fail("unmatched interpolation phase")
        elif word & 0xFE000000 in (0x10000000, 0x0A000000):
            field = word & 511
            literal = take() if field == 255 else None
            a, b = fp(field, literal), v((word >> 9) & 255)
            assign((word >> 17) & 255, "float", f"{a} * {b}" if word & 0xFE000000 == 0x10000000 else f"{b} - {a}")
        elif word & 0xFFFFFF00 == 0xD5A58000:
            ext = take()
            if ext & ~511 != 0x20000000:
                fail("expected negative input and clamp on v_exp_f32")
            assign(word & 255, "float", f"saturate(exp2(-{fp(ext & 511)}))")
        elif word & 0xFFFFFF00 in (0xD5080000, 0xD54B0000, 0xCC210000, 0xCC220000):
            ext = take()
            fields = (ext & 511, (ext >> 9) & 511, (ext >> 18) & 511)
            if ext >> 27 or fields.count(255) > 1:
                fail("unsupported vector modifiers")
            literal = take() if 255 in fields else None
            op, dst = word & 0xFFFFFF00, word & 255
            a, b = fp(fields[0], literal), fp(fields[1], literal)
            if op == 0xD5080000:
                if fields[2]:
                    fail("unexpected third operand on multiply")
                assign(dst, "float", f"{a} * {b}")
            else:
                c = fp(fields[2], literal)
                expr = f"mad({a}, {b}, {c})"
                if op == 0xD54B0000:
                    assign(dst, "float", expr)
                elif op == 0xCC210000:
                    assign(dst, "uint", f"f32tof16({expr})")
                else:
                    assign(dst, "uint", f"({bits(dst)} & 0xffffu) | (f32tof16({expr}) << 16u)")
        elif word & 0xFE000000 == 0x5E000000:
            a, b = fp(word & 511), v((word >> 9) & 255)
            assign((word >> 17) & 255, "uint", f"half_rtz({a}) | (half_rtz({b}) << 16u)")
        elif word == 0xF8001C0F:
            packed = take()
            if packed >> 16 != 0x8080:
                fail("expected compressed unmodified MRT0 export")
            rg, ba = bits(packed & 255), bits((packed >> 8) & 255)
            code += [
                f"    float4 rgba = f16tof32(uint4({rg} & 0xffffu, {rg} >> 16u, {ba} & 0xffffu, {ba} >> 16u));",
                "    return rgba;",
            ]
            exported = True
        else:
            fail(f"unsupported fragment instruction 0x{word:08x}")
    else:
        fail("missing s_endpgm")

    return "\n".join([
        "// Generated from vkQuake basic_notex.frag compiled by RADV for gfx1030.",
        "cbuffer QuakeFog : register(b2) { float3 fog_color; float fog_density; };",
        "struct Pixel { float4 position : SV_Position; float4 color : COLOR0; float fog : TEXCOORD0; };",
        "// The capture ABI assumes finite depth and normalized finite color inputs.",
        "uint half_rtz(float value) {",
        "    uint bits = f32tof16(value);",
        "    return abs(f16tof32(bits)) > abs(value) ? bits - 1u : bits;",
        "}",
        "float4 main(Pixel input) : SV_Target0 {",
        *code,
        "}",
        "",
    ])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("input", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    try:
        if args.input.resolve() == args.output.resolve():
            raise ValueError("input and output must be different files")
        with args.input.open("rb") as f:
            hlsl = translate(f.read(257))
        args.output.write_text(hlsl, encoding="utf-8")
    except (OSError, ValueError) as exc:
        print(f"RDNA 2 graphics: {exc}", file=sys.stderr)
        return 2
    return 0


if __name__ == "__main__":
    sys.exit(main())
