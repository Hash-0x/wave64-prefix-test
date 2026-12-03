"""Decode the gfx1030 subset used by LuxCore's RGB32F Gaussian kernels.

This is a bounded instruction lift, not a reconstruction from the kernel name.
No cross-lane operations are accepted. Memory reads are synchronous in HLSL,
and original waits/prefetch hints need no corresponding target instruction.
"""
from dataclasses import dataclass
import re
import struct


@dataclass
class Instruction:
    start: int
    end: int
    lines: list
    branch: tuple | None = None
    scalar_reads: frozenset = frozenset()
    saves_mask: bool = False


def translate_gaussian_rgb(blob, arguments):
    if not blob or len(blob) % 4 or len(blob) > 1024:
        raise ValueError("invalid RGB32F Gaussian instruction size")
    words = struct.unpack(f"<{len(blob) // 4}I", blob)
    abi = {}
    for key, value in (("width", "width"), ("height", "height"),
                       ("src", "0u"), ("dst", "0u"), ("weight", "weight_bits")):
        abi[arguments[key]] = value
        if key in ("src", "dst"):
            abi[arguments[key] + 4] = "1u" if key == "src" else "2u"

    pc = 0
    code = []
    guard_pc = None
    masked_jump = False

    def fail(reason):
        raise ValueError(f"Gaussian RGB byte 0x{start * 4:02x}: {reason}")

    def take():
        nonlocal pc
        if pc >= len(words):
            fail("truncated instruction")
        result = words[pc]
        pc += 1
        return result

    def reg(bank, idx):
        if not 0 <= idx < 32:
            fail("register outside the lift's scalar/vector file")
        return f"{bank}[{idx}]"

    def v(idx):
        return reg("v", idx)

    def s(idx):
        return reg("s", idx)

    def operand(field):
        if 0 <= field < 32:
            scalar_reads.add(field)
            return s(field)
        if 128 <= field <= 192:
            return f"{field - 128}u"
        if 193 <= field <= 208:
            return f"0x{(192 - field) & 0xFFFFFFFF:08x}u"
        if field in (240, 241, 242, 243, 244, 245, 246, 247):
            return f"asuint({('.5f', '-.5f', '1.f', '-1.f', '2.f', '-2.f', '4.f', '-4.f')[field - 240]})"
        if 256 <= field < 288:
            return v(field - 256)
        fail(f"unsupported operand {field}")

    def pair(bank, idx):
        if bank == "s":
            scalar_reads.update((idx, idx + 1))
        return f"uint2({reg(bank, idx)}, {reg(bank, idx + 1)})"

    def pair_shift(bank, dst, source, amount):
        return [f"uint2 p_{start} = shift64({pair(bank, source)}, {amount}u);",
                f"{reg(bank, dst)} = p_{start}.x;", f"{reg(bank, dst + 1)} = p_{start}.y;"]

    while pc < len(words):
        start = pc
        w = take()
        lines = []
        br = None
        scalar_reads = set()
        saves_mask = False
        top = w & 0xFFFF0000
        if w == 0xBF810000:
            if pc != len(words):
                fail("expected one terminal s_endpgm")
            br = ("return", -1)
        elif top in (0xBF820000, 0xBF850000, 0xBF880000):
            imm = w & 65535
            target = pc + (imm - 65536 if imm >= 32768 else imm)
            condition = {0xBF820000: "always", 0xBF850000: "scc", 0xBF880000: "!active"}[top]
            if condition == "!active":
                if masked_jump or guard_pc != start or target != len(words) - 1:
                    fail("EXEC guard must go directly to s_endpgm")
                masked_jump = True
            elif not masked_jump:
                fail("nonuniform entry control is not supported")
            br = (condition, target)
        elif w in (0xBF800000, 0xBFA00001, 0xBFA00002, 0xBFA10001,
                   0xBF8CC07F, 0xBF8C3F70, 0xBF8C3F71):
            pass  # NOP/prefetch/clause hints and waits for synchronous target loads.
        elif top in (0xF4000000, 0xF4040000, 0xF4080000):
            ext = take()
            size = {0xF4000000: 1, 0xF4040000: 2, 0xF4080000: 4}[top]
            off = ext & 0x1FFFFF
            if (w & 0xFFFF003F) != (top | 2) or ext != (0xFA000000 | off):
                fail("only immediate scalar kernarg loads via s[4:5] are supported")
            values = [abi.get(off + i * 4) for i in range(size)]
            if None in values:
                fail("scalar load does not match the RGB32F argument metadata")
            dst = (w >> 6) & 127
            scalar_reads.update((4, 5))
            lines.append("if (s[4] != 0u || s[5] != 3u) { fault(1u); return; }")
            lines.extend(f"{s(dst + i)} = {a};" for i, a in enumerate(values))
        elif w & 0xFF80FF00 == 0xBE800300:
            lines = [f"{s((w >> 16) & 127)} = {operand(w & 255)};"]
        elif w & 0xFF80FFFF == 0xBE80047E:
            dst = (w >> 16) & 127
            lines = [f"{s(dst)} = mask_lo;", f"{s(dst + 1)} = mask_hi;"]
            saves_mask = True
        elif w & 0xFF800000 == 0x8F800000:
            source, amount = w & 255, ((w >> 8) & 255) - 128
            if not 0 < amount < 32:
                fail("unsupported scalar 64-bit shift")
            dst = (w >> 16) & 127
            lines = pair_shift("s", dst, source, amount)
            lines += [f"scc = any(p_{start} != 0u);"]
        elif w & 0xFF800000 in (0x81000000, 0x93000000):
            a, b = operand(w & 255), operand((w >> 8) & 255)
            dst = s((w >> 16) & 127)
            if w & 0xFF800000 == 0x81000000:
                # S_ADD_I32 SCC indicates signed overflow.
                lines = [f"uint a_{start} = {a}, b_{start} = {b};",
                         f"{dst} = a_{start} + b_{start};",
                         f"scc = (~(a_{start} ^ b_{start}) & (a_{start} ^ {dst}) & 0x80000000u) != 0u;"]
            else:
                # S_MUL_I32 returns the low 32 bits and does not write SCC.
                lines = [f"{dst} = {a} * {b};"]
        elif w & 0xFFFF0000 in (0xBF070000, 0xBF0A0000):
            op = "!=" if top == 0xBF070000 else "<"
            lines = [f"scc = {operand(w & 255)} {op} {operand((w >> 8) & 255)};"]
        elif w == 0xD4F4007E:
            ext = take()
            a, b = ext & 511, ((ext >> 9) & 511) - 256
            if ext >> 18 or guard_pc is not None:
                fail("unsupported or repeated EXEC bounds guard")
            lines = [f"active = greater64({pair('s', a)}, {pair('v', b)});"]
            guard_pc = pc
        elif w & 0xFFFFE000 in (0xDC348000, 0xDC388000, 0xDC3C8000, 0xDC7C8000):
            kind = w & 0xFFFFE000
            span = {0xDC348000: 2, 0xDC388000: 4, 0xDC3C8000: 3, 0xDC7C8000: 3}[kind]
            ext = take()
            address, offset = ext & 255, w & 8191
            store = kind == 0xDC7C8000
            data_reg = ((ext >> 8) & 255) if store else (ext >> 24)
            expected = 0x007D0000 | address | (data_reg << (8 if store else 24))
            if ext != expected or offset > 64 or offset % 4 or not masked_jump:
                fail("unsupported global RGB memory operands or offset")
            tag = 2 if store else 1
            lines = [f"uint2 addr_{start} = {pair('v', address)};",
                     f"if (!address_ok(addr_{start}, {offset}u, {span * 4}u, extent, {tag}u)) {{ fault(2u); return; }}"]
            if store:
                triplet = ", ".join(v(data_reg + i) for i in range(3))
                lines += [f"output_rgb.Store3(addr_{start}.x + {offset}u, uint3({triplet}));"]
            else:
                lines += [f"uint{span} data_{start} = input_rgb.Load{span}(addr_{start}.x + {offset}u);"]
                lines += [f"{v(data_reg + i)} = data_{start}[{i}];" for i in range(span)]
        elif w & 0xFE000000 == 0x7E000000:
            opcode = (w >> 9) & 255
            src = operand(w & 511)
            expr = {
                1: src, 0x2a: f"asuint(rcp(asfloat({src})))",
                0x3f: f"frexp_exp({src})", 0x40: f"frexp_mant({src})",
            }.get(opcode)
            if expr is None:
                fail(f"unsupported VOP1 0x{opcode:02x}")
            lines = [f"{v((w >> 17) & 255)} = {expr};"]
        elif w & 0xFFFFFF00 in (0xD70F6A00, 0xD5030000, 0xD7620000, 0xD5690000, 0xD7460000, 0xD6FF0000):
            ext = take()
            if ext >> 27:
                fail("unsupported VOP3 modifiers")
            a_field, b_field, c_field = ext & 511, (ext >> 9) & 511, (ext >> 18) & 511
            op, dst = w & 0xFFFFFF00, w & 255
            if c_field and op != 0xD7460000:
                fail("unexpected third operand")
            if op == 0xD6FF0000:
                amount = a_field - 128
                if b_field < 256 or not 0 < amount < 32:
                    fail("unsupported vector 64-bit shift")
                lines = pair_shift("v", dst, b_field - 256, amount)
            else:
                a, b = operand(a_field), operand(b_field)
                if op == 0xD70F6A00:
                    expr = f"add_carry({a}, {b}, false, vcc)"
                elif op == 0xD5030000:
                    expr = f"asuint(asfloat({a}) + asfloat({b}))"
                elif op == 0xD7620000:
                    expr = f"asuint(ldexp(asfloat({a}), float(asint({b}))))"
                elif op == 0xD5690000:
                    expr = f"{a} * {b}"
                else:
                    expr = f"({a} << ({b} & 31u)) + {operand(c_field)}"
                lines = [f"{v(dst)} = {expr};"]
        elif w & 0xFE000000 in (0x06000000, 0x10000000, 0x38000000, 0x4C000000, 0x50000000, 0x56000000):
            op = w & 0xFE000000
            a, b = operand(w & 511), v((w >> 9) & 255)
            dst = v((w >> 17) & 255)
            expr = {
                0x06000000: f"asuint(asfloat({a}) + asfloat({b}))",
                0x10000000: f"asuint(asfloat({a}) * asfloat({b}))",
                0x38000000: f"{a} | {b}", 0x4C000000: f"{a} - {b}",
                0x50000000: f"add_carry({a}, {b}, vcc, vcc)",
                0x56000000: f"asuint(mad(asfloat({a}), asfloat({b}), asfloat({dst})))",
            }[op]
            lines = [f"{dst} = {expr};"]
        else:
            fail(f"unsupported instruction 0x{w:08x}")
        code.append(Instruction(start, pc, lines, br, frozenset(scalar_reads), saves_mask))

    if not masked_jump or not code or code[-1].branch != ("return", -1):
        raise ValueError("Gaussian RGB kernel is missing its bounds guard or exit")
    starts = {i.start for i in code}
    blocks = {0}
    for item in code:
        if item.branch and item.branch[0] != "return":
            if item.branch[1] not in starts or item.end not in starts:
                raise ValueError("Gaussian branch target does not fall on an instruction boundary")
            blocks.update((item.branch[1], item.end))
    # A native EXEC snapshot is wave-wide. Its numeric use would make
    # per-invocation lowering unsound, so reject it along every CFG path.
    items = {i.start: i for i in code}
    mask_at = {0: set()}
    todo = [0]
    while todo:
        current = todo.pop()
        item = items[current]
        incoming = mask_at[current]
        if incoming & item.scalar_reads:
            raise ValueError(f"Gaussian RGB byte 0x{current * 4:02x}: unsupported numeric use of saved EXEC")
        writes = {int(m[1]) for line in item.lines if (m := re.match(r"s\[(\d+)\] =", line))}
        outgoing = incoming - writes
        if item.saves_mask:
            outgoing |= writes
        if not item.branch:
            successors = (item.end,)
        elif item.branch[0] == "return":
            successors = ()
        elif item.branch[0] == "always":
            successors = (item.branch[1],)
        else:
            successors = (item.end, item.branch[1])
        for successor in successors:
            if successor not in mask_at or not outgoing <= mask_at[successor]:
                mask_at.setdefault(successor, set()).update(outgoing)
                todo.append(successor)
    body = []
    for item in code:
        if item.start in blocks:
            body.append(f"        case {item.start}u: {{")
        body += ["            " + line for line in item.lines]
        if item.branch:
            cond, dest = item.branch
            if cond == "return":
                body.append("            return;")
            elif cond == "always":
                body.extend([f"            pc = {dest}u;", "            break;"])
            else:
                body.extend([f"            pc = {cond} ? {dest}u : {item.end}u;", "            break;"])
            body.append("        }")
        elif item.end in blocks:
            body.extend([f"            pc = {item.end}u;", "            break;", "        }"])
    return "\n".join([HEADER, *body, FOOTER])


HEADER = """// Generated from the decoded gfx1030 RGB32F Gaussian control flow.
ByteAddressBuffer input_rgb : register(t0);
RWByteAddressBuffer output_rgb : register(u0);
RWByteAddressBuffer diagnostic : register(u1);
cbuffer BlurParams : register(b0) { uint width; uint height; uint weight_bits; };

void fault(uint reason) { uint old; diagnostic.InterlockedOr(0u, reason, old); }
uint2 shift64(uint2 v, uint amount) { return uint2(v.x << amount, (v.y << amount) | (v.x >> (32u - amount))); }
bool greater64(uint2 a, uint2 b) { return a.y > b.y || (a.y == b.y && a.x > b.x); }
uint add_carry(uint a, uint b, bool carry, out bool overflow) {
    uint sum = a + b, result = sum + uint(carry);
    overflow = sum < a || result < sum;
    return result;
}
// The host restricts weight and its positive intermediate sums to normals.
uint frexp_exp(uint bits) { return uint(int((bits >> 23u) & 255u) - 126); }
uint frexp_mant(uint bits) { return (bits & 0x807fffffu) | 0x3f000000u; }
bool address_ok(uint2 addr, uint offset, uint span, uint extent, uint tag) {
    return addr.y == tag && (addr.x & 3u) == 0u && span + offset <= extent && addr.x <= extent - (span + offset);
}

[numthreads(256, 1, 1)]
void main(uint3 group : SV_GroupID, uint local_id : SV_GroupIndex) {
    float weight = asfloat(weight_bits);
    if (width < 2u || height < 2u || width > 4096u || height > 4096u || !(weight >= 0.0009765625f && weight <= 1.f)) {
        fault(8u);
        return;
    }
    const uint extent = width * height * 12u;
    uint s[32] = (uint[32])0;
    uint v[32] = (uint[32])0;
    s[5] = 3u; // virtual kernarg handle
    s[6] = group.x;
    v[0] = local_id;
    const uint bit = 1u << (local_id & 31u);
    const uint mask_lo = (local_id & 32u) == 0u ? bit : 0u;
    const uint mask_hi = (local_id & 32u) != 0u ? bit : 0u;
    uint pc = 0u;
    bool scc = false, vcc = false, active = true;
    const uint budget = 64u + 16u * (width + height);
    [loop] for (uint step = 0; step < budget; ++step) {
        switch (pc) {"""
FOOTER = """        default: fault(4u); return;
        }
    }
    fault(4u);
}
"""
