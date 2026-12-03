"""Read the bounded gfx1030 AMDHSA V5 ELF profile used by the WARP probe."""
from io import BytesIO
import struct

MAX_HSACO_BYTES = 1024 * 1024


def _unique_map(pairs):
    result = {}
    for key, value in pairs:
        if not isinstance(key, str) or key in result:
            raise ValueError("metadata keys must be distinct strings")
        result[key] = value
    return result


def _arguments(kernel, size, lds_size):
    args = kernel.get(".args")
    if not isinstance(args, list) or len(args) not in ((3,) if lds_size else (3, 4)):
        raise ValueError("expected two buffers, a uint32 element count and optional rounds")
    offsets, occupied, scalars = {}, set(), []
    for arg in args:
        if not isinstance(arg, dict):
            raise ValueError("malformed kernel argument")
        kind = arg.get(".value_kind")
        count = kind == "by_value"
        width = 4 if count else 8
        offset = arg.get(".offset")
        if type(offset) is not int or offset < 0 or offset % width or offset + width > size:
            raise ValueError("kernel argument has an invalid offset")
        if type(arg.get(".size")) is not int or arg[".size"] != width:
            raise ValueError("kernel argument has an invalid size")
        region = set(range(offset, offset + width))
        if occupied & region:
            raise ValueError("kernel arguments overlap")
        occupied |= region
        if count:
            scalars.append(offset)
            continue
        if kind == "global_buffer" and arg.get(".address_space") == "global":
            role = arg.get(".actual_access")
            if role not in ("read_only", "write_only"):
                raise ValueError("global buffer must declare read_only or write_only access")
        else:
            raise ValueError("unsupported kernel argument kind")
        if role in offsets.values():
            raise ValueError("duplicate kernel argument role")
        offsets[offset] = role
    if len(offsets) != 2 or len(scalars) != len(args) - 2:
        raise ValueError("expected two buffers and the expected number of uint32 scalars")
    # The lower-offset scalar is element count; the optional second is rounds.
    offsets.update(zip(sorted(scalars), ("count", "rounds")))
    return offsets


def _image_arguments(kernel, size):
    args = kernel.get(".args")
    if not isinstance(args, list) or len(args) != 4:
        raise ValueError("image ABI requires two 2D resources, width and height")
    roles, occupied = {}, set()
    for arg in args:
        if not isinstance(arg, dict):
            raise ValueError("malformed image argument")
        offset, width = arg.get(".offset"), arg.get(".size")
        if type(offset) is not int or type(width) is not int or width not in (4, 8):
            raise ValueError("invalid image argument offset or size")
        if offset < 0 or offset % width or offset + width > size:
            raise ValueError("out-of-bounds image argument")
        region = set(range(offset, offset + width))
        if occupied & region:
            raise ValueError("image arguments overlap")
        occupied |= region
        if width == 8 and arg.get(".value_kind") == "image" and arg.get(".type_name") == "image2d_t":
            role = arg.get(".access")
            if role not in ("read_only", "write_only"):
                raise ValueError("image access must be read_only or write_only")
        elif width == 4 and arg.get(".value_kind") == "by_value" and arg.get(".name") in ("width", "height"):
            role = arg[".name"]
        else:
            raise ValueError("unsupported image argument")
        roles[offset] = role
    if set(roles.values()) != {"read_only", "write_only", "width", "height"}:
        raise ValueError("duplicate or missing image ABI roles")
    return roles


def _linear_rgb_arguments(kernel, size):
    args = kernel.get(".args")
    if not isinstance(args, list) or not any(isinstance(a, dict) and a.get(".type_name") == "float*" for a in args):
        return None
    expected = {
        ("filmWidth", "uint", "by_value"): ("width", 4),
        ("filmHeight", "uint", "by_value"): ("height", 4),
        ("channel_IMAGEPIPELINE", "float*", "global_buffer"): ("rgb", 8),
        ("scale", "float", "by_value"): ("scale", 4),
    }
    if len(args) != len(expected):
        raise ValueError("unsupported float buffer ABI: expected in-place RGB32F exposure")
    roles, occupied = {}, set()
    for arg in args:
        if not isinstance(arg, dict):
            raise ValueError("malformed RGB32F argument")
        fields = (arg.get(".name"), arg.get(".type_name"), arg.get(".value_kind"))
        if not all(isinstance(f, str) for f in fields) or fields not in expected:
            raise ValueError("unsupported RGB32F argument")
        role, width = expected[fields]
        offset = arg.get(".offset")
        if (type(offset) is not int or offset < 0 or offset % width or offset + width > size
                or arg.get(".size") != width or role in roles
                or (role == "rgb" and arg.get(".address_space") != "global")):
            raise ValueError("invalid RGB32F argument range or role")
        region = set(range(offset, offset + width))
        if occupied & region:
            raise ValueError("overlapping RGB32F arguments")
        occupied |= region
        roles[role] = offset
    return roles


def _gaussian_rgb_arguments(kernel, size):
    expected = {
        ("filmWidth", "uint", "by_value"): ("width", 4),
        ("filmHeight", "uint", "by_value"): ("height", 4),
        ("src", "float*", "global_buffer"): ("src", 8),
        ("dst", "float*", "global_buffer"): ("dst", 8),
        ("weight", "float", "by_value"): ("weight", 4),
    }
    args = kernel.get(".args")
    if not isinstance(args, list) or len(args) != len(expected):
        raise ValueError("unsupported Gaussian RGB argument count")
    result, occupied = {}, set()
    for arg in args:
        if not isinstance(arg, dict):
            raise ValueError("invalid Gaussian RGB metadata")
        keys = (arg.get(".name"), arg.get(".type_name"), arg.get(".value_kind"))
        if not all(isinstance(k, str) for k in keys) or keys not in expected:
            raise ValueError("unsupported Gaussian RGB argument")
        role, width = expected[keys]
        offset = arg.get(".offset")
        if (type(offset) is not int or offset < 0 or offset % width or offset + width > size
                or arg.get(".size") != width or role in result or (width == 8 and arg.get(".address_space") != "global")
                or (role == "src" and arg.get(".is_const") is not True)
                or (role == "dst" and arg.get(".is_const") is True)):
            raise ValueError("invalid Gaussian RGB argument role or range")
        region = set(range(offset, offset + width))
        if region & occupied:
            raise ValueError("overlapping Gaussian RGB arguments")
        occupied |= region
        result[role] = offset
    return result


def read_kernel(blob, name):
    """Return machine code, argument roles keyed by kernarg offsets, and entry profile."""
    try:
        from elftools.common.exceptions import ELFError
        from elftools.elf.elffile import ELFFile
        import msgpack
    except ImportError as exc:
        raise ValueError("install the optional .hsaco dependencies from requirements-hsaco.txt") from exc

    if not (64 <= len(blob) <= MAX_HSACO_BYTES):
        raise ValueError("expected an ELF between 64 bytes and 1 MiB")
    # Read the raw OS ABI number: pyelftools' generic name for 64 is architecture dependent.
    if blob[:9] != b"\x7fELF\x02\x01\x01\x40\x03":
        raise ValueError("expected little-endian ELF64 AMDHSA code object V5")
    try:
        elf = ELFFile(BytesIO(blob))
        if (elf["e_machine"] != "EM_AMDGPU" or elf["e_type"] != "ET_DYN"
                or elf["e_flags"] != 0x36):
            raise ValueError("only linked gfx1030 AMDGPU code objects are supported")
        section_count = elf["e_shnum"]
        if (not 1 <= section_count <= 128 or elf["e_shentsize"] != 64
                or elf["e_shoff"] + 64 * section_count > len(blob)):
            raise ValueError("section table is out of bounds")

        sections = list(elf.iter_sections())
        by_name = {}
        for sec in sections:
            if sec["sh_type"] != "SHT_NOBITS" and sec["sh_offset"] + sec["sh_size"] > len(blob):
                raise ValueError("section is out of bounds")
            if sec["sh_flags"] & 0x800 or sec["sh_type"] in ("SHT_REL", "SHT_RELA", "SHT_RELR"):
                raise ValueError("compressed sections and relocations are not supported")
            if sec.name in by_name:
                raise ValueError("duplicate section name")
            by_name[sec.name] = sec

        note_section, symbols = by_name.get(".note"), by_name.get(".dynsym")
        if (note_section is None or note_section["sh_type"] != "SHT_NOTE"
                or symbols is None or symbols["sh_type"] != "SHT_DYNSYM"
                or symbols["sh_entsize"] != 24 or symbols["sh_size"] % 24):
            raise ValueError("missing AMDHSA note or dynamic symbol table")
        notes = [n for n in note_section.iter_notes() if n.n_name == "AMDGPU" and n.n_type == 32]
        if len(notes) != 1 or not 1 <= notes[0].n_descsz <= 65536:
            raise ValueError("expected one bounded AMDGPU metadata note")
        meta = msgpack.unpackb(notes[0].n_desc, object_pairs_hook=_unique_map)
        if not isinstance(meta, dict) or meta.get("amdhsa.version") != [1, 2]:
            raise ValueError("expected AMDHSA metadata version 1.2")
        kernels = meta.get("amdhsa.kernels")
        if not isinstance(kernels, list) or not all(isinstance(k, dict) for k in kernels):
            raise ValueError("malformed kernel list")
        matches = [k for k in kernels if k.get(".name") == name]
        if len(matches) != 1:
            raise ValueError(f"kernel {name!r} is missing or ambiguous")
        kernel = matches[0]
        lds_size = kernel.get(".group_segment_fixed_size")
        group = kernel.get(".reqd_workgroup_size")
        image2d = group == [16, 8, 1] and kernel.get(".language") == "Assembler"
        gaussian = group == [256, 1, 1] and kernel.get(".language") == "OpenCL C"
        if (kernel.get(".wavefront_size") != 64 or (group != [128, 1, 1] and not (image2d or gaussian))
                or lds_size not in ((0,) if image2d or gaussian else (0, 512))
                or kernel.get(".private_segment_fixed_size") != 0):
            raise ValueError("expected wave64, group size 128x1x1, supported LDS and no scratch")
        compiled = kernel.get(".language") == "OpenCL C"
        if lds_size == 0 and not (compiled or image2d):
            raise ValueError("the pointwise profile expects OpenCL metadata")
        size = kernel.get(".kernarg_segment_size")
        if type(size) is not int or not 20 <= size <= 256 or size % 4:
            raise ValueError("unsupported kernarg segment size")
        rgb_args = _linear_rgb_arguments(kernel, size) if compiled and lds_size == 0 and not gaussian else None
        if gaussian:
            offsets = _gaussian_rgb_arguments(kernel, size)
        elif rgb_args is not None:
            offsets = rgb_args
        else:
            offsets = _image_arguments(kernel, size) if image2d else _arguments(kernel, size, lds_size)

        def get_symbol(symbol_name, symbol_type, section_name, max_size):
            candidates = symbols.get_symbol_by_name(symbol_name) or []
            if len(candidates) != 1 or candidates[0]["st_info"]["type"] != symbol_type:
                raise ValueError(f"missing or ambiguous {symbol_name!r} symbol")
            sym = candidates[0]
            idx = sym["st_shndx"]
            if not isinstance(idx, int) or not 0 < idx < section_count:
                raise ValueError("symbol does not reference an ELF section")
            sec = sections[idx]
            start = sym["st_value"] - sec["sh_addr"]
            length = sym["st_size"]
            if (sec.name != section_name or sec["sh_type"] != "SHT_PROGBITS"
                    or start < 0 or not 0 < length <= max_size or start + length > sec["sh_size"]):
                raise ValueError("symbol range is out of bounds")
            return sym["st_value"], sec.data()[start:start + length]

        if not isinstance(kernel.get(".symbol"), str):
            raise ValueError("kernel descriptor symbol is missing")
        descriptor_addr, descriptor = get_symbol(kernel[".symbol"], "STT_OBJECT", ".rodata", 64)
        code_addr, code = get_symbol(name, "STT_FUNC", ".text", 1024 if gaussian else (512 if image2d else 256))
        if len(descriptor) != 64 or descriptor_addr % 64 or code_addr % 256:
            raise ValueError("invalid kernel descriptor or entry alignment")
        lds, scratch, kernarg = struct.unpack_from("<III", descriptor)
        entry = struct.unpack_from("<q", descriptor, 16)[0]
        rsrc1, rsrc2, properties = struct.unpack_from("<IIH", descriptor, 48)
        # The OpenCL profile adds four private-segment-buffer SGPRs before
        # kernarg. It has no scratch instructions and never reads those SGPRs
        # until they are overwritten. Both profiles have group/local ID X only.
        expected_rsrc2, expected_properties = (0x984, 8) if image2d else ((0x8C, 9) if compiled else (0x84, 8))
        image_vgprs = kernel.get(".vgpr_count") if image2d else None
        if image2d and (type(image_vgprs) is not int or image_vgprs not in (6, 12)):
            raise ValueError("unsupported native image VGPR allocation")
        if ((lds, scratch, kernarg) != (lds_size, 0, size) or rsrc2 != expected_rsrc2
                or properties != expected_properties
                or (image2d and rsrc1 & 0x3f != (image_vgprs - 1) // 4)
                or descriptor_addr + entry != code_addr):
            raise ValueError("kernel descriptor disagrees with the supported entry ABI")
        return code, offsets, lds_size, compiled, image_vgprs
    except (ELFError, struct.error, TypeError, IndexError, KeyError) as exc:
        raise ValueError("malformed AMDHSA code object") from exc
