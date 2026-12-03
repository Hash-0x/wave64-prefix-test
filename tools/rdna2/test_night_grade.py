from io import BytesIO
from pathlib import Path
import struct
import tempfile
import unittest

from elftools.elf.elffile import ELFFile

from export_night_demo import main as export_pngs, verify_texture_frames
from translate import translate_hsaco


class NightGradeTests(unittest.TestCase):
    def setUp(self):
        self.blob = bytearray(Path(__file__).with_name("night_grade.hsaco").read_bytes())
        elf = ELFFile(BytesIO(self.blob))
        self.start = elf.get_section_by_name(".text")["sh_offset"]

    def shader(self):
        return translate_hsaco(bytes(self.blob), "night_grade")

    def set_word(self, index, value):
        struct.pack_into("<I", self.blob, self.start + 4 * index, value)

    def test_decodes_the_compiled_colour_pass(self):
        shader = self.shader()
        self.assertIn("0xff000000u & ", shader)
        self.assertIn(">> 2u) & 0x0000003fu", shader)
        self.assertIn("0x00007f00u & ", shader)
        self.assertIn("0x007f0000u & ", shader)
        self.assertIn("0x00300000u + ", shader)
        self.assertIn("global_output.Store(byte_address", shader)

    def test_retargets_verified_linear_accesses_as_texel_coordinates(self):
        shader = translate_hsaco(bytes(self.blob), "night_grade", texture2d=True)
        self.assertIn("Texture2D<uint> input_texture : register(t0);", shader)
        self.assertIn("RWTexture2D<uint> output_texture : register(u0);", shader)
        self.assertIn("[numthreads(16, 8, 1)]", shader)
        self.assertIn("pixel.x < width && pixel.y < height", shader)
        self.assertIn("input_texture.Load(int3(pixel, 0))", shader)
        self.assertIn("output_texture[pixel] =", shader)
        self.assertIn("0x00300000u + ", shader)
        self.assertNotIn("ByteAddressBuffer", shader)

    def test_texture_profile_rejects_cross_thread_and_loop_kernels(self):
        for name in ("fused_exchange", "uniform_loop", "divergent_loop"):
            with self.subTest(name=name), self.assertRaisesRegex(ValueError, "texture2d ABI"):
                data = Path(__file__).with_name(f"{name}.hsaco").read_bytes()
                translate_hsaco(data, name, texture2d=True)

    def test_vop3_literal_is_read_from_the_binary(self):
        self.set_word(32, 0x007E0000)
        self.assertIn("0x007e0000u & ", self.shader())

    def test_rejects_unsupported_bitfield_range(self):
        self.set_word(27, 0x02010502)
        with self.assertRaisesRegex(ValueError, "bitfield extraction"):
            self.shader()

    def test_texture_comparison_checks_full_frame_and_cropped_edge(self):
        with tempfile.TemporaryDirectory() as temp:
            folder = Path(temp)
            baseline, textures = folder / "buffers", folder / "textures"
            baseline.mkdir()
            (textures / "borde").mkdir(parents=True)
            full = b"P6\n3 2\n255\n" + bytes(range(18))
            edge = b"P6\n2 1\n255\n" + bytes(range(6))
            for name in ("antes.ppm", "despues.ppm"):
                (baseline / name).write_bytes(full)
                (textures / name).write_bytes(full)
                (textures / "borde" / name).write_bytes(edge)
            verify_texture_frames(textures, baseline)
            (textures / "borde" / "despues.ppm").write_bytes(edge[:-1] + b"\x00")
            with self.assertRaisesRegex(ValueError, "edge frame differs"):
                verify_texture_frames(textures, baseline)

    def test_exports_two_frames_and_phone_comparison(self):
        with tempfile.TemporaryDirectory() as temp:
            folder = Path(temp)
            (folder / "antes.ppm").write_bytes(b"P6\n1 1\n255\n\x20\x10\x02")
            (folder / "despues.ppm").write_bytes(b"P6\n1 1\n255\n\x08\x08\x31")
            export_pngs(folder)
            for name, height in (("antes", 1), ("despues", 1), ("comparativa", 8)):
                png = (folder / f"{name}.png").read_bytes()
                self.assertEqual(png[:8], b"\x89PNG\r\n\x1a\n")
                self.assertEqual(struct.unpack_from(">II", png, 16), (1, height))


if __name__ == "__main__":
    unittest.main()
