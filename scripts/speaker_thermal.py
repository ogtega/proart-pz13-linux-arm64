# SPDX-License-Identifier: MIT
"""Offline PZ13 thermal detector and gain replay. No hardware control."""
from collections import deque
import cmath
import math
from statistics import median
import struct
from typing import NamedTuple


def replay_offset(vi_us, cps_us):
    """Find the CPS index offset for the central 150 recorded VI periods.

    Both inputs include two extra 20 ms periods at each end. This aligns
    host receipts for offline replay only. It cannot align DSP samples.
    """
    for times in (vi_us, cps_us):
        if (len(times) != 154 or any(type(t) is not int or t <= 0 for t in times)
                or any(not 10000 <= b - a < 30000 for a, b in zip(times, times[1:]))):
            raise ValueError("invalid 20 ms receipt sequence")

    def nearest(times, index, other, distance):
        return all(abs(times[j] - other) > distance
                   for j in (index - 1, index + 1) if 0 <= j < len(times))

    # Choose once. Never skip a late block or change partners midstream.
    def gaps(d):
        return [vi_us[i] - cps_us[i + d] for i in range(2, 152)]

    offset = min(range(-2, 3), key=lambda d: abs(median(gaps(d))))
    residuals = gaps(offset)
    # Leave 2 ms before the half-period boundary for host delivery jitter.
    if (max(map(abs, residuals)) > 8000 or max(residuals) - min(residuals) > 3000
            or abs(median(residuals[:50]) - median(residuals[-50:])) > 1500):
        raise ValueError("unstable or out-of-range receipt alignment")
    for i, gap in enumerate(residuals, 2):
        j = i + offset
        if (not nearest(vi_us, i, cps_us[j], abs(gap))
                or not nearest(cps_us, j, vi_us[i], abs(gap))):
            raise ValueError("ambiguous or shifting receipt alignment")
    return offset


def check_pilot_edges(lanes):
    """Compare the four 8 kHz traces from the 300 ms reduced stereo probe.

    Return first and last active window starts in ms. Only an edge can
    expose a whole-cycle delay on an otherwise periodic signal.
    """
    if len(lanes) != 4:
        raise ValueError("expected both VI pairs")
    basis = [cmath.exp(-2j * math.pi * k / 5) / 100 for k in range(5)]
    edges = []
    for lane in lanes:
        if len(lane) != 154 * 160 or any(type(x) is not int or abs(x) >= 512 for x in lane):
            raise ValueError("invalid reduced probe trace")
        # Average out the program tones in 5 ms bins, then project one cycle.
        sums = [sum(lane[i:i+40]) for i in range(0, len(lane), 40)]
        active = [5 * i for i in range(len(sums) - 4)
                  if abs(sum(x * w for x, w in zip(sums[i:i+5], basis))) >= 20]
        if (not 58 <= len(active) <= 62 or active[-1] - active[0] != 5 * (len(active) - 1)
                or active[0] == 0 or active[-1] == 5 * (len(sums) - 5)):
            raise ValueError("expected a single complete pilot burst")
        edges.append((active[0], active[-1]))
    if any(max(times) - min(times) > 10 for times in zip(*edges)):
        raise ValueError("misaligned pilot edges")
    return edges


def check_pilot_continuity(lanes):
    """Check the reduced stereo probe with a marker on each speaker.

    Each marker advances an extra 3/11 cycles per pilot period. A delayed
    copy can preserve the edges and the pilot but rotate the marker.
    """
    edges = check_pilot_edges(lanes)
    pilot = [cmath.exp(-2j * math.pi * k / 200) / 100 for k in range(200)]
    for i, (lane, (first, last)) in enumerate(zip(lanes, edges)):
        hz = (800 if i < 2 else 1200) + 120 / 11
        omega = -2j * math.pi * hz / 8000
        basis = [cmath.exp(omega * k) / 100 for k in range(200)]
        reference = None
        # Keep the last steady window. A full cycle of trailing guard
        # misses delayed data that returns to normal before the falling edge.
        for start in range(8 * (first + 25), 8 * (last - 10) + 1, 40):
            x = lane[start:start + 200]
            dc = sum(x) / 200
            p = sum(a * b for a, b in zip(x, pilot))
            # Remove the pilot and bias before measuring a noninteger bin.
            z = sum((a - dc - 100 * (p * b.conjugate()).real) * w
                    for a, b, w in zip(x, pilot, basis)) * cmath.exp(omega * start)
            if not (24 <= abs(p) <= 56 and 6 <= abs(z) <= 18):
                raise ValueError("missing or unexpected probe component")
            p *= cmath.exp(-2j * math.pi * start / 200)
            if reference is None:
                reference, initial = z, p
            if abs(z - reference) > 0.35 * abs(reference) or abs(p - initial) > 0.2 * abs(initial):
                raise ValueError("inconsistent probe marker")
    return edges


def check_vi_assignment(windows):
    """Check four steady 20 ms DSP input windows against one TICK1221 bypass run.

    Use the 96-count probes in order L800, R1200, L1200, R800. This measures
    relative polarity only. It cannot establish absolute electrical calibration.
    """
    reference = ((0, 800, 45.486, 59.626, -10.984),
                 (1, 1200, 48.095, 59.532, -3.221),
                 (0, 1200, 49.091, 59.644, -3.537),
                 (1, 800, 43.913, 59.496, -10.624))
    if len(windows) != len(reference):
        raise ValueError("expected four VI windows")
    basis = {hz: [cmath.exp(-2j * math.pi * hz * k / 8000) / 80 for k in range(160)]
             for hz in (800, 1200)}
    results = []
    for block, (side, hz, current, voltage, phase) in zip(windows, reference):
        if not isinstance(block, (bytes, bytearray)) or len(block) != 1280:
            raise ValueError("expected a packed 20 ms VI period")
        samples = struct.unpack("<640h", block)
        if min(samples) <= -512 or max(samples) >= 512:
            raise ValueError("outside the low-level test range")
        bins = {(lane, f): sum(x * w for x, w in zip(samples[lane::4], weights))
                for f, weights in basis.items() for lane in range(4)}
        v, i = bins.pop((2 * side, hz)), bins.pop((2 * side + 1, hz))
        if (max(map(abs, bins.values())) >= 2 or abs(abs(i) / current - 1) >= .05 or
                abs(abs(v) / voltage - 1) >= .05):
            raise ValueError("unexpected speaker, frequency or VI magnitude")
        angle = math.degrees(cmath.phase(v / i))
        if abs(angle - phase) >= 2:
            raise ValueError("unexpected relative VI phase")
        results.append((abs(v), abs(i), angle))
    return results


def _scale(record):
    if type(record) is not int or record not in (0, 1):
        raise ValueError("expected factory record 0 or 1")
    return (6630, 6260)[record] / 256


# Periodic Hann, eight cycles of 40 Hz at 8 kHz, normalized to peak counts.
_PILOT_BIN = tuple((1 - math.cos(math.tau * n / 1600))
                   * cmath.exp(-1j * math.tau * n / 200) / 800 for n in range(1600))


def pilot_temperature(record, r0_q24, t0_q6, current, voltage):
    """Cross-check one 200 ms, 8 kHz VI window from the reduced music probe.

    Return modeled degrees C. The caller must establish alignment, pilot
    presence and calibration order independently. A coherent stale pair
    can pass this check. Never use it to authorize playback.
    """
    if type(record) is not int or record not in (0, 1):
        raise ValueError("expected factory record 0 or 1")
    if (type(r0_q24) is not int or not 2 << 24 <= r0_q24 <= 64 << 24 or
            type(t0_q6) is not int or not -30 * 64 <= t0_q6 <= 80 * 64):
        raise ValueError("invalid resistance or temperature reference")
    for lane in (current, voltage):
        if len(lane) != 1600 or any(type(x) is not int or abs(x) >= 512 for x in lane):
            raise ValueError("expected 1600 low-level VI samples per lane")
    i, v = (sum(x * w for x, w in zip(lane, _PILOT_BIN)) for lane in (current, voltage))
    if not (10 <= abs(i) <= 60 and 15 <= abs(v) <= 65):
        raise ValueError("missing or unexpected 40 Hz component")
    if abs(cmath.phase(v / i)) > math.radians(5):
        raise ValueError("unexpected 40 Hz phase")
    scale, extra = ((6.00241935484, .07761687), (6.4835385056, .32049578))[record]
    resistance = scale * (v / i).real - extra
    result = t0_q6 / 64 + (resistance / (r0_q24 / 2**24) - 1) * 36994 / 128
    if not -30 <= result <= 200:
        raise ValueError("estimate outside the thermal model")
    return result


def _smooth(history, power):
    return history + (power - history) * (141 if power > history else 35) / (1 << 18)


def power_history(record, windows):
    """Yield modeled watts after each consecutive millisecond from zero state.

    Each window contains the 47 remaining signed Q29 detector words from
    an emulator snapshot. Raw playback and amplifier PCM are incompatible.
    Record numbers refer to factory order, independent of physical side.
    """
    scale = _scale(record)
    history = 0.0
    for words in windows:
        if len(words) != 47 or any(type(x) is not int or not -(1 << 31) <= x < 1 << 31
                                   for x in words):
            raise ValueError("expected 47 signed 32-bit detector words")
        # The first word is unavailable after processing. Extrapolate from
        # the next two until a pre-update trace can supply all 48 values.
        first = 2 * words[0] - words[1]
        power = (first + sum(words)) * scale / (48 * (1 << 29))
        history = _smooth(history, power)
        yield history


class Power(NamedTuple):
    factory: float
    full: float


def pcm_history(record, blocks):
    """Compare modeled watts from rendered mono S16_LE, 48 samples per block.

    Start at reset and preserve the original 1 ms block boundaries. Each
    result describes the detector after the NEXT millisecond of processing.
    The full path includes every sample. Neither value is a safety bound.
    """
    scale = _scale(record) / 48
    # 60 Hz Butterworth low-pass fitted to the squared signal at 48 kHz.
    k = math.tan(math.pi * 60 / 48000)
    d = 1 + math.sqrt(2) * k + k * k
    b = k * k / d
    a1 = 2 * (1 - k * k) / d
    a2 = 1 - 2 * math.sqrt(2) * k / d
    state = [(0., 0., 0.)] * 2
    for block in blocks:
        if not isinstance(block, bytes) or len(block) != 96:
            raise ValueError("expected one 48-sample mono S16_LE block")
        samples = struct.unpack("<48h", block)
        for path, (u, v, history) in enumerate(state):
            total = 0.
            for i, sample in enumerate(samples):
                x = (sample / 32768) ** 2
                # Reproduce the emulator's 48-byte copy only for comparison.
                if path == 0:
                    x = 2 * x if i < 24 else 0.
                y = b * x + u
                u, v = 2 * b * x + a1 * y + v, b * x - a2 * y
                total += y
            state[path] = u, v, _smooth(history, total * scale)
        yield Power(state[0][2], state[1][2])


def _sat(value):
    return max(-(1 << 31), min((1 << 31) - 1, value))


def conditioned_q22(updates):
    """Replay one channel after the playback validity gate, one tick per ms.

    Supply (valid, temperature_q22) for a write, including when the gate
    clears validity. None leaves the previous record in place. This models
    the factory response to stale data and cannot establish freshness.
    """
    temperature = 50 << 22
    valid, target = False, 0
    count = allowance = 0
    step = 268435  # Q22, about 0.064 °C per tick
    for update in updates:
        if update is not None:
            valid, target = update
            if type(valid) is not bool or type(target) is not int or target != _sat(target):
                raise ValueError("expected boolean validity and signed Q22 temperature")
        if valid:
            # A retained valid record counts again on every playback tick.
            if count < 1000:
                temperature = target
            else:
                temperature += max(-allowance, min(allowance, target - temperature))
            temperature = max(-30 << 22, min(200 << 22, temperature))
            count += 1
            allowance = step
        else:
            allowance = _sat(allowance + step)
        yield temperature


def gain_db_q23(updates, *, derivative_q12=700, detector_words=False):
    """Replay one factory channel from reset, one update per millisecond.

    Each pair is smoothed power (Q23 W) and conditioned temperature (Q22 °C)
    for the same DSP tick. Take the lower of the two channel results for the
    linked request. This excludes sensor conditioning and audio rendering.
    ASUS sends 700 per channel via 0x08001314. Use 800 to reproduce the
    isolated library without that parameter. Set detector_words=True only
    for the DSP's signed internal trace. It can dip below zero in silence.
    """
    if type(detector_words) is not bool:
        raise ValueError("expected a boolean detector_words flag")
    minimum = -(1 << 31) if detector_words else 0
    if type(derivative_q12) is not int or not 0 <= derivative_q12 <= 32767:
        raise ValueError("expected a nonnegative signed 16-bit Q12 coefficient")
    derivative_scale = derivative_q12 * 64000
    delayed = deque([0] * 121)
    state = previous = integral = 0
    floor = -(12 << 23)
    for power, temperature in updates:
        if type(power) is not int or not minimum <= power < 1 << 31:
            raise ValueError("invalid Q23 power for this input")
        if type(temperature) is not int or not -(30 << 22) <= temperature <= 200 << 22:
            raise ValueError("expected conditioned Q22 temperature")

        # Filter the margin with delayed heating added back, then subtract
        # current heating. Preserve the accumulator between rounded outputs.
        heat = _sat(2387 * power >> 8)
        margin = _sat((90 << 22) - temperature + delayed.popleft())
        delayed.append(heat)
        drive = 3367972 * margin
        filtered = _sat((state + drive + (1 << 30)) >> 31)
        state = drive + 2140747703 * filtered
        error = _sat(filtered - heat)

        proportional = _sat(4866 * error >> 11)
        candidate = _sat(integral + (137 * error >> 17))
        derivative = _sat(derivative_scale * (error - previous) >> 17)
        previous = error
        request = _sat(_sat(proportional + candidate) + derivative)
        # Stop accumulating further into either limit. At unity discard
        # positive integral gain, retaining any earlier negative charge.
        if request > 0 and error > 0:
            if candidate > 0:
                integral = 0
        elif not (request <= floor and error < 0 and candidate < 0):
            integral = candidate
        yield max(floor, min(0, request))
