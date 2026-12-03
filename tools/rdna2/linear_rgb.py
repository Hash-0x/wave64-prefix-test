"""Lift the bounded in-place RGB32F exposure kernel emitted by Clang 19."""
import struct


def translate_linear_rgb(blob, arguments):
    if not blob or len(blob) % 4 or len(blob) > 256:
        raise ValueError("invalid RGB32F kernel size")
    words = struct.unpack(f"<{len(blob) // 4}I", blob)
    pc = 0

    def take(*pattern, name):
        nonlocal pc
        if words[pc:pc + len(pattern)] != pattern:
            raise ValueError(f"linear RGB byte 0x{pc * 4:02x}: expected {name}")
        pc += len(pattern)

    def branch():
        nonlocal pc
        if pc >= len(words) or words[pc] >> 16 != 0xBF88 or pc + 1 + (words[pc] & 65535) != len(words) - 1:
            raise ValueError(f"linear RGB byte 0x{pc * 4:02x}: expected EXEC skip to s_endpgm")
        pc += 1

    def load_offset(role):
        return 0xFA000000 | arguments[role]

    if arguments["height"] != arguments["width"] + 4:
        raise ValueError("width and height must be an adjacent pair")
    take(0xF4040002, load_offset("width"), name="kernarg load of width and height")
    # Local id and the shifted group id construct a 64-bit global id.
    take(0xBE870380, 0x8F828706, 0x38020002, 0x7E040203, name="128-thread global index")
    take(0xBF8CC07F, 0x93060001, 0xBE80047E, 0xD4F4007E, 0x00020206,
         name="wait, pixel count and EXEC bounds comparison")
    branch()
    take(0xF4040002, load_offset("rgb"), 0xBF8CC07F, name="load and wait for the RGB32F buffer base")
    take(0xD5767D00, 0x00011901, 0xD5430001, 0x04051902,
         name="64-bit address calculation, 12 bytes per RGB pixel")
    take(0xDC308000, 0x027D0000, 0xBF8C3F70, name="load and wait for the red float")
    take(0xD40D0200, 0x000204FF, 0x7F800000, 0x87FE007E,
         name="mask lanes with either sign of infinity in red; keep NaNs")
    branch()
    take(0xDC348004, 0x037D0000, name="load green and blue at byte offset 4")
    take(0xF4000002, load_offset("scale"), 0xBF8CC07F, name="load and wait for the float exposure")
    take(0x10040400, 0xBF8C3F70, 0x10060600, 0x10080800, name="scale RGB after both loads")
    take(0xDC7C8000, 0x007D0200, 0xBF810000, name="store all three floats to the same pixel and exit")
    if pc != len(words):
        raise ValueError("unexpected bytes after linear RGB kernel")

    return "\n".join([
        "// Generated from a Clang-emitted gfx1030 in-place RGB32F exposure kernel.",
        "RWByteAddressBuffer image_rgb : register(u0);",
        "cbuffer ToneMapParams : register(b0) { uint width; uint height; uint scale_bits; };",
        "[numthreads(128, 1, 1)]",
        "void main(uint3 dispatch_id : SV_DispatchThreadID) {",
        "    uint index = dispatch_id.x;",
        "    [branch] if (index >= width * height) return;",
        "    uint address = index * 12u;",
        "    uint red = image_rgb.Load(address);",
        "    [branch] if ((red & 0x7fffffffu) == 0x7f800000u) return;",
        "    uint2 gb = image_rgb.Load2(address + 4u);",
        "    float3 rgb = asfloat(uint3(red, gb));",
        "    precise float3 scaled = rgb * asfloat(scale_bits);",
        "    image_rgb.Store3(address, asuint(scaled));",
        "}",
        "",
    ])
