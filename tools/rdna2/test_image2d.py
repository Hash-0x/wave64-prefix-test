from io import BytesIO
from pathlib import Path
import struct
import unittest

from elftools.elf.elffile import ELFFile

from translate import translate_hsaco


class NativeImageTests(unittest.TestCase):
    def setUp(self):
        self.blob = bytearray(Path(__file__).with_name("night_grade_image.hsaco").read_bytes())
        elf = ELFFile(BytesIO(self.blob))
        self.start = elf.get_section_by_name(".text")["sh_offset"]

    def shader(self):
        return translate_hsaco(bytes(self.blob), "night_grade_image")

    def set_word(self, index, value):
        struct.pack_into("<I", self.blob, self.start + 4 * index, value)

    def test_decodes_image_accesses_coordinates_and_color_math(self):
        hlsl = self.shader()
        self.assertIn("from native gfx1030 image_load/image_store", hlsl)
        self.assertIn("pixel.x < width && pixel.y < height", hlsl)
        self.assertIn("Texture2D<uint>", hlsl)
        self.assertIn("input_texture.Load(int3(pixel, 0))", hlsl)
        self.assertIn("output_texture[pixel] =", hlsl)
        self.assertIn("0x00300000u + ", hlsl)
        self.assertNotIn("ByteAddressBuffer", hlsl)

    def test_follows_descriptor_provenance_not_fixed_banks(self):
        expected = self.shader()
        self.set_word(9, 0xF40C0602)
        self.set_word(11, 0xF40C0403)
        self.set_word(22, 0x00060002)
        self.set_word(39, 0x00040002)
        self.assertEqual(self.shader(), expected)

    def test_arithmetic_immediate_comes_from_binary(self):
        self.set_word(37, 0x00200000)
        self.assertIn("0x00200000u + ", self.shader())

    def test_rejects_input_descriptor_on_output(self):
        self.set_word(39, 0x00040002)
        with self.assertRaisesRegex(ValueError, "descriptor role"):
            self.shader()

    def test_rejects_coordinate_pair_change(self):
        self.set_word(22, 0x00040003)
        with self.assertRaisesRegex(ValueError, "image coordinates"):
            self.shader()

    def test_rejects_multi_channel_load(self):
        self.set_word(21, 0xF0001308)
        with self.assertRaisesRegex(ValueError, "dmask:0x1"):
            self.shader()

    def test_requires_both_bounds_checks(self):
        self.set_word(18, 0x878A0A0A)
        with self.assertRaisesRegex(ValueError, "both bounds masks"):
            self.shader()

    def test_requires_descriptor_wait(self):
        self.set_word(13, 0xBF800000)
        with self.assertRaisesRegex(ValueError, "before image instructions"):
            self.shader()

    def test_requires_wait_before_using_load(self):
        self.set_word(23, 0xBF800000)
        with self.assertRaisesRegex(ValueError, "before using the image result"):
            self.shader()

    def test_disallows_buffer_retarget_flag(self):
        with self.assertRaisesRegex(ValueError, "do not use --texture2d"):
            translate_hsaco(bytes(self.blob), "night_grade_image", texture2d=True)


if __name__ == "__main__":
    unittest.main()
