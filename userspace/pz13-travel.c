// SPDX-License-Identifier: MIT
// Offline stereo replay. No device I/O, pilot, calibration or fault recovery.
#include <float.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>

struct section { double b0, b1, b2, a1, a2; };
struct delay { double u, v; };
struct profile {
	struct section hp, first, second, other;
};
struct reading {
	struct section motion, full;
	double budget, ceiling;
};
struct bands { double high[48], low[48]; };
struct prediction { struct delay motion[2], full; };
struct channel {
	struct delay hp, first, second, other;
	struct prediction prediction[2];
	struct bands prev;
	double peaks[6], gain, low[48];
};
struct model {
	struct channel side[2];
	double rise[48], requests[8], nominal_bass, bass, amplitude, prior_amp;
	double damping; // Assumed minimum mechanical damping ratio, zero by default.
	unsigned int tick;
	bool valid, unmapped, bass_first, passive;
};

static bool stable(struct section s)
{
	return isfinite(s.b0) && isfinite(s.b1) && isfinite(s.b2) &&
		fabs(s.a2) < 1 && fabs(s.a1) < 1 + s.a2;
}

static double step(struct delay *d, struct section s, double x)
{
	double y = s.b0 * x + d->u;
	d->u = s.b1 * x - s.a1 * y + d->v;
	d->v = s.b2 * x - s.a2 * y;
	return y;
}

static void reset(struct model *m)
{
	*m = (struct model){.valid = true, .nominal_bass = 1, .bass = 1, .amplitude = 1};
	for (int c = 0; c < 2; c++)
		m->side[c].gain = 1;
	for (int i = 0; i < 8; i++)
		m->requests[i] = 1;
	for (int i = 0; i < 48; i++) {
		double w = sin(3.141592653589793 * (i + .5) / 96);
		m->rise[i] = round(65536 * w * w) / 65536;
	}
}

// Reserve 0.1% for rounding and small changes in projected motion.
static const double travel_fraction = .999;

// Require every gain from zero up to the request to work. This lets
// the other channel or the amplitude stage reduce it without losing
// cancellation the first channel depended on.
static bool bound(double *request, double limit, double past, double next)
{
	if (!isfinite(past) || !isfinite(next) || fabs(past) > limit)
		return false;
	if (next != 0) {
		double room = limit * travel_fraction - (next > 0 ? past : -past);
		// Leave one float epsilon of the new contribution free. Otherwise
		// rounding the emitted block can consume all room for the next one.
		double cap = fmax(0, room) / fabs(next);
		*request = fmin(*request, cap * (1 - FLT_EPSILON));
	}
	return true;
}

enum { HORIZON = 128 };

// In passive mode u,v carry position and velocity/(2*sample rate).
static double predict(struct delay *state, struct section h, double x, bool passive)
{
	if (!passive)
		return step(state, h, x);
	double d = state->u, w = state->v;
	double y = ((3 - h.a1 - h.a2) * d + (1 - h.a1 + h.a2) * w) / 4 + h.b0 * x;
	state->u = 2 * y - d;
	state->v = state->u - d - w;
	return y;
}

// For a bilinear oscillator this ratio is (2*sample rate)^2 * mass/stiffness.
static double kinetic_weight(struct section h)
{
	return (1 - h.a1 + h.a2) / (1 + h.a1 + h.a2);
}

static double energy(struct delay a, double k)
{
	return a.u * a.u + k * a.v * a.v;
}

// First turning point after drive removal, with velocity in natural time.
static double coast(struct delay a, double k, double z)
{
	double v = sqrt(k) * a.v, q = sqrt(1 - z * z);
	double angle = atan2(q * v, a.u + z * v);
	if (angle < 0)
		angle += 3.141592653589793;
	double turn = hypot(q * v, a.u + z * v) * exp(-z * angle / q);
	return fmax(fabs(a.u), turn);
}

static bool coast_fits(struct delay a, double k, double z, double budget)
{
	double e = energy(a, k);
	return isfinite(e) && (e <= budget * budget || (z > 0 && coast(a, k, z) <= budget));
}

// Without drive, passive damping can only decrease spring plus kinetic energy.
// With no damping floor, intersect the gain ray with the energy ellipse.
static bool bound_energy(double z, double *gain, struct reading r, struct delay a, struct delay b)
{
	double k = kinetic_weight(r.full);
	double start = energy(a, k), limit = r.budget * r.budget;
	if (!(isfinite(limit) && limit > 0) || !coast_fits(a, k, z, r.budget) ||
	    !bound(gain, r.budget, a.u + a.v, b.u + b.v))
		return false;
	struct delay sum = {a.u + *gain * b.u, a.v + *gain * b.v};
	if (!isfinite(energy(sum, k)))
		return false;
	if (z > 0) {
		// Peak displacement is convex in gain. Keep the feasible end.
		double target = r.budget * travel_fraction;
		if (coast_fits(sum, k, z, target))
			return true;
		double lo = 0, hi = *gain;
		for (int i = 0; i < 16; i++) {
			double mid = (lo + hi) / 2;
			struct delay x = {a.u + mid * b.u, a.v + mid * b.v};
			if (coast_fits(x, k, z, target))
				lo = mid;
			else
				hi = mid;
		}
		*gain = lo * (1 - FLT_EPSILON);
		return true;
	}
	limit = fmax(start, limit * travel_fraction * travel_fraction);
	if (energy(sum, k) > limit) {
		double dot = a.u * b.u + k * a.v * b.v, size = energy(b, k);
		double root = sqrt(dot * dot + size * (limit - start));
		if (!(size > 0 && isfinite(root)))
			return false;
		double cap = dot > 0 ? (limit - start) / (root + dot) : (root - dot) / size;
		*gain = fmin(*gain, cap * (1 - FLT_EPSILON));
	}
	return true;
}

// Bound both ends of the allowed gain interval if playback cuts here.
static bool bound_stop(const struct model *m, double *request, struct reading r,
                       struct delay past, struct delay next)
{
	if (m->passive)
		return bound_energy(m->damping, request, r, past, next);
	// With fixed complex poles the zero-input response is a decaying
	// sinusoid. Use its envelope only to finish early, never to set gain.
	double re = -r.full.a1 / 2, im = sqrt(fmax(0, r.full.a2 - re * re));
	double limit = r.budget * travel_fraction;
	for (int k = 0; k < HORIZON; k++) {
		double u = past.u + *request * next.u, v = past.v + *request * next.v;
		if (im > 0 && hypot(past.u, (re * past.u + past.v) / im) <= limit &&
		    hypot(u, (re * u + v) / im) <= limit)
			return true;
		if (!bound(request, r.budget, step(&past, r.full, 0), step(&next, r.full, 0)))
			return false;
		// A contractive recurrence needs just the first two outputs.
		if (k && fabs(r.full.a1) + fabs(r.full.a2) <= 1)
			return true;
	}
	return false;
}

static bool project(const struct model *m, const struct channel *s,
		    const struct prediction *state, const struct bands *b,
		    struct reading r, double bass, bool full, double *request)
{
	// First constrain bass with both 24 kHz phases. Then constrain
	// amplitude against the actual mix with the 48 kHz filter.
	bool passive = full && m->passive;
	int stride = full ? 1 : 2;
	struct section filter = full ? r.full : r.motion;
	for (int phase = 0; phase < stride; phase++) {
		struct delay carried = full ? state->full : state->motion[phase], added = {0};
		// Check the block about to be emitted, including its overlap.
		for (int i = phase; i < 48; i += stride) {
			double x = s->prev.low[i], w = m->rise[i];
			double high = full ? s->prev.high[i] : 0;
			double old = (high + m->bass * x) * m->prior_amp;
			double a = predict(&carried, filter, old * (1 - w), passive);
			double y = predict(&added, filter, (high + bass * x) * w, passive);
			if (!bound(request, r.budget, a, y) ||
			    (full && !bound_stop(m, request, r, carried, added)))
				return false;
		}
		// Forecast the new block at steady gain and with a fade to
		// zero. Include a further ms of ring-down for the fade.
		struct delay fade = added;
		for (int i = phase; i < 96; i += stride) {
			double a = predict(&carried, filter, 0, passive);
			double x = 0;
			if (i < 48) {
				x = full ? b->high[i] + bass * b->low[i] : b->low[i];
				if (!bound(request, r.budget, a, predict(&added, filter, x, passive)) ||
				    (full && !bound_stop(m, request, r, carried, added)))
					return false;
				x *= 1 - m->rise[i];
			}
			if (!bound(request, r.budget, a, predict(&fade, filter, x, passive)) ||
			    (full && i < 48 && !bound_stop(m, request, r, carried, fade)))
				return false;
		}
	}
	return true;
}

// When calibration order is uncertain, each waveform needs its own
// history under each possible load. Both constrain the same gain.
static bool forecast(const struct model *m, int c, const struct bands *b,
		     const struct reading r[2], double bass, bool full,
		     double *request, double *alternate)
{
	const struct channel *s = &m->side[c];
	return project(m, s, &s->prediction[0], b, r[c], bass, full, request) &&
		(!m->unmapped ||
		 project(m, s, &s->prediction[1], b, r[c ^ 1], bass, full, alternate));
}

static double mix_peak(const struct bands *b, double bass)
{
	double peak = 0;
	for (int i = 0; i < 48; i++)
		peak = fmax(peak, fabs(b->high[i] + bass * b->low[i]));
	return peak;
}

static double ceiling_gain(double limit, double peak)
{
	// Leave room for floating-point rounding in the overlap.
	limit *= 1 - 1e-9;
	return peak > limit ? limit / peak : 1;
}

static double smooth(double gain, double target)
{
	return fmin(target, gain + .021837621927261353 * (target - gain));
}

static bool band_input(struct channel *s, struct profile p, struct reading r,
		       const double in[48], struct bands *now)
{
	if (!stable(p.hp) || !stable(p.first) || !stable(p.second) ||
	    !stable(p.other) || !stable(r.motion) ||
	    !isfinite(r.budget) || r.budget <= 0 ||
	    !(r.ceiling > 0 && r.ceiling <= 1))
		return false;
	for (int i = 0; i < 48; i++) {
		if (!(fabs(in[i]) <= 1))
			return false;
		double x = step(&s->hp, p.hp, in[i]);
		double a = step(&s->first, p.first, x);
		double u = step(&s->second, p.second, a);
		double v = step(&s->other, p.other, x);
		now->low[i] = (u + v) / 2;
		now->high[i] = (u - v) / 2;
		if (!isfinite(now->low[i]) || !isfinite(now->high[i]))
			return false;
	}
	return true;
}

static double held_peak(struct channel *s, const struct bands *now, double bass, unsigned int tick)
{
	double a = mix_peak(&s->prev, bass);
	double peak = fmax(a, mix_peak(now, bass));
	for (int i = 0; i < 6; i++)
		peak = fmax(peak, s->peaks[i]);
	s->peaks[tick % 6] = a;
	return peak;
}

static double bass_gain(struct model *m, double request)
{
	m->requests[m->tick % 8] = request;
	for (int i = 0; i < 8; i++)
		request = fmin(request, m->requests[i]);
	return smooth(m->passive ? m->nominal_bass : m->bass, request);
}

static double overlap(struct model *m, struct channel *s, int i, double bass, double amp)
{
	double w = m->rise[i], a = (1 - w) * m->prior_amp, b = w * amp;
	s->low[i] = s->prev.low[i] * (a * m->bass + b * bass);
	return s->low[i] + s->prev.high[i] * (a + b);
}

static bool advance_prediction(struct prediction *state, const struct reading *v,
                               unsigned int i, double low, double sample, const struct model *m)
{
	double y = step(&state->motion[i % 2], v->motion, low);
	double z = predict(&state->full, v->full, sample, m->passive);
	if (m->passive && (!coast_fits(state->full, kinetic_weight(v->full), m->damping, v->budget) ||
	                   fabs(state->full.u + state->full.v) > v->budget))
		return false;
	return fabs(y) <= v->budget && fabs(z) <= v->budget;
}

// The alternate load uses the same amplifier's sensor, even if its
// calibration record belongs to the other side.
static bool render_block(struct model *m, const struct profile p[2], const struct reading r[2],
			 const double swapped[2], const double in[2][48], double out[2][48])
{
	struct bands now[2];
	double result[2][48];
	double ceiling[2];
	double request = 1, alternate = 1;
	if (!m->valid || !(m->damping >= 0 && m->damping < 1) || (m->damping && !m->passive))
		goto reject;
	m->prior_amp = m->amplitude;
	for (int c = 0; c < 2; c++) {
		struct channel *s = &m->side[c];
		struct section h = r[c].full;
		if (!stable(h) || !band_input(s, p[c], r[c], in[c], &now[c]))
			goto reject;
		if (m->passive) {
			double driven = (1 - h.a2) / sqrt((1 - h.a1 + h.a2) * (1 + h.a1 + h.a2));
			if (!(h.b0 > 0 && h.b1 == 2 * h.b0 && h.b2 == h.b0 &&
			      kinetic_weight(h) > 0 && isfinite(kinetic_weight(h)) && m->damping <= driven))
				goto reject;
		}
		// A supply drop also affects the unplayed part of the old mix.
		// Reduce it before projecting motion, on both channels together.
		double peak = mix_peak(&s->prev, m->bass);
		ceiling[c] = r[c].ceiling;
		if (m->unmapped) {
			if (!(swapped[c] > 0 && swapped[c] <= 1))
				goto reject;
			ceiling[c] = fmin(ceiling[c], swapped[c]);
		}
		m->prior_amp = fmin(m->prior_amp, ceiling_gain(ceiling[c], peak));
	}
	for (int c = 0; c < 2; c++) {
		// Only charge the low band for peaks it exceeds on its own.
		// The linked amplitude check still bounds the recombined signal.
		if (m->bass_first && mix_peak(&now[c], 1) > ceiling[c]) {
			double low = 0;
			for (int i = 0; i < 48; i++)
				low = fmax(low, fabs(now[c].low[i]));
			request = fmin(request, ceiling_gain(ceiling[c], low));
		}
		if (!forecast(m, c, &now[c], r, 1, false, &request, &alternate))
			goto reject;
	}

	double bass = bass_gain(m, request), amp = 1;
	// The low band sees bass * amp. Keep the nominal split only if
	// the mixed peak already requires the extra cut for the other load.
	if (bass > alternate) {
		double cap = 1;
		for (int c = 0; c < 2; c++) {
			double peak = fmax(mix_peak(&m->side[c].prev, bass), mix_peak(&now[c], bass));
			cap = fmin(cap, ceiling_gain(ceiling[c], peak));
		}
		if (bass * cap > alternate)
			bass = bass_gain(m, alternate); // Replace this tick's request.
	}
	// Hold the supply decision at the requested bass level. Feeding a
	// stop correction back into this envelope hides later supply peaks.
	m->nominal_bass = bass;
	double supply[2], gains[2], cap = 1, safe = 1;
	for (int c = 0; c < 2; c++) {
		struct channel *s = &m->side[c];
		double peak = held_peak(s, &now[c], bass, m->tick);
		supply[c] = ceiling_gain(ceiling[c], peak);
		cap = fmin(cap, supply[c]);
		double target = supply[c];
		if (!forecast(m, c, &now[c], r, bass, true, &target, &target))
			goto reject;
		safe = fmin(safe, target);
		gains[c] = smooth(s->gain, target);
		amp = fmin(amp, gains[c]);
	}
	if (m->passive && safe < cap) {
		// Try spending only the extra motion cut on bass. A new mix
		// can lose cancellation, so check both limits again.
		double low = bass * (safe / cap), retry[2];
		for (int c = 0; c < 2; c++) {
			struct channel *s = &m->side[c];
			double peak = fmax(mix_peak(&s->prev, low), mix_peak(&now[c], low));
			double target = fmin(supply[c], ceiling_gain(ceiling[c], peak));
			if (!forecast(m, c, &now[c], r, low, true, &target, &target))
				goto reject;
			retry[c] = smooth(s->gain, target);
		}
		double revised = fmin(retry[0], retry[1]);
		if (revised > amp) {
			bass = low;
			amp = revised;
			memcpy(gains, retry, sizeof(gains));
		}
	}
	for (int c = 0; c < 2; c++)
		m->side[c].gain = gains[c];
	if (bass * amp > alternate)
		goto reject;

	for (int c = 0; c < 2; c++) {
		struct channel *s = &m->side[c];
		for (int i = 0; i < 48; i++) {
			result[c][i] = overlap(m, s, i, bass, amp);
			if (!(fabs(result[c][i]) <= ceiling[c]))
				goto reject;
			for (int swap = 0; swap <= m->unmapped; swap++) {
				struct prediction *state = &s->prediction[swap];
				const struct reading *v = &r[c ^ swap];
				if (!advance_prediction(state, v, i, s->low[i], result[c][i], m))
					goto reject;
			}
		}
		s->prev = now[c];
	}
	m->bass = bass;
	m->amplitude = amp;
	m->tick = (m->tick + 1) % 24;
	m->valid = true;
	memcpy(out, result, sizeof(result));
	return true;
reject:
	m->valid = false;
	memset(out, 0, sizeof(result));
	return false;
}

// Without separate sensor lookups, keep the tighter ceiling on both sides.
static inline bool render(struct model *m, const struct profile p[2], const struct reading r[2],
			  const double in[2][48], double out[2][48])
{
	const double swapped[] = {r[1].ceiling, r[0].ceiling};
	return render_block(m, p, r, swapped, in, out);
}

enum { SPEAKER_BANDS = 22, UNMUTE_FRAMES = 240 }; // 5 ms at 48 kHz

// Feed a fixed-load stereo replay from arbitrary callback sizes. A completed
// input block releases the previous block. Emit its first frame immediately.
struct split_stream {
	struct model model;
	struct profile filters[2];
	struct reading loads[2];
	struct prediction emitted[2][2];
	double fixed_ceiling, swapped[2];
	struct delay eq[2][SPEAKER_BANDS];
	double input[2][48], output[2][48];
	unsigned int used;
	bool muted[2];
	unsigned int fade[2];
};

static void split_start(struct split_stream *s, const struct profile p[2],
			const struct reading r[2])
{
	*s = (struct split_stream){0};
	reset(&s->model);
	s->model.unmapped = true;
	if (!(r[0].ceiling > 0 && r[0].ceiling <= 1 &&
	      r[1].ceiling > 0 && r[1].ceiling <= 1))
		s->model.valid = false;
	s->fixed_ceiling = fmin(r[0].ceiling, r[1].ceiling);
	s->swapped[0] = s->swapped[1] = s->fixed_ceiling;
	memcpy(s->filters, p, sizeof(s->filters));
	memcpy(s->loads, r, sizeof(s->loads));
}

static inline void split_mute(struct split_stream *s, bool left, bool right)
{
	for (int c = 0; c < 2; c++) {
		bool mute = c ? right : left;
		if (mute && !s->muted[c]) {
			// Clear audio only. Keep the shared clock, gains, predictions and fault latch.
			struct channel *ch = &s->model.side[c];
			ch->hp = ch->first = ch->second = ch->other = (struct delay){0};
			ch->prev = (struct bands){0};
			memset(ch->low, 0, sizeof(ch->low));
			memset(s->eq[c], 0, sizeof(s->eq[c]));
			memset(s->input[c], 0, sizeof(s->input[c]));
			memset(s->output[c], 0, sizeof(s->output[c]));
			s->fade[c] = UNMUTE_FRAMES;
		}
		s->muted[c] = mute;
	}
}

// Optional speaker EQ before the peak stage. Use fixed, validated sections.
static inline bool split_equalize(struct split_stream *s, const struct section bands[SPEAKER_BANDS],
				  double trim, float stereo[2])
{
	if (!s->model.valid || !(trim >= 0 && trim <= 1) ||
	    !isfinite(stereo[0]) || !isfinite(stereo[1]))
		goto reject;
	for (int c = 0; c < 2; c++) {
		double x = s->muted[c] ? 0 : stereo[c];
		for (int i = 0; i < SPEAKER_BANDS; i++)
			x = step(&s->eq[c][i], bands[i], x);
		stereo[c] = x * trim;
		if (!isfinite(stereo[c]))
			goto reject;
	}
	return true;
reject:
	s->model.valid = false;
	stereo[0] = stereo[1] = 0;
	return false;
}

// Rows are amplifier IDs in playback order, columns are load records.
// Apply one linked gain to the unsent suffix. Never undo a previous cut.
static inline bool split_limits(struct split_stream *s, const double limits[2][2])
{
	if (!s->model.valid)
		goto reject;
	double gain = 1;
	for (int c = 0; c < 2; c++) {
		for (int j = 0; j < 2; j++)
			if (!(limits[c][j] > 0 && limits[c][j] <= 1))
				goto reject;
		s->loads[c].ceiling = fmin(limits[c][c], s->fixed_ceiling);
		s->swapped[c] = fmin(limits[c][1-c], s->fixed_ceiling);
		double ceiling = fmin(s->loads[c].ceiling, s->swapped[c]);
		double peak = 0;
		for (unsigned int i = s->used + 1; i < 48; i++)
			peak = fmax(peak, fabs(s->output[c][i]));
		if (peak > ceiling)
			gain = fmin(gain, ceiling_gain(ceiling, peak));
	}
	if (gain < 1) {
		for (int c = 0; c < 2; c++)
			for (unsigned int i = s->used + 1; i < 48; i++) {
				s->output[c][i] *= gain;
				s->model.side[c].low[i] *= gain;
			}
	}
	return true;
reject:
	s->model.valid = false;
	return false;
}

static inline bool split_limit(struct split_stream *s, double ceiling)
{
	const double limits[2][2] = {{ceiling, ceiling}, {ceiling, ceiling}};
	return split_limits(s, limits);
}

static bool split_frame(struct split_stream *s, float stereo[2])
{
	if (!s->model.valid || !(fabsf(stereo[0]) <= 1 && fabsf(stereo[1]) <= 1))
		goto reject;
	for (int c = 0; c < 2; c++) {
		double x = s->muted[c] ? 0 : stereo[c];
		if (!s->muted[c] && s->fade[c]) {
			s->fade[c]--;
			x *= 1 - (double)s->fade[c] / UNMUTE_FRAMES;
		}
		s->input[c][s->used] = x;
	}
	if (++s->used == 48) {
		s->used = 0;
		// The prior forecast can differ from the delivered block after a cut or mute.
		for (int c = 0; c < 2; c++)
			memcpy(s->model.side[c].prediction, s->emitted[c], sizeof(s->emitted[c]));
		if (!render_block(&s->model, s->filters, s->loads, s->swapped, s->input, s->output))
			goto reject;
	}
	for (int c = 0; c < 2; c++) {
		double low = s->muted[c] ? 0 : s->model.side[c].low[s->used];
		stereo[c] = s->muted[c] ? 0 : s->output[c][s->used];
		for (int j = 0; j < 2; j++)
			if (!advance_prediction(&s->emitted[c][j], &s->loads[c ^ j],
			                        s->used, low, stereo[c], &s->model))
				goto reject;
	}
	return true;
reject:
	s->model.valid = false;
	stereo[0] = stereo[1] = 0;
	return false;
}

// Alternative post-peak replay at 48 kHz, with fixed loads and no lookahead.
struct decay {
	double impulse[HORIZON], limit, a, b;
	int count;
};
// Independent downstream gains in [0, 1]. Store both extrema as magnitudes.
struct range { double pos, neg; };
struct stream {
	struct decay load[2];
	struct range reference[4][2][HORIZON], actual[4][2][HORIZON];
	double gain, previous, minimum;
	int frames;
	bool valid;
};

static bool stream_start(struct stream *s, const struct reading r[2])
{
	*s = (struct stream){.gain = 1, .previous = 1, .minimum = 1};
	for (int m = 0; m < 2; m++) {
		struct decay *d = &s->load[m];
		struct section h = r[m].full;
		d->limit = r[m].budget;
		if (!stable(h) || (!h.b0 && !h.b1 && !h.b2) ||
		    !(d->limit > 0 && isfinite(d->limit)))
			return false;
		struct delay u = {1, 0}, impulse = {0};
		for (int k = 0; k < HORIZON; k++) {
			d->impulse[k] = step(&impulse, h, k == 0);
			if (!isfinite(d->impulse[k]))
				return false;

			// For j >= 2, y[j+k] = a*y[j] + b*y[j-1] after a cut.
			double b = u.v;
			double a = step(&u, h, 0);
			// A smaller sum reduces overestimation in the extrapolated tail.
			if (d->count && fabs(a) + fabs(b) >= fabs(d->a) + fabs(d->b))
				break;
			if (k && k + 1 < HORIZON && fabs(a) + fabs(b) < .95) {
				d->a = a;
				d->b = b;
				d->count = k + 2;
			}
		}
		if (!d->count)
			return false;
	}
	s->valid = true;
	return true;
}

static struct range scale(struct range r, double a)
{
	if (a < 0)
		return (struct range){-a * r.neg, -a * r.pos};
	return (struct range){a * r.pos, a * r.neg};
}

static void advance(struct range *r, const struct decay *d, double x)
{
	for (int i = 1; i < d->count; i++) {
		double v = x * d->impulse[i];
		r[i - 1] = (struct range){r[i].pos + fmax(0, v), r[i].neg + fmax(0, -v)};
	}
	// The updated entries 1 and 0 bound y[2] and y[1]. Extrapolate
	// the missing last entry without assuming equal volume at any time.
	struct range a = scale(r[1], d->a), b = scale(r[0], d->b);
	r[d->count - 1] = (struct range){a.pos + b.pos, a.neg + b.neg};
}

// Four filter ports, before hardware slot mapping. No lookahead.
static bool stream_frame(struct stream *s, float x[4])
{
	if (!s->valid)
		goto reject;
	double cap = 1;
	for (int c = 0; c < 4; c++) {
		if (!(fabs(x[c]) <= 1))
			goto reject;
		for (int m = 0; m < 2; m++) {
			const struct decay *d = &s->load[m];
			struct range *ref = s->reference[c][m], *out = s->actual[c][m];
			double peak = 0;
			for (int i = 0; i < d->count; i++) {
				// Spend at most a quarter of the available room per sample.
				double v = 4 * x[c] * d->impulse[i];
				double past = v < 0 ? out[i].neg : out[i].pos;
				double reference = v < 0 ? ref[i].neg : ref[i].pos;
				if (!isfinite(reference + fabs(v)) || !(past <= d->limit))
					goto reject;
				peak = fmax(peak, reference + fabs(v));
				if (past + cap * fabs(v) > d->limit)
					cap = (d->limit - past) / fabs(v);
			}
			if (peak > .95*d->limit)
				s->minimum = fmin(s->minimum, .95*d->limit / peak);
			advance(ref, d, x[c]);
		}
	}
	// Keep transient corrections out of the slower release envelope.
	double target = fmin(s->previous, s->minimum);
	if (++s->frames == 480) {
		s->previous = s->minimum;
		s->minimum = 1;
		s->frames = 0;
	}
	s->gain = fmin(target, s->gain + .00045988572*(target - s->gain));
	double gain = fmin(s->gain, cap);
	for (int c = 0; c < 4; c++) {
		x[c] *= gain;
		for (int m = 0; m < 2; m++)
			advance(s->actual[c][m], &s->load[m], x[c]);
	}
	return true;
reject:
	s->valid = false;
	memset(x, 0, 4 * sizeof(*x));
	return false;
}

// Whole 256-frame graph cycles and 480-frame PCM periods share a 32-frame
// grid. Each piece owns a share of each future sample's budget regardless
// of its neighbours. This assumes the input already passed the peak stage.
enum { QUANTUM = 256, PIECE = 32 };
struct allocation {
	double impulse[QUANTUM], prefix[QUANTUM + 1];
};
struct splice {
	struct allocation load[2];
	double gain;
	bool valid;
};

static bool splice_start(struct splice *s, const struct reading r[2])
{
	*s = (struct splice){.gain = 1};
	for (int m = 0; m < 2; m++) {
		struct allocation *a = &s->load[m];
		struct section h = r[m].full;
		double real = -.5 * h.a1;
		if (!stable(h) || h.a2 <= real * real || !isfinite(r[m].budget))
			return false;
		struct delay d = {0};
		double sum = 0, tail = 0;
		for (int i = 0; i < QUANTUM; i++) {
			a->impulse[i] = step(&d, h, i == 0);
			sum += fabs(a->impulse[i]);
		}
		// Reserve the complete older history at peak, even after reset.
		// The remaining conjugate-pole response decays as radius^n.
		for (int i = 0; i < 512; i++)
			tail += fabs(step(&d, h, 0));
		double im = sqrt(h.a2 - real * real);
		tail += hypot(d.u, (real * d.u + d.v) / im) / (1 - sqrt(h.a2));
		double room = r[m].budget - .902 * tail;
		if (!(room > 0 && sum > 0 && isfinite(sum)))
			return false;
		// Split 90% by impulse magnitude. Extra weight at either end
		// avoids letting a single edge sample set the whole block gain.
		double weight = .05;
		for (int i = 0; i < QUANTUM; i++) {
			double tap = fabs(a->impulse[i]);
			double prior = i ? .5 * fabs(a->impulse[i - 1]) : 0;
			weight += .9 * tap / sum;
			// Make room for the two transition samples even at unity.
			double needed = .902 * (tap + prior);
			if (i >= PIECE)
				needed += a->prefix[i + 1 - PIECE];
			a->prefix[i + 1] = fmax(a->prefix[i], fmax(room * weight, needed));
		}
		if (a->prefix[QUANTUM] > room ||
		    room - a->prefix[QUANTUM + 1 - PIECE] < .451 * fabs(a->impulse[QUANTUM - 1]))
			return false;
		a->prefix[QUANTUM] = room;
	}
	s->valid = true;
	return true;
}

static bool splice_block(struct splice *s, float *x[4], int frames)
{
	if (!s->valid || frames < PIECE || frames > QUANTUM || frames % PIECE)
		goto reject;
	double gain = 1 - (1 - s->gain) * pow(1 - .00045988572, frames);
	for (int c = 0; c < 4; c++) {
		bool quiet = true;
		for (int j = 0; j < frames; j++) {
			if (!(fabs(x[c][j]) <= .901f))
				goto reject;
			quiet &= x[c][j] == 0;
		}
		if (quiet)
			continue;
		for (int m = 0; m < 2; m++) {
			const struct allocation *a = &s->load[m];
			struct range terms[2 * QUANTUM - 1] = {0};
			// Gain starts at the previous value, crosses the midpoint
			// at frame 1 and reaches the requested value at frame 2.
			for (int j = 1; j < frames; j++) {
				double v = x[c][j] * (j == 1 ? .5 : 1);
				for (int k = 0; k < QUANTUM; k++) {
					double y = v * a->impulse[k];
					terms[j + k].pos += y > 0 ? y : 0;
					terms[j + k].neg += y < 0 ? -y : 0;
				}
			}
			for (int i = 0; i < frames + QUANTUM - 1; i++) {
				// A downstream mute can remove either sign independently.
				double room = a->prefix[i < QUANTUM ? i + 1 : QUANTUM];
				if (i >= frames)
					room -= a->prefix[i + 1 - frames];
				double u = i < QUANTUM ? x[c][0] * a->impulse[i] : 0;
				double v = i && i <= QUANTUM ? .5 * x[c][1] * a->impulse[i - 1] : 0;
				double pos = room - s->gain * (fmax(0, u) + fmax(0, v));
				double neg = room - s->gain * (fmax(0, -u) + fmax(0, -v));
				if (!(pos >= 0 && neg >= 0))
					goto reject;
				if (gain * terms[i].pos > pos)
					gain = pos / terms[i].pos;
				if (gain * terms[i].neg > neg)
					gain = neg / terms[i].neg;
			}
		}
	}
	for (int c = 0; c < 4; c++) {
		x[c][0] *= s->gain;
		x[c][1] *= .5 * (s->gain + gain);
		for (int i = 2; i < frames; i++)
			x[c][i] *= gain;
	}
	s->gain = gain;
	return true;
reject:
	s->valid = false;
	if (frames > 0)
		for (int c = 0; c < 4; c++)
			memset(x[c], 0, frames * sizeof(float));
	return false;
}

// Separate 48 kHz replay for a fixed final sample bound. Start at unity.
struct recovery {
	double gain, activity;
	unsigned hold, recent;
};

static double recover_gain(struct recovery *s, double request)
{
	// Cover a 20 Hz half-cycle. Allow 0.5% for crests between samples at 1.5 kHz.
	if (request < 1)
		s->recent = 1200;
	else if (s->recent)
		s->recent--;
	s->activity += ((s->recent != 0) - s->activity) / 9600;
	if (request < 1 && request <= s->gain * 1.005) {
		s->hold = 1200;
		s->gain = fmin(request, s->gain);
	} else if (s->hold) {
		s->hold--;
	} else {
		// Stretch the 5 ms recovery during sustained limiting.
		double busy = fmin(1, fmax(0, (s->activity - .3) * 5));
		double step = (1 - exp(-1.0 / 240)) / (1 + 200 * busy);
		s->gain = fmin(request, s->gain + step * (1 - s->gain));
	}
	return s->gain;
}

static inline bool recovery_frame(struct recovery *s, float x[4], double ceiling)
{
	double peak = 0;
	for (int c = 0; c < 4; c++) {
		if (!isfinite(x[c]))
			goto reject;
		peak = fmax(peak, fabs(x[c]));
	}
	if (!(ceiling > 0 && ceiling <= .901))
		goto reject;
	double gain = recover_gain(s, peak > ceiling ? ceiling / peak : 1);
	for (int c = 0; c < 4; c++)
		x[c] *= gain;
	return true;
reject:
	memset(x, 0, 4 * sizeof(*x));
	return false;
}

// Offline 48 kHz replay. Use burst_allowance() for both records first.
static inline bool burst_block(struct recovery *s, float x[PIECE][4], int base, int extra)
{
	double peak[PIECE] = {0}, lo = 0, hi = 1;

	if (base < 0 || base > 32767 || extra < 0 || extra > 32767 - base)
		goto reject;
	for (int i = 0; i < PIECE; i++)
		for (int c = 0; c < 4; c++) {
			if (!(fabs(x[i][c]) <= .901f))
				goto reject;
			peak[i] = fmax(peak[i], 32768 * fabs(x[i][c]));
		}

	// Round away from zero to cover the final conversion to signed PCM.
	for (int k = 0; k < 15 && lo < 1; k++) {
		double gain = k ? .5 * (lo + hi) : 1;
		int used = 0;
		for (int i = 0; i < PIECE; i++)
			used += fmax(0, ceil(peak[i] * gain) - base);
		if (used > extra)
			hi = gain;
		else
			lo = gain;
	}
	for (int i = 0; i < PIECE; i++) {
		double gain = recover_gain(s, lo);
		for (int c = 0; c < 4; c++)
			x[i][c] *= gain;
	}
	return true;
reject:
	memset(x, 0, PIECE * sizeof(*x));
	return false;
}
