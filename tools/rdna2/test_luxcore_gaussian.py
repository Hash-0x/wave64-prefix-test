from io import BytesIO
from pathlib import Path
import struct
import unittest

from elftools.elf.elffile import ELFFile

from translate import translate_hsaco

X = "GaussianBlur3x3FilterPlugin_FilterX"
Y = "GaussianBlur3x3FilterPlugin_FilterY"


class GaussianTests(unittest.TestCase):
    def setUp(self):
        self.blob = bytearray(Path(__file__).with_name("luxcore_gaussian.hsaco").read_bytes())
        self.elf = ELFFile(BytesIO(self.blob))

    def shader(self, name=X):
        return translate_hsaco(bytes(self.blob), name)

    def replace_in_x(self, before, after):
        symbol = self.elf.get_section_by_name(".dynsym").get_symbol_by_name(X)[0]
        text = self.elf.get_section(symbol["st_shndx"])
        begin = text["sh_offset"] + symbol["st_value"] - text["sh_addr"]
        end = begin + symbol["st_size"]
        offset = next(i for i in range(begin, end, 4)
                      if struct.unpack_from("<I", self.blob, i)[0] == before)
        struct.pack_into("<I", self.blob, offset, after)

    def test_decodes_both_upstream_kernels_and_preserves_distinct_control_flow(self):
        x, y = self.shader(), self.shader(Y)
        self.assertNotEqual(x, y)
        for shader in (x, y):
            self.assertIn("[numthreads(256, 1, 1)]", shader)
            self.assertIn("switch (pc)", shader)
            self.assertIn("input_rgb.Load3", shader)
            self.assertIn("output_rgb.Store3", shader)
            self.assertIn("asuint(ldexp(", shader)
            self.assertIn("fault(2u)", shader)

    def test_rejects_bad_exec_skip(self):
        self.replace_in_x(0xBF88007A, 0xBF880079)
        with self.assertRaisesRegex(ValueError, "EXEC guard"):
            self.shader()

    def test_rejects_branch_into_the_middle_of_an_instruction(self):
        self.replace_in_x(0xBF85FFDD, 0xBF85FFE2)
        with self.assertRaisesRegex(ValueError, "instruction boundary"):
            self.shader()

    def test_rejects_numeric_use_of_a_saved_exec_mask(self):
        self.replace_in_x(0xBE860301, 0xBE860302)  # s2 contains a saved EXEC mask.
        with self.assertRaisesRegex(ValueError, "numeric use of saved EXEC"):
            self.shader()

    def test_rejects_extra_address_modes(self):
        self.replace_in_x(0xDC348010, 0xDC348090)
        with self.assertRaisesRegex(ValueError, "global RGB memory operands"):
            self.shader()

    def test_lifts_an_alternative_vector_operand_from_the_binary(self):
        baseline = self.shader()
        self.replace_in_x(0x1020090F, 0x1020090E)
        self.assertNotEqual(baseline, self.shader())


if __name__ == "__main__":
    unittest.main()
