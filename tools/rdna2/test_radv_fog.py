from pathlib import Path
import struct
import unittest

from extract_radv_words import extract
from translate_radv_fog import translate


class QuakeFogTests(unittest.TestCase):
    def setUp(self):
        self.blob = bytearray(Path(__file__).with_name("vkquake_fog_gfx1030.bin").read_bytes())

    def replace(self, before, after):
        for pos in range(0, len(self.blob), 4):
            if struct.unpack_from("<I", self.blob, pos)[0] == before:
                struct.pack_into("<I", self.blob, pos, after)
                return
        raise AssertionError("opcode missing from capture")

    def test_decodes_captured_fog_and_fp16_export(self):
        shader = translate(bytes(self.blob))
        self.assertIn("input.fog", shader)
        self.assertIn("input.color.a", shader)
        self.assertIn("saturate(exp2(-", shader)
        self.assertIn("half_rtz", shader)
        self.assertIn("f16tof32(uint4", shader)

    def test_uses_the_machine_code_literal(self):
        self.replace(0x3fb8aa3b, 0x3F800000)
        self.assertIn("asfloat(0x3f800000u)", translate(bytes(self.blob)))

    def test_rejects_bad_interpolation_pair(self):
        self.replace(0xC80D0401, 0xC80D0001)
        with self.assertRaisesRegex(ValueError, "unmatched interpolation"):
            translate(bytes(self.blob))

    def test_rejects_unknown_export_target(self):
        self.replace(0xF8001C0F, 0xF8001C1F)
        with self.assertRaisesRegex(ValueError, "unsupported fragment instruction"):
            translate(bytes(self.blob))

    def test_radv_repeated_encoding_is_preserved(self):
        sample = "BB0:\n\tv_mul_f32 v2, v1, v2 ; 10040501\n\t(then repeated 1 times)\n\ts_endpgm ; bf810000\n\0"
        self.assertEqual(extract(sample), struct.pack("<III", 0x10040501, 0x10040501, 0xBF810000))


if __name__ == "__main__":
    unittest.main()
