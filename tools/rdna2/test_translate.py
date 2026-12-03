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


class SplitWaveTests(unittest.TestCase):
    def setUp(self):
        blob = Path(__file__).with_name("split_wave64.bin").read_bytes()
        self.words = list(struct.unpack(f"<{len(blob) // 4}I", blob))

    def shader(self):
        return translate(struct.pack(f"<{len(self.words)}I", *self.words))

    def test_decodes_two_complementary_exec_masks(self):
        hlsl = self.shader()
        self.assertIn("lanes_0[40]", hlsl)
        self.assertIn("lanes_2[8]", hlsl)
        self.assertIn("bool lane_in_first_mask = v2 < 32u;", hlsl)
        prefix, branch = hlsl.split("    if (lane_in_first_mask)")
        self.assertEqual(prefix.count("GroupMemoryBarrierWithGroupSync();"), 2)
        self.assertNotIn("GroupMemoryBarrierWithGroupSync();", branch)
        self.assertIn("v1 = s0 + v0;", branch.split("else")[0])
        self.assertIn("v1 = s1 + v0;", branch.split("else")[1])

    def test_threshold_is_not_hardcoded(self):
        self.words[5] = (self.words[5] & ~(0x1FF << 9)) | ((128 + 17) << 9)
        self.assertIn("v2 < 17u;", self.shader())

    def test_rejects_mismatched_mask(self):
        self.words[8] ^= 0x100
        with self.assertRaisesRegex(ValueError, "under these EXEC masks"):
            self.shader()

    def test_rejects_early_termination_in_mask(self):
        del self.words[-2]  # remove restore of EXEC
        with self.assertRaisesRegex(ValueError, "early termination"):
            self.shader()

    def test_rejects_cross_lane_read_in_mask(self):
        self.words[7:7] = self.words[0:2]
        with self.assertRaisesRegex(ValueError, "no barriers"):
            self.shader()

    def test_rejects_branch_without_output_write(self):
        del self.words[7]
        with self.assertRaisesRegex(ValueError, "first EXEC mask"):
            self.shader()


class LdsExchangeTests(unittest.TestCase):
    def setUp(self):
        blob = Path(__file__).with_name("lds_swap_wave64.bin").read_bytes()
        self.words = list(struct.unpack(f"<{len(blob) // 4}I", blob))

    def shader(self):
        return translate(struct.pack(f"<{len(self.words)}I", *self.words), 128)

    def test_decodes_ordered_cross_wave_exchange(self):
        hlsl = self.shader()
        self.assertIn("[numthreads(128, 1, 1)]", hlsl)
        self.assertIn("groupshared uint lds_data[128];", hlsl)
        store = hlsl.index("lds_data[v3 >> 2u] = v0;")
        barrier = hlsl.index("GroupMemoryBarrierWithGroupSync();")
        load = hlsl.index("uint v1 = lds_data[v4 >> 2u];")
        self.assertLess(store, barrier)
        self.assertLess(barrier, load)
        self.assertIn("uint v4 = v2 ^ 64u;", hlsl)

    def test_xor_mask_is_decoded_from_binary(self):
        self.words[5] = (self.words[5] & ~0x1FF) | (128 + 32)
        self.assertIn("v2 ^ 32u;", self.shader())

    def test_rejects_missing_barrier(self):
        del self.words[4]
        with self.assertRaisesRegex(ValueError, "s_barrier"):
            self.shader()

    def test_rejects_missing_write_wait(self):
        del self.words[3]
        with self.assertRaisesRegex(ValueError, "after the LDS write"):
            self.shader()

    def test_rejects_missing_read_wait(self):
        del self.words[9]
        with self.assertRaisesRegex(ValueError, "after the LDS read"):
            self.shader()

    def test_rejects_unproven_byte_address(self):
        self.words[8] ^= 1
        with self.assertRaisesRegex(ValueError, "tracked address into v1"):
            self.shader()

    def test_rejects_nonzero_lds_offset(self):
        self.words[1] |= 4
        with self.assertRaisesRegex(ValueError, "zero offset"):
            self.shader()


class GlobalBufferTests(unittest.TestCase):
    def setUp(self):
        blob = Path(__file__).with_name("global_lds_wave64.bin").read_bytes()
        self.words = list(struct.unpack(f"<{len(blob) // 4}I", blob))

    def shader(self, group_size=128):
        return translate(struct.pack(f"<{len(self.words)}I", *self.words), group_size,
                         global_buffers=True)

    def test_bounds_mask_surrounds_accesses_not_barrier(self):
        hlsl = self.shader()
        self.assertIn("ByteAddressBuffer global_input : register(t0);", hlsl)
        self.assertIn("RWByteAddressBuffer global_output : register(u0);", hlsl)
        self.assertIn("register(b0) { uint element_count; }", hlsl)
        self.assertIn("uint v6 = v5 << 2u;", hlsl)
        self.assertIn("uint v0 = 0u;", hlsl)
        self.assertIn("bool in_range = v5 < element_count;", hlsl)
        load = hlsl.index("    [branch] if (in_range) { v0 = global_input.Load(v6); }")
        barrier = hlsl.index("    GroupMemoryBarrierWithGroupSync();")
        store = hlsl.index("    [branch] if (in_range) { global_output.Store(v6, v1); }")
        self.assertLess(load, barrier)
        self.assertLess(barrier, store)

    def test_requires_global_profile_group_size(self):
        with self.assertRaisesRegex(ValueError, "128-thread"):
            self.shader(64)

    def test_rejects_changes_to_bounds_provenance(self):
        self.words[3] ^= 1
        with self.assertRaisesRegex(ValueError, "logical count"):
            self.shader()

    def test_rejects_wrong_load_binding(self):
        self.words[6] ^= 1 << 16
        with self.assertRaisesRegex(ValueError, "input t0"):
            self.shader()

    def test_rejects_missing_global_load_wait(self):
        del self.words[7]
        with self.assertRaisesRegex(ValueError, "after the global load"):
            self.shader()

    def test_rejects_mask_at_workgroup_barrier(self):
        del self.words[8]
        with self.assertRaisesRegex(ValueError, "restore full EXEC before LDS"):
            self.shader()

    def test_rejects_missing_store_mask(self):
        del self.words[19]
        with self.assertRaisesRegex(ValueError, "bounds mask before the store"):
            self.shader()

    def test_rejects_wrong_store_address(self):
        self.words[21] ^= 1
        with self.assertRaisesRegex(ValueError, "output u0"):
            self.shader()

    def test_rejects_lds_clobber_of_global_address(self):
        self.words[9] = (self.words[9] & ~(255 << 17)) | (6 << 17)
        self.words[11] = 6
        with self.assertRaisesRegex(ValueError, "LDS address"):
            self.shader()


if __name__ == "__main__":
    unittest.main()
