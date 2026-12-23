# SPDX-License-Identifier: MIT
import struct
import unittest

from scripts.speaker_cps import check_supply_phase, decode_period


class CpsTests(unittest.TestCase):
    def test_supply_phase(self):
        rows = []
        for i in range(40):
            tick = 1400 + 240 * i + i % 20
            cut, recovery = (5.48, 1.90) if i < 20 else (5.27, 1.62)
            for offset, db in [(-1, 0), (0, 1.9), (1, cut), (40, recovery)]:
                energy = round(9e9 * 10**(-db / 10))
                rows.append((tick + offset, energy, energy))
        check_supply_phase(19645, rows)
        for peak in (0, 22001, 19645.0):
            self.assertRaises(ValueError, check_supply_phase, peak, rows)
        for bad in (rows[:-1], rows + rows[:1], rows[4:] + rows[:4]):
            self.assertRaises(ValueError, check_supply_phase, 19645, bad)
        for j, (tick, left, right) in enumerate(rows):
            swapped = rows[(j + 80) % 160][1] if j % 4 >= 2 else 0
            flat = 9_000_000_000 if j % 4 else 1
            for changed in ((tick + 1, left, right), (tick, left, 0),
                            (tick, swapped, swapped), (tick, flat, flat)):
                self.assertRaises(ValueError, check_supply_phase, 19645,
                                  rows[:j] + [changed] + rows[j+1:])

    def test_planes_and_windows(self):
        a = 744 | (412 << 10)
        b = 558 | (400 << 10)
        words = [a] * 480 + [b] * 480
        words[479] = b
        for i in (0, 1, 2, 24, 25, 26, 27):
            words[i] |= 1 << 22
        left, right = decode_period(struct.pack("<960I", *words))
        self.assertEqual((len(left), len(right)), (20, 20))
        self.assertFalse(left[0].flag)
        self.assertTrue(left[1].flag)
        self.assertEqual(left[0].mean_v, 4)
        self.assertEqual(left[-1].mean_v, 95 / 24)
        self.assertEqual(left[-1].minimum_v, 3)
        self.assertAlmostEqual(left[-1].die_c, (4096 * 400 - 1171456) / 12953 - 10)
        self.assertTrue(all(r.mean_v == 3 and r.die_c == left[-1].die_c for r in right))

    def test_reject_partial_or_missing_inputs_on_either_side(self):
        word = 784 | (432 << 10)
        raw = struct.pack("<I", word) * 960
        for malformed in (raw[:-1], raw + raw, bytes(3840), 3840):
            self.assertRaises(ValueError, decode_period, malformed)
        for i in (0, 479, 480, 959):
            for bad in (0, 784, 432 << 10, word | (1 << 25)):
                self.assertRaises(ValueError, decode_period,
                                  raw[:4*i] + struct.pack("<I", bad) + raw[4*i+4:])
