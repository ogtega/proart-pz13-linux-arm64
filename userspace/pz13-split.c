// SPDX-License-Identifier: MIT
// LADSPA file replay at 48 kHz. Modeled loads only, no live protection.
#include <float.h>
#include <ladspa.h>
#include <stdint.h>
#include <stdlib.h>
#include "pz13-travel.c"

// Supply the tables in the translation unit that includes this file.
extern const struct profile pz13_filters[2];
extern const struct reading pz13_loads[2];
// Post-trim full-rate travel in units of remaining budget, by record and endpoint.
extern const struct section pz13_bounds[2][2];

enum { DIRECTIONS = 72, MIN_RUN = 256 };
static const double entry = .75;
struct projection {
	double a[DIRECTIONS], b[DIRECTIONS], input[DIRECTIONS], error[DIRECTIONS];
};
struct forecast {
	double past[DIRECTIONS], ahead[DIRECTIONS];
	double low[DIRECTIONS], high[DIRECTIONS];
	bool have_low;
};
struct envelope {
	struct projection end[2];
	double cap[DIRECTIONS], intact;
	struct forecast state[2][2];
};

// A downstream mixer may independently retain any fraction of each sample.
static void propagate(const struct envelope *p, double s[restrict DIRECTIONS + 1], double x)
{
	s[DIRECTIONS] = s[0];
	const struct projection *a = &p->end[0], *b = &p->end[1];
	for (int i = 0; i < DIRECTIONS; i++) {
		double u = a->a[i] * s[i] + a->b[i] * s[i + 1] + a->error[i];
		double v = b->a[i] * s[i] + b->b[i] * s[i + 1] + b->error[i];
		s[i] = fmax(u + fmax(0, a->input[i] * x), v + fmax(0, b->input[i] * x));
	}
}

// Enclose (position, rho * velocity) by its support in evenly spaced directions.
// A transposed one-sample step must land between the same two adjacent normals.
static bool prepare(struct envelope *p, const struct section h[2])
{
	const double dt = 2 * acos(-1) / DIRECTIONS;
	*p = (struct envelope){0};
	for (int e = 0; e < 2; e++)
		if (!stable(h[e]) || !(h[e].b0 > 0) ||
		    h[e].b1 != 2 * h[e].b0 || h[e].b2 != h[e].b0)
			return false;
	double rho = sqrt(fmax(kinetic_weight(h[0]), kinetic_weight(h[1])));
	for (int i = 0; i < DIRECTIONS; i++) {
		double t = i * dt, x = cos(t), y = sin(t);
		p->cap[i] = .995 * cos(dt / 2);
		for (int e = 0; e < 2; e++) {
			struct projection *q = &p->end[e];
			double a = (1 - h[e].a1 - h[e].a2) / 2;
			double b = (1 - h[e].a1 + h[e].a2) / 2;
			double u = a * x + rho * (a - 1) * y;
			double v = b / rho * x + (b - 1) * y;
			q->a[i] = (u * sin(t + dt) - v * cos(t + dt)) / sin(dt);
			q->b[i] = (v * x - u * y) / sin(dt);
			q->input[i] = 2 * h[e].b0 * (x + rho * y);
			q->error[i] = fabs(q->input[i]) / 32768 + 1e-12;
			if (!(q->a[i] >= 0 && q->a[i] < 1 && q->b[i] > 0))
				return false;
		}
	}
	// Tighten until zero drive, including one S16 count of error, stays inside.
	for (int n = 0; n < 3 * DIRECTIONS; n++) {
		int i = n % DIRECTIONS, j = (i + 1) % DIRECTIONS;
		for (int e = 0; e < 2; e++) {
			struct projection *q = &p->end[e];
			double room = (1 - q->a[i]) * p->cap[i] - 2 * q->error[i];
			if (!(room > 0))
				return false;
			if (n < 2 * DIRECTIONS)
				p->cap[j] = fmin(p->cap[j], (1 - 1e-9) * room / q->b[i]);
			else if (!(q->b[i] * p->cap[j] < room))
				return false;
		}
	}
	// After MIN_RUN samples the response from any allowed entry state
	// plus the driven response must fit back into the entry envelope.
	double tail[DIRECTIONS + 1], left = 0;
	for (int i = 0; i < DIRECTIONS; i++)
		tail[i] = entry * p->cap[i];
	for (int n = 0; n < MIN_RUN; n++)
		propagate(p, tail, 0);
	for (int i = 0; i < DIRECTIONS; i++)
		left = fmax(left, tail[i] / p->cap[i]);
	p->intact = entry - left;
	return p->intact >= .5;
}

// One conditioned DSP input per millisecond for offline comparison.
// Raw sensor words and die temperature are not controller inputs.
enum heat_source { COOL, RECORDED_POWER, PROGRAM_POWER, PACKET_POWER };
struct thermal_input {
	uint32_t tick;
	int32_t watts_q23[2], coil_q22[2];
};
struct coil_input {
	uint32_t tick;
	int32_t coil_q22[2];
};
struct power_history {
	struct delay filter;
	double mean;
};

// File replay after the mixer. Stereo zeros can be either a mute or a rest.
struct replay_tail {
	unsigned zeros, fall, release;
};

enum { SPLIT_DELAY = 143 };
static const double split_headroom = .5011872336272722;

static inline float tail_gain(struct replay_tail *t, bool quiet)
{
	enum { delay = SPLIT_DELAY, fade = 48 };
	// Pass the last delayed sample and reopen exactly on the delayed attack.
	if (t->release && !--t->release)
		t->fall = 0;
	if (!quiet) {
		if (t->zeros > delay)
			t->release = delay;
		t->zeros = 0;
	} else if (t->zeros <= delay) {
		t->zeros++;
	}
	if (!t->fall && t->zeros <= delay)
		return 1;
	if (t->fall < fade)
		t->fall++;
	return t->fall == fade ? 0 : .5 + .5 * cos(t->fall * (3.141592653589793 / fade));
}

// Offline sensing reference only. Keep the pilot out of the LADSPA output.
struct pilot_reference {
	int64_t u[2], v[2], history[2][13], energy[2];
	bool active[2];
	unsigned slot, phase, ramp;
	bool falling, steady;
};

// One millisecond of stereo S16 at the protection input, including quiet ticks.
// Discard the entire comparison on false. The reference is common to both sides.
static inline bool predict_pilot(struct pilot_reference *p, const int16_t pcm[96], double wave[48])
{
	for (int c = 0; c < 2; c++) {
		// The floating crossover loses the rounding residue near the gate.
		struct section h = pz13_filters[c].hp;
		if (!stable(h) || !(fabs(h.b0) <= 2 && fabs(h.b1) <= 2 && fabs(h.b2) <= 2))
			return false;
		int64_t b0 = llround(h.b0 * 0x1p30), b1 = llround(h.b1 * 0x1p30);
		int64_t b2 = llround(h.b2 * 0x1p30);
		int64_t a1 = llround(h.a1 * 0x1p30), a2 = llround(h.a2 * 0x1p30);
		int64_t sum = 0;
		for (int i = 0; i < 48; i++) {
			int64_t x = pcm[2 * i + c] * 4096;
			int64_t y = (p->v[c] + b0 * x + (1LL << 29)) >> 30;
			if (y < -(1LL << 29) || y >= (1LL << 29))
				return false;
			p->v[c] = p->u[c] + b1 * x - a1 * y;
			p->u[c] = b2 * x - a2 * y;
			sum += (y >> 7) * (y >> 7);
		}
		p->energy[c] += sum - p->history[c][p->slot];
		p->history[c][p->slot] = sum;
		// 13 blocks of 48 samples, Q20 threshold 589, ±25% in energy.
		const int64_t center = 13LL * 48 * 589 * 589;
		p->active[c] = p->energy[c] >= (p->active[c] ? 3 : 5) * center / 4;
	}
	p->slot = (p->slot + 1) % 13;
	p->steady = false;
	// Either side starts both. At a cycle boundary both must sustain the tone.
	if (!p->ramp && !p->active[0] && !p->active[1]) {
		memset(wave, 0, 48 * sizeof(*wave));
		return true;
	}
	if (p->ramp && !p->phase && !(p->active[0] && p->active[1]))
		p->falling = true;
	// The estimator can still report valid during either ramp.
	p->steady = p->ramp == 600 && !p->falling;
	for (int i = 0; i < 48; i++) {
		double level = fmin(1, p->ramp * (55.0 / 32768));
		wave[i] = (2621.0 / 262144) * level * sin(p->phase * (6.283185307179586 / 1200));
		p->phase = (p->phase + 1) % 1200;
		if (p->falling)
			p->ramp -= p->ramp != 0;
		else
			p->ramp += p->ramp < 600;
	}
	if (!p->ramp) {
		p->phase = 0;
		p->falling = false;
	}
	return true;
}

static int32_t saturate(int64_t x)
{
	return x > INT32_MAX ? INT32_MAX : x < INT32_MIN ? INT32_MIN : (int32_t)x;
}

// Offline, one speaker, one millisecond of planar DSP feedback (V,I pairs).
struct pilot_scale {
	int32_t voltage, current, min_v, min_i;
	int32_t trace_q24, r0_q24, t0_q6, low_q24, high_q24;
};

// VI thermal record, one speaker. These qualify a measurement, not a playback level.
static inline bool pilot_limits(struct pilot_scale *s, uint32_t tone_q18, uint32_t full_q10,
				uint32_t fraction_q16, uint32_t nominal_q8)
{
	if (!s)
		return false;
	s->min_v = s->min_i = 0;
	if (tone_q18 > UINT16_MAX || full_q10 > INT16_MAX || fraction_q16 > UINT16_MAX ||
	    nominal_q8 < 512 || nominal_q8 > INT16_MAX)
		return false;
	// The DSP truncates to Q24 before applying the fraction.
	uint64_t peak = (tone_q18 * full_q10) >> 4;
	s->min_v = (peak * fraction_q16) >> 16;
	s->min_i = ((int64_t)s->min_v << 8) / nominal_q8;
	return s->min_i > 0;
}

struct pilot_lane {
	float u[6], v[6], samples[50];
	unsigned pos;
};
enum { METER_WARMUP_MS = 100 };
struct pilot_meter {
	struct pilot_lane voltage, current;
	int32_t raw, smooth;
	uint32_t next;
};

static inline int32_t pilot_amplitude(struct pilot_lane *p, const struct section bank[6],
				      const int16_t *in)
{
	for (int j = 0; j < 8; j++) {
		float x = in[2*j] * 0x1p-15f;
		// Two sections at 8 kHz, four more at 2 kHz.
		for (int k = 0; k < (j % 4 ? 2 : 6); k++) {
			const struct section *s = bank + k;
			float y = k < 2 && j ? p->u[k] + x * (float)s->b0 :
				fmaf(x, (float)s->b0, p->u[k]);
			p->u[k] = fmaf(x, (float)s->b1, p->v[k]) - y * (float)s->a1;
			p->v[k] = x * (float)s->b2 - y * (float)s->a2;
			x = y;
		}
		if (j % 4 == 0) {
			p->samples[p->pos++] = x;
			if (p->pos == 50)
				p->pos = 0;
		}
	}
	float sum = 0;
	for (int j = 0; j < 50; j++)
		sum += p->samples[j] * p->samples[j];
	float level = sqrtf(sum / 50) * 0x1.6a09e6p0f * 0x1p30f;
	return level < 0x1p31f ? (int32_t)level : -1;
}

static inline int64_t scale_level(int32_t level, int32_t scale)
{
	return (((int64_t)level * scale >> 16) * 0x1320358) >> 24;
}

static inline bool estimate_coil(struct pilot_meter *m, const struct section bank[6],
				 struct pilot_scale s, const int16_t vi[16], uint32_t tick,
				 bool *valid, int32_t *target)
{
	if (!m || !valid || !target || m->next == UINT32_MAX)
		return false;
	*valid = false;
	// A gap or malformed input ends this replay. Weak pilot levels do not.
	uint32_t expected = m->next;
	m->next = UINT32_MAX;
	if (!bank || !vi || tick != expected || s.voltage <= 0 || s.voltage > 65536 ||
	    s.current <= 0 || s.current > 65536 || s.min_v <= 0 || s.min_i <= 0 ||
	    s.trace_q24 < 0 || s.low_q24 <= 0 || s.r0_q24 <= s.low_q24 ||
	    s.r0_q24 >= s.high_q24 || s.t0_q6 < -30 * 64 || s.t0_q6 > 200 * 64)
		return false;
	for (int k = 0; k < 6; k++)
		if (!stable(bank[k]) || fabs(bank[k].b0) > FLT_MAX ||
		    fabs(bank[k].b1) > FLT_MAX || fabs(bank[k].b2) > FLT_MAX)
			return false;
	for (int j = 0; j < 16; j++)
		if (vi[j] == INT16_MIN || vi[j] == INT16_MAX)
			return false;
	int32_t a = pilot_amplitude(&m->voltage, bank, vi);
	int32_t b = pilot_amplitude(&m->current, bank, vi + 1);
	if (a < 0 || b < 0)
		return false;
	int64_t v = scale_level(a, s.voltage), i = scale_level(b, s.current);
	bool strong = v >= s.min_v && i >= s.min_i;
	int32_t r = tick ? m->raw : s.r0_q24;
	if (strong) {
		int64_t ratio = tick < METER_WARMUP_MS ? s.r0_q24 : (v << 24) / i;
		if (ratio <= s.trace_q24 || ratio - s.trace_q24 > INT32_MAX)
			return false;
		r = ratio - s.trace_q24;
	}
	double y = ((double)r + m->raw) * 2093796357 * 0x1p-36 +
		(double)m->smooth * 2016621376 * 0x1p-31;
	if (y > INT32_MAX)
		return false;
	m->raw = r;
	m->smooth = floor(y + 0.5);
	// Warm the filter for 100 ms while reporting the calibration baseline.
	r = tick < METER_WARMUP_MS ? s.r0_q24 - s.trace_q24 : m->smooth;
	if (r < s.low_q24 || r > s.high_q24)
		return false;
	int64_t change = saturate((r - (int64_t)s.r0_q24) * 2147483648 / s.r0_q24);
	m->next = tick + 1;
	*valid = strong;
	*target = saturate(((change * 36994) >> 16) + (int64_t)s.t0_q6 * 65536);
	return true;
}

// Offline equivalent of speaker_thermal.conditioned_q22 with the pilot gate.
struct coil_history {
	int32_t temperature, allowance;
	unsigned accepted; // Conditioning count saturates at 1,000 and survives clean reopens.
	uint32_t waiting_ms, longest_wait_ms;
	bool cooling;
};

static inline int32_t condition_coil(struct coil_history *h, const struct pilot_reference *p,
				     bool valid, int32_t target)
{
	const int32_t step = 268435;
	// A fresh packet can carry no usable temperature while the pilot is steady.
	if (p->steady && !valid) {
		if (h->waiting_ms < UINT32_MAX)
			h->waiting_ms++;
		if (h->waiting_ms > h->longest_wait_ms)
			h->longest_wait_ms = h->waiting_ms;
	} else {
		h->waiting_ms = 0;
	}
	if (!p->steady || !valid) {
		h->allowance = saturate((int64_t)h->allowance + step);
		return h->accepted ? h->temperature : 50 << 22;
	}
	int64_t next = target;
	// A reopened player has no evidence of cooling during the gap.
	if (h->cooling && next < h->temperature - step)
		next = h->temperature - step;
	else
		h->cooling = false;
	if (h->accepted < 1000)
		h->accepted++;
	else {
		int64_t previous = h->temperature;
		if (next > previous + h->allowance)
			next = previous + h->allowance;
		if (next < previous - h->allowance)
			next = previous - h->allowance;
	}
	h->allowance = step;
	h->temperature = next < -(30 << 22) ? -(30 << 22) : next > (200 << 22) ? 200 << 22 : next;
	return h->temperature;
}

// Offline replay only. Both 5 ms inputs must already be time aligned.
enum { PILOT_MISS_LIMIT_MS = 100 };
struct coil_replay {
	struct pilot_reference gate;
	struct pilot_meter meter[2];
	struct coil_history history[2];
	unsigned reacquire[2];
	uint32_t accepted_ms[2];
	unsigned unrecovered_ms;
};
struct coil_packet {
	struct coil_input tick[5];
	uint8_t valid[2], accepted[2]; // Bit i describes millisecond i.
};

static inline bool replay_coils(struct coil_replay *state, const struct section bank[6],
				const struct pilot_scale scale[2], uint64_t sequence,
				const int16_t *pcm, size_t frames, const int16_t *vi,
				size_t bytes, uint32_t top_cfg1, struct coil_packet *out)
{
	if (!state || !out || !bank || !scale || !pcm || !vi || frames != 240 || bytes != 320 ||
	    (uintptr_t)vi % _Alignof(int16_t) || (uintptr_t)pcm % _Alignof(int16_t) ||
	    top_cfg1 || sequence >= UINT32_MAX / 5)
		goto fail;
	struct coil_packet packet = {0};
	for (int i = 0; i < 5; i++) {
		double wave[48];
		struct coil_input *tick = packet.tick + i;
		tick->tick = sequence * 5 + i;
		if (!predict_pilot(&state->gate, pcm + 96 * i, wave))
			goto fail;
		for (int c = 0; c < 2; c++) {
			// Capture has a plane per speaker and current in the low half.
			const int16_t *src = vi + 80 * c + 16 * i;
			int16_t pairs[16];
			for (int j = 0; j < 16; j++)
				pairs[j] = src[j ^ 1];
			int32_t target;
			bool valid;
			if (!estimate_coil(state->meter + c, bank, scale[c], pairs,
					   tick->tick, &valid, &target))
				goto fail;
			if (valid)
				packet.valid[c] |= 1u << i;
			struct coil_history *h = &state->history[c];
			if (state->reacquire[c]) {
				// A quiet player can outlast the meter's calibration baseline.
				if (!valid || !state->gate.steady || tick->tick < METER_WARMUP_MS)
					state->reacquire[c] = METER_WARMUP_MS;
				else
					state->reacquire[c]--;
				if (valid && state->gate.steady && state->reacquire[c] &&
				    (tick->tick < METER_WARMUP_MS || (h->accepted && target < h->temperature))) {
					h->waiting_ms = 0;
					tick->coil_q22[c] = h->accepted ? h->temperature : 50 << 22;
					continue;
				}
				if (!state->reacquire[c])
					h->cooling = h->accepted != 0;
			}
			if (valid && state->gate.steady)
				packet.accepted[c] |= 1u << i;
			tick->coil_q22[c] = condition_coil(h, &state->gate, valid, target);
		}
		// A linked output needs both readings. Latch even if the next tick
		// in this packet recovers. Idle time and baseline values earn no credit.
		if (state->gate.steady && state->unrecovered_ms < PILOT_MISS_LIMIT_MS) {
			if (!(packet.valid[0] & packet.valid[1] & (1u << i)))
				state->unrecovered_ms++;
			else if (tick->tick >= METER_WARMUP_MS && state->unrecovered_ms)
				state->unrecovered_ms--;
		}
	}
	// Count only complete packets. The sequence bound keeps the total in range.
	for (int c = 0; c < 2; c++)
		state->accepted_ms[c] += __builtin_popcount(packet.accepted[c]);
	*out = packet;
	return true;
fail:
	if (state)
		state->meter[0].next = state->meter[1].next = UINT32_MAX;
	if (out)
		*out = (struct coil_packet){0};
	return false;
}

// Full-window path in speaker_thermal.pcm_history. This is program
// history for comparison, not electrical power measured at the load.
static void power_step(struct power_history *h, const double samples[48])
{
	const double k = tan(acos(-1) * 60 / 48000);
	double d = 1 + sqrt(2) * k + k * k, b = k * k / d;
	struct section lp = {b, 2 * b, b, -2 * (1 - k * k) / d, 1 - 2 * sqrt(2) * k / d};
	double sum = 0;
	for (int i = 0; i < 48; i++) {
		double x = round(samples[i] * 32768) / 32768;
		sum += step(&h->filter, lp, x * x);
	}
	double delta = sum / 48 - h->mean;
	h->mean += delta * (delta > 0 ? 141 : 35) / 262144;
}

static int32_t program_watts(const struct power_history *h, int record)
{
	return lround(fmax(h->mean, 0) * (record ? 6260 : 6630) * 32768);
}

enum { HEAT_DELAY_MS = 121 };
struct thermal_channel {
	int64_t filter;
	int32_t delayed[HEAT_DELAY_MS], previous, integral;
};

// ASUS derivative coefficient 700 in Q12. See gain_db_q23 in speaker_thermal.py.
static int32_t thermal_request(struct thermal_channel *h, unsigned slot, int32_t power,
			       int32_t temperature)
{
	int32_t heat = saturate((2387LL * power) >> 8);
	int32_t margin = saturate((90LL << 22) - temperature + h->delayed[slot]);
	h->delayed[slot] = heat;
	int64_t drive = 3367972LL * margin;
	int32_t filtered = saturate((h->filter + drive + (1LL << 30)) >> 31);
	h->filter = drive + 2140747703LL * filtered;
	int32_t error = saturate((int64_t)filtered - heat);
	int32_t prop = saturate((4866LL * error) >> 11);
	int32_t candidate = saturate(h->integral + ((137LL * error) >> 17));
	int32_t deriv = saturate((44800000LL * ((int64_t)error - h->previous)) >> 17);
	h->previous = error;
	int32_t request = saturate((int64_t)saturate((int64_t)prop + candidate) + deriv);
	const int32_t floor_db = -(12 << 23);
	if (request > 0 && error > 0) {
		if (candidate > 0)
			h->integral = 0;
	} else if (!(request <= floor_db && error < 0 && candidate < 0)) {
		h->integral = candidate;
	}
	return request > 0 ? 0 : request < floor_db ? floor_db : request;
}

struct replay {
	struct split_stream stream;
	struct envelope load[2];
	struct thermal_channel heat[2][2];
	struct power_history power[2];
	uint32_t thermal_ticks;
	double thermal, packet_gain;
	double gain, pending[2][48], ready[2][48];
	float *port[8];
	const struct paired_replay *session;
	bool started, reuse, unsupported_rate;
	enum heat_source source;
};

// The mixer has already copied these samples out of the split stage.
// A new output ceiling also applies to both unsent, post-trim buffers.
static inline bool replay_limits(struct replay *p, const double limits[2][2])
{
	struct split_stream *s = &p->stream;
	if (!split_limits(s, limits))
		return false;
	for (int ahead = 0; ahead < 2; ahead++) {
		double (*buf)[48] = ahead ? p->pending : p->ready;
		unsigned first = ahead ? 0 : s->used + 1;
		double gain = 1;
		for (int c = 0; c < 2; c++) {
			double ceiling = fmin(s->loads[c].ceiling, s->swapped[c]);
			double peak = 0;
			for (unsigned i = first; i < 48; i++)
				peak = fmax(peak, fabs(buf[c][i]));
			if (peak > ceiling)
				gain = fmin(gain, ceiling_gain(ceiling, peak));
		}
		if (gain < 1) {
			for (int c = 0; c < 2; c++)
				for (unsigned i = first; i < 48; i++)
					buf[c][i] *= gain;
			if (ahead)
				p->reuse = false;
		}
	}
	return true;
}

static void advance_run(const struct envelope *h, double *s, bool cut, double x)
{
	// A skip or repeat can make any sample the first of a new run.
	if (cut)
		for (int i = 0; i < DIRECTIONS; i++)
			s[i] = fmax(s[i], entry * h->cap[i]);
	propagate(h, s, x);
}

// Only calculate the zero-gain endpoint when needed. Keep the state
// at frame 48 for the pending block even if the forecast goes further.
static void advance_low(const struct envelope *h, struct forecast *f, bool cut,
			const double *pending, double prior, double *lo, int begin, int end)
{
	if (!begin)
		memcpy(lo, f->past, sizeof(f->past));
	for (int j = begin; j < end; j++) {
		double x = j < 48 ? pending[j] * ((1 - (j + 1) / 48.0) * prior) : 0;
		advance_run(h, lo, cut, x);
		if (j == 47) {
			memcpy(f->low, lo, sizeof(f->low));
			f->have_low = true;
		}
	}
}

// Ramp to one shared gain over the pending millisecond and hold it over
// the next. Convexity bounds any intermediate gain by the zero/unity chord.
static bool forecast_run(struct envelope *h, int c, bool cut, const double pending[48],
			 const double next[48], bool reuse, double prior, double *gain)
{
	struct forecast *f = &h->state[c][cut];
	double lo[DIRECTIONS + 1], hi[DIRECTIONS + 1];
	int done = 0;
	f->have_low = false;
	// At unity the previous lookahead already checked the pending block.
	memcpy(hi, reuse ? f->ahead : f->past, sizeof(f->past));
	if (reuse)
		memcpy(f->high, hi, sizeof(f->high));
	for (int j = reuse ? 48 : 0; j < 96; j++) {
		double t = j < 48 ? (j + 1) / 48.0 : 1;
		double x = j < 48 ? pending[j] : next[j - 48];
		advance_run(h, hi, cut, x * ((1 - t) * prior + t));
		if (j == 47)
			memcpy(f->high, hi, sizeof(f->high));
		// Check all axes together before solving individual gain limits.
		int fits = 1;
		for (int i = 0; i < DIRECTIONS; i++)
			fits &= hi[i] <= h->cap[i] * (cut ? 1 : h->intact);
		if (fits)
			continue;
		advance_low(h, f, cut, pending, prior, lo, done, j + 1);
		done = j + 1;
		for (int i = 0; i < DIRECTIONS; i++) {
			double cap = h->cap[i] * (cut ? 1 : h->intact);
			if (hi[i] <= cap)
				continue;
			if (!(lo[i] <= cap && isfinite(hi[i])))
				return false;
			double d = hi[i] - lo[i];
			if (lo[i] + *gain * d > cap)
				*gain = (cap - lo[i]) / d;
		}
	}
	memcpy(f->ahead, hi, sizeof(f->ahead));
	return true;
}

static bool thermal_step(struct replay *p, const struct thermal_input *input, int32_t *linked)
{
	const bool program = p->source == PROGRAM_POWER || p->source == PACKET_POWER;
	if (input->tick != p->thermal_ticks || p->thermal_ticks == UINT32_MAX)
		return false;
	for (int c = 0; c < 2; c++) {
		int32_t power = input->watts_q23[c], temp = input->coil_q22[c];
		if (power < 0 || temp < -(30 << 22) || temp > (200 << 22))
			return false;
		// Each possible record needs its own integral and delayed history.
		for (int r = 0; r < (program ? 2 : 1); r++) {
			if (program)
				power = program_watts(&p->power[c], r);
			int32_t request = thermal_request(&p->heat[c][r], p->thermal_ticks % HEAT_DELAY_MS,
							  power, temp);
			if (request < *linked)
				*linked = request;
		}
	}
	p->thermal_ticks++;
	return true;
}

static bool reserve(struct replay *p, const struct thermal_input *input)
{
	double thermal = 1;
	if (input) {
		int32_t linked = 0;
		if (!thermal_step(p, input, &linked))
			return false;
		thermal = pow(10, linked / (20.0 * (1 << 23)));
	} else if (p->source == PACKET_POWER) {
		thermal = p->packet_gain;
	} else if (p->thermal_ticks) {
		return false;
	}
	// Keep 6 dB of constant headroom so the mixer check rarely changes gain.
	// Preserve the factory program trim without emitting a sensing tone.
	const double trim = 64881.0 / 65536;
	double next[2][48];
	for (int c = 0; c < 2; c++) {
		double program[48];
		for (int j = 0; j < 48; j++) {
			// The linked thermal ramp multiplies the already mixed bands.
			double gain = p->thermal + (thermal - p->thermal) * ((j + 1) / 48.0);
			next[c][j] = p->stream.output[c][j] * (trim * split_headroom) * gain;
			if (p->source == PROGRAM_POWER)
				program[j] = p->stream.output[c][j] * trim * gain;
		}
		if (p->source == PROGRAM_POWER)
			power_step(&p->power[c], program);
	}
	p->thermal = thermal;
	double gain = p->gain + .044 * (1 - p->gain);
	// Release can round back to the same value just below unity.
	if (1 - gain <= 8 * DBL_EPSILON)
		gain = 1;
	for (int m = 0; m < 2; m++)
		for (int c = 0; c < 2; c++)
			for (int cut = 0; cut < 2; cut++)
				if (!forecast_run(&p->load[m], c, cut, p->pending[c], next[c],
						  p->reuse, p->gain, &gain))
					return false;
	for (int m = 0; m < 2; m++)
		for (int c = 0; c < 2; c++)
			for (int cut = 0; cut < 2; cut++) {
				struct forecast *f = &p->load[m].state[c][cut];
				if (gain == 1) {
					memcpy(f->past, f->high, sizeof(f->past));
					continue;
				}
				// A different record or channel may have limited the gain.
				if (!f->have_low) {
					double lo[DIRECTIONS + 1];
					advance_low(&p->load[m], f, cut, p->pending[c], p->gain,
						    lo, 0, 48);
				}
				for (int i = 0; i < DIRECTIONS; i++)
					f->past[i] = (1 - gain) * f->low[i] + gain * f->high[i];
			}
	p->reuse = gain == 1;
	for (int c = 0; c < 2; c++)
		for (int j = 0; j < 48; j++)
			p->ready[c][j] = p->pending[c][j] *
				(p->gain + (gain - p->gain) * ((j + 1) / 48.0));
	memcpy(p->pending, next, sizeof(next));
	p->gain = gain;
	return true;
}

static void activate(LADSPA_Handle handle)
{
	struct replay *p = handle;
	if (p->unsupported_rate)
		return;
	split_start(&p->stream, pz13_filters, pz13_loads);
	p->stream.model.passive = true;
	for (int m = 0; m < 2; m++)
		if (!prepare(&p->load[m], pz13_bounds[m]))
			p->stream.model.valid = false;
	memset(p->pending, 0, sizeof(p->pending));
	memset(p->ready, 0, sizeof(p->ready));
	memset(p->heat, 0, sizeof(p->heat));
	memset(p->power, 0, sizeof(p->power));
	p->session = NULL;
	p->thermal_ticks = 0;
	p->thermal = 1;
	p->gain = 1;
	p->started = p->reuse = false;
	p->source = COOL;
}

static LADSPA_Handle create(const LADSPA_Descriptor *desc, unsigned long rate)
{
	(void)desc;
	struct replay *p = calloc(1, sizeof(*p));
	if (p) {
		// A failed activation removes this stage even after 48 kHz returns.
		p->unsupported_rate = rate != 48000;
		activate(p);
	}
	return p;
}

static void connect_port(LADSPA_Handle handle, unsigned long port, float *data)
{
	struct replay *p = handle;
	p->port[port] = data;
}

static void split_render(struct replay *p, unsigned long frames, enum heat_source source,
			 const struct thermal_input *trace, const struct coil_input *batch, size_t count)
{
	size_t used = 0;
	if (!frames) {
		if (source == PROGRAM_POWER && count)
			p->stream.model.valid = false;
		return;
	}
	if (p->unsupported_rate || (p->started && p->source != source) ||
	    (source == COOL && count) ||
	    (source == PROGRAM_POWER && ((!batch && count) ||
	     count != frames / 48 + (frames % 48 + p->stream.used) / 48)))
		p->stream.model.valid = false;
	p->source = source;
	for (unsigned long i = 0; i < frames && p->stream.model.valid; i++) {
		float x[2] = {p->port[0][i], p->port[1][i]};
		if (p->port[2][i] != 0 || p->port[3][i] != 0) {
			p->stream.model.valid = false;
			break;
		}
		// A trace includes leading silence. Only skip untraced graph padding.
		if (source != COOL || x[0] != 0 || x[1] != 0)
			p->started = true;
		if (p->started && split_frame(&p->stream, x) && !p->stream.used) {
			struct thermal_input tick;
			const struct thermal_input *input = NULL;
			if (source == PROGRAM_POWER) {
				tick = (struct thermal_input){.tick = batch[used].tick};
				memcpy(tick.coil_q22, batch[used++].coil_q22, sizeof(tick.coil_q22));
				input = &tick;
			} else if (trace && p->thermal_ticks < count) {
				input = trace + p->thermal_ticks;
			}
			if ((source != COOL && source != PACKET_POWER && !input) || !reserve(p, input))
				p->stream.model.valid = false;
		}
		for (int c = 0; c < 2; c++)
			p->port[4 + c][i] = p->stream.model.valid ? p->ready[c][p->stream.used] : 0;
		p->port[6][i] = p->port[7][i] = 0;
	}
	// No part of this callback has been delivered yet.
	if (!p->stream.model.valid)
		for (int c = 4; c < 8; c++)
			memset(p->port[c], 0, frames * sizeof(float));
}

// Supply the whole trace from tick zero on every callback, or NULL for cool replay.
static void split_process(struct replay *p, unsigned long frames,
			  const struct thermal_input *trace, size_t count)
{
	split_render(p, frames, trace ? RECORDED_POWER : COOL, trace, NULL, count);
}

// Only the newly completed milliseconds. No recorded powers or future temperatures.
static inline void split_temperatures(struct replay *p, unsigned long frames,
				      const struct coil_input *batch, size_t count)
{
	split_render(p, frames, PROGRAM_POWER, NULL, batch, count);
}

static void run(LADSPA_Handle handle, unsigned long frames)
{
	split_process(handle, frames, NULL, 0);
}

const LADSPA_Descriptor *ladspa_descriptor(unsigned long index)
{
	static const LADSPA_PortDescriptor ports[] = {
		LADSPA_PORT_INPUT | LADSPA_PORT_AUDIO, LADSPA_PORT_INPUT | LADSPA_PORT_AUDIO,
		LADSPA_PORT_INPUT | LADSPA_PORT_AUDIO, LADSPA_PORT_INPUT | LADSPA_PORT_AUDIO,
		LADSPA_PORT_OUTPUT | LADSPA_PORT_AUDIO, LADSPA_PORT_OUTPUT | LADSPA_PORT_AUDIO,
		LADSPA_PORT_OUTPUT | LADSPA_PORT_AUDIO, LADSPA_PORT_OUTPUT | LADSPA_PORT_AUDIO
	};
	static const char *const names[] = {
		"In FL", "In FR", "In AUX0", "In AUX1",
		"Out FL", "Out FR", "Out AUX0", "Out AUX1"
	};
	static const LADSPA_PortRangeHint hints[8] = { { 0 } };
	static const LADSPA_Descriptor desc = {
		.UniqueID = 41488, .Label = "pz13_motion",
		.Name = "PZ13 split-band replay", .Maker = "PZ13 Linux",
		.Copyright = "MIT", .PortCount = 8, .PortDescriptors = ports,
		.PortNames = names, .PortRangeHints = hints, .instantiate = create,
		.connect_port = connect_port, .activate = activate, .run = run,
		.cleanup = free
	};
	return index ? NULL : &desc;
}
