from io import BytesIO
from pathlib import Path
import struct
import unittest

from elftools.elf.elffile import ELFFile

from translate import translate_hsaco


class LuxCoreLinearTests(unittest.TestCase):
    def setUp(self):
        self.blob = bytearray(Path(__file__).with_name("luxcore_linear.hsaco").read_bytes())
        elf = ELFFile(BytesIO(self.blob))
        self.start = elf.get_section_by_name(".text")["sh_offset"]

    def shader(self):
        return translate_hsaco(bytes(self.blob), "LinearToneMap_Apply")

    def set_word(self, index, value):
        struct.pack_into("<I", self.blob, self.start + 4 * index, value)

    def test_decodes_the_shipped_luxcore_kernel(self):
        hlsl = self.shader()
        self.assertIn("index >= width * height", hlsl)
        self.assertIn("index * 12u", hlsl)
        self.assertIn("(red & 0x7fffffffu) == 0x7f800000u", hlsl)
        self.assertIn("image_rgb.Load2(address + 4u)", hlsl)
        self.assertIn("rgb * asfloat(scale_bits)", hlsl)
        self.assertIn("image_rgb.Store3(address", hlsl)

    def test_rejects_bad_dispatch_branch(self):
        self.set_word(11, 0xBF880019)
        with self.assertRaisesRegex(ValueError, "EXEC skip"):
            self.shader()

    def test_rejects_wrong_scale_offset(self):
        self.set_word(31, 0xFA000014)
        with self.assertRaisesRegex(ValueError, "float exposure"):
            self.shader()

    def test_rejects_wrong_rgb_store_width(self):
        self.set_word(38, 0xDC748000)
        with self.assertRaisesRegex(ValueError, "store all three floats"):
            self.shader()

    def test_does_not_offer_texture_retargeting_for_in_place_rgb(self):
        with self.assertRaisesRegex(ValueError, "does not support --texture2d"):
            translate_hsaco(bytes(self.blob), "LinearToneMap_Apply", texture2d=True)


if __name__ == "__main__":
    unittest.main()
