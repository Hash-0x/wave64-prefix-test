from io import BytesIO
from pathlib import Path
import struct
import unittest

from elftools.elf.elffile import ELFFile

from translate import translate_hsaco


class PointwiseTests(unittest.TestCase):
    def setUp(self):
        self.blob = bytearray(Path(__file__).with_name("pointwise.hsaco").read_bytes())
        elf = ELFFile(BytesIO(self.blob))
        self.start = elf.get_section_by_name(".text")["sh_offset"]

    def shader(self, name="pointwise_parity"):
        return translate_hsaco(bytes(self.blob), name)

    def set_word(self, index, value):
        struct.pack_into("<I", self.blob, self.start + 4 * index, value)

    def test_decodes_both_kernels_with_opposite_argument_order(self):
        parity = self.shader()
        threshold = self.shader("pointwise_threshold")
        for hlsl in (parity, threshold):
            self.assertIn("[branch] if (dispatch_id.x < element_count)", hlsl)
            self.assertIn("global_input.Load(byte_address)", hlsl)
            self.assertIn("global_output.Store(byte_address", hlsl)
        self.assertIn("21u ^", parity)
        self.assertIn("0u ==", parity)
        self.assertIn("11u +", threshold)
        self.assertIn("64u >", threshold)

    def test_does_not_depend_on_the_compilers_temporary_register_number(self):
        expected = self.shader()
        self.set_word(21, 0x4A0E0487)  # v4 -> v7, within the allocated VGPR block
        self.set_word(24, 0x02040507)
        self.assertEqual(self.shader(), expected)

    def test_tracks_the_immediate_from_the_binary(self):
        self.set_word(21, 0x4A080489)  # 7 -> 9
        self.assertIn("9u +", self.shader())

    def test_rejects_branch_into_the_middle_of_an_instruction(self):
        self.set_word(7, 0xBF880015)
        with self.assertRaisesRegex(ValueError, "skip directly"):
            self.shader()

    def test_rejects_inverted_bounds_check(self):
        self.set_word(5, 0x7D840000)
        with self.assertRaisesRegex(ValueError, "uint expression|bounds"):
            self.shader()

    def test_rejects_wrong_buffer_role(self):
        self.set_word(15, 0x00020002)  # Low word of output instead of input.
        self.set_word(16, 0x50060203)  # Matching high word.
        with self.assertRaisesRegex(ValueError, "matching buffer"):
            self.shader()

    def test_rejects_inconsistent_pointer_pair(self):
        self.set_word(16, 0x50060203)
        with self.assertRaisesRegex(ValueError, "matching carry"):
            self.shader()

    def test_rejects_unproven_byte_offset(self):
        self.set_word(12, 0x00020081)
        with self.assertRaisesRegex(ValueError, "byte offset"):
            self.shader()

    def test_rejects_input_used_without_wait(self):
        self.set_word(19, 0xBF8CC07F)
        with self.assertRaisesRegex(ValueError, "before its wait"):
            self.shader()


if __name__ == "__main__":
    unittest.main()
