import struct
import unittest
from pathlib import Path

from translate import translate


FIXTURE = Path(__file__).with_name("readlane40.bin").read_bytes()
WORDS = struct.unpack("<4I", FIXTURE)


def replace_word(index, value):
    changed = list(WORDS)
    changed[index] = value
    return struct.pack("<4I", *changed)


class TranslateTests(unittest.TestCase):
    def test_real_assembled_fragment(self):
        hlsl = translate(FIXTURE)
        self.assertIn("lanes_0[40]", hlsl)
        self.assertIn("uint v1 = s0 + v0;", hlsl)
        self.assertIn("GroupMemoryBarrierWithGroupSync();", hlsl)
        self.assertNotIn("WaveReadLaneAt", hlsl)

    def test_lane_is_decoded_from_bytes(self):
        for lane in (0, 31, 32, 63):
            with self.subTest(lane=lane):
                second_word = (WORDS[1] & ~(0x1FF << 9)) | ((128 + lane) << 9)
                self.assertIn(f"uint s0 = lanes_0[{lane}];", translate(replace_word(1, second_word)))

    def test_add_register_is_decoded(self):
        self.assertIn("uint v1 = v0 + v0;", translate(replace_word(2, WORDS[2] | 256)))

    def test_rejects_bad_length(self):
        for blob in (b"", FIXTURE[:-1], FIXTURE * 9):
            with self.subTest(size=len(blob)), self.assertRaisesRegex(ValueError, "32-bit words"):
                translate(blob)

    def test_rejects_unsupported_or_uninitialized_input(self):
        for index, value in ((0, 0), (1, WORDS[1] | 1), (2, WORDS[2] | 1)):
            with self.subTest(index=index), self.assertRaisesRegex(ValueError, "unsupported|uninitialized"):
                translate(replace_word(index, value))

    def test_rejects_truncation_or_invalid_termination(self):
        for blob, reason in (
            (FIXTURE[:4], "truncated"),
            (FIXTURE[:-4], "missing"),
            (FIXTURE + FIXTURE[-4:], "trailing"),
            (FIXTURE[-4:], "did not write"),
        ):
            with self.subTest(reason=reason), self.assertRaisesRegex(ValueError, reason):
                translate(blob)


if __name__ == "__main__":
    unittest.main()
