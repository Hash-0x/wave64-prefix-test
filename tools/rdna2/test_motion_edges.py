from io import BytesIO
from pathlib import Path
import struct
import unittest

from elftools.elf.elffile import ELFFile

from translate import translate_hsaco


class MotionEdgeTests(unittest.TestCase):
    def setUp(self):
        self.blob = bytearray(Path(__file__).with_name("motion_edges.hsaco").read_bytes())
        elf = ELFFile(BytesIO(self.blob))
        self.start = elf.get_section_by_name(".text")["sh_offset"]

    def shader(self):
        return translate_hsaco(bytes(self.blob), "motion_edges")

    def set_word(self, index, value):
        struct.pack_into("<I", self.blob, self.start + 4 * index, value)

    def test_decodes_centre_and_four_clamped_samples(self):
        shader = self.shader()
        self.assertEqual(shader.count("input_texture.Load"), 5)
        for clamp in ("max(int(pixel.x) - 1, 0)", "min(pixel.x + 1u, width - 1u)",
                      "max(int(pixel.y) - 1, 0)", "min(pixel.y + 1u, height - 1u)"):
            self.assertIn(clamp, shader)
        self.assertIn("0xffecd75au", shader)
        self.assertIn("28u >", shader)

    def test_threshold_comes_from_binary(self):
        self.set_word(59, 0x7D88149D)
        self.assertIn("29u >", self.shader())

    def test_rejects_unclamped_left_coordinate(self):
        self.set_word(24, 0x7E080304)
        with self.assertRaisesRegex(ValueError, "clamp left"):
            self.shader()

    def test_rejects_wrong_height_limit(self):
        self.set_word(40, 0x260A0A08)
        with self.assertRaisesRegex(ValueError, "clamp below"):
            self.shader()

    def test_rejects_neighbour_using_the_output_image(self):
        self.set_word(27, 0x00060604)
        with self.assertRaisesRegex(ValueError, "descriptor role"):
            self.shader()

    def test_rejects_aliasing_the_centre_load(self):
        self.set_word(27, 0x00040004)
        with self.assertRaisesRegex(ValueError, "must not alias"):
            self.shader()

    def test_waits_until_all_image_loads_are_complete(self):
        self.set_word(43, 0xBF800000)
        with self.assertRaisesRegex(ValueError, "before using the image result"):
            self.shader()


if __name__ == "__main__":
    unittest.main()
