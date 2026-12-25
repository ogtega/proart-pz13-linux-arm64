# SPDX-License-Identifier: MIT
"""Offline check of modeled excursion. No device access or playback control."""
import cmath
from fractions import Fraction
import math


def _exact(value):
    if type(value) is not int and not (type(value) is float and math.isfinite(value)):
        raise ValueError("expected a finite sample or travel budget")
    return Fraction(value)


def _section(coefficients):
    b0, b1, b2, a1, a2 = map(_exact, coefficients)
    if not (b0 or b1 or b2) or abs(a2) >= 1 or abs(a1) >= 1 + a2:
        raise ValueError("expected a stable nonzero section")
    return b0, b1, b2, a1, a2


def sample_ceiling(budget, coefficients):
    """Largest symmetric S16 peak for any sample order in one fixed model.

    Use the smaller result for the two channels. The model starts at rest
    and maps samples divided by 32768 to travel in the budget's units.
    This calculation covers the final PCM, including any rounding.
    """
    limit = 32768 * _exact(budget)
    b0, b1, b2, a1, a2 = _section(coefficients)
    if limit <= 0:
        raise ValueError("expected a positive budget")

    # Beyond tap 2, h[i] = a*h[i-k] + b*h[i-k-1]. Find a stride k
    # with a contracting absolute sum so the infinite tail can be bounded.
    a, b = 1, 0
    for k in range(1, 257):
        a, b = b - a1*a, -a2*a
        if abs(a) + abs(b) < 1:
            break
    else:
        raise ValueError("no contracting stride within 256 samples")

    # All inputs are integers or binary floats. Scale tap i by d**(i+1)
    # to avoid reducing a many-thousand-bit fraction at every sample.
    d = max(v.denominator for v in (b0, b1, b2, a1, a2))
    u, v = int(a1*d), int(a2*d*d)
    prev = older = 0
    sums = [0]
    for n in range(128, 2049, 128):
        for i in range(n-128, n):
            tap = int((b0, b1, b2)[i] * d**(i+1)) if i < 3 else 0
            older, prev = prev, tap - u*prev - v*older
            sums.append(d*sums[-1] + abs(prev))
        if n < k + 2:
            continue
        # Summing the recurrence from n onward counts the unknown tail
        # on both sides. Move it to the left before dividing.
        known = sums[n]
        tail = (abs(a) * (known - sums[n-k] * d**k)
                + abs(b) * (known - sums[n-k-1] * d**(k+1)))
        tail /= 1 - abs(a) - abs(b)
        scaled = limit * d**n
        ceiling = min(32767, scaled // (known + tail))
        # Play the signs of the taps in reverse time to attain the finite sum.
        if ceiling == 32767 or (ceiling + 1) * known > scaled:
            return ceiling
    raise ValueError("could not resolve a one-count difference")


def _symmetric_hull(points):
    # Include both signs. A half-turn maps the lower chain to the upper one.
    lower = []
    for u, v in sorted(points + [(-x, -y) for x, y in points]):
        if lower and (u, v) == lower[-1]:
            continue
        while len(lower) >= 2:
            x, y = lower[-2]
            a, b = lower[-1]
            if (a-x)*(v-y) > (b-y)*(u-x):
                break
            lower.pop()
        lower.append((u, v))
    return lower + [(-x, -y) for x, y in lower[1:-1]]


def switching_ceiling(budget, first, last):
    """Conservative S16 bound for a segment of transposed biquad coefficients.

    Start at rest. All five coefficients use one common interpolation
    fraction, independently chosen at each sample. Retain both delay
    values across changes, with real arithmetic as in step() in the model.
    """
    limit = 32768 * _exact(budget)
    if limit <= 0:
        raise ValueError("expected a positive budget")
    first = tuple(first)
    left, right = _section(first), _section(last)
    if left == right:
        return sample_ceiling(budget, first)

    grid, scale = _enclosure(_delay_maps(left, right))
    peak = Fraction(-grid[0][0], scale) + max(abs(left[0]), abs(right[0]))
    return min(32767, limit // peak)


def _delay_maps(left, right):
    # y = u + b0*x. The next state at x=1 is (v-a1*u+p, -a2*u+q).
    # Products a*b0 are quadratic. The middle Bernstein control uses
    # the two cross products, not the filter evaluated at the midpoint.
    def control(s, t):
        b0, b1, b2, a1, a2 = s
        c0, c1, c2, d1, d2 = t
        return ((a1+d1)/2, (a2+d2)/2, (b1+c1-a1*c0-d1*b0)/2,
                (b2+c2-a2*c0-d2*b0)/2)

    controls = [control(left, left), control(left, right), control(right, right)]
    return [(-a, 1, p, -b, 0, q) for a, b, p, q in controls]


def _oscillator(section):
    p, middle, end, a, b = _section(section)
    if p <= 0 or middle != 2*p or end != p:
        raise ValueError("expected a positive (p, 2p, p) numerator")
    # d' = r*d + s*w + 2*p*x, w' = d' - d - w, w = velocity/(2*rate).
    return (1-a-b)/2, (1-a+b)/2, 2*p


def passive_tone_bound(budget, sections, hz):
    """Upper bound on twice the absolute Fourier coefficient of a drive.

    One 48 kHz displacement section per ms. Each sample boundary, including
    the initial one, must satisfy d² + (rho*w)² <= budget² for the smallest
    kinetic weight rho² in the window. This estimates feasibility only.
    It gives no permission to drive a speaker at the returned amplitude.
    """
    budget, hz = float(_exact(budget)), float(_exact(hz))
    rows = [_oscillator(h) for h in sections]
    if budget <= 0 or not 0 < hz < 24000 or not rows:
        raise ValueError("expected a positive budget, in-band frequency and sections")
    rho = math.sqrt(min(s / (1-r) for r, s, _ in rows))
    q = cmath.exp(-1j * math.tau * hz / 48000)

    # x = (d' - r*d - s*w)/k. Add L*(d' - d - w' - w), identically
    # zero. Minimize the squared interior weights for the first section.
    r, s, k = map(float, rows[0])
    y = q.conjugate()
    a, b = (y-r)/k, -s/(k*rho)
    u, v = y-1, -(y+1)/rho
    weight = -(a*u.conjugate() + b*v.conjugate()) / (abs(u)**2 + abs(v)**2)

    # Group adjacent terms by state. Bound the endpoints separately.
    prior_d = prior_v = squares = power = 0
    n = 0
    for row in rows:
        r, s, k = map(float, row)
        for _ in range(48):
            z = q**n
            d = prior_d - z*(r/k + weight)
            v = prior_v - z*(s/k + weight)/rho
            if n:
                squares += d*d + v*v
                power += abs(d)**2 + abs(v)**2
            else:
                first = math.hypot(abs(d), abs(v))
            prior_d, prior_v = z*(1/k + weight), -z*weight/rho
            n += 1
    # For every projection angle, sum Re(rotated weight)^2 is at most
    # (power + abs(squares))/2. Apply Cauchy-Schwarz to the interior.
    interior = math.sqrt((n-1) * (power + abs(squares)) / 2)
    bound = 2 * budget * (first + interior + math.hypot(abs(prior_d), abs(prior_v))) / n
    if not math.isfinite(bound):
        raise ValueError("non-finite tone bound")
    return bound


def period_peaks(periods, section):
    """Compare independent edits at each fixed-size S16 period boundary.

    For one channel and fixed load, yield peaks for ordinary playback,
    dropping the previous period, starting from rest, stopping instead
    of playing this period, and repeating it once. Score one period
    after each edit. Only the ordinary history carries forward.
    """
    r, s, k = map(float, _oscillator(section))

    def replay(state, samples):
        d, w = state
        peak = abs(d)
        for x in samples:
            end = r*d + s*w + k*(x/32768)
            if not math.isfinite(end) or not math.isfinite(d+w):
                raise ValueError("non-finite position")
            peak = max(peak, abs(d+w), abs(end))
            d, w = end, end-d-w
        return (d, w), peak

    rest = previous = current = (0., 0.)
    silence = None
    for period in periods:
        samples = tuple(period)
        if silence is None:
            silence = (0,) * len(samples)
        if not samples or len(samples) != len(silence) or any(
                type(x) is not int or not -32768 <= x <= 32767 for x in samples):
            raise ValueError("expected equal nonempty S16 periods")
        after, normal = replay(current, samples)
        yield (normal, replay(previous, samples)[1], replay(rest, samples)[1],
               replay(current, silence)[1], replay(after, samples)[1])
        previous, current = current, after


def position_ceiling(budget, first, last):
    """Check a second realization carrying position and scaled velocity.

    Assume a bilinear oscillator at rest, with a constant input and load
    within each step. Bound the step endpoints and quadratic interpolation
    with linear velocity. This is not a model of the DAC reconstruction.
    """
    limit = 32768 * _exact(budget)
    if limit <= 0:
        raise ValueError("expected a positive budget")
    maps = _position_maps(first, last)
    grid, scale = _enclosure(maps)
    # Quadratic Bezier control positions are d, d+w and d'. Both endpoints
    # belong to the same invariant set. Include the middle point as well.
    peak = max(max(abs(d), abs(d+w)) for d, w in grid)
    return min(32767, limit * scale // peak)


def _position_maps(first, last):
    maps = []
    for section in (first, last):
        r, s, k = _oscillator(section)
        maps.append((r, s, k, r-1, s-1, k))
    return maps


def _burst_cost(maps, direct):
    """Upper bounds in grid units for a sustained count and a burst count."""
    grid, scale = _enclosure(maps)
    d = max(v.denominator for row in maps for v in row)
    rows = [tuple(int(v*d) for v in row) for row in maps]

    def project(poly):
        if direct is None:  # Position and the intermediate control point.
            return max(max(abs(u), abs(u+v)) for u, v in poly)
        return max(abs(u) for u, v in poly)

    def cover(points):
        # Round each exact vertex out to a grid cell, including both signs.
        return _symmetric_hull([(x//d+i, y//d+j) for x, y in _symmetric_hull(points)
                                for i in (0, 1) for j in (0, 1)])

    def advance(poly):
        return cover([(a*u+b*v, c*u+e*v) for a, b, _, c, e, _ in rows for u, v in poly])

    first = math.ceil((direct or 0) * scale)
    sustained = project(grid) + first
    impulse = cover([(p*scale, q*scale) for _, _, p, _, _, q in rows])
    # The delay realization has a direct tap before the first state update.
    best = [0, first] if direct is not None else [0]
    for _ in range(256):
        best.append(max(best[-1], project(impulse) + best[max(0, len(best)-32)]))
        impulse = advance(impulse)
        grid = advance(grid)

    # Each tap is covered by the preceding 32 increments of best, including
    # its own. A sliding window crosses at most one edit. Each of its two
    # runs touches at most two source blocks. The older tail costs one peak.
    return sustained, 4*best[-1] + project(grid), scale


def burst_allowance(budget, first, last, sustained):
    """Total absolute S16 excess above sustained allowed per 32-frame block.

    Cover both switching realizations from rest. Edits may start anywhere
    but must be at least 32 frames apart. Take the lower result per model.
    """
    limit = 32768 * _exact(budget)
    if limit <= 0 or type(sustained) is not int or not 0 <= sustained <= 32767:
        raise ValueError("expected a positive budget and a nonnegative S16 ceiling")
    first, last = tuple(first), tuple(last)
    left, right = _section(first), _section(last)
    allowance = 32767 - sustained
    for maps, direct in ((_position_maps(first, last), None),
                         (_delay_maps(left, right), max(abs(left[0]), abs(right[0])))):
        base, extra, scale = _burst_cost(maps, direct)
        room = limit * scale - base * sustained
        if room < 0:
            raise ValueError("sustained ceiling already exceeds the model bound")
        allowance = min(allowance, room // extra)
    return allowance


def _enclosure(maps):
    # All exact coefficients are dyadic. Use a common denominator for
    # integer containment checks. Symmetry covers x=-1 as well.
    d = max(v.denominator for row in maps for v in row)
    exact = [tuple(int(v*d) for v in row) for row in maps]
    approx = [tuple(map(float, row)) for row in maps]
    poly = [(0., 0.)]
    scale = 1 << 39
    for n in range(1, 1281):
        # Slight inflation helps find an enclosing polygon. Only the
        # exact check below can accept it, regardless of search error.
        poly = _symmetric_hull([((a*u+b*v+p)*1.00000001, (c*u+e*v+q)*1.00000001)
                                for u, v in poly for a, b, p, c, e, q in approx])
        if len(poly) > 8192 or not all(math.isfinite(x) for p in poly for x in p):
            break
        if n not in (16, 64, 256, 1280):
            continue
        grid = _symmetric_hull([(round(u*scale), round(v*scale)) for u, v in poly])
        before = [(u*d, v*d) for u, v in grid]
        after = [(a*u+b*v+p*scale, c*u+e*v+q*scale)
                 for u, v in grid for a, b, p, c, e, q in exact]
        if _symmetric_hull(before + after) == before:
            return grid, scale
    raise ValueError("could not enclose switching states")


def gain_interval(left, right):
    """Intersect the two speakers' modeled constraints for one millisecond.

    Each side supplies (remaining travel, 24 pairs of motion estimates).
    Each pair is (existing motion, contribution at unity low-band gain).
    Use the same units for all three quantities. Return inclusive rational
    bounds in [0, 1] or None if no shared gain satisfies all 48 constraints.
    The interval describes only the input model, never hardware safety.
    """
    lo, hi = Fraction(0), Fraction(1)
    for budget, samples in (left, right):
        limit = _exact(budget)
        if limit <= 0 or not isinstance(samples, (list, tuple)) or len(samples) != 24:
            raise ValueError("expected positive travel budget and 24 pairs per side")
        for existing, contribution in samples:
            x, y = _exact(existing), _exact(contribution)
            # Solve -limit <= x + gain*y <= limit. Cancellation can require
            # a positive minimum gain, even with the factory floor disabled.
            if y == 0:
                if abs(x) > limit:
                    hi = Fraction(-1)
                continue
            if y < 0:
                x, y = -x, -y
            lo = max(lo, (-limit - x) / y)
            hi = min(hi, (limit - x) / y)
    return (lo, hi) if lo <= hi else None


def motion_coefficients(feedback, *, series_q24, mass_q24, scale_q27, rate=24000):
    """Build one channel's motion filter for this millisecond of replay.

    Use all four Q24 words (r, g, b, k) from the same excursion update.
    The three fixed words are profile entries 97, 101 and 98 plus 78 per
    channel. The DSP models its low band at 24 kHz. Use 48 kHz only for
    a separate comparison against the complete waveform.
    """
    if type(rate) is not int or rate not in (24000, 48000):
        raise ValueError("expected 24 or 48 kHz")
    if not isinstance(feedback, (list, tuple)) or len(feedback) != 4:
        raise ValueError("expected four motion parameters")
    if (type(series_q24) is not int or not 0 <= series_q24 < 1 << 31 or
            any(type(v) is not int or not 0 < v < 1 << 31
                for v in (*feedback, mass_q24, scale_q27))):
        raise ValueError("invalid motion parameters")
    r, g, b, k = (v / 2**24 for v in feedback)
    r += series_q24 / 2**24
    # The profile uses milliseconds as the unit of time.
    w = 2 * rate // 1000
    inertia = w * w * (mass_q24 / 2**24)
    drag = w * (r * b + g * g)
    d = r * (inertia + k) + drag
    x = (scale_q27 / 2**27) * g / d
    coefficients = x, 2*x, x, 2*r*(k - inertia)/d, (r*(inertia + k) - drag)/d
    _section(coefficients)
    return coefficients


def motion_peaks(blocks):
    """Yield one channel's post-gain model peak per ms, before scale and margins.

    Start at reset. Each block supplies 24 low-band samples at 24 kHz,
    (b0, b1, b2, a1, a2), linked bass gain and linked amplitude gain.
    The new samples contribute to the next block. Supply a trailing block
    to observe the last input and keep feeding silence to measure decay.
    """
    rise = [round(65536 * math.sin(math.pi * (i + .5) / 48) ** 2) / 65536
            for i in range(24)]
    previous = [0.] * 24
    u = v = prior_gain = 0.
    for samples, coefficients, bass, amplitude in blocks:
        if not isinstance(samples, (tuple, list)) or len(samples) != 24:
            raise ValueError("expected 24 low-band samples")
        b0, b1, b2, a1, a2 = coefficients
        values = (*samples, b0, b1, b2, a1, a2, bass, amplitude)
        if any(type(x) not in (int, float) or not math.isfinite(x) for x in values):
            raise ValueError("expected finite model inputs")
        if not (0 <= bass <= 1 and 0 <= amplitude <= 1):
            raise ValueError("expected both gains in [0, 1]")
        gain = bass * amplitude
        peak = 0.
        for sample, w in zip(previous, rise):
            x = sample * ((1 - w) * prior_gain + w * gain)
            y = b0 * x + u
            u, v = b1 * x - a1 * y + v, b2 * x - a2 * y
            if not (math.isfinite(y) and math.isfinite(u) and math.isfinite(v)):
                raise ValueError("non-finite motion filter state")
            peak = max(peak, abs(y))
        previous, prior_gain = tuple(samples), gain
        yield peak
