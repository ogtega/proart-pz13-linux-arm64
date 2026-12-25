# SPDX-License-Identifier: MIT
import itertools
import math
import random
import struct
import unittest

from scripts.speaker_thermal import (check_pilot_continuity, check_pilot_edges, check_vi_assignment,
                                     conditioned_q22, gain_db_q23, pcm_history, power_history,
                                     pilot_temperature, replay_offset)


class ThermalTests(unittest.TestCase):
    def test_pilot_temperature(self):
        # Dither so rounding errors don't repeat every 40 Hz cycle.
        rng = random.Random(774)

        def lane(peak, phase=0):
            return [145 + round(peak * math.sin(math.tau * k / 200 + phase)
                                + 12 * math.sin(math.tau * k / 10)
                                + rng.uniform(-.5, .5)) for k in range(1600)]

        voltage = lane(25)
        for record, scale, extra in ((0, 6.00242, .07762), (1, 6.48354, .32050)):
            reference = (record, (7 + record) << 24, 25 << 6)
            for temp in (37, 100):
                ohms = (7 + record) * (1 + (temp - 25) * 128 / 36994) + extra
                current = lane(25 * scale / ohms)
                estimate = pilot_temperature(*reference, current, voltage)
                self.assertAlmostEqual(estimate, temp, delta=2)
                target = round(estimate * (1 << 22))
                for history in (0, 1000):
                    updates = [(True, 37 << 22)] * history + [(True, target)] * 620
                    gain = gain_db_q23((0, t) for t in conditioned_q22(updates))
                    self.assertEqual(min(gain) < 0, temp == 100 and history == 0)
            for bad in (lane(0), lane(11), lane(30, math.pi), lane(30, .2), current[:-1],
                        [512] + current[1:]):
                self.assertRaises(ValueError, pilot_temperature, *reference, bad, voltage)
        for bad in ((2, 7 << 24, 0), (0, 0, 0), (0, 7 << 24, 81 << 6)):
            self.assertRaises(ValueError, pilot_temperature, *bad, current, voltage)

    def test_replay_offset(self):
        vi = [100000 + i * 20000 for i in range(154)]
        for offset in range(-2, 3):
            cps = [t - 20000 * offset + (i % 3 - 1) * 800 for i, t in enumerate(vi)]
            self.assertEqual(replay_offset(vi, cps), offset)
            self.assertEqual(replay_offset(cps, vi), -offset)
        for phase in (9000, 10000, 11000, 60000):
            self.assertRaises(ValueError, replay_offset, vi, [t + phase for t in vi])
        for bad in (vi[:-1], [t + 20000 * (i >= 74) for i, t in enumerate(vi)],
                    [t + i * 16 for i, t in enumerate(vi)],
                    [t + min(i * 200, 20000) for i, t in enumerate(vi)]):
            self.assertRaises(ValueError, replay_offset, vi, bad)
        for index, delta in ((0, 10001), (153, 10000), (50, -10001), (1, 0.5)):
            bad = vi.copy()
            bad[index] += delta
            self.assertRaises(ValueError, replay_offset, bad, vi)
        # Two competing arrivals 8 ms on either side, even with valid gaps.
        cps = [t + 8000 for t in vi]
        cps[1] += 4000
        self.assertRaisesRegex(ValueError, "ambiguous", replay_offset, vi, cps)
        self.assertRaisesRegex(ValueError, "ambiguous", replay_offset, cps, vi)

    def test_pilot_edges(self):
        def trace(peak, offset):
            lane = [150] * (154 * 160)
            for j in range(2400):
                phase = math.tau * j / 200
                lane[8000 + offset + j] += round(peak * math.sin(phase) + 13 * math.sin(20 * phase))
            return lane

        lanes = [trace(p, 0) for p in (37, 45, 37, 45)]
        self.assertEqual(len(check_pilot_edges(lanes)), 4)
        for c, lane in enumerate(lanes):
            for bad in (lane[:-1], [150] * len(lane), [512] + lane[1:], trace(40, 200),
                        lane[:9000] + lane[8800:-200]):
                self.assertRaises(ValueError, check_pilot_edges, lanes[:c] + [bad] + lanes[c+1:])
        self.assertRaises(ValueError, check_pilot_edges, lanes[:3])

    def test_pilot_continuity(self):
        lanes = []
        for c, peak in enumerate((36, 43, 36, 43)):
            x = [145] * (154 * 160)
            hz = (800 if c < 2 else 1200) + 120 / 11
            for j in range(2560):
                ramp = (1 - math.cos(math.pi * min(j, 2559 - j, 160) / 160)) / 2
                t = math.tau * j / 8000
                x[7840 + j] += round(ramp * (peak * math.sin(40 * t) + 10 * math.sin(hz * t)))
            lanes.append(x)
        edges = check_pilot_continuity(lanes)
        for cycles in range(1, 11):
            start = 8050 + cycles * 200
            stale = [x[:start] + x[8050:8210] + x[start + 160:] for x in lanes]
            # A common 20 ms replacement leaves both pilot edges intact.
            self.assertEqual(check_pilot_edges(stale), edges)
            self.assertRaisesRegex(ValueError, "marker|component", check_pilot_continuity, stale)
        for c, x in enumerate(lanes):
            start = 8 * (edges[c][1] - 3)
            late = x[:start] + x[start - 2000:start - 1840] + x[start + 160:]
            self.assertRaises(ValueError, check_pilot_continuity, lanes[:c] + [late] + lanes[c+1:])
            missing = x[:8880] + [145] * 160 + x[9040:]
            self.assertRaises(ValueError, check_pilot_continuity, lanes[:c] + [missing] + lanes[c+1:])
        self.assertRaises(ValueError, check_pilot_continuity, lanes[2:] + lanes[:2])

    def test_packed_vi_assignment(self):
        frames = []
        for side, hz, current, angle in ((0, 800, 45.5, -11), (1, 1200, 48, -3),
                                         (0, 1200, 49, -3.5), (1, 800, 44, -10.5)):
            period = []
            for k in range(160):
                row = [188, 144, 189, 108]
                phase = math.tau * hz * k / 8000
                row[2 * side] += round(60 * math.sin(phase + math.radians(angle)))
                row[2 * side + 1] += round(current * math.sin(phase))
                period.append(row)
            frames.append(period)

        def packed(order):
            return [struct.pack("<640h", *(row[j] for row in p for j in order)) for p in frames]

        valid = packed(range(4))
        self.assertEqual(len(check_vi_assignment(valid)), 4)
        for order in itertools.permutations(range(4)):
            if order != (0, 1, 2, 3):
                self.assertRaises(ValueError, check_vi_assignment, packed(order))
        for bad in (valid[:3], valid + valid[:1], [valid[0][:-1]] + valid[1:],
                    [bytes(1280)] + valid[1:], valid[::-1]):
            self.assertRaises(ValueError, check_vi_assignment, bad)
        for row in frames[3]:
            row[3] = 216 - row[3]
        self.assertRaisesRegex(ValueError, "phase", check_vi_assignment, packed(range(4)))

    def test_missing_and_invalid_cool_updates(self):
        hot, cool = (True, 105 << 22), (True, 65 << 22)
        start = [None] * 13 + [hot] * 1387 + [cool]
        missing = list(conditioned_q22(start + [None] * 800 + [hot]))
        invalid = list(conditioned_q22(start + [(False, 65 << 22)] * 800 + [hot]))
        self.assertEqual(missing, list(conditioned_q22(start + [cool] * 800 + [hot])))
        self.assertEqual([missing[t] for t in (0, 1400, 1755, 2200, 2201)],
                         [50 << 22, 440133485, 344839060, 272629760, 272898195])
        self.assertEqual(invalid[1400:2201], [440133485] * 801)
        self.assertEqual(invalid[2201], 105 << 22)

    def test_slew_counts_valid_ticks(self):
        warm = (True, 95 << 22)
        result = list(conditioned_q22([None] * 13 + [warm] + [None] * 998 +
                                      [(True, 60 << 22), (True, 90 << 22)]))
        self.assertEqual(result[-2:], [60 << 22, (60 << 22) + 268435])
        for bad in ((1, 0), (True, 1 << 31), (False, 1.0)):
            with self.assertRaises(ValueError):
                list(conditioned_q22([bad]))

    def test_same_temperature_step_across_startup_boundary(self):
        # Isolate the validity counter from the VI estimator and power history.
        # The hot target arrives at the same time in both 2,900 ms runs.
        for valid_ticks, minimum in ((999, -(12 << 23)), (1000, 0)):
            updates = ([(False, 0)] * (2000 - valid_ticks)
                       + [(True, 37 << 22)] * valid_ticks
                       + [(True, 110 << 22)] * 900)
            requests = list(gain_db_q23((0, t) for t in conditioned_q22(updates)))
            self.assertEqual(requests[:2000], [0] * 2000)
            self.assertEqual(min(requests[2000:]), minimum)

    def test_hot_restart_without_new_readings(self):
        # Isolate the two histories with zero modeled power. Losing the
        # readings alone and starting a fresh playback processor differ.
        # The sensor can keep reporting the old value with validity clear.
        gap = [(False, 100 << 22)] * 1800

        def channel(prior):
            inputs = [(True, prior << 22)] * 1800 if prior is not None else []
            return list(gain_db_q23((0, t) for t in conditioned_q22(inputs + gap)))[-len(gap):]

        cool, hot, fresh = map(channel, (25, 100, None))
        self.assertEqual(cool, [0] * len(gap))
        self.assertEqual(fresh, cool)
        self.assertEqual(list(map(min, hot, cool)), [-(12 << 23)] * len(gap))

    def test_emulated_thermal_requests(self):
        # Zero-based DSP ticks. The seeded half-watt state decayed by one
        # detector update before each observed controller input.
        left = [(4193744 if 500 <= t < 1300 else 0,
                 (85 if t else 50) << 22) for t in range(1500)]
        right = [(0, temp << 22) for temp in [50] + [97] * 999 + [78] * 500]

        def sample(inputs, ticks, **params):
            gains = list(gain_db_q23(inputs, **params))
            return [gains[t] for t in ticks]

        a = (499, 500, 501, 620, 621, 622, 750, 1300)
        b = (0, 13, 499, 500, 999, 1000, 1200)
        self.assertEqual(sample(left, a),
                         [0, -100663296, -48623015, -49596729, -28499379, -7322673, 0, 0])
        self.assertEqual(sample(right, b),
                         [0, -32389849, -69085343, -69134857, -89217443, -46236120, 0])
        self.assertEqual(sample(left, a, derivative_q12=800),
                         [0, -100663296, -47971061, -49148145, -25057680, -897282, 0, 0])
        self.assertEqual(sample(right, b, derivative_q12=800),
                         [0, -36804741, -70044376, -70090862, -89416808, -40332165, 0])
        # Clamping a signed detector word also changes the next request.
        quiet = [(x, 91 << 22) for x in (0, -10, 0)]
        self.assertEqual(list(gain_db_q23(quiet, detector_words=True)),
                         [-2263977, -4504360, -4585633])

    def test_invalid_controller_input(self):
        for value in (-1, 32768, True, 700.0):
            with self.assertRaises(ValueError):
                list(gain_db_q23([(0, 50 << 22)], derivative_q12=value))
        for pair in ((-1, 0), (1 << 31, 0), (True, 0), (0, 85.), (0, -31 << 22),
                     (0, 201 << 22)):
            with self.assertRaises(ValueError):
                list(gain_db_q23([pair]))
        for word, flag in ((-1, 1), (-(1 << 31) - 1, True), (1 << 31, True)):
            with self.assertRaises(ValueError):
                list(gain_db_q23([(word, 0)], detector_words=flag))

    def test_pcm_against_emulated_detector(self):
        # Q23 readings after 100, 500, 1000 ms of alternating +/-8192 in
        # the first half of each detector block, then 1000 ms of silence.
        first = ((686887, 3182664, 5634227, 4941087), (648554, 3005036, 5319761, 4665281))
        # Filling both halves directly gives twice the full-window weighting.
        both = ((1370455, 6363469, 11268003, 9884703), (1293973, 6008330, 10639138, 9333019))
        block = struct.pack("<hh", 8192, -8192) * 24
        for record in range(2):
            result = list(pcm_history(record, [block] * 1000 + [bytes(96)] * 1000))
            self.assertEqual(len(result), 2000)
            for t, a, b in zip((100, 500, 1000, 2000), first[record], both[record]):
                self.assertAlmostEqual(result[t - 1].factory, a / 2**23, delta=.0002)
                self.assertAlmostEqual(result[t - 1].full, b / 2**24, delta=.0002)

    def test_second_half_energy(self):
        tail = bytes(48) + struct.pack("<hh", 8192, -8192) * 12
        result = list(pcm_history(0, [tail] * 1000))
        self.assertTrue(all(row.factory == 0 for row in result))
        self.assertAlmostEqual(result[-1].full, 5632061 / 2**24, delta=.0002)

    def test_invalid_pcm(self):
        for record, block in ((-1, bytes(96)), (0, bytes(95)), (1, bytes(97)), (0, [0] * 96)):
            with self.assertRaises(ValueError):
                list(pcm_history(record, [block]))

    def test_rise_and_decay(self):
        for record, gain in enumerate((6630, 6260)):
            windows = [[1 << 27] * 47] * 500 + [[0] * 47] * 100
            result = list(power_history(record, windows))
            self.assertEqual(len(result), 600)
            peak = gain / 1024 * (1 - (1 - 141 / 262144) ** 500)
            self.assertAlmostEqual(result[499], peak)
            self.assertAlmostEqual(result[-1], peak * (1 - 35 / 262144) ** 100)

    def test_reconstruct_signed_ramp(self):
        # The inferred first value is -2, followed by -1 through 45.
        value, = power_history(0, [list(range(-1, 46))])
        self.assertEqual(value, 21.5 * 6630 * 141 / (1 << 55))

    def test_invalid_record_or_window(self):
        for record in (-1, 2, True):
            with self.assertRaises(ValueError):
                list(power_history(record, []))
        for bad in ([0] * 46, [0] * 48, [1 << 31] * 47, [-2147483649] * 47, [0.] * 47):
            with self.assertRaises(ValueError):
                list(power_history(1, [[0] * 47, bad]))
