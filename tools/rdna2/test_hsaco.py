from io import BytesIO
from pathlib import Path
import struct
import unittest

from elftools.elf.elffile import ELFFile
import msgpack

from translate import translate, translate_hsaco

NAME = "global_lds_hsaco"
FIXTURES = Path(__file__).parent


class HsacoTests(unittest.TestCase):
    def setUp(self):
        self.blob = bytearray((FIXTURES / f"{NAME}.hsaco").read_bytes())
        self.elf = ELFFile(BytesIO(self.blob))
        self.text = self.elf.get_section_by_name(".text")["sh_offset"]

    def shader(self):
        return translate_hsaco(bytes(self.blob), NAME)

    def set_word(self, index, value):
        struct.pack_into("<I", self.blob, self.text + index * 4, value)

    def edit_metadata(self, action):
        note = next(self.elf.get_section_by_name(".note").iter_notes())
        meta = msgpack.unpackb(note.n_desc)
        action(meta["amdhsa.kernels"][0])
        packed = msgpack.packb(meta)
        self.assertEqual(len(packed), note.n_descsz)
        start = note.n_offset + 20  # ELF note header plus padded "AMDGPU\0".
        self.blob[start:start + len(packed)] = packed

    def test_linked_code_object_matches_previous_kernel(self):
        raw = (FIXTURES / "global_lds_wave64.bin").read_bytes()
        self.assertEqual(translate(raw, 128, global_buffers=True), self.shader())

    def test_uses_metadata_offsets_not_argument_positions(self):
        expected = self.shader()

        def move_arguments(kernel):
            kernel[".args"][0][".offset"] = 8
            kernel[".args"][1][".offset"] = 0
            kernel[".args"].reverse()

        self.edit_metadata(move_arguments)
        self.set_word(1, 0xFA000008)
        self.set_word(3, 0xFA000000)
        self.assertEqual(expected, self.shader())

    def test_rejects_mismatched_metadata(self):
        self.set_word(1, 0xFA000008)
        with self.assertRaisesRegex(ValueError, "kernarg"):
            self.shader()

    def test_rejects_local_size_mismatch(self):
        self.edit_metadata(lambda kernel: kernel[".reqd_workgroup_size"].__setitem__(1, 2))
        with self.assertRaisesRegex(ValueError, "group size"):
            self.shader()

    def test_rejects_wrong_architecture(self):
        struct.pack_into("<I", self.blob, 48, 0x33)
        with self.assertRaisesRegex(ValueError, "gfx1030"):
            self.shader()

    def test_rejects_wrong_entry(self):
        descriptor = self.elf.get_section_by_name(".rodata")["sh_offset"]
        self.blob[descriptor + 16] ^= 1
        with self.assertRaisesRegex(ValueError, "descriptor"):
            self.shader()

    def test_rejects_unknown_kernel(self):
        with self.assertRaisesRegex(ValueError, "missing or ambiguous"):
            translate_hsaco(bytes(self.blob), "unknown")

    def test_rejects_truncated_file(self):
        with self.assertRaisesRegex(ValueError, "section table"):
            translate_hsaco(bytes(self.blob[:1024]), NAME)


if __name__ == "__main__":
    unittest.main()
