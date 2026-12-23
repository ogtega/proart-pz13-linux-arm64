# SPDX-License-Identifier: MIT
"""Offline PZ13 TX2 analysis. No device access or protection decisions."""
import math
import struct
from typing import NamedTuple


class Reading(NamedTuple):
    mean_v: float
    minimum_v: float
    die_c: float
    flag: bool


def _millisecond(words):
    supply = [w & 1023 for w in words]
    die = min((w >> 10) & 1023 for w in words)
    return Reading(sum(supply) / (24 * 186), min(supply) / 186,
                   (4096 * die - 1171456) / 12953 - 10,
                   sum((w >> 22) & 1 for w in words) >= 4)


def decode_period(raw):
    """Return 20 one-ms estimates for ID 0 and then 20 for ID 1.

    Requires one aligned, active CPS1221 period from the packed 24 kHz
    graph. The byte stream cannot establish alignment or sensor freshness.
    The conversion follows the emulated decoder. The die is in the amp.
    """
    if not isinstance(raw, bytes) or len(raw) != 3840:
        raise ValueError("expected one 3840-byte TX2 period")
    words = struct.unpack("<960I", raw)
    if any(w >> 25 or not (w & 1023) or not ((w >> 10) & 1023) for w in words):
        raise ValueError("unsupported padding or missing sensor code")
    # ALSA reports interleaved access, but the DSP writes one plane per ID.
    return tuple(tuple(_millisecond(words[i:i + 24])
                       for i in range(start, start + 480, 24))
                 for start in (0, 480))


def check_supply_phase(peak, rows):
    """Check the disconnected 40-dip replay, never microphone or live audio.

    peak covers the entire run. Rows are (output tick, left energy, right
    energy), each energy the sum of squares of 48 signed 16-bit samples.
    The two identical test tones should track even during a one-sided dip.
    These tolerances describe this synthetic fixture only.
    """
    if type(peak) is not int or not 0 < peak <= 22000:
        raise ValueError("invalid replay peak")
    if len(rows) != 160:
        raise ValueError("expected four measurements per dip")
    for i in range(40):
        side, phase = divmod(i, 20)
        start = 1400 + 240 * i + phase
        energy = []
        for j, offset in enumerate((-1, 0, 1, 40)):
            tick, left, right = rows[4 * i + j]
            if (any(type(x) is not int for x in (tick, left, right)) or
                    tick != start + offset or left != right or not 0 < left <= 48 * peak**2):
                raise ValueError(f"invalid stereo measurement at tick {start + offset}")
            energy.append(left)
        # The two modeled loads differ most clearly during recovery.
        onset, cut, recovery = (10 * math.log10(energy[0] / x) for x in energy[1:])
        target = (5.46, 1.89) if side == 0 else (5.26, 1.60)
        if (not 8.8e9 <= energy[0] <= 9.2e9 or not 1.8 <= onset <= 2.0 or
                abs(cut - target[0]) > .08 or abs(recovery - target[1]) > .10):
            raise ValueError(f"unexpected supply response on input {side} at phase {phase}")
