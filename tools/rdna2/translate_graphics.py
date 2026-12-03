#!/usr/bin/env python3
"""Lift the first bounded AMD PAL gfx1030 vertex and pixel stages to HLSL."""
import argparse
from io import BytesIO
from pathlib import Path
import struct
import sys

MAX_OBJECT = 64 * 1024


def _unique_map(pairs):
    seen = {}
    for key, value in pairs:
        if not isinstance(key, (str, int)) or key in seen:
            raise ValueError("invalid or duplicate PAL metadata key")
        seen[key] = value
    return seen


def read_pal(blob, entry, stage):
    try:
        from elftools.common.exceptions import ELFError
        from elftools.elf.elffile import ELFFile
        import msgpack
    except ImportError as exc:
        raise ValueError("install requirements-hsaco.txt to read AMD PAL") from exc
    if not 64 <= len(blob) <= MAX_OBJECT or blob[:9] != b"\x7fELF\x02\x01\x01\x41\x00":
        raise ValueError("expected bounded AMD PAL ELF64 LE object")
    try:
        elf = ELFFile(BytesIO(blob))
        if elf["e_machine"] != "EM_AMDGPU" or elf["e_type"] != "ET_REL" or elf["e_flags"] != 0x36:
            raise ValueError("only gfx1030 AMD PAL relocatable objects are supported")
        count = elf["e_shnum"]
        if not 1 <= count <= 64 or elf["e_shentsize"] != 64 or elf["e_shoff"] + 64 * count > len(blob):
            raise ValueError("invalid section table")
        sections = list(elf.iter_sections())
        by_name = {}
        for sec in sections:
            if (sec.name in by_name or sec["sh_offset"] + sec["sh_size"] > len(blob)
                    or sec["sh_type"] in ("SHT_REL", "SHT_RELA", "SHT_RELR", "SHT_NOBITS")
                    or sec["sh_flags"] & 0x800):
                raise ValueError("unsupported section, relocation or compression")
            by_name[sec.name] = sec
        note, table = by_name[".note"], by_name[".symtab"]
        if note["sh_type"] != "SHT_NOTE" or table["sh_type"] != "SHT_SYMTAB" or table["sh_entsize"] != 24:
            raise ValueError("invalid PAL note or symbol table")
        notes = [n for n in note.iter_notes() if n.n_type == 32 and n.n_name == "AMDGPU"]
        if len(notes) != 1 or not 1 <= notes[0].n_descsz <= 4096:
            raise ValueError("expected one bounded AMD PAL metadata note")
        meta = msgpack.unpackb(notes[0].n_desc, strict_map_key=False, object_pairs_hook=_unique_map)
        pipelines = meta["amdpal.pipelines"]
        if len(pipelines) != 1 or set(pipelines[0][".hardware_stages"]) != {"." + stage}:
            raise ValueError("requested stage does not match the PAL metadata")
        registers = pipelines[0][".registers"]
        if stage == "ps" and (registers.get(41395), registers.get(41396)) != (3, 3):
            raise ValueError("the PS ABI requires perspective-centre I/J inputs")
        info = pipelines[0][".hardware_stages"]["." + stage]
        if (info[".entry_point"] != entry or info[".scratch_memory_size"] != 0
                or info[".sgpr_count"] != (16 if stage == "vs" else 1)
                or type(info[".vgpr_count"]) is not int or not 1 <= info[".vgpr_count"] <= 32):
            raise ValueError("unsupported vertex/pixel entry ABI")
        matches = table.get_symbol_by_name(entry) or []
        if len(matches) != 1 or matches[0]["st_info"]["type"] != "STT_FUNC":
            raise ValueError("missing or ambiguous stage entry symbol")
        symbol = matches[0]
        index, size, offset = symbol["st_shndx"], symbol["st_size"], symbol["st_value"]
        if not isinstance(index, int) or not 0 < index < count:
            raise ValueError("invalid stage symbol section")
        section = sections[index]
        if (section.name != ".text" or section["sh_type"] != "SHT_PROGBITS"
                or not 0 < size <= 512 or size % 4 or offset % 4 or offset + size > section["sh_size"]):
            raise ValueError("stage code extent outside supported .text")
        return section.data()[offset:offset + size], info[".vgpr_count"]
    except (ELFError, struct.error, IndexError, KeyError, TypeError) as exc:
        raise ValueError("malformed AMD PAL object") from exc


def translate_graphics(blob, entry, stage):
    if stage not in ("vs", "ps"):
        raise ValueError("expected vs or ps")
    code, vgprs = read_pal(blob, entry, stage)
    words = struct.unpack(f"<{len(code) // 4}I", code)
    if stage == "vs":
        regs = {i: ("float", expr) for i, expr in enumerate(
            ("input.position.x", "input.position.y", "input.position.z",
             "input.color.r", "input.color.g", "input.color.b"))}
    else:
        regs = {0: ("barycentric", "i"), 1: ("barycentric", "j")}
    declarations, exports = [], {}
    mask_loaded = False
    pc = 0

    def fail(reason):
        raise ValueError(f"{stage} byte 0x{start * 4:02x}: {reason}")

    def take():
        nonlocal pc
        if pc >= len(words):
            fail("truncated graphics instruction")
        word = words[pc]
        pc += 1
        return word

    def reg(index):
        if not 0 <= index < vgprs or index not in regs:
            fail("graphics VGPR read before initialization or out of range")
        return regs[index]

    def assign(index, kind, value):
        if index >= vgprs:
            fail("graphics VGPR destination out of range")
        name = f"t{start}"
        declarations.append(f"    {'precise ' if kind == 'float' else ''}{kind} {name} = {value};")
        regs[index] = (kind, name)

    def operand(field, kind, literal=None):
        if field < 16 and stage == "vs" and kind == "float":
            return f"rows[{field // 4}][{field % 4}]"
        if 256 <= field <= 511:
            ty, expr = reg(field - 256)
            if ty != kind:
                fail("operand type disagrees with graphics instruction")
            return expr
        if kind == "float" and field in (240, 242):
            return ".5f" if field == 240 else "1.f"
        if kind == "uint" and 128 <= field <= 192:
            return f"{field - 128}u"
        if field == 255 and literal is not None:
            value = f"0x{literal:08x}u"
            return f"asfloat({value})" if kind == "float" else value
        fail("unsupported graphics operand")

    def vector(index, kind):
        return operand(256 + index, kind)

    while pc < len(words):
        start = pc
        w = take()
        if w == 0xBF810000:
            if pc != len(words):
                fail("unexpected words after s_endpgm")
            break
        if w in (0xF80008CF, 0xF800020F, 0xF8001801):
            ext = take()
            if stage == "vs" and w != 0xF8001801:
                target = "position" if w == 0xF80008CF else "color"
                expr = "float4(" + ", ".join(vector((ext >> (8 * i)) & 255, "float") for i in range(4)) + ")"
            elif stage == "ps" and w == 0xF8001801 and not ext >> 8:
                target = "mrt0"
                expr = vector(ext & 255, "uint")
            else:
                fail("unexpected export target, mask or stage")
            if target in exports:
                fail("duplicate graphics export")
            name = f"export_{target}"
            declarations.append(f"    {'uint' if stage == 'ps' else 'float4'} {name} = {expr};")
            exports[target] = name
            continue
        if w == 0xBEFC0300 and stage == "ps" and not mask_loaded:
            mask_loaded = True  # m0 reads the synthetic PAL primitive mask.
            continue
        if w & 0xFC000000 == 0xC8000000 and stage == "ps":
            dst, phase = (w >> 18) & 255, (w >> 16) & 3
            attr, channel, src = (w >> 10) & 63, (w >> 8) & 3, w & 255
            if not mask_loaded or attr != 0 or channel > 2 or dst >= vgprs:
                fail("only attr0 RGB perspective interpolation is supported")
            if phase == 0 and reg(src) == ("barycentric", "i"):
                regs[dst] = ("partial", channel)
            elif phase == 1 and reg(src) == ("barycentric", "j") and reg(dst) == ("partial", channel):
                # The D3D12 rasterizer supplies the complete perspective varying.
                regs[dst] = ("float", "input.color." + "rgb"[channel])
            else:
                fail("unmatched interpolation phase or barycentric input")
            continue
        kind = w & 0xFE000000
        if kind in (0x06000000, 0x10000000):
            field = w & 511
            literal = take() if field == 255 else None
            a, b = operand(field, "float", literal), vector((w >> 9) & 255, "float")
            assign((w >> 17) & 255, "float", f"{a} {'+' if kind == 0x06000000 else '*'} {b}")
        elif w & 0xFE01FE00 == 0x7E000200:  # V_MOV_B32
            assign((w >> 17) & 255, "float", operand(w & 511, "float"))
        elif w & 0xFE01FE00 == 0x7E000E00 and stage == "ps":  # V_CVT_U32_F32
            field = w & 511
            if field == 249:
                ext = take()
                if ext & 0xFFFFFF00 != 0x00060500:
                    fail("only SDWA WORD_1 with zero padding is supported")
                expr = f"((uint({vector(ext & 255, 'float')}) & 65535u) << 16u)"
            else:
                expr = f"uint({operand(field, 'float')})"
            assign((w >> 17) & 255, "uint", expr)
        elif w & 0xFFFFFF00 in (0xD76F0000, 0xD7720000) and stage == "ps":
            ext = take()
            fields = (ext & 511, (ext >> 9) & 511, (ext >> 18) & 511)
            if ext >> 27 or fields.count(255) > 1:
                fail("unsupported integer export modifiers")
            literal = take() if 255 in fields else None
            a, b, c = (operand(field, "uint", literal) for field in fields)
            expr = f"({a} << ({b} & 31u)) | {c}" if w & 0xFFFFFF00 == 0xD76F0000 else f"{a} | {b} | {c}"
            assign(w & 255, "uint", expr)
        else:
            fail(f"unsupported graphics instruction 0x{w:08x}")
    else:
        fail("missing s_endpgm")

    if stage == "vs" and set(exports) == {"position", "color"}:
        return "\n".join([
            "// Generated from AMD PAL gfx1030 vector arithmetic and EXP.",
            "cbuffer Camera : register(b1) { float4 rows[4]; };",
            "struct Vertex { float3 position : POSITION; float3 color : COLOR0; };",
            "struct Pixel { float4 position : SV_Position; float4 color : COLOR0; };",
            "Pixel main(Vertex input) {", *declarations,
            "    Pixel output;", "    output.position = export_position;", "    output.color = export_color;",
            "    return output;", "}", "",
        ])
    if stage == "ps" and set(exports) == {"mrt0"}:
        return "\n".join([
            "// Generated from AMD PAL gfx1030 interpolation, packing and EXP.",
            "struct Pixel { float4 position : SV_Position; float4 color : COLOR0; };",
            "uint main(Pixel input) : SV_Target0 {", *declarations,
            "    return export_mrt0;", "}", "",
        ])
    raise ValueError(f"{stage} does not export the required outputs")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--stage", choices=("vs", "ps"), required=True)
    parser.add_argument("--entry", required=True)
    parser.add_argument("input", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    try:
        if args.input.resolve() == args.output.resolve():
            raise ValueError("input and output must be different files")
        with args.input.open("rb") as f:
            hlsl = translate_graphics(f.read(MAX_OBJECT + 1), args.entry, args.stage)
        args.output.write_text(hlsl, encoding="utf-8")
    except (OSError, ValueError) as exc:
        print(f"RDNA 2 graphics: {exc}", file=sys.stderr)
        return 2
    return 0


if __name__ == "__main__":
    sys.exit(main())
