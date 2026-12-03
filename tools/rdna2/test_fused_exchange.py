from io import BytesIO
from pathlib import Path
import struct
import unittest

from elftools.elf.elffile import ELFFile

from translate import translate_hsaco


class FusedExchangeTests(unittest.TestCase):
    def setUp(self):
        self.blob = bytearray(Path(__file__).with_name("fused_exchange.hsaco").read_bytes())
        elf = ELFFile(BytesIO(self.blob))
        self.start = elf.get_section_by_name(".text")["sh_offset"]

    def shader(self):
        return translate_hsaco(bytes(self.blob), "fused_exchange")

    def set_word(self, index, value):
        struct.pack_into("<I", self.blob, self.start + 4 * index, value)

    def test_places_barrier_between_two_independent_bounds_checks(self):
        hlsl = self.shader()
        self.assertIn("uint lane_value = 0u;", hlsl)
        self.assertIn("for (uint remaining = min(", hlsl)
        self.assertIn("    }\n    lds_data[lane] = lane_value;\n"
                      "    GroupMemoryBarrierWithGroupSync();\n"
                      "    [branch] if (dispatch_id.x < element_count) {", hlsl)
        self.assertIn("lds_data[lane ^ 64u]", hlsl)
        self.assertLess(hlsl.index("global_input.Load"), hlsl.index("lds_data[lane] ="))
        self.assertLess(hlsl.index("GroupMemoryBarrierWithGroupSync"), hlsl.index("global_output.Store"))

    def test_decodes_peer_index_from_instructions(self):
        self.set_word(50, 0x3A0000A0)
        self.assertIn("lds_data[lane ^ 32u]", self.shader())

    def test_rejects_nonzero_fallback(self):
        self.set_word(7, 0x7E040281)
        with self.assertRaisesRegex(ValueError, "zero fallback"):
            self.shader()

    def test_rejects_partial_exec_before_lds_write(self):
        self.set_word(42, 0x88FE047E)
        with self.assertRaisesRegex(ValueError, "requires full EXEC"):
            self.shader()

    def test_rejects_rejoin_that_skips_group_restore(self):
        self.set_word(11, 0xBF88001F)
        with self.assertRaisesRegex(ValueError, "skip directly to full EXEC"):
            self.shader()

    def test_rejects_missing_wait_before_barrier(self):
        self.set_word(46, 0xBF8C3F70)
        with self.assertRaisesRegex(ValueError, "completed LDS write"):
            self.shader()

    def test_rejects_missing_barrier(self):
        self.set_word(47, 0xBF8CC07F)
        with self.assertRaisesRegex(ValueError, "only guard input and post-barrier output"):
            self.shader()

    def test_rejects_missing_lds_read_wait(self):
        self.set_word(60, 0xBF8C3F70)
        with self.assertRaisesRegex(ValueError, "completed input load and any LDS read"):
            self.shader()

    def test_rejects_writing_without_the_peer_value(self):
        self.set_word(62, 0x007D0200)
        with self.assertRaisesRegex(ValueError, "synchronized LDS peer"):
            self.shader()


if __name__ == "__main__":
    unittest.main()
