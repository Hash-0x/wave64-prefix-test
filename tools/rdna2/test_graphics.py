from io import BytesIO
from pathlib import Path
import struct
import unittest

from elftools.elf.elffile import ELFFile

from translate_graphics import translate_graphics


class GraphicsTests(unittest.TestCase):
    def blob(self, stage):
        return bytearray(Path(__file__).with_name(f"camera_color_{stage}.o").read_bytes())

    def shader(self, stage, blob=None):
        data = self.blob(stage) if blob is None else blob
        return translate_graphics(bytes(data), f"camera_color_{stage}", stage)

    def set_word(self, blob, index, value):
        elf = ELFFile(BytesIO(blob))
        start = elf.get_section_by_name(".text")["sh_offset"]
        struct.pack_into("<I", blob, start + 4 * index, value)

    def test_decodes_vertex_matrix_and_two_exports(self):
        vs = self.shader("vs")
        self.assertIn("rows[0][0] * input.position.x", vs)
        self.assertIn("rows[3][3]", vs)
        self.assertIn("output.position = export_position", vs)
        self.assertIn("float4(input.color.r, input.color.g, input.color.b,", vs)

    def test_decodes_pixel_interpolation_packing_and_export(self):
        ps = self.shader("ps")
        for letter in "rgb":
            self.assertIn(f"input.color.{letter}", ps)
        self.assertIn("asfloat(0x437f0000u)", ps)
        self.assertIn("<< 16u", ps)
        self.assertIn("0xff000000u", ps)
        self.assertIn("return export_mrt0;", ps)

    def test_matrix_operand_change_comes_from_binary(self):
        blob = self.blob("vs")
        self.set_word(blob, 0, 0x100C0001)
        self.assertIn("rows[0][1] * input.position.x", self.shader("vs", blob))

    def test_mismatched_interpolation_pair_is_rejected(self):
        blob = self.blob("ps")
        self.set_word(blob, 4, 0xC8090101)
        with self.assertRaisesRegex(ValueError, "unmatched interpolation"):
            self.shader("ps", blob)

    def test_partial_position_export_is_rejected(self):
        blob = self.blob("vs")
        self.set_word(blob, 25, 0xF80008C7)
        with self.assertRaisesRegex(ValueError, "unsupported graphics instruction"):
            self.shader("vs", blob)

    def test_wrong_stage_is_rejected_from_pal_metadata(self):
        with self.assertRaisesRegex(ValueError, "stage does not match"):
            translate_graphics(bytes(self.blob("vs")), "camera_color_vs", "ps")

    def test_wrong_machine_is_rejected(self):
        blob = self.blob("vs")
        struct.pack_into("<I", blob, 48, 0x33)
        with self.assertRaisesRegex(ValueError, "only gfx1030"):
            self.shader("vs", blob)


if __name__ == "__main__":
    unittest.main()
