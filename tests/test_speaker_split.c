// SPDX-License-Identifier: MIT
#include <assert.h>
#include "../userspace/pz13-paired.c"

// Synthetic low-only crossover and two different loads.
static const struct section unit = {.b0 = 1};
const struct profile pz13_filters[2] = {
	{unit, unit, unit, unit}, {unit, unit, unit, unit}
};
const struct reading pz13_loads[2] = {
	{unit, {.001, .002, .001, -1.96, .964}, .36, .75},
	{unit, {.002, .004, .002, -1.94, .948}, .42, .65}
};
const struct section pz13_bounds[2][2] = {
	{{.003, .006, .003, -1.958, .962}, {.002, .004, .002, -1.968, .972}},
	{{.002, .004, .002, -1.958, .962}, {.003, .006, .003, -1.968, .972}}
};

#ifndef PZ13_TEST_PLUGIN
enum { N = 1152 };
static float data[4][N + 48], reference[4][N];

static void play(const LADSPA_Descriptor *d, LADSPA_Handle p, int pad, int bad)
{
	d->activate(p);
	memset(data, 0, sizeof(data));
	data[1][pad] = .125f;
	data[0][pad + 193] = .875f;
	data[1][pad + 808] = .25f;
	if (bad >= 0)
		data[bad][pad + 160] = NAN;
	for (int i = 0; i < pad + N; i += 127) {
		for (int c = 0; c < 4; c++) {
			d->connect_port(p, c, data[c] + i);
			d->connect_port(p, c + 4, data[c] + i);
		}
		int left = pad + N - i;
		d->run(p, left > 127 ? 127 : left);
	}
}

static void check_mixer(struct replay *p)
{
	struct envelope invalid;
	struct section h[2] = {pz13_bounds[0][0], pz13_bounds[0][1]};
	h[1].b1 = NAN;
	assert(!prepare(&invalid, h));
	h[1] = (struct section){1, 2, 1, 0, 0};
	assert(!prepare(&invalid, h));

	activate(p);
	float history[384 * 48];
	struct delay d[2][9] = {0};
	double minimum = 1;
	for (int tick = 0; tick < 384; tick++) {
		for (int i = 0; i < 48; i++) {
			double x = tick < 240 ? .5 * sin(.062 * (tick * 48 + i)) : 0;
			p->stream.output[0][i] = x;
			p->stream.output[1][i] = -x;
		}
		assert(reserve(p, NULL));
		minimum = fmin(minimum, p->gain);
		for (int i = 0; i < 48; i++) {
			assert(p->ready[0][i] == -p->ready[1][i]);
			history[tick * 48 + i] = p->ready[0][i];
			for (int m = 0; m < 2; m++) {
				const struct section *b = pz13_bounds[m];
				for (int k = 0; k < 9; k++) {
					double t = k == 8 ? (i % 2) : k / 7.;
					struct section f = {
						.b0 = (1 - t) * b[0].b0 + t * b[1].b0,
						.a1 = (1 - t) * b[0].a1 + t * b[1].a1,
						.a2 = (1 - t) * b[0].a2 + t * b[1].a2
					};
					double x = (float)p->ready[0][i];
					if ((tick + i / 8 + k) % 5 == 0)
						x = 0;
					predict(&d[m][k], f, round(x * 32768) / 32768, true);
					assert(energy(d[m][k], kinetic_weight(f)) < 1);
				}
			}
		}
	}
	assert(minimum < .8 && minimum > 0 && p->gain > .99);
	for (int i = 0; i < 1000 && !p->reuse; i++)
		assert(reserve(p, NULL));
	assert(p->reuse && p->gain == 1);

	// Re-enter at unaligned offsets, sometimes repeating the entire prior run.
	for (int m = 0; m < 2; m++) {
		const struct envelope *h = &p->load[m];
		double state[DIRECTIONS + 1] = {0};
		for (int run = 0; run < 64; run++) {
			int start = (run / 2 * 719) % 11000;
			int count = run % 4 < 2 ? MIN_RUN : 480;
			for (int i = 0; i < count; i++) {
				propagate(h, state, history[start + i]);
				for (int k = 0; k < DIRECTIONS; k++)
					assert(state[k] <= h->cap[k]);
			}
			for (int k = 0; k < DIRECTIONS; k++)
				assert(state[k] <= entry * h->cap[k]);
		}
	}
}

// The quiet side must apply the gain requested by the other record or side,
// including when the decision comes after its lookahead was checked.
static void check_lookahead(void)
{
	struct replay cached = {0}, fresh = {0};
	activate(&cached);
	activate(&fresh);
	bool limited = false;
	for (int tick = 0; tick < 80; tick++) {
		for (int i = 0; i < 48; i++) {
			double x = sin(.062 * (tick * 48 + i));
			cached.stream.output[0][i] = .02 * x;
			cached.stream.output[1][i] = (tick < 24 ? .01 : .8) * x;
		}
		memcpy(fresh.stream.output, cached.stream.output, sizeof(fresh.stream.output));
		fresh.reuse = false;
		assert(reserve(&cached, NULL) && reserve(&fresh, NULL));
		assert(cached.gain == fresh.gain);
		assert(!memcmp(cached.ready, fresh.ready, sizeof(cached.ready)));
		for (int m = 0; m < 2; m++)
			for (int cut = 0; cut < 2; cut++)
				assert(!memcmp(cached.load[m].state[0][cut].past,
					       fresh.load[m].state[0][cut].past, DIRECTIONS * sizeof(double)));
		if (tick < 23)
			assert(cached.reuse);
		if (cached.gain < .9)
			limited = true;
	}
	assert(limited && !cached.reuse);
	activate(&cached);
	assert(!cached.reuse && cached.gain == 1);
}

static void check_tail(void)
{
	struct replay_tail t = {0};
	for (int gap = 1; gap <= 256; gap++) {
		float last = 1;
		for (int i = 0; i < gap + 144; i++) {
			float gain = tail_gain(&t, i < gap);
			if (gap <= 143 || i < 143 || i == gap + 143)
				assert(gain == 1);
			else if (i < 190)
				assert(gain > 0 && gain < last);
			else
				assert(gain == 0);
			last = gain;
		}
	}
}

static void check_pilot(void)
{
	// Identity high-pass fixture. The same intermediate level retains either state.
	struct pilot_reference p = {0};
	int16_t input[96];
	double wave[48];
	for (int t = 0; t < 90; t++) {
		int level = t < 13 ? 16 : t < 26 ? 21 : t < 52 ? 16 : 0;
		for (int j = 0; j < 96; j++)
			input[j] = level;
		assert(predict_pilot(&p, input, wave));
		assert(p.steady == (t >= 37 && t < 74));
		if (t == 12 || t == 51) {
			assert(p.energy[0] == 13LL * 48 * 512 * 512);
			assert(p.active[0] == (t == 51));
		}
		double peak = 0;
		for (int j = 0; j < 48; j++)
			peak = fmax(peak, fabs(wave[j]));
		assert((peak > 0) == (t >= 24 && t < 87));
	}
	assert(!p.phase && !p.ramp && !p.falling);

	// One side sustains 37.5 ms bursts, restarting at phase zero every 38 ms.
	for (int c = 0; c < 2; c++) {
		struct coil_history h = {0};
		p = (struct pilot_reference){0};
		memset(input, 0, sizeof(input));
		for (int j = 0; j < 48; j++)
			input[2 * j + c] = 128;
		for (int t = 0; t < 76; t++) {
			assert(predict_pilot(&p, input, wave));
			assert(p.steady == (t % 38 >= 13 && t % 38 < 25));
			// A valid cool report during the gap must not release the hot estimate.
			int target = (t < 25 ? 100 : 37) << 22;
			int expected = t < 13 ? 50 : t < 51 ? 100 : 37;
			assert(condition_coil(&h, &p, true, target) == expected << 22);
			assert(p.active[c] && !p.active[1 - c]);
			for (int j = 0; j < 48; j++) {
				int n = t % 38 * 48 + j;
				double env = fmax(0, fmin(1, fmin(n, 1800 - n) * 55 / 32768));
				double want = 2621.0 / 262144 * env * sin(acos(-1) * n / 600);
				assert(fabs(wave[j] - want) < 1e-12);
			}
		}
	}
}

static void check_estimator(void)
{
	struct section bank[6] = {unit, unit, unit, unit, unit, unit};
	struct pilot_scale s = {32768, 32768, 1000, 1000, 0, 7 << 24, 25 << 6, 4 << 24, 12 << 24};
	struct pilot_meter m = {0};
	int16_t vi[16] = {0};
	int32_t target;
	bool valid;
	// Synthetic VI record. One combined shift gives 995269 instead.
	struct pilot_scale derived = s;
	assert(pilot_limits(&derived, 3275, 14327, 22242, 1871));
	assert(derived.min_v == 995268 && derived.min_i == 136177);
	assert(!pilot_limits(&derived, 3275, 14327, 22242, 0));
	assert(!estimate_coil(&m, bank, derived, vi, 0, &valid, &target));
	m = (struct pilot_meter){0};
	assert(!pilot_limits(&derived, 65536, 14327, 22242, 1871));
	assert(!pilot_limits(&derived, 1, 1, 1, 1871));
	assert(estimate_coil(&m, bank, s, vi, 0, &valid, &target) && !valid);
	for (int j = 0; j < 16; j += 2) {
		vi[j] = 4096;
		vi[j + 1] = 512;
	}
	for (int t = 1; t <= 300; t++) {
		assert(estimate_coil(&m, bank, s, vi, t, &valid, &target) && valid);
		if (t < 100)
			assert(target == 25 << 22);
	}
	assert(fabs(target * 0x1p-22 - (25 + 36994.0 / (128 * 7))) < .001);
	// At steady 4096/512 through unity sections, both scaled minima are inclusive.
	for (int weak = 0; weak < 3; weak++) {
		struct pilot_meter copy = m;
		struct pilot_scale limit = s;
		limit.min_v = 113447485 + (weak == 1);
		limit.min_i = 14180935 + (weak == 2);
		assert(estimate_coil(&copy, bank, limit, vi, 301, &valid, &target));
		assert(valid == (weak == 0));
	}
	memset(vi, 0, sizeof(vi));
	for (int t = 301; t <= 325; t++) {
		assert(estimate_coil(&m, bank, s, vi, t, &valid, &target));
		assert(valid == (t < 325));
	}
	assert(!estimate_coil(&m, bank, s, vi, 327, &valid, &target));
	assert(!estimate_coil(&m, bank, s, vi, 326, &valid, &target));
	// Same current error at both temperatures mostly cancels. Drift does not.
	const double expected[2][2] = {{100, 89.1}, {111.33, 100.08}};
	for (int ref = 0; ref <= 1; ref++)
		for (int run = 0; run <= 1; run++) {
			struct pilot_scale pair = s;
			pair.trace_q24 = 1 << 22;
			pair.r0_q24 = llround((7.25 / (ref ? 1.03 : 1) - .25) * 0x1p24);
			m = (struct pilot_meter){0};
			for (int j = 0; j < 16; j += 2) {
				vi[j] = lround(7250 + 7000 * 75 * 128.0 / 36994);
				vi[j + 1] = run ? 1030 : 1000;
			}
			for (int t = 0; t <= 300; t++)
				assert(estimate_coil(&m, bank, pair, vi, t, &valid, &target) && valid);
			assert(fabs(target * 0x1p-22 - expected[ref][run]) < .1);
		}
	m = (struct pilot_meter){0};
	vi[3] = INT16_MIN;
	assert(!estimate_coil(&m, bank, s, vi, 0, &valid, &target));
	m = (struct pilot_meter){0};
	vi[3] = 0;
	s.min_i = 0;
	assert(!estimate_coil(&m, bank, s, vi, 0, &valid, &target));
	m = (struct pilot_meter){0};
	s.min_i = 1000;
	bank[5].a2 = 1;
	assert(!estimate_coil(&m, bank, s, vi, 0, &valid, &target));
}

static uint64_t done;
struct arrivals {
	struct paired_batch batch[2];
	uint64_t time[2];
	unsigned calls;
	struct paired_heat *interrupt;
};

static uint64_t poll_test(void *opaque, struct paired_batch *b)
{
	struct arrivals *s = opaque;
	unsigned i = s->calls++;
	if (s->interrupt && i == 1)
		atomic_store(&s->interrupt->epoch, 0);
	if (i < 2)
		*b = s->batch[i];
	return i == 0 ? s->time[0] : i == 1 ? s->time[1] : done;
}

static uint64_t finish(void) { return done; }

static uint64_t staggered(void)
{
	done += 500;
	return done;
}

static void check_start_skip(void)
{
	uint64_t a[16], b[16];
	for (int i = 0; i < 16; i++)
		a[i] = b[i] = (i + 1) * 5000;
	assert(paired_start_skip(a, b) == 0);
	assert(paired_start_skip(NULL, b) < 0);
	for (int i = 1; i < 15; i++) {
		a[i] += 4980;
		assert(paired_start_skip(a, b) == (i <= 13 ? 16 : -1));
		assert(paired_start_skip(b, a) == (i <= 13 ? 16 : -1));
		assert(paired_start_skip(a, a) < 0);
		a[i] = b[i];
	}
	a[10] += 5106;
	assert(paired_start_skip(a, b) < 0);
	a[11] += 130;
	assert(paired_start_skip(a, b) == 16);
	a[4] += 4990;
	assert(paired_start_skip(a, b) < 0);
	a[4] = b[4];
	a[11] = a[10];
	assert(paired_start_skip(a, b) < 0);
	a[11] = b[11] + 1001;
	assert(paired_start_skip(a, b) < 0);
	a[10] = b[10] - 2600;
	assert(paired_start_skip(a, b) < 0);
	a[10] = b[10] + 5000;
	a[11] = b[11] + 5000;
	assert(paired_start_skip(a, b) < 0);
}

static void check_follow(void)
{
	const uint64_t start = 800000;
	// Keep the 256-frame producer on the PCM clock for ten minutes.
	// Only the host timestamps drift. Do not modify the sample counts.
	for (int ppm = -1500; ppm <= 1500; ppm += 500) {
		struct paired_cursor c = {.earliest = start, .latest = start};
		bool fixed = true;
		int k;
		for (k = 0; k < 112500; k++) {
			uint64_t sent = 19200 + k * 256;
			uint64_t elapsed = (sent - 768) * (1000000 + ppm) / 48000;
			int pending = 769 + (sent - 768) % 480;
			uint64_t now = start + elapsed;
			fixed &= paired_position_ok(start, sent, pending, now, now + 4);
			if (!paired_follow(&c, sent, pending, now, now + 4))
				break;
		}
		assert(fixed == (ppm == 0));
		assert((k == 112500) == (abs(ppm) <= 1000));
	}
	for (int fault = 0; fault < 9; fault++) {
		struct paired_cursor c = {.earliest = start, .latest = start};
		assert(paired_follow(&c, 19200, 961, start + 384000, start + 384004));
		uint64_t sent = 19456, t = start + 389333;
		int q = 1217;
		switch (fault) {
		case 0: sent -= 256; q -= 256; break;
		case 1: sent += 256; q += 256; break;
		case 2: q++; break;
		case 3: q += 480; break;
		case 4: t += 80000; break;
		case 5: t -= 6000; break;
		case 6: t += 20000; break;
		case 7: sent = UINT64_MAX; break;
		case 8: q -= 480; t -= 4000; break;
		}
		assert(!paired_follow(&c, sent, q, t, t + 4));
		assert(!paired_follow(&c, 19456, 1217, start + 389333, start + 389337));
	}
}

static void check_origin(void)
{
	struct playback_edge edges[24];
	uint64_t vi[96];
	check_start_skip();
	check_follow();
	for (int fault = 10; fault >= 0; fault--) {
		for (int i = 0; i < 24; i++) {
			uint64_t n = i + 5, t = 800000 + n * 10000;
			edges[i] = (struct playback_edge){t - 150, t + 150, n * 480 - 481, n * 480 - 1};
		}
		for (int i = 0; i < 96; i++)
			vi[i] = 1200000 + (i + 1) * 5000;
		vi[20] += 1500;
		uint64_t prefix = 60 * 480;
		switch (fault) {
		case 0: break;
		case 1: edges[4].after_frame++; break;
		case 2: edges[7].before_frame -= 480; break;
		case 3: edges[2].after_us = edges[2].before_us + 2000; break;
		case 4: edges[8].before_us -= 1150; edges[8].after_us -= 1150; break;
		case 5: vi[4] += 2500; break;
		case 6: vi[31] = vi[30]; break;
		case 7: for (int i = 50; i < 80; i++) vi[i] += 1000; break;
		case 8: prefix++; break;
		case 9: prefix = 30 * 480; break;
		case 10: vi[0] = UINT64_MAX; break;
		}
		assert(paired_origin_us(edges, vi, prefix) == (fault ? 0 : 206150));
	}
	// Rebasing both clocks must leave the program tag unchanged.
	uint64_t origin = paired_origin_us(edges, vi, 80 * 480);
	assert(origin == 406150);
	uint64_t start = paired_playback_us(edges);
	assert(start == 800000 && !paired_playback_us(NULL));
	// Absolute positions across 25 wraps of the 3,840-frame PCM buffer.
	for (int k = 0; k < 375; k++) {
		uint64_t sent = 41 * 480 + k * 256;
		uint64_t now = start + (sent - 864) * 1000 / 48;
		int pending = 865 + (sent - 864) % 480;
		assert(paired_position_ok(start, sent, pending, now, now + 50));
		assert(!paired_position_ok(start, sent, pending + 1, now, now + 50));
		assert(!paired_position_ok(start, sent + 256, pending, now, now + 50));
		assert(!paired_position_ok(start, sent, pending, now + 12000, now + 12050));
	}
	// Period 39 starts at 1,190,000 us. Both adjacent depths are in range.
	const uint64_t sent = 41 * 480;
	assert(paired_position_ok(start, sent, 961, 1188800, 1188900));
	assert(!paired_position_ok(start, sent, 961, 1188800, 1188899));
	assert(paired_position_ok(start, sent, 961, 1201099, 1201200));
	assert(!paired_position_ok(start, sent, 961, 1201100, 1201200));
	assert(!paired_position_ok(start, sent, 1441, 1195000, 1195050));
	assert(!paired_position_ok(start, sent, 481, 1195000, 1195050));
	assert(!paired_position_ok(start, sent, 961, 1195000, 1197000));
	assert(!paired_position_ok(start, sent, 961, 1195000, 1194999));
	assert(!paired_position_ok(start, sent, -1, 1195000, 1195050));
	assert(!paired_position_ok(start, sent, 961, 1275000, 1275050));
	assert(!paired_position_ok(start, sent + 3840, 961, 1195000, 1195050));
	assert(paired_position_ok(start, sent, 481, 1205000, 1205050));
	assert(!paired_position_ok(start, sent - 1, 480, 1205000, 1205050));
	assert(paired_position_ok(start, sent - 1, 1920, 1175000, 1175050));
	assert(!paired_position_ok(start, sent, 1921, 1175000, 1175050));
	assert(!paired_position_ok(start, 256, 961, 1195000, 1195050));
	assert(!paired_position_ok(start, sent, 961, start - 1, start));
	assert(!paired_position_ok(start, UINT64_MAX, 961, 1195000, 1195050));
	assert(!paired_position_ok(0, sent, 961, 395000, 395050));
	vi[10] += 4980;
	int skip = paired_start_skip(vi, vi + 16);
	assert(skip == 16 && !paired_origin_us(edges, vi, 80 * 480));
	uint64_t shifted = paired_origin_us(edges, vi + skip, 80 * 480);
	assert(shifted == origin - 80000);
	assert(paired_first_frame(shifted, 74 - skip) == paired_first_frame(origin, 74));
	vi[30] += 4980;
	assert(!paired_origin_us(edges, vi + skip, 80 * 480));
	assert(paired_first_frame(453036, 82) == -2065);
	assert(paired_first_frame(402499, 72) == -2017);
	assert(paired_first_frame(402500, 72) == -2065);
	assert(paired_first_frame(480000, 95) == -241);
	assert(!paired_first_frame(479000, 95));
	assert(!paired_first_frame(480000, 82));
	assert(!paired_first_frame(0, 0));
	assert(!paired_first_frame(UINT64_MAX, 0));
	assert(!paired_first_frame(453036, UINT64_MAX));
}

static void check_paired(struct replay *p, const struct section bank[6],
			 const struct pilot_scale scale[2], const int16_t *pcm, const int16_t *vi)
{
	int16_t program[480] = {0};
	struct coil_packet burst = {0};
	int32_t linked = 0, last = 0;
	activate(p);
	p->source = PACKET_POWER;
	for (int i = 0; i < 5; i++)
		burst.tick[i] = (struct coil_input){i, {50 << 22, (i ? 50 : 110) << 22}};
	assert(packet_heat(p, &burst, program, &linked));
	for (int i = 0; i < 5; i++)
		burst.tick[i] = (struct coil_input){5 + i, {50 << 22, 50 << 22}};
	assert(packet_heat(p, &burst, program, &last));
	assert(linked < 0 && !last && p->thermal_ticks == 10);

	struct supply_table t = {0};
	for (int i = 0; i < 13; i++)
		t.volts[i] = 2.5 + .25 * i;
	for (int i = 0; i < 14; i++) {
		t.degrees[i] = -30 + 15 * i;
		for (int j = 0; j < 13; j++)
			t.dbfs[i][j] = t.volts[j] - .01 * t.degrees[i] - 12;
	}
	const struct supply_table tables[2] = {t, t};
	uint32_t steady[240], dip[240];
	for (int i = 0; i < 240; i++) {
		steady[i] = (412u << 10) | 744;
		dip[i] = (412u << 10) | (i < 24 ? 558 : 744);
	}
	struct cps_packet cps[] = {{0, steady, sizeof steady}, {1, dip, sizeof dip},
				   {2, steady, sizeof steady}, {3, steady, sizeof steady}};
	struct vi_packet v[] = {{0, pcm, pcm, vi, 240, 320, 0}, {1, pcm, pcm, vi, 240, 320, 0},
				{2, pcm, pcm, vi, 240, 320, 0}, {3, pcm, pcm, vi, 240, 320, 0}};
	const uint64_t vt[] = {5000, 10000, 16300, 20100};
	const uint64_t ct[] = {5200, 11200, 15700, 20500};
	for (int c = 0; c < 8; c++)
		connect_port(p, c, data[c % 4]);
	// The same in-place mix with a linear reference and a wrapping history.
	enum { lag = 1200, runs = 810, samples = 2 * (lag + 256 * runs) };
	static int16_t dry[samples], wet[samples];
	static double power[runs][2], reference_wave[runs * 256 + SPLIT_DELAY];
	struct paired_history history;
	// The meter can be warm before the playback clock is aligned.
	for (int lock = 18; lock <= 20; lock++) {
		activate(p);
		history = (struct paired_history){.post_mix = true, .preroll = true};
		struct paired_heat m = {.epoch = HEAT_FIRST};
		struct paired_replay s = {.history = &history, .opened_us = 1};
		assert(paired_restore_heat(&m, p, &s));
		const int16_t silence[256 * 4] = {0};
		for (int n = 0; n <= 20; n++) {
			done = 5000 * (n + 1) + 500;
			struct arrivals a = {.time = {done, done}};
			a.batch[0] = (struct paired_batch){
				.vi = {{n, NULL, NULL, vi, 240, 320, 0}},
				.cps = {{n, steady, sizeof steady}},
				.vt = {done - 500}, .ct = {done - 500}, .nv = 1, .nc = 1,
				.output_frame = {n < lock ? INT64_MIN : SPLIT_DELAY - lag + n * 240}};
			assert(paired_mixer_input(p, &s, n * 256, silence, sizeof silence));
			assert(paired_render(p, 256, &s, bank, scale, tables, poll_test, &a, finish));
			assert(paired_start_ready(p, &s, done) == (n >= lock && n >= 19));
		}
		assert(!paired_start_ready(p, &s, done + 7000));
		s.supply.next = 19;
		assert(!paired_start_ready(p, &s, done));
		s.supply.next = 21;
		for (int c = 0; c < 2; c++) {
			s.coils.meter[c].next--;
			assert(!paired_start_ready(p, &s, done));
			s.coils.meter[c].next++;
		}
		m.epoch = 0;
		assert(!paired_start_ready(p, &s, done));
	}
	// Seed a residual signal where a delayed mute crosses an in-place block.
	for (int post = 0; post < 2; post++) {
		activate(p);
		history = (struct paired_history){.post_mix = post};
		struct paired_heat m = {.epoch = HEAT_FIRST};
		struct paired_replay s = {.history = &history, .opened_us = 1};
		assert(paired_restore_heat(&m, p, &s));
		for (int n = 0; n < 2; n++) {
			done = 5000 * (n + 1) + 500;
			struct arrivals a = {.time = {done, done}};
			a.batch[0] = (struct paired_batch){
				.vi = {{n, NULL, NULL, vi, 240, 320, 0}}, .cps = {cps[n]},
				.vt = {vt[n]}, .ct = {vt[n]}, .nv = 1, .nc = 1,
				.output_frame = {SPLIT_DELAY - lag + n * 240}};
			memset(data, 0, sizeof data);
			if (post) {
				int16_t block[256 * 4] = {0};
				if (!n)
					block[81 * 4 + 2] = 164;
				assert(paired_mixer_input(p, &s, n * 256, block, sizeof block));
			} else if (!n)
				data[1][81] = 164.f / 32768;
			if (n)
				for (int c = 0; c < 2; c++) {
					p->ready[c][17] = .01f;
					p->ready[c][33] = .01f;
				}
			assert(paired_render(p, 256, &s, bank, scale, tables, poll_test, &a, finish));
		}
		for (int c = 0; c < 2; c++) {
			assert(data[c][0] == (post ? .0025f : .01f));
			assert(data[c][16] == (post ? 0 : .01f));
			assert(history.output[256][c] == lrint(data[c][0] * 32768.0 / split_headroom));
			assert(history.output[272][c] == lrint(data[c][16] * 32768.0 / split_headroom));
		}
		history.post_mix = !post;
		struct arrivals change = {0};
		assert(!paired_render(p, 256, &s, bank, scale, tables, poll_test, &change, finish));
		assert(!change.calls && history.end == 512 && !paired_fresh(&s, done));
		assert(!data[0][0] && !data[1][0]);
	}
	// The final block is published but never written. Recheck the writer's
	// own tail and ensure the estimator never used the discarded frames.
	for (int fault = 0; fault < 5; fault++) {
		activate(p);
		history = (struct paired_history){.post_mix = true};
		struct paired_heat m = {.epoch = HEAT_FIRST};
		struct paired_replay s = {.history = &history, .opened_us = 1};
		assert(paired_restore_heat(&m, p, &s));
		struct probe_queue q = {0};
		int16_t tail[512 * 4] = {0};
		for (unsigned n = 0; n < 3; n++) {
			assert(paired_mixer_input(p, &s, 256 * n, tail, sizeof tail / 2));
			done = (vt[n] > ct[n] ? vt[n] : ct[n]) + 100;
			struct arrivals a = {.time = {done, done}};
			a.batch[0] = (struct paired_batch){
				.vi = {{n, NULL, NULL, vi, 240, 320, 0}}, .cps = {cps[n]},
				.vt = {vt[n]}, .ct = {ct[n]}, .nv = 1, .nc = 1,
				.output_frame = {SPLIT_DELAY - lag + (int)n * 240}};
			assert(paired_render(p, 256, &s, bank, scale, tables, poll_test, &a, finish));
			struct probe_block b = {.seq = n, .vi = n + 1, .cps = n + 1,
				.vtime = vt[n], .ctime = ct[n], .finish = done};
			assert(probe_push(&q, &b));
			if (n < 2) q.consumed++;
		}
		probe_end(&q);
		struct probe_clock clock = {.frame = 1503, .checked = done,
			.advanced = done, .published = done};
		if (fault == 1) tail[0] = 1;
		if (fault == 2) history.next = 513;
		if (fault == 3) q.slot[0].ctime--;
		if (fault == 4) q.slot[0].pcm[1022] = 1;
		assert(paired_save_stop(&m, p, &s, &q, &clock, done, 768, 512,
		       ct[1] + 100, tail, sizeof tail) == !fault);
		assert(m.epoch == (fault ? 0 : done));
	}
	enum { SKIP = 7, DUPLICATE, MISSING, UNCOVERED, PENDING, SHORT_WRITE,
	       WRONG_COUNT, DIRTY_TAIL, OLD_CLOCK, LATE_WRITE, STALE_FEED, COMPLETE };
	for (int fault = 0; fault <= COMPLETE; fault++) {
		activate(p);
		struct paired_heat m = {.epoch = HEAT_FIRST};
		history = (struct paired_history){.post_mix = true};
		struct paired_replay s = {.history = &history, .opened_us = 1};
		assert(paired_restore_heat(&m, p, &s));
		int16_t block[256 * 4] = {INT16_MIN, 0, INT16_MAX};
		if (fault >= PENDING)
			memset(block, 0, sizeof block);
		const int16_t *src = block;
		size_t bytes = sizeof block;
		for (int c = 0; c < 4; c++)
			data[c][255] = .5f;
		if (fault >= DUPLICATE) {
			assert(paired_mixer_input(p, &s, 0, block, sizeof block));
			assert(data[0][0] == block[0] * 0x1p-15f && data[1][0] == block[2] * 0x1p-15f);
		}
		if (fault >= MISSING) {
			done = 5500;
			struct arrivals a = {.time = {done, done}};
			a.batch[0] = (struct paired_batch){
				.vi = {{0, NULL, NULL, vi, 240, 320, 0}}, .cps = {cps[0]},
				.vt = {vt[0]}, .ct = {ct[0]}, .nv = 1, .nc = 1,
				.output_frame = {SPLIT_DELAY - lag}};
			assert(paired_render(p, 256, &s, bank, scale, tables, poll_test, &a, finish));
			assert(history.end == 256 && history.input[0][0] == block[0] &&
			       history.input[0][1] == block[2]);
			if (fault == MISSING) {
				a.calls = 0;
				assert(!paired_render(p, 256, &s, bank, scale, tables, poll_test, &a, finish));
				assert(!a.calls && !m.epoch && history.end == 256);
			} else {
				assert(paired_program_complete(&s) == (fault != UNCOVERED));
				if (fault == PENDING)
					assert(paired_mixer_input(p, &s, 256, block, sizeof block));
				struct probe_queue q = {.produced = 1, .consumed = 1};
				probe_end(&q);
				struct probe_clock clock = {.frame = 1023, .checked = done,
					.advanced = done, .published = fault == OLD_CLOCK ? 1 : done};
				unsigned offered = fault == WRONG_COUNT ? 512 : 256;
				if (fault == WRONG_COUNT) {
					q.produced = PROBE_ENDED | 2;
					q.consumed = 2;
				}
				memset(block, 0, sizeof block);
				if (fault == DIRTY_TAIL) block[2] = 1;
				uint64_t at = done + (fault == STALE_FEED ? 7499 : 0);
				assert(paired_save_stop(&m, p, &s, &q, &clock, at, offered,
				       offered - (fault == SHORT_WRITE), at + (fault == LATE_WRITE),
				       block, sizeof block) == (fault == COMPLETE));
				assert(m.epoch == (fault == COMPLETE ? done : 0));
			}
			continue;
		}
		switch (fault) {
		case 0: block[1] = -1; break;
		case 1: block[1023] = 1; break;
		case 2: bytes--; break;
		case 3: bytes++; break;
		case 4: src = NULL; break;
		case 5: history.post_mix = false; break;
		case 6: m.epoch = 0; break;
		case SKIP: case DUPLICATE: break;
		}
		assert(!paired_mixer_input(p, &s, fault == SKIP ? 256 : 0, src, bytes));
		assert(!m.epoch && !p->stream.model.valid && !history.end);
		assert(!paired_mixer_input(p, &s, 0, block, sizeof block));
		for (int c = 0; c < 4; c++)
			for (int i = 0; i < 256; i++)
				assert(!data[c][i]);
	}
	history = (struct paired_history){.post_mix = true, .end = HISTORY_FRAMES + 256,
					  .next = HISTORY_FRAMES - 1};
	struct paired_replay stopped = {.history = &history, .mixer_end = history.end};
	history.output[HISTORY_FRAMES - 2][0] = 1; // Already processed.
	history.input[HISTORY_FRAMES - 2 - SPLIT_DELAY][1] = 1;
	assert(paired_program_complete(&stopped));
	stopped.coils.gate.ramp = 1;
	assert(!paired_program_complete(&stopped));
	stopped.coils.gate.ramp = 0;
	for (int c = 0; c < 2; c++) {
		history.input[HISTORY_FRAMES - 1 - SPLIT_DELAY][c] = 1;
		assert(!paired_program_complete(&stopped));
		history.input[HISTORY_FRAMES - 1 - SPLIT_DELAY][c] = 0;
		history.output[255][c] = -1;
		assert(!paired_program_complete(&stopped));
		history.output[255][c] = 0;
	}
	history.next = 255 + SPLIT_DELAY;
	assert(!paired_program_complete(&stopped));
	for (int stream = 0; stream <= 2; stream++) {
		history = (struct paired_history){.preroll = stream == 2};
		struct paired_replay s = {.history = stream ? &history : NULL};
		struct paired_pilot pilot = {0};
		double wave[256];
		activate(p);
		memset(data, 0, sizeof data);
		unsigned seq = 0;
		for (int n = 0; n < runs; n++) {
			done = (n + 1) * 16000 / 3;
			struct arrivals a = {.time = {done, done}};
			struct paired_batch *b = a.batch;
			while (seq < done / 5000) {
				size_t i = b->nv++;
				assert(i < 2);
				b->nc++;
				b->vi[i] = v[0];
				b->vi[i].sequence = seq;
				b->vi[i].pcm = stream ? NULL : dry + 480 * seq;
				b->vi[i].program = stream ? NULL : wet + 480 * seq + 286;
				b->output_frame[i] = (int64_t)seq * 240 + 143 - lag;
				if (stream == 2)
					b->output_frame[i] = n < 16 ? INT64_MIN :
						paired_first_frame(207000, 37) + (int64_t)seq * 240;
				b->cps[i] = (struct cps_packet){seq, steady, sizeof steady};
				b->vt[i] = b->ct[i] = 5000 * ++seq;
			}
			int start = lag + n * 256;
			for (int i = 0; i < 256; i++)
				for (int c = 0; c < 2; c++) {
					int sample = n % 117 < 17 || (n % 117 > 83 && c) ? 0 :
						(17 * (start + i) + c * 111) % 977 - 488;
					dry[2 * (start + i) + c] = sample;
					data[c][i] = sample * 0x1p-15f;
				}
			assert(paired_render(p, 256, &s, bank, scale, tables, poll_test, &a, finish));
			if (stream) {
				assert(paired_pilot_block(&pilot, &s, wave));
				assert(!memcmp(wave, reference_wave + n * 256, sizeof(wave)));
			}
			assert(history.preroll == (stream == 2 && n < 16));
			for (int c = 0; c < 2; c++) {
				if (!stream)
					power[n][c] = p->power[c].mean;
				assert(power[n][c] == p->power[c].mean);
				for (int i = 0; i < 256; i++) {
					long x = lrint(data[c][i] * 32768.0 / split_headroom);
					if (!stream)
						wet[2 * (start + i) + c] = x;
					assert(wet[2 * (start + i) + c] == x);
				}
			}
		}
		assert(s.coils.history[0].accepted && s.coils.history[1].accepted);
		if (!stream) {
			struct pilot_reference ref = {0};
			for (int i = 0; i < runs * 256; i += 48)
				assert(predict_pilot(&ref, dry + 2*(lag+i), reference_wave + i + SPLIT_DELAY));
			continue;
		}
		struct paired_pilot bad = pilot;
		if (stream == 2)
			bad.end -= 512;
		assert(!paired_pilot_block(&bad, &s, wave));
		// A late loss of either feed must silence even a fully warmed-up stream.
		struct paired_history copy = history;
		s.history = &copy;
		for (int j = 0; j < 2; j++, seq++) {
			done = (runs + j + 1) * 16000 / 3;
			struct arrivals a = {.time = {done, done}};
			a.batch[0] = (struct paired_batch){
				.vi = {{seq, NULL, NULL, vi, 240, 320, 0}},
				.cps = {{seq, steady, sizeof steady}},
				.output_frame = {copy.next}, .nv = stream == 1, .nc = stream == 2,
				.vt = {5000 * (seq+1)}, .ct = {5000 * (seq+1)}};
			for (int i = 0; i < 256; i++)
				data[0][i] = data[1][i] = .005f;
			assert(paired_render(p, 256, &s, bank, scale, tables, poll_test, &a, finish) == !j);
			assert(!paired_pilot_block(&bad, &s, wave));
			assert(paired_pilot_block(&pilot, &s, wave) == !j);
		}
		for (int i = 0; i < 256; i++)
			assert(!wave[i] && !data[0][i] && !data[1][i]);
	}
	assert(history.end == runs * 256);
	int16_t input[480], output[480];
	int64_t next = history.next;
	assert(!aligned_stereo(&history, INT64_MIN, 1, input, output));
	assert(!aligned_stereo(&history, next - 240, 1, input, output));
	assert(!aligned_stereo(&history, next + 240, 1, input, output));
	assert(!aligned_stereo(&history, next, 0, input, output));
	assert(aligned_stereo(&history, next, 1, input, output));
	for (int i = 0; i < 3; i++) {
		history.next = (int64_t[]){history.end - 97, history.end - 3985, next + 1}[i];
		assert(!aligned_stereo(&history, history.next, 1, input, output));
	}
	// A bad first block cannot publish history or leave playable samples.
	for (int fault = 0; fault < 6; fault++) {
		activate(p);
		memset(data, 0, sizeof data);
		history = (struct paired_history){0};
		struct paired_replay s = {.history = &history};
		done = 5500;
		struct arrivals a = {.time = {done, done}};
		a.batch[0] = (struct paired_batch){.vi = {v[0]}, .cps = {cps[0]},
			.vt = {vt[0]}, .ct = {ct[0]}, .nv = 1, .nc = 1, .output_frame = {143 - lag}};
		a.batch[0].vi[0].program = NULL;
		if (fault != 0)
			a.batch[0].vi[0].pcm = NULL;
		if (fault == 1)
			a.batch[0].output_frame[0]++;
		data[0][0] = .05f;
		data[1][255] = fault == 2 ? NAN : fault == 3 ? 1.f : 0.f;
		if (fault == 4) {
			history.preroll = true;
			a.batch[0].output_frame[0] = INT64_MIN;
			data[0][0] = 0x1p-20f;
		}
		if (fault == 5) {
			// A fractional count must not turn into a silent frame in the mute detector.
			history.post_mix = true;
			data[0][0] = 0;
			data[1][255] = 0x1p-17f;
		}
		assert(!paired_render(p, 256, &s, bank, scale, tables, poll_test, &a, finish));
		assert(!history.end && !paired_fresh(&s, done) && !data[0][0] && !data[1][255]);
	}
	// Valid but smaller current on either side must reduce both outputs together.
	float cold = 0;
	for (int side = -1; side < 2; side++) {
		struct paired_replay s = {.opened_us = 1};
		int16_t readings[160];
		memcpy(readings, vi, sizeof readings);
		activate(p);
		struct paired_heat saved = {.epoch = HEAT_FIRST};
		assert(paired_restore_heat(&saved, p, &s));
		memset(data, 0, sizeof data);
		unsigned seq = 0;
		for (unsigned n = 1; n <= 180; n++) {
			if (side >= 0 && n == 31)
				for (int j = 0; j < 40; j++)
					readings[80 * side + 2 * j] = 420;
			done = n * 16000 / 3;
			struct arrivals a = {.time = {done, done}};
			struct paired_batch *b = &a.batch[0];
			while (seq < done / 5000) {
				size_t i = b->nv++;
				assert(i < 2);
				b->nc++;
				b->vi[i] = (struct vi_packet){seq, pcm, pcm, readings, 240, 320, 0};
				b->cps[i] = (struct cps_packet){seq, steady, sizeof steady};
				b->vt[i] = b->ct[i] = 5000 * ++seq;
			}
			for (int i = 0; i < 256; i++)
				data[0][i] = data[1][i] = .005f;
			assert(paired_render(p, 256, &s, bank, scale, tables, poll_test, &a, finish));
			assert(p->gain == 1 && (n > 30 || p->thermal == 1));
		}
		assert(p->thermal_ticks == 960 && data[0][255] == data[1][255]);
		if (side < 0) {
			cold = data[0][255];
			assert(cold > 0 && p->thermal == 1);
		} else {
			assert(s.coils.history[side].temperature > 90 << 22);
			assert(p->thermal < 1 && data[0][255] > 0 && data[0][255] < cold);
		}
		// A clean close, silence and the next meter baseline cannot clear misses.
		s.coils.unrecovered_ms = 99;
		assert(paired_save_heat(&saved, p, &s, done));
		assert(!paired_fresh(&s, done));
		// A silent open and an interrupted warm-up cannot reset the previous cut.
		int16_t quiet[480] = {0};
		for (int pass = 0; pass < 3; pass++) {
			double prior = saved.gain;
			uint64_t opened = done + 1;
			s = (struct paired_replay){.opened_us = opened};
			activate(p);
			assert(paired_restore_heat(&saved, p, &s) && paired_active(&s));
			assert(!s.coils.accepted_ms[0] && !s.coils.accepted_ms[1]);
			assert(!paired_fresh(&s, opened) && !p->thermal_ticks && p->thermal == prior);
			assert(!p->started && !p->stream.used && !s.coils.meter[0].next);
			for (int n = 0; n < (pass == 1 ? 22 : 60); n++) {
				done = opened + 5000 * (n + 1);
				struct arrivals a = {.time = {done, done}};
				a.batch[0] = (struct paired_batch){
					.vi = {{n, pass ? pcm : quiet, quiet, readings, 240, 320, 0}},
					.cps = {{n, steady, sizeof steady}}, .nv = 1, .nc = 1,
					.vt = {done}, .ct = {done}};
				memset(data, 0, sizeof data);
				if (pass)
					for (int j = 0; j < 256; j++)
						data[0][j] = data[1][j] = .005f;
				assert(paired_render(p, 256, &s, bank, scale, tables, poll_test, &a, finish));
				if (!pass)
					assert(!data[0][255] && !data[1][255]);
				if (side >= 0)
					assert(p->thermal <= prior && s.coils.history[side].temperature > 90 << 22);
				else
					assert(p->thermal == 1);
				for (int c = 0; c < 2; c++)
					assert(!!s.coils.reacquire[c] == (!pass || n < 39));
			}
			assert(s.coils.unrecovered_ms == (pass == 0 ? 99 : pass == 1 ? 89 : 0));
			assert(paired_save_heat(&saved, p, &s, done));
		}
		activate(p);
		s = (struct paired_replay){.opened_us = done};
		assert(!paired_restore_heat(&saved, p, &s));
		assert(!p->stream.model.valid && s.supply.next == UINT64_MAX);
		assert(!paired_save_heat(&saved, p, &s, done + 1));
	}
	// One normal millisecond lifts the 25 ms RMS past 422. A brief recovery
	// cannot erase all earlier misses. The last recovery falls inside a packet.
	const int spans[] = {99, 100, 150, 100};
	for (int side = 0; side < 2; side++)
		for (int pattern = 0; pattern < 4; pattern++) {
			bool alternate = pattern == 3;
			int gap = spans[pattern];
			int last = (13 + gap) / 5;
			struct paired_heat saved = {.epoch = HEAT_FIRST};
			struct paired_replay s = {.opened_us = 1};
			struct pilot_scale levels[2] = {scale[0], scale[1]};
			for (int c = 0; c < 2; c++)
				if (alternate || c == side)
					levels[c].min_i = scale_level(lround(422 * sqrt(2) * 32768),
								     levels[c].current);
			activate(p);
			assert(paired_restore_heat(&saved, p, &s));
			memset(data, 0, sizeof data);
			for (int n = 0; n <= last; n++) {
				int16_t weak[160];
				memcpy(weak, vi, sizeof weak);
				for (int j = 0; j < 40 && 5 * n + j / 8 < 13 + gap; j++) {
					int t = 5 * n + j / 8;
					if (alternate) {
						// A 25 ms window qualifies on just one side at a time.
						weak[80 * side + 2 * j] = t % 50 == 0 ? 512 : 420;
						weak[80 * (1-side) + 2 * j] = t % 50 == 25 ? 512 : 420;
					} else if (pattern != 2 || t != 110)
						weak[80 * side + 2 * j] = 420;
				}
				done = 5000 * (n + 1);
				struct arrivals a = {.time = {done, done}};
				a.batch[0] = (struct paired_batch){
					.vi = {{n, pcm, pcm, weak, 240, sizeof weak, 0}},
					.cps = {{n, steady, sizeof steady}},
					.vt = {done}, .ct = {done}, .nv = 1, .nc = 1};
				for (int i = 0; i < 256; i++)
					data[0][i] = data[1][i] = .05f;
				assert(paired_render(p, 256, &s, bank, levels, tables, poll_test,
						     &a, finish) == (n < last || gap < 100));
			}
			// A failed callback never queues a block to wake the waiting writer.
			struct probe_queue pending = {0};
			struct probe_block next, empty = {0};
			memset(&next, 0x55, sizeof next);
			assert(probe_pop(&pending, &next, finish, &saved.epoch, s.opened_us) ==
			       (gap < 100 ? WAIT : STOP));
			assert(pending.stopped == (gap >= 100) && !memcmp(&next, &empty, sizeof next));
			assert(s.coils.unrecovered_ms == (gap < 100 ? 96 : 100));
			if (alternate) {
				assert(s.coils.history[0].longest_wait_ms == 25);
				assert(s.coils.history[1].longest_wait_ms == 25);
			} else {
				assert(s.coils.history[side].longest_wait_ms == (pattern == 2 ? 97u : (unsigned)gap));
				assert(s.coils.accepted_ms[side] == (pattern == 2 ? 27u : 102u - gap));
				assert(s.coils.accepted_ms[1-side] == 5u * (last + 1) - 13);
			}
			assert(!s.coils.history[side].waiting_ms);
			assert(p->stream.model.valid == (gap < 100));
			for (int i = 0; i < 256; i++) {
				if (gap < 100)
					assert(data[0][i] > 0 && data[1][i] > 0);
				else
					assert(!data[0][i] && !data[1][i] && !data[2][i] && !data[3][i]);
			}
		}
	// 3 ms of work. The first readings expire before callback end.
	for (int missing = 0; missing < 3; missing++) {
		struct paired_replay s = {0};
		struct arrivals a = {.time = {9800, 10300}};
		a.batch[0] = (struct paired_batch){.vi = {v[0]}, .cps = {cps[0]},
			.vt = {5000}, .ct = {5200}, .nv = 1, .nc = 1};
		a.batch[1] = (struct paired_batch){.vi = {v[1]}, .cps = {cps[1]},
			.vt = {10000}, .ct = {10200}, .nv = missing != 1, .nc = missing != 2};
		activate(p);
		memset(data, 0, sizeof data);
		for (int i = 0; i < 256; i++)
			data[0][i] = .05f;
		done = 9800;
		assert(paired_render(p, 256, &s, bank, scale, tables, poll_test, &a, staggered) == !missing);
		assert(a.calls == 6);
		if (!missing)
			assert(p->thermal_ticks == 10 && s.supply.next == 2 && data[0][230] > 0);
		else
			for (int i = 0; i < 256; i++)
				assert(!data[0][i]);
	}
	// Losing the render state or the session during a callback must silence the block.
	for (int reset = 0; reset < 2; reset++) {
		struct paired_heat m = {.epoch = HEAT_FIRST};
		struct paired_replay s = {.opened_us = 1};
		activate(p);
		assert(paired_restore_heat(&m, p, &s));
		if (reset)
			activate(p); // Discarded heat before the first callback.
		done = 5500;
		struct arrivals a = {.time = {done, done}, .interrupt = &m};
		a.batch[0] = (struct paired_batch){.vi = {v[0]}, .cps = {cps[0]},
			.vt = {vt[0]}, .ct = {ct[0]}, .nv = 1, .nc = 1};
		for (int i = 0; i < 256; i++)
			data[0][i] = .05f;
		assert(!paired_render(p, 256, &s, bank, scale, tables, poll_test, &a, finish));
		assert(a.calls == (reset ? 0 : 2) && !paired_fresh(&s, done) && !m.epoch);
		for (int i = 0; i < 256; i++)
			assert(!data[0][i]);
	}
	// Sequence zero and both newest packets are fresh even in the rejected cases.
	for (int stale = 0; stale < 3; stale++) {
		struct paired_replay s = {.opened_us = 5000};
		activate(p);
		memset(data, 0, sizeof data);
		done = 11500;
		struct arrivals a = {.time = {done, done}};
		a.batch[0] = (struct paired_batch){.vi = {v[0], v[1]}, .cps = {cps[0], cps[1]},
			.vt = {stale == 1 ? 5000 : 5001, vt[1]},
			.ct = {stale == 2 ? 4999 : ct[0], ct[1]}, .nv = 2, .nc = 2};
		assert(paired_render(p, 256, &s, bank, scale, tables, poll_test, &a, finish) == !stale);
		assert(paired_fresh(&s, done) == !stale);
		if (stale)
			assert(s.supply.next == UINT64_MAX && !p->thermal_ticks);
	}
	for (int fault = 0; fault <= 9; fault++) {
		struct paired_replay s = {0};
		assert(!paired_fresh(&s, 1));
		activate(p);
		memset(data, 0, sizeof data);
		done = 11100;
		struct arrivals a = {.time = {10800, done}};
		a.batch[0] = (struct paired_batch){.vi = {v[0], v[1]}, .cps = {cps[0]},
			.vt = {vt[0], vt[1]}, .ct = {ct[0]}, .nv = 2, .nc = 1};
		assert(paired_render(p, 256, &s, bank, scale, tables, poll_test, &a, finish));
		assert(p->thermal_ticks == 10 && p->power[0].mean > 0);
		assert(!paired_fresh(&s, 5199));
		assert(paired_fresh(&s, 12699) && !paired_fresh(&s, 12700));
		done = 16200;
		a = (struct arrivals){.time = {16100, done}};
		a.batch[0] = (struct paired_batch){.cps = {cps[1], cps[2]},
			.ct = {ct[1], ct[2]}, .nc = 2};
		assert(paired_render(p, 256, &s, bank, scale, tables, poll_test, &a, finish));
		assert(s.held && p->thermal_ticks == 10 && s.supply.limits[0][0] < s.supply.limits[1][0]);
		assert(paired_fresh(&s, 17499) && !paired_fresh(&s, 17500));
		struct vi_packet pair[] = {v[2], v[3]};
		done = 21700;
		switch (fault) {
		case 1: pair[1].sequence--; break;
		case 2: pair[1].sequence++; break;
		case 3: pair[1].program = NULL; break;
		case 4: done = 27600; break; // VI stale during render, supply still fresh.
		case 5: pair[1].bytes--; break;
		case 6: pair[1].top_cfg1 = 1; break;
		case 7: activate(p); break;
		case 8: done = 21399; break; // Clock went backwards.
		case 9: break; // Wrong quantum.
		}
		for (int i = 0; i < 256; i++)
			data[0][i] = .05f;
		a = (struct arrivals){.time = {21400, done}};
		a.batch[0] = (struct paired_batch){.vi = {pair[0], pair[1]}, .cps = {cps[3]},
			.vt = {vt[2], vt[3]}, .ct = {ct[3]}, .nv = 2, .nc = 1};
		assert(paired_render(p, fault == 9 ? 128 : 256, &s, bank, scale, tables,
				     poll_test, &a, finish) == !fault);
		if (!fault) {
			assert(p->thermal_ticks == 20 && s.supply.next == 4 && data[0][230] > 0);
			continue;
		}
		assert(!p->stream.model.valid && s.supply.next == UINT64_MAX);
		assert(!paired_fresh(&s, 21700));
		for (int c = 0; c < 4; c++)
			for (int i = 0; i < (fault == 9 ? 128 : 256); i++)
				assert(!data[c][i]);
		if (fault == 9)
			assert(data[0][128] == .05f);
		assert(!paired_render(p, 256, &s, bank, scale, tables, poll_test, &a, finish));
	}
}

static void check_coil_packets(struct replay *p)
{
	const struct section bank[6] = {unit, unit, unit, unit, unit, unit};
	const struct pilot_scale s[2] = {
		{32768, 32768, 1000, 1000, 0, 7 << 24, 25 << 6, 4 << 24, 12 << 24},
		{32768, 32768, 1000, 1000, 0, 8 << 24, 30 << 6, 4 << 24, 12 << 24}
	};
	int16_t pcm[480], vi[160];
	for (int j = 0; j < 480; j++)
		pcm[j] = 128;
	for (int j = 0; j < 160; j += 2) {
		vi[j] = 512;
		vi[j + 1] = j < 80 ? 4096 : 4608;
	}
	check_paired(p, bank, s, pcm, vi);
	struct coil_replay state = {0};
	struct coil_packet out;
	for (int n = 0; n < 60; n++) {
		assert(replay_coils(&state, bank, s, n, pcm, 240, vi, sizeof(vi), 0, &out));
		for (int c = 0; c < 2; c++) {
			assert(out.valid[c] == 31);
			assert(out.accepted[c] == (n < 2 ? 0 : n == 2 ? 24 : 31));
		}
		for (int i = 0; i < 5; i++)
			assert(out.tick[i].tick == (unsigned)n * 5 + i);
	}
	assert(fabs(out.tick[4].coil_q22[0] * 0x1p-22 - (25 + 36994.0 / (128 * 7))) < .001);
	assert(fabs(out.tick[4].coil_q22[1] * 0x1p-22 - (30 + 36994.0 / (128 * 8))) < .001);
	for (int bad = 0; bad < 6; bad++) {
		struct coil_replay copy = state;
		if (bad == 5)
			vi[159] = INT16_MAX;
		assert(!replay_coils(&copy, bank, s, bad == 0 ? 59 : bad == 1 ? 61 : 60,
				     pcm, bad == 2 ? 239 : 240, vi, bad == 3 ? 318 : sizeof(vi),
				     bad == 4, &out));
		assert(!out.valid[0] && !out.accepted[1] && !out.tick[4].tick);
		assert(!memcmp(copy.accepted_ms, state.accepted_ms, sizeof copy.accepted_ms));
		vi[159] = 4608;
		assert(!replay_coils(&copy, bank, s, 60, pcm, 240, vi, sizeof(vi), 0, &out));
	}
	for (int n = 60; n < 3400; n++)
		assert(replay_coils(&state, bank, s, n, pcm, 240, vi, sizeof(vi), 0, &out));
	for (int c = 0; c < 2; c++) {
		assert(state.history[c].accepted == 1000);
		assert(state.accepted_ms[c] == 17000 - 13);
	}
}

static void check_conditioning(void)
{
	struct pilot_reference p = {0};
	struct coil_history h = {0};
	const int hot = 105 << 22, cool = 65 << 22;
	assert(condition_coil(&h, &p, true, hot) == 50 << 22);
	assert(!h.waiting_ms && !h.longest_wait_ms);
	p.steady = true;
	assert(condition_coil(&h, &p, false, hot) == 50 << 22);
	assert(h.waiting_ms == 1 && h.longest_wait_ms == 1);
	for (int i = 0; i < 1000; i++)
		assert(condition_coil(&h, &p, true, i % 2 ? hot : cool) == (i % 2 ? hot : cool));
	assert(condition_coil(&h, &p, false, cool) == hot);
	assert(h.waiting_ms == 1);
	p.steady = false;
	assert(condition_coil(&h, &p, true, cool) == hot);
	assert(!h.waiting_ms && h.longest_wait_ms == 1);
	p.steady = true;
	assert(condition_coil(&h, &p, true, cool) == hot - 3 * 268435);
	assert(condition_coil(&h, &p, true, hot) == hot - 2 * 268435);
	for (int i = 0; i < 8100; i++)
		assert(condition_coil(&h, &p, false, 0) == hot - 2 * 268435);
	assert(h.waiting_ms == 8100 && h.longest_wait_ms == 8100);
	assert(condition_coil(&h, &p, true, INT32_MIN) == -(30 << 22));
	assert(!h.waiting_ms && h.longest_wait_ms == 8100);
	h.waiting_ms = UINT32_MAX;
	condition_coil(&h, &p, false, 0);
	assert(h.waiting_ms == UINT32_MAX && h.longest_wait_ms == UINT32_MAX);
	h = (struct coil_history){0};
	assert(condition_coil(&h, &p, true, INT32_MAX) == 200 << 22);
	for (int valid = 1; valid <= 1000; valid += 999) {
		h = (struct coil_history){.temperature = hot, .accepted = valid, .cooling = true};
		for (int i = 0; i < 500; i++)
			assert(condition_coil(&h, &p, false, cool) == hot);
		assert(condition_coil(&h, &p, true, cool) == hot - 268435);
		assert(condition_coil(&h, &p, true, hot) == hot && !h.cooling);
	}
}

static void check_thermal(struct replay *p)
{
	const uint64_t invalid[] = {0, INT64_MAX, HEAT_BUSY, HEAT_FIRST};
	for (unsigned i = 0; i < sizeof invalid / sizeof *invalid; i++) {
		struct paired_heat saved = {.epoch = HEAT_FIRST};
		struct paired_replay s = {.opened_us = invalid[i]};
		activate(p);
		assert(!paired_restore_heat(&saved, p, &s) && !saved.epoch);
	}
	// A late close must not replace the current player's thermal state.
	for (int fault = 0; fault < 6; fault++) {
		struct paired_heat m = {.epoch = HEAT_FIRST};
		struct paired_replay a = {.opened_us = 1}, b = {.opened_us = 5};
		activate(p);
		assert(paired_restore_heat(&m, p, &a));
		p->started = true;
		p->source = PACKET_POWER;
		p->thermal_ticks = 5;
		p->packet_gain = 1;
		a.received = a.supply.checked = a.supply.received = 3;
		a.supply.next = 1;
		struct replay prior = *p;
		if (fault == 0) {
			assert(!paired_save_heat(&m, p, &a, 2));
			assert(!paired_save_heat(&m, p, &a, 4));
		} else if (fault == 1) {
			assert(!paired_save_heat(&m, p, &a, HEAT_BUSY));
		} else if (fault == 2) {
			atomic_store(&m.epoch, HEAT_BUSY); // Copier exited before publication.
		} else if (fault == 3) {
			assert(paired_save_heat(&m, p, &a, 4));
			activate(p);
			assert(paired_restore_heat(&m, p, &b));
			assert(!paired_save_heat(&m, &prior, &a, 6));
			assert(!paired_active(&b));
		} else if (fault == 4) {
			assert(paired_save_heat(&m, p, &a, 4));
			m.unrecovered_ms = PILOT_MISS_LIMIT_MS;
		} // Otherwise the first player disappeared without closing.
		struct paired_replay replacement = {.opened_us = 7};
		activate(p);
		assert(!paired_restore_heat(&m, p, &replacement));
		assert(!m.epoch && !p->stream.model.valid && !paired_active(&a));
	}
	// Every possible phase of the delayed heating ring must survive a new tick zero.
	for (unsigned n = 1; n <= 121; n++) {
		activate(p);
		struct paired_heat saved = {.epoch = HEAT_FIRST};
		struct paired_replay session = {.opened_us = 1};
		assert(paired_restore_heat(&saved, p, &session));
		p->started = true;
		p->source = PACKET_POWER;
		p->thermal_ticks = n;
		p->packet_gain = .75;
		session.received = session.supply.received = session.supply.checked = 2;
		session.supply.next = 1;
		struct thermal_channel linear = {0};
		for (unsigned j = 0; j < n; j++)
			thermal_request(&linear, j, 4000 * (j + 1), 91 << 22);
		p->heat[1][1] = linear;
		assert(paired_save_heat(&saved, p, &session, 3));
		activate(p);
		session = (struct paired_replay){.opened_us = 4};
		assert(paired_restore_heat(&saved, p, &session) && p->thermal == .75);
		for (unsigned j = 0; j < 242; j++)
			assert(thermal_request(&linear, (n + j) % 121, 10000, 88 << 22) ==
			       thermal_request(&p->heat[1][1], j % 121, 10000, 88 << 22));
		activate(p);
		session = (struct paired_replay){.opened_us = 5};
		assert(!paired_restore_heat(&saved, p, &session));
	}
	// Same two controller inputs as test_emulated_thermal_requests.
	struct thermal_channel h[2] = {0};
	for (int t = 0; t <= 1200; t++) {
		int32_t l = thermal_request(&h[0], t % 121, t >= 500 ? 4193744 : 0,
					    (t ? 85 : 50) << 22);
		int32_t r = thermal_request(&h[1], t % 121, 0,
					    (!t ? 50 : t < 1000 ? 97 : 78) << 22);
		if (t == 500) assert(l == -100663296 && r == -69134857);
		if (t == 620) assert(l == -49596729);
		if (t == 621) assert(l == -28499379);
		if (t == 999) assert(r == -89217443);
		if (t == 1000) assert(r == -46236120);
		if (t == 1200) assert(r == 0);
	}
	activate(p);
	struct thermal_input input = {.coil_q22 = {50 << 22, 50 << 22}};
	for (int j = 0; j < 48; j++) {
		p->stream.output[0][j] = .01;
		p->stream.output[1][j] = -.02;
	}
	assert(reserve(p, &input) && p->thermal == 1);
	double base = p->pending[0][0];
	input.tick++;
	input.watts_q23[1] = INT32_MAX;
	assert(reserve(p, &input));
	double end = pow(10, -12.0 / 20);
	assert(fabs(p->thermal - end) < 1e-12 && p->gain == 1);
	for (int j = 0; j < 48; j++) {
		assert(fabs(p->pending[0][j] / base - (1 + (end - 1) * (j + 1) / 48)) < 1e-12);
		assert(p->pending[1][j] == -2 * p->pending[0][j]);
	}

	struct thermal_input trace[N / 48] = {0};
	for (unsigned t = 0; t < N / 48; t++)
		trace[t] = (struct thermal_input){.tick = t, .coil_q22 = {97 << 22, 50 << 22}};
	for (int c = 0; c < 8; c++)
		connect_port(p, c, data[c % 4]);
	for (int bad = 0; bad < 6; bad++) {
		activate(p);
		memset(data, 0, sizeof(data));
		data[0][48] = .125f;
		split_process(p, 193, trace, N / 48);
		assert(p->stream.model.valid && p->thermal_ticks == 4 && data[0][191] > 0);
		struct thermal_input saved = trace[4];
		if (bad == 0) trace[4].tick--;
		if (bad == 1) trace[4].tick++;
		if (bad == 2) trace[4].watts_q23[1] = -1;
		if (bad == 3) trace[4].coil_q22[0] = 201 << 22;
		split_process(p, 48, bad == 4 ? NULL : trace, bad == 4 ? 0 : bad == 5 ? 4 : N / 48);
		assert(!p->stream.model.valid);
		trace[4] = saved;
		split_process(p, N, trace, N / 48);
		for (int j = 0; j < N; j++)
			assert(!data[0][j] && !data[1][j]);
	}
	activate(p);
	data[0][0] = .125f;
	run(p, 1);
	split_process(p, 1, trace, N / 48);
	assert(!p->stream.model.valid);
}

static void check_program_power(void)
{
	// Same full-window detector vectors as test_speaker_thermal.py.
	const int at[] = {100, 500, 1000, 2000};
	const int both[2][4] = {{1370455, 6363469, 11268003, 9884703},
				{1293973, 6008330, 10639138, 9333019}};
	struct power_history full = {0}, tail = {0};
	double samples[48];
	for (int t = 1; t <= 2000; t++) {
		for (int j = 0; j < 48; j++)
			samples[j] = t > 1000 ? 0 : j % 2 ? -.25 : .25;
		power_step(&full, samples);
		memset(samples, 0, 24 * sizeof(double));
		power_step(&tail, samples);
		if (t == 1000)
			assert(fabs(program_watts(&tail, 0) - 5632061 / 2.) < 1678);
		for (int i = 0; i < 4; i++)
			if (t == at[i])
				for (int r = 0; r < 2; r++)
					assert(fabs(program_watts(&full, r) - both[r][i] / 2.) < 1678);
	}
}

static void check_temperature_batches(struct replay *p)
{
	struct coil_input batch[11];
	for (int c = 0; c < 8; c++)
		connect_port(p, c, data[c % 4]);
	activate(p);
	memset(data, 0, sizeof(data));
	split_temperatures(p, 47, NULL, 0);
	assert(p->stream.model.valid && !p->thermal_ticks);
	for (unsigned t = 0; t < 11; t++)
		batch[t] = (struct coil_input){t, {50 << 22, 97 << 22}};
	split_temperatures(p, 1, batch, 1);
	assert(p->stream.model.valid && p->thermal_ticks == 1 && p->thermal < 1);
	split_temperatures(p, 0, batch + 1, 1);
	assert(!p->stream.model.valid);

	for (int bad = 0; bad <= 8; bad++) {
		activate(p);
		for (int i = 0; i < 256; i++) {
			data[0][i] = .08f;
			data[1][i] = -.04f;
		}
		split_temperatures(p, 256, batch, 5);
		assert(p->stream.model.valid && p->thermal_ticks == 5);
		assert(p->power[0].mean > p->power[1].mean && p->power[1].mean > 0);
		struct coil_input last = batch[9];
		if (bad == 1) batch[9].tick--;
		if (bad == 2) batch[9].tick++;
		if (bad == 3) batch[9].coil_q22[1] = -(31 << 22);
		if (bad == 4) batch[9].coil_q22[0] = 201 << 22;
		if (bad == 8)
			run(p, 256);
		else
			split_temperatures(p, 256, bad == 5 ? NULL : batch + 5,
					   bad == 6 ? 4 : bad == 7 ? 6 : 5);
		batch[9] = last;
		if (!bad) {
			assert(p->stream.model.valid && p->thermal_ticks == 10 && data[0][0] > 0);
			continue;
		}
		// Even an invalid last tick must mute the entire pending callback.
		assert(!p->stream.model.valid);
		for (int c = 0; c < 4; c++)
			for (int i = 0; i < 256; i++)
				assert(!data[c][i]);
		split_temperatures(p, 48, batch + p->thermal_ticks, 1);
		assert(!p->stream.model.valid && !data[0][0]);
	}
}

static void check_queued_limits(struct replay *p)
{
	// The last impulse leaves at index 190. Move a supply cut through both
	// mixer buffers, on either side and in either load assignment.
	for (int side = 0; side < 2; side++)
		for (int load = 0; load < 2; load++)
			for (int cut = 96; cut <= 191; cut++) {
				float buf[4][192] = {0};
				double limits[2][2] = {{1, 1}, {1, 1}};
				buf[side][0] = buf[side][47] = .125f;
				buf[1 - side][0] = buf[1 - side][47] = -.0625f;
				activate(p);
				for (int c = 0; c < 8; c++)
					connect_port(p, c, buf[c % 4]);
				run(p, cut);
				limits[side][load] = 1. / 64;
				assert(replay_limits(p, limits));
				limits[side][load] = 1;
				assert(replay_limits(p, limits));
				for (int c = 0; c < 8; c++)
					connect_port(p, c, buf[c % 4] + cut);
				run(p, 192 - cut);
				float peak = buf[side][190];
				assert(p->stream.model.valid && peak > 0);
				assert(peak == -2 * buf[1 - side][190]);
				assert(cut == 191 ? peak > .06f : peak <= 1.f / 64);
			}
}

int main(void)
{
	const LADSPA_Descriptor *d = ladspa_descriptor(0);
	assert(d && !ladspa_descriptor(1));
	const unsigned rates[] = {44100, 96000};
	for (int i = 0; i < 2; i++) {
		LADSPA_Handle muted = d->instantiate(d, rates[i]);
		assert(muted);
		for (int pass = 0; pass < 2; pass++) {
			play(d, muted, 0, -1);
			for (int c = 0; c < 4; c++)
				for (int j = 0; j < N; j++)
					assert(data[c][j] == 0);
		}
		d->cleanup(muted);
	}
	LADSPA_Handle p = d->instantiate(d, 48000);
	assert(p);
	play(d, p, 0, -1);
	assert(fabs(data[1][143] - .125 * (64881.0 / 65536) * pow(10, -6.0 / 20)) < 1e-8);
	assert(data[0][336] > 0 && data[0][336] < .65 && data[1][951] > 0);
	for (int c = 0; c < 4; c++) {
		for (int i = 0; i < N; i++)
			if (i < 143 || c >= 2)
				assert(data[c][i] == 0);
		memcpy(reference[c], data[c], sizeof(reference[c]));
	}
	for (int pad = 1; pad <= 48; pad++) {
		play(d, p, pad, -1);
		for (int c = 0; c < 4; c++)
			assert(!memcmp(reference[c], data[c] + pad, sizeof(reference[c])));
	}
	for (int c = 0; c < 4; c++) {
		play(d, p, 0, c);
		for (int i = 160; i < N; i++)
			assert(!data[0][i] && !data[1][i]);
	}
	check_mixer(p);
	check_lookahead();
	check_tail();
	check_pilot();
	check_estimator();
	check_origin();
	check_coil_packets(p);
	check_conditioning();
	check_thermal(p);
	check_program_power();
	check_temperature_batches(p);
	check_queued_limits(p);
	d->cleanup(p);
}
#endif
