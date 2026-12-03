"""Decode the narrow gfx1030 native 2D image ABI used by the WARP demo."""
import struct


def translate_image2d(blob, arguments):
    if not blob or len(blob) % 4 or len(blob) > 256:
        raise ValueError("invalid native image kernel size")
    words = struct.unpack(f"<{len(blob) // 4}I", blob)
    pc = 0

    def fail(reason):
        raise ValueError(f"image2d byte 0x{pc * 4:02x}: {reason}")

    def take(name, mask=0, bits=0):
        nonlocal pc
        if pc >= len(words) or (words[pc] & mask) != bits:
            fail(f"expected {name}")
        word = words[pc]
        pc += 1
        return word

    def exact(word, name):
        return take(name, 0xFFFFFFFF, word)

    def displacement():
        return take("scalar immediate byte offset", 0xFFE00000, 0xFA000000) & 0x1FFFFF

    exact(0xF4080100, "load both image-handle pointers from kernarg into s[4:7]")
    offset = displacement()
    pointer_roles = {4: arguments.get(offset), 6: arguments.get(offset + 8)}
    if set(pointer_roles.values()) != {"read_only", "write_only"}:
        fail("image handle load does not match the two declared image arguments")
    exact(0xF4040200, "load width and height from kernarg into s[8:9]")
    offset = displacement()
    if (arguments.get(offset), arguments.get(offset + 4)) != ("width", "height"):
        fail("dimension load does not match width and height metadata")
    x = take("v_lshl_or_b32 for X", 0xFFFFFF00, 0xD76F0000) & 255
    exact(0x04010802, "X = group ID x * 16 + local ID x")
    y = take("v_lshl_or_b32 for Y", 0xFFFFFF00, 0xD76F0000) & 255
    exact(0x04050603, "Y = group ID y * 8 + local ID y")
    if x < 2 or y >= 6 or y != x + 1:
        fail("expected a consecutive X/Y pair preserving the entry local IDs")
    exact(0xBF8CC07F, "s_waitcnt lgkmcnt(0) before dereferencing image handles")

    descriptors = {}
    for _ in range(2):
        op = take("s_load_dwordx8 for an image descriptor", 0xFFFFE000, 0xF40C0000)
        base = (op & 63) * 2
        dst = (op >> 6) & 127
        if (base not in pointer_roles or dst not in (16, 24)
                or dst in descriptors or pointer_roles[base] in descriptors.values()):
            fail("descriptor must come from its own metadata-declared handle")
        exact(0xFA000000, "descriptor at offset zero")
        descriptors[dst] = pointer_roles[base]
    exact(0xBF8CC07F, "s_waitcnt lgkmcnt(0) before image instructions")

    exact(0xD4C1000A, "compare X against width")
    exact((8 << 9) | (256 + x), "X/width comparison operands")
    exact(0xD4C1000C, "compare Y against height")
    exact((9 << 9) | (256 + y), "Y/height comparison operands")
    exact(0x878A0C0A, "combine both bounds masks")
    exact(0xBE8E240A, "apply the rectangular bounds mask to EXEC")
    skip = take("s_cbranch_execz to s_endpgm", 0xFFFF0000, 0xBF880000) & 65535
    if pc + skip != len(words) - 1 or words[-1] != 0xBF810000:
        fail("out-of-range lanes must skip directly to s_endpgm")

    def access(bits, role):
        take(f"{'image_load' if role == 'read_only' else 'image_store'} dim:2D dmask:0x1 unorm",
             0xFFFFFFFF, bits)
        operands = take("image address, data and descriptor")
        address = operands & 255
        data = (operands >> 8) & 255
        descriptor = ((operands >> 16) & 31) * 4
        if operands >> 21 or address != x or descriptors.get(descriptor) != role or data >= 6 or data in (x, y):
            fail("image coordinates or descriptor role do not match the verified ABI")
        return data

    loaded = access(0xF0001108, "read_only")
    exact(0xBF8C3F70, "s_waitcnt vmcnt(0) before using the image result")
    regs = {loaded: "sample_value"}
    code = ["        uint sample_value = input_texture.Load(int3(pixel, 0));"]

    def val(field, literal=None):
        if 128 <= field <= 192:
            return f"{field - 128}u"
        if field == 255 and literal is not None:
            return f"0x{literal:08x}u"
        if 256 <= field <= 511 and field - 256 in regs:
            return regs[field - 256]
        fail("unsupported or uninitialized pixel arithmetic operand")

    while pc < len(words) and words[pc] != 0xF0201108:
        op = take("pixel arithmetic or image_store")
        kind = op & 0xFE000000
        if kind in (0x2C000000, 0x36000000, 0x4A000000):
            field = op & 511
            literal = take("full-width literal") if field == 255 else None
            a, b = val(field, literal), val(256 + ((op >> 9) & 255))
            dst = (op >> 17) & 255
            if kind == 0x2C000000:
                expr = f"{b} >> ({a} & 31u)"
            elif kind == 0x36000000:
                expr = f"{a} & {b}"
            else:
                expr = f"{a} + {b}"
        elif (op & 0xFFFFFF00) in (0xD5480000, 0xD7710000, 0xD7720000):
            ext = take("three arithmetic operands", 0xF8000000, 0)
            fields = (ext & 511, (ext >> 9) & 511, (ext >> 18) & 511)
            if fields.count(255) > 1:
                fail("more than one literal operand")
            literal = take("full-width literal") if 255 in fields else None
            a, b, c = (val(field, literal) for field in fields)
            dst = op & 255
            if (op & 0xFFFFFF00) == 0xD5480000:
                start, size = fields[1] - 128, fields[2] - 128
                if not 0 <= start < 32 or not 1 <= size <= 31 or start + size > 32:
                    fail("bitfield extraction requires a proven inline range")
                expr = f"({a} >> {start}u) & 0x{((1 << size) - 1):08x}u"
            elif (op & 0xFFFFFF00) == 0xD7710000:
                expr = f"({a} & {b}) | {c}"
            else:
                expr = f"{a} | {b} | {c}"
        else:
            fail(f"unsupported pixel instruction 0x{op:08x}")
        if dst >= 6 or dst in (x, y):
            fail("arithmetic may not clobber the coordinates or leave the supported VGPR range")
        regs[dst] = f"t{pc}"
        code.append(f"        uint t{pc} = {expr};")

    output = access(0xF0201108, "write_only")
    if output not in regs:
        fail("image_store reads an uninitialized value")
    exact(0xBBFD0000, "s_waitcnt_vscnt null, 0 after image_store")
    exact(0xBF810000, "s_endpgm")
    if pc != len(words):
        fail("trailing words after s_endpgm")

    return "\n".join([
        "// Generated from native gfx1030 image_load/image_store instructions.",
        "Texture2D<uint> input_texture : register(t0);",
        "RWTexture2D<uint> output_texture : register(u0);",
        "cbuffer TextureDimensions : register(b0) { uint width; uint height; };",
        "[numthreads(16, 8, 1)]",
        "void main(uint3 dispatch_id : SV_DispatchThreadID) {",
        "    uint2 pixel = dispatch_id.xy;",
        "    [branch] if (pixel.x < width && pixel.y < height) {",
        *code,
        f"        output_texture[pixel] = {regs[output]};",
        "    }",
        "}",
        "",
    ])
