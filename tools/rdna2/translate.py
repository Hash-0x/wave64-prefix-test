#!/usr/bin/env python3
"""Translate a bounded gfx1030 fragment, not a complete code object."""
import argparse
from pathlib import Path
import struct
import sys

from hsaco import MAX_HSACO_BYTES, read_kernel
from image2d import translate_image2d
from linear_rgb import translate_linear_rgb
from gaussian_rgb import translate_gaussian_rgb
from pointwise import translate_pointwise

WAVE_SIZE = 64
MAX_WORDS = 32


def shader_source(shared, code, group_size):
    return "\n".join([
        "// Generated from a synthetic gfx1030 fragment; all lanes initially active.",
        "StructuredBuffer<uint> input_values : register(t0);",
        "RWStructuredBuffer<uint4> output_values : register(u0);",
        *shared,
        "",
        f"[numthreads({group_size}, 1, 1)]",
        "void main(uint3 dispatch_id : SV_DispatchThreadID, uint lane : SV_GroupIndex) {",
        "    uint v0 = input_values[dispatch_id.x];",
        "    uint v2 = lane;",
        *code,
        f"    output_values[dispatch_id.x] = uint4(v1, lane % {WAVE_SIZE}u, {WAVE_SIZE}u, 0xC0DEu);",
        "}",
        "",
    ])


def translate_lds(words, global_buffers=False, bindings=(0, 2)):
    """Lower one ordered LDS exchange in a fully active 128-thread workgroup."""
    group_size = 2 * WAVE_SIZE
    pc = 0
    code = []
    initialized = {0, 2} if not global_buffers else {2, 5}
    reserved = {0, 1, 2, 5, 6} if global_buffers else {0, 1, 2}

    def take(name, mask=0, expected=0):
        nonlocal pc
        if pc >= len(words) or (words[pc] & mask) != expected:
            raise ValueError(f"byte 0x{pc * 4:02x}: expected {name}")
        word = words[pc]
        pc += 1
        return word

    def vop2(name, opcode):
        word = take(name, 0xFE000000, opcode)
        return (word >> 17) & 0xFF, (word >> 9) & 0xFF, word & 0x1FF

    def assign(reg, expression):
        declaration = "" if reg in initialized else "uint "
        code.append(f"    {declaration}v{reg} = {expression};")
        initialized.add(reg)

    def address(source):
        dst, src, shift = vop2("v_lshlrev_b32_e32 for an LDS byte address", 0x34000000)
        if dst in reserved or src != source or shift != 130:
            raise ValueError("LDS address must be the tracked in-bounds index shifted left by 2")
        assign(dst, f"v{src} << 2u")
        return dst

    if global_buffers:
        take("v6 = global thread ID v5 shifted left by 2", 0xFFFFFFFF, 0x340C0A82)
        assign(6, "v5 << 2u")
        take("v0 = 0 for inactive input lanes", 0xFFFFFFFF, 0x7E000280)
        assign(0, "0u")
        take("v_cmp_lt_u32_e64 into s[4:5]", 0xFFFFFFFF, 0xD4C10004)
        take("compare global index v5 against logical count s8", 0xFFFFFFFF, 0x00001105)
        code.append("    bool in_range = v5 < element_count;")
        take("save EXEC and apply the bounds mask before the load", 0xFFFFFFFF, 0xBE862404)
        take("global_load_dword with scalar base and zero offset", 0xFFFFFFFF, 0xDC308000)
        take("global_load_dword operands (input t0)", 0xFFFFFFFF, (bindings[0] << 16) | 6)
        take("s_waitcnt vmcnt(0) after the global load", 0xFFFFFFFF, 0xBF8C3F70)
        take("restore full EXEC before LDS or its barrier", 0xFFFFFFFF, 0xBEFE0406)
        code.append("    [branch] if (in_range) { v0 = global_input.Load(v6); }")

    write_addr = address(2)
    take("ds_write_b32 with zero offset in LDS", 0xFFFFFFFF, 0xD8340000)
    take("ds_write_b32 operands: tracked address and v0", 0xFFFFFFFF, write_addr)
    code.append(f"    lds_data[v{write_addr} >> 2u] = v0;")

    take("s_waitcnt lgkmcnt(0) after the LDS write", 0xFFFFFFFF, 0xBF8CC07F)
    take("s_barrier before any LDS read", 0xFFFFFFFF, 0xBF8A0000)
    # The validated wait + barrier lower to a single HLSL group barrier.
    code.append("    GroupMemoryBarrierWithGroupSync();")

    dst, src, immediate = vop2("v_xor_b32_e32 for the LDS read index", 0x3A000000)
    if src != 2 or dst in reserved or not 128 <= immediate <= 192:
        raise ValueError("LDS read index must XOR v2 with an inline mask 0–64")
    assign(dst, f"v{src} ^ {immediate - 128}u")
    # XOR with a mask below 128 preserves the proven index range [0, 127].
    read_addr = address(dst)
    take("ds_read_b32 with zero offset in LDS", 0xFFFFFFFF, 0xD8D80000)
    take("ds_read_b32 operands: tracked address into v1", 0xFFFFFFFF, 0x01000000 | read_addr)
    take("s_waitcnt lgkmcnt(0) after the LDS read", 0xFFFFFFFF, 0xBF8CC07F)
    assign(1, f"lds_data[v{read_addr} >> 2u]")
    if global_buffers:
        take("save EXEC and apply the same bounds mask before the store", 0xFFFFFFFF, 0xBE862404)
        take("global_store_dword with scalar base and zero offset", 0xFFFFFFFF, 0xDC708000)
        take("global_store_dword operands (output u0)", 0xFFFFFFFF, (bindings[1] << 16) | 0x106)
        take("s_waitcnt_vscnt null, 0 after the store", 0xFFFFFFFF, 0xBBFD0000)
        take("restore full EXEC after the store", 0xFFFFFFFF, 0xBEFE0406)
        code.append("    [branch] if (in_range) { global_output.Store(v6, v1); }")
    take("s_endpgm", 0xFFFFFFFF, 0xBF810000)
    if pc != len(words):
        raise ValueError("trailing words after s_endpgm")
    if global_buffers:
        return "\n".join([
            "// Generated from a synthetic gfx1030 fragment with a fixed global-buffer ABI.",
            "ByteAddressBuffer global_input : register(t0);",
            "RWByteAddressBuffer global_output : register(u0);",
            "cbuffer ProbeParameters : register(b0) { uint element_count; };",
            f"groupshared uint lds_data[{group_size}];",
            f"[numthreads({group_size}, 1, 1)]",
            "void main(uint3 dispatch_id : SV_DispatchThreadID, uint lane : SV_GroupIndex) {",
            "    uint v2 = lane;",
            "    uint v5 = dispatch_id.x;",
            *code,
            "}",
            "",
        ])
    return shader_source([f"groupshared uint lds_data[{group_size}];"], code, group_size)


def translate(blob, group_size=WAVE_SIZE, *, global_buffers=False):
    if not blob or len(blob) % 4 or len(blob) > 4 * MAX_WORDS:
        raise ValueError(f"expected 1–{MAX_WORDS} little-endian 32-bit words")
    words = struct.unpack(f"<{len(blob) // 4}I", blob)
    if group_size == 2 * WAVE_SIZE:
        return translate_lds(words, global_buffers)
    if global_buffers:
        raise ValueError("the global-buffer ABI requires a 128-thread workgroup")
    if group_size != WAVE_SIZE:
        raise ValueError("only 64-thread wave or 128-thread LDS profiles are supported")
    vectors, scalars = {0, 2}, set()  # v0 = input; v2 = logical lane ID
    shared, code = [], []
    phase = None  # one structured EXEC region at most: save, then, else, restored
    masked_write = False
    pc = 0

    def assign(prefix, initialized, index, expression):
        declaration = "" if index in initialized else "uint "
        code.append(f"    {declaration}{prefix}{index} = {expression};")
        initialized.add(index)

    def fail(reason):
        raise ValueError(f"byte 0x{pc * 4:02x}: {reason}")

    while pc < len(words):
        word = words[pc]
        if phase == "save":
            if word != 0xBE862404:  # s_and_saveexec_b64 s[6:7], s[4:5]
                fail("expected s_and_saveexec_b64 after the lane comparison")
            if 1 not in vectors:
                code.append("    uint v1;")
            code.append("    if (lane_in_first_mask) {")
            phase = "then"
            pc += 1
            continue
        if word == 0x89FE067E:  # s_xor_b64 exec, exec, s[6:7]
            if phase != "then" or not masked_write:
                fail("expected a v1 write under the first EXEC mask before switching")
            code.append("    } else {")
            phase, masked_write = "else", False
            pc += 1
            continue
        if word == 0xBEFE0406:  # s_mov_b64 exec, s[6:7]
            if phase != "else" or not masked_write:
                fail("expected a v1 write under the second EXEC mask before restoring")
            code.append("    }")
            vectors.add(1)  # both complementary masks assigned v1
            phase = "restored"
            pc += 1
            continue
        if phase in ("then", "else") and (word & 0xFE000000) != 0x4A000000:
            fail("only a vector add is allowed under these EXEC masks; no barriers or early termination")
        if word == 0xD4C10004:  # v_cmp_lt_u32_e64 s[4:5], v2, inline lane threshold
            if phase is not None or scalars.intersection({4, 5, 6, 7}):
                fail("expected one EXEC region with unused mask registers s4–s7")
            if pc + 1 == len(words):
                fail("truncated lane comparison")
            operands = words[pc + 1]
            limit = ((operands >> 9) & 0x1FF) - 128
            if operands >> 18 or operands & 0x1FF != 258 or not 1 <= limit < WAVE_SIZE:
                fail("unsupported lane comparison operands (need v2 and inline limit 1–63)")
            code.append(f"    bool lane_in_first_mask = v2 < {limit}u;")
            phase = "save"
            pc += 2
            continue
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
            if phase in ("then", "else"):
                if dst != 1 or masked_write:
                    fail("each EXEC mask must contain exactly one write to v1")
                code.append(f"        v1 = {lhs} + v{src1};")
                masked_write = True
            else:
                assign("v", vectors, dst, f"{lhs} + v{src1}")
            pc += 1
            continue
        fail(f"unsupported instruction 0x{word:08x}")
    else:
        fail("missing s_endpgm")

    return shader_source(shared, code, group_size)


def translate_hsaco(blob, name, *, texture2d=False):
    code, offsets, lds_size, compiled, image_vgprs = read_kernel(blob, name)
    if image_vgprs is not None:
        if texture2d:
            raise ValueError("native image kernels do not use --texture2d retargeting")
        return translate_image2d(code, offsets, image_vgprs)
    if compiled and "weight" in offsets:
        if texture2d:
            raise ValueError("scanline RGB Gaussian does not support --texture2d")
        return translate_gaussian_rgb(code, offsets)
    if compiled and "rgb" in offsets:
        if texture2d:
            raise ValueError("in-place RGB32F does not support --texture2d")
        return translate_linear_rgb(code, offsets)
    if compiled:
        return translate_pointwise(code, offsets, exchange=lds_size == 512, texture2d=texture2d)
    if texture2d:
        raise ValueError("the texture2d ABI requires a compiled pointwise kernel")
    if len(code) % 4 or not 10 * 4 < len(code) <= (10 + MAX_WORDS) * 4:
        raise ValueError("unexpected kernel instruction length")
    words = struct.unpack(f"<{len(code) // 4}I", code)
    registers = {}
    seen = set()
    for pc in (0, 2, 4):
        op, operand = words[pc:pc + 2]
        reg = (op >> 6) & 0x7F
        offset = operand & 0x1FFFFF
        role = offsets.get(offset)
        expected = 0xF4000000 if role == "count" else 0xF4040000
        if (role is None or role in registers or op != (expected | (reg << 6))
                or operand != (0xFA000000 | offset)
                or reg not in ((8,) if role == "count" else (12, 14)) or reg in seen):
            raise ValueError(f"byte 0x{pc * 4:02x}: invalid kernarg load or binding")
        registers[role] = reg
        seen.add(reg)
    # Validate that the compiled prologue computes the same indices as
    # SV_GroupIndex and SV_DispatchThreadID, using the descriptor-checked ABI.
    if words[6:10] != (0xBF8CC07F, 0x7E040300, 0x8F098702, 0x4A0A0409):
        raise ValueError("expected kernarg wait and 128-thread global-index prologue")
    return translate_lds(words[10:], True, (registers["read_only"], registers["write_only"]))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("input", type=Path, help="raw gfx1030 .text or linked .hsaco (with --kernel)")
    parser.add_argument("output", type=Path, help="destination .hlsl")
    parser.add_argument("--group-size", type=int, choices=(64, 128),
                        help="workgroup ABI: 64 for wave instructions, 128 for the LDS exchange")
    parser.add_argument("--global-buffers", action="store_true",
                        help="use the fixed t0/u0/b0 global-buffer ABI (requires --group-size 128)")
    parser.add_argument("--kernel", help="select a named kernel from a linked AMDHSA .hsaco")
    parser.add_argument("--texture2d", action="store_true",
                        help="retarget a straight --kernel to two D3D12 R32_UINT textures")
    args = parser.parse_args()
    try:
        if args.texture2d and args.kernel is None:
            raise ValueError("--texture2d requires --kernel")
        with args.input.open("rb") as source:
            if args.kernel is not None:
                if args.global_buffers or args.group_size is not None:
                    raise ValueError("--kernel gets its interface from ELF; omit raw input flags")
                code = translate_hsaco(source.read(MAX_HSACO_BYTES + 1), args.kernel,
                                       texture2d=args.texture2d)
            else:
                code = translate(source.read(4 * MAX_WORDS + 1), args.group_size or WAVE_SIZE,
                                 global_buffers=args.global_buffers)
        if args.input.resolve() == args.output.resolve():
            raise ValueError("input and output must be different files")
        args.output.write_text(code, encoding="utf-8")
    except (OSError, ValueError) as exc:
        print(f"RDNA 2: {exc}", file=sys.stderr)
        return 2
    return 0


if __name__ == "__main__":
    sys.exit(main())
