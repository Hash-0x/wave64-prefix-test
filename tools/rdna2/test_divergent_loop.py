from io import BytesIO
from pathlib import Path
import struct
import unittest

from elftools.elf.elffile import ELFFile

from translate import translate_hsaco


class DivergentLoopTests(unittest.TestCase):
    def setUp(self):
        self.blob = bytearray(Path(__file__).with_name("divergent_loop.hsaco").read_bytes())
        elf = ELFFile(BytesIO(self.blob))
        self.start = elf.get_section_by_name(".text")["sh_offset"]

    def shader(self):
        return translate_hsaco(bytes(self.blob), "divergent_loop")

    def set_word(self, index, value):
        struct.pack_into("<I", self.blob, self.start + 4 * index, value)

    def test_rounds_come_from_each_lanes_input_and_store_is_after_rejoin(self):
        hlsl = self.shader()
        self.assertIn("31u & t18;", hlsl)
        self.assertIn("min(t21, 16u)", hlsl)
        loop_end = hlsl.index("        }", hlsl.index("[loop]"))
        self.assertLess(loop_end, hlsl.index("13u ^ t18"))
        self.assertLess(loop_end, hlsl.index("global_output.Store"))

    def test_decodes_an_alternative_exit_mask_register_pair(self):
        expected = self.shader()
        self.set_word(25, 0xBE860480)  # Accumulate in s[6:7] instead of s[4:5].
        self.set_word(30, 0x8886066A)
        self.set_word(31, 0x8AFE067E)
        self.set_word(33, 0x88FE067E)
        self.assertEqual(self.shader(), expected)

    def test_reads_clamp_from_binary(self):
        self.set_word(24, 0x26060688)
        self.assertIn("min(t21, 8u)", self.shader())

    def test_rejects_wrong_zero_trip_target(self):
        self.set_word(23, 0xBF880009)
        with self.assertRaisesRegex(ValueError, "zero-trip lanes"):
            self.shader()

    def test_rejects_nonempty_exit_mask(self):
        self.set_word(25, 0xBE840481)
        with self.assertRaisesRegex(ValueError, "empty finished-lane mask"):
            self.shader()

    def test_rejects_backedge_skipping_the_decrement(self):
        self.set_word(32, 0xBF89FFFA)
        with self.assertRaisesRegex(ValueError, "branch back to the decrement"):
            self.shader()

    def test_rejects_failure_to_retire_finished_lanes(self):
        self.set_word(31, 0x88FE047E)
        with self.assertRaisesRegex(ValueError, "retire completed lanes"):
            self.shader()

    def test_rejects_partial_restore(self):
        self.set_word(33, 0x88FE007E)
        with self.assertRaisesRegex(ValueError, "restore finished lanes"):
            self.shader()

    def test_rejects_rejoin_without_saved_outer_bounds(self):
        self.set_word(17, 0xBE86047E)
        with self.assertRaisesRegex(ValueError, "saved bounds EXEC"):
            self.shader()


if __name__ == "__main__":
    unittest.main()
