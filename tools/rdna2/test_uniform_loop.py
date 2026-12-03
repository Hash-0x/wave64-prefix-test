from io import BytesIO
from pathlib import Path
import struct
import unittest

from elftools.elf.elffile import ELFFile

from translate import translate_hsaco


class UniformLoopTests(unittest.TestCase):
    def setUp(self):
        self.blob = bytearray(Path(__file__).with_name("uniform_loop.hsaco").read_bytes())
        elf = ELFFile(BytesIO(self.blob))
        self.start = elf.get_section_by_name(".text")["sh_offset"]

    def shader(self):
        return translate_hsaco(bytes(self.blob), "uniform_loop")

    def set_word(self, index, value):
        struct.pack_into("<I", self.blob, self.start + 4 * index, value)

    def test_decodes_runtime_bound_and_loop_carried_accumulator(self):
        hlsl = self.shader()
        self.assertIn("uint round_count;", hlsl)
        self.assertIn("min(round_count, 16u)", hlsl)
        self.assertIn("remaining != 0u; --remaining", hlsl)
        self.assertIn("= (t19 ^ 21u) + 7u;", hlsl)
        self.assertLess(hlsl.index("global_input.Load"), hlsl.index("[loop]"))
        self.assertLess(hlsl.index("[loop]"), hlsl.index("global_output.Store"))

    def test_reads_smaller_cap_and_different_transform_from_instruction_words(self):
        self.set_word(22, 0x83808809)  # cap 8
        self.set_word(25, 0x02252B02)  # add 9
        hlsl = self.shader()
        self.assertIn("min(round_count, 8u)", hlsl)
        self.assertIn("+ 9u;", hlsl)

    def test_rejects_larger_cap(self):
        self.set_word(22, 0x83809109)
        with self.assertRaisesRegex(ValueError, "capped"):
            self.shader()

    def test_rejects_invalid_zero_trip_edge(self):
        self.set_word(21, 0xBF850006)
        with self.assertRaisesRegex(ValueError, "zero-trip edge"):
            self.shader()

    def test_rejects_branch_into_middle_of_loop(self):
        self.set_word(28, 0xBF84FFFC)
        with self.assertRaisesRegex(ValueError, "backedge"):
            self.shader()

    def test_rejects_non_decrementing_counter(self):
        self.set_word(26, 0x81008100)
        with self.assertRaisesRegex(ValueError, "backedge"):
            self.shader()

    def test_rejects_missing_wait_inside_loop(self):
        self.set_word(23, 0xBF8CC07F)
        with self.assertRaisesRegex(ValueError, "loop must wait"):
            self.shader()

    def test_rejects_missing_wait_on_zero_trip_path(self):
        self.set_word(32, 0xBF8CC07F)
        with self.assertRaisesRegex(ValueError, "completed input load"):
            self.shader()


if __name__ == "__main__":
    unittest.main()
