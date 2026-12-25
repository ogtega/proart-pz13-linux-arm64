# SPDX-License-Identifier: MIT
from fractions import Fraction
import itertools
import math
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

from scripts.speaker_travel import (
    burst_allowance, gain_interval, motion_coefficients, motion_peaks,
    passive_tone_bound, period_peaks, position_ceiling, sample_ceiling,
    switching_ceiling,
)


def side(x=0, y=0, limit=1):
    return limit, [(0, 0)] * 23 + [(x, y)]


class TravelTests(unittest.TestCase):
    @unittest.skipUnless(shutil.which("cc"), "requires a C compiler")
    def test_split_buffers(self):
        if subprocess.call(["cc", "-E", "-include", "ladspa.h", "-"],
                           stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL,
                           stderr=subprocess.DEVNULL):
            self.skipTest("requires LADSPA headers")
        source = Path(__file__).with_name("test_speaker_split.c")
        with tempfile.TemporaryDirectory() as tmp:
            exe = Path(tmp) / "check-split"
            subprocess.run(["cc", "-std=c11", "-O2", "-Wall", "-Wextra", "-Werror",
                            "-Wno-unused-function", source, "-lm", "-o", exe], check=True)
            subprocess.run([exe], check=True, timeout=30)

    @unittest.skipUnless(shutil.which("cc"), "requires a C compiler")
    def test_stereo_replay(self):
        source = Path(__file__).resolve().with_suffix(".c")
        with tempfile.TemporaryDirectory() as tmp:
            exe = Path(tmp) / "check-travel"
            subprocess.run(["cc", "-std=c11", "-O2", "-Wall", "-Wextra", "-Werror",
                            source, "-lm", "-o", exe], check=True)
            subprocess.run([exe], check=True, timeout=30)

    def test_arbitrary_replay(self):
        # A constant signal cancels in this filter. Alternating signs
        # instead attain the full absolute sum, even across a splice.
        self.assertEqual(sample_ceiling(1, (1, -2, 1, 0, 0)), 8192)
        self.assertEqual(sample_ceiling(1, (1, 0, 0, 0, 0)), 32767)
        self.assertEqual(sample_ceiling(1, (32769, 0, 0, 0, 0)), 0)
        for pole in (.5, -.5):
            self.assertEqual(sample_ceiling(1, (1, 0, 0, pole, 0)), 16384)
        # Two real poles at 1/2. Absolute recurrence coefficients sum
        # above one for stride one, although all taps are positive.
        self.assertEqual(sample_ceiling(.9, (1, 0, 0, -1, .25)), 7372)
        # Conjugate poles. Even taps alternate with ratio -3/4.
        self.assertEqual(sample_ceiling(1, (1, 0, 0, 0, .75)), 8192)
        # Both odd and even taps contribute after the first two samples.
        self.assertEqual(sample_ceiling(1, (1, .5, -.25, 0, .75)), 4681)

    def test_unresolved_peak(self):
        for args in ((0, (1, 0, 0, 0, 0)), (1, (0, 0, 0, 0, 0)),
                     (1, (1, 0, 0, 1.5, .5)), (1, (math.nan, 0, 0, 0, 0)),
                     (1, (1, 0, 0, -1.998046875, .9990234375))):
            with self.assertRaises(ValueError):
                sample_ceiling(*args)

    def test_change_retains_delayed_sample(self):
        delayed = (0, 1, 0, 0, 0)
        direct = (.5, 0, 0, 0, 0)
        # Both sections accept full scale alone. After switching, the
        # first stored input adds to half the next input.
        for start, end in ((delayed, direct), (direct, delayed)):
            self.assertEqual(sample_ceiling(1, start), 32767)
            self.assertEqual(switching_ceiling(1, start, end), 21845)
        self.assertEqual(switching_ceiling(.5, iter(delayed), delayed), 16384)

    def test_intermediate_load_can_exceed_both_endpoints(self):
        # At each endpoint b1 == b0*a1, so the delay stays zero. At
        # the midpoint it stores -1/16 after a unit input.
        left, right = (1, 0, 0, 0, 0), (.5, .25, 0, .5, 0)
        bound = switching_ceiling(1, left, right)
        self.assertGreater(bound, 0)
        self.assertLessEqual(bound * 17, 32768 * 16)
        for path in itertools.product((0, .25, .5, .75, 1), repeat=3):
            for signs in itertools.product((-bound, bound), repeat=3):
                u = 0
                for t, x in zip(path, signs):
                    y = u + (1 - t/2) * x
                    self.assertLessEqual(abs(y), 32768)
                    u = x * t/4 - y * t/2

    def test_no_bound_from_unstable_switching(self):
        # Each section is stable, but alternating them can grow the state.
        left, right = (1, 0, 0, 1, .5), (1, 0, 0, -1, .5)
        for args in ((1, left, right), (0, left, left),
                     (1, left, (1, 0, math.nan, 0, 0))):
            with self.assertRaises(ValueError):
                switching_ceiling(*args)

    def test_position_and_velocity(self):
        # For either input sign the next position plus scaled velocity is
        # exactly the current input for this section. The sum can therefore
        # reach the full budget. Allow one count for polygon inflation.
        h = (.25, .5, .25, 0, 0)
        self.assertIn(position_ceiling(.5, h, h), (16383, 16384))
        other = (.125, .25, .125, -.5, .5)
        cap = position_ceiling(.5, h, other)
        self.assertEqual(cap, position_ceiling(.5, other, h))
        self.assertGreater(cap, 0)
        for path in itertools.product((h, other, (.1875, .375, .1875, -.25, .25)), repeat=4):
            for signs in itertools.product((-cap, cap), repeat=4):
                d = w = 0
                for (p, _, _, a, b), x in zip(path, signs):
                    y = ((3-a-b)*d + (1-a+b)*w)/4 + p*x
                    d, w = 2*y-d, 2*y-2*d-w
                    self.assertLessEqual(max(abs(d), abs(d+w)), 16384)
        for bad in ((.25, .25, .25, 0, 0), (.25, .5, 0, 0, 0),
                    (-1, -2, -1, 0, 0), (1, 2, 1, 0, 1)):
            with self.assertRaises(ValueError):
                position_ceiling(1, h, bad)
        with self.assertRaises(ValueError):
            position_ceiling(0, h, other)

    def test_passive_tone_bound(self):
        h = (.25, .5, .25, 0, 0)
        # At a quarter of the sample rate this section traces a circle
        # of radius 1/sqrt(2) for a unit sinusoid.
        cap = passive_tone_bound(1, [h]*20, 12000)
        self.assertGreaterEqual(cap, math.sqrt(2))
        self.assertLess(cap, 1.42)

        # Non-periodic endpoints, changing coefficients and harmonics.
        rows = [h, (.125, .25, .125, -.5, .5), h]
        for hz in (650, 11900, 19200):
            d, w = .6, -.8
            peak, tone = 1, 0j
            for n in range(48*len(rows)):
                phase = math.tau * hz * n / 48000
                x = math.cos(phase) + .15*math.sin(3*phase)
                tone += x * complex(math.cos(phase), -math.sin(phase))
                p, _, _, a, b = rows[n//48]
                end = ((1-a-b)*d + (1-a+b)*w)/2 + 2*p*x
                d, w = end, end-d-w
                peak = max(peak, math.hypot(d, w))
            self.assertLessEqual(2*abs(tone)/(n+1), passive_tone_bound(peak, rows, hz))
        for args in ((0, [h], 650), (1, [], 650), (1, [h], 24000),
                     (1, [h], math.nan), (1, [(1, 0, 0, 0, 0)], 650)):
            with self.assertRaises(ValueError):
                passive_tone_bound(*args)

    def test_burst_at_unaligned_joins(self):
        a = (.25, .5, .25, 0, 0)
        b = (.125, .25, .125, -.5, .5)
        base = 4000
        extra = burst_allowance(.5, a, b, base)
        self.assertGreater(extra, 0)
        self.assertEqual(extra, burst_allowance(.5, b, a, base))
        # Each 32-frame run takes the end and start of two source blocks.
        # Put the full excess on each side of the internal block boundary.
        for cut in range(1, 32):
            u = v = d = w = 0.
            for i in range(640):
                t = (0, .5, 1, .25, .75)[i % 5]
                p, _, _, c, e = (x+(y-x)*t for x, y in zip(a, b))
                peak = base + extra * (i % 32 in (cut-1, cut))
                x = peak * (1, -1, 0, .5, -1, 1, -1)[i % 7]
                y = u + p*x
                u, v = v + 2*p*x - c*y, p*x - e*y
                pos = ((3-c-e)*d + (1-c+e)*w)/4 + p*x
                d, w = 2*pos-d, 2*pos-2*d-w
                self.assertLessEqual(max(abs(y), abs(d), abs(d+w)), 16384)

    def test_burst_rejects_impossible_budget(self):
        h = (.25, .5, .25, 0, 0)
        for base in (-1, 32768, True, .5, 20000):
            with self.assertRaises(ValueError):
                burst_allowance(.5, h, h, base)
        with self.assertRaises(ValueError):
            burst_allowance(1, h, (1, 0, 0, 0, 0), 100)

    def test_period_edits_against_full_replay(self):
        # Recompute the biquad from rest after each edit. Reconstruct the
        # boundary positions independently from its midpoint outputs.
        section = (.125, .25, .125, -.75, .25)
        blocks = [[-32768, 0, 8192], [1000, 32767, -50], [0, 0, 0], [10, -29, -30]]

        def last_peak(sequence):
            d = w = u = v = 0.
            for block in sequence:
                peak = abs(d)
                for sample in block:
                    x = sample / 32768
                    y = .125*x + u
                    u, v = .25*x + .75*y + v, .125*x - .25*y
                    end = 2*y - d
                    peak = max(peak, abs(d+w), abs(end))
                    d, w = end, end-d-w
            return peak

        actual = list(period_peaks(map(iter, blocks), section))
        self.assertEqual(len(actual), len(blocks))
        for i, block in enumerate(blocks):
            past = blocks[:i]
            edits = (past + [block], past[:-1] + [block], [block],
                     past + [[0]*3], past + [block, block])
            self.assertEqual(actual[i], tuple(map(last_peak, edits)))

    def test_invalid_periods(self):
        section = (.125, .25, .125, -.75, .25)
        for blocks in ([[]], [[0], [0, 1]], [[-32769]], [[32768]], [[True]], [[.5]]):
            with self.assertRaises(ValueError):
                list(period_peaks(blocks, section))
        with self.assertRaises(ValueError):
            list(period_peaks([[0]], (1, 0, 0, 0, 0)))

    def test_repeat_can_exceed_budget_without_a_higher_sample(self):
        section = (.125, .25, .125, -.75, .25)
        rows = list(period_peaks([[16384]*2, [-16384]*2]*2, section))
        self.assertLess(max(row[0] for row in rows), .5)
        self.assertGreater(rows[0][4], .5)
        self.assertEqual(rows[2][1], rows[0][4])  # Dropping the negative pair.

    def test_motion_uses_both_gain_histories(self):
        direct = (1, 0, 0, 0, 0)
        silence = [0] * 24
        for i in range(24):
            pulse = silence.copy()
            pulse[i] = -2
            blocks = [(pulse, direct, .5, .5), (silence, direct, 1, .75),
                      (silence, direct, 1, 1)]
            w = round(32768 * (1 - math.cos(math.pi * (i + .5) / 24))) / 65536
            self.assertEqual(list(motion_peaks(blocks)), [0, .5 + w, 0])

    def test_motion_parameters_change_at_constant_resistance(self):
        q = 1 << 24
        model = dict(series_q24=q, mass_q24=q, scale_q27=1 << 27)
        words = [q, q, q, 4*q]
        low = motion_coefficients(words, **model)
        self.assertEqual(low, (1/4760, 2/4760, 1/4760, -9200/4760, 4472/4760))
        full = motion_coefficients(words, rate=48000, **model)
        self.assertEqual(full, (1/18728, 2/18728, 1/18728, -36848/18728, 18152/18728))
        for i in (1, 2, 3):
            changed = words.copy()
            changed[i] *= 2
            self.assertNotEqual(motion_coefficients(changed, **model), low)

    def test_invalid_motion_parameters(self):
        q = 1 << 24
        model = dict(series_q24=0, mass_q24=q, scale_q27=1 << 27)
        for words in ([q]*3, [q]*5, [q, 0, q, q], [True, q, q, q], [q, q, q, 1 << 31]):
            with self.assertRaises(ValueError):
                motion_coefficients(words, **model)
        for bad in (dict(rate=8000), dict(mass_q24=0), dict(series_q24=-1),
                    dict(scale_q27=math.nan)):
            with self.assertRaises(ValueError):
                motion_coefficients([q]*4, **{**model, **bad})

    def test_motion_carries_filter_state_across_blocks(self):
        # The last sample creates two delayed terms in the next block.
        pulse = [0] * 23 + [1]
        blocks = [(p, (1, 2, 3, -.5, .25), 1, 1)
                  for p in (pulse, [0] * 24, [0] * 24)]
        self.assertEqual(list(motion_peaks(blocks)), [0, 1, 4])

    def test_invalid_motion_inputs(self):
        direct = (1, 0, 0, 0, 0)
        for block in (([0] * 23, direct, 1, 1), ([0] * 24, direct, -1, 1),
                      ([0] * 24, direct, 1, 1.1), ([math.nan] * 24, direct, 1, 1),
                      ([0] * 24, (1, 0, 0, math.inf, 0), 1, 1)):
            with self.assertRaises(ValueError):
                list(motion_peaks([block]))
        with self.assertRaises(ValueError):
            list(motion_peaks([([1e308] * 24, (2, 0, 0, 0, 0), 1, 1)] * 2))

    def test_gain_floor_conflict(self):
        # Synthetic units. At a quarter gain the first speaker exceeds budget.
        a, b = side(1, 8, 2), side(0, 2)
        lo, hi = gain_interval(a, b)
        self.assertEqual((lo, hi), (0, Fraction(1, 8)))
        self.assertLess(hi, Fraction(1, 4))
        self.assertEqual(gain_interval(b, a), (lo, hi))

    def test_cancellation_and_unavoidable_excess(self):
        self.assertEqual(gain_interval(side(2, -2), side(0, 2)),
                         (Fraction(1, 2), Fraction(1, 2)))
        self.assertIsNone(gain_interval(side(2, -2), side(0, 3)))
        self.assertIsNone(gain_interval(side(-2, 0), side()))
        self.assertEqual(gain_interval(side(-1, 0), side()), (0, 1))

    def test_all_positions_and_signs(self):
        for i in range(24):
            for sign in (-1, 1):
                a = side()
                a[1][i] = (0, sign * 3)
                self.assertEqual(gain_interval(a, side()), (0, Fraction(1, 3)))

    def test_against_direct_motion(self):
        # Evaluate the original inequalities independently at 17 gains.
        for x, y, u, v in itertools.product(range(-2, 3), repeat=4):
            bounds = gain_interval(side(x, y), side(u, v))
            for i in range(17):
                expected = max(abs(16*x + i*y), abs(16*u + i*v)) <= 16
                inside = bounds is not None and bounds[0] <= Fraction(i, 16) <= bounds[1]
                self.assertEqual(inside, expected, (x, y, u, v, i))

    def test_invalid_input_even_after_an_impossible_side(self):
        for bad in (side(float("nan")), side(0, float("inf")), side(False),
                    side(limit=0), side(limit=-1), (1, [(0, 0)] * 23),
                    (1, [(0, 0)] * 25), (1, [(0,)] * 24)):
            with self.assertRaises(ValueError):
                gain_interval(side(2, 0), bad)
