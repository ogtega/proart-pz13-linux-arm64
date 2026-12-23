// SPDX-License-Identifier: MIT
#include <assert.h>
#include "../userspace/pz13-feedback.c"
#include "../userspace/pz13-travel.c"

// Synthetic sections. Equal paths send everything to the low band.
static const struct section identity = {.b0 = 1};
static struct profile p[2];
static struct reading r[2];
static struct model m;
static double in[2][48], out[2][48];

static void start(void)
{
	reset(&m);
	memset(in, 0, sizeof(in));
	for (int c = 0; c < 2; c++) {
		p[c] = (struct profile){identity, identity, identity, identity};
		r[c] = (struct reading){identity, identity, 1, 1};
	}
}

static void silent(void)
{
	for (int c = 0; c < 2; c++)
		for (int i = 0; i < 48; i++)
			assert(out[c][i] == 0);
}

static void reject(void)
{
	memset(out, 1, sizeof(out));
	assert(!render(&m, p, r, in, out));
	silent();
	assert(!m.valid);
}

static const struct reading fixed[2] = {
	{.full = {.b0 = .001, .b1 = .002, .b2 = .001, .a1 = -1.96, .a2 = .964}, .budget = .36},
	{.full = {.b0 = .002, .b1 = .004, .b2 = .002, .a1 = -1.94, .a2 = .948}, .budget = .42}
};

// The sink can scale each sample after limiting. For each output time,
// selecting positive terms alone (or negative alone) gives both extrema.
static void unmute(void)
{
	enum { N = 1500 };
	struct stream s;
	assert(stream_start(&s, fixed));
	double y[N];
	for (int i = 0; i < N; i++) {
		float x[4] = {i < 500 ? .8 : i < 1200 ? .85 * sin(i * .13) : 0};
		assert(stream_frame(&s, x));
		y[i] = x[0];
		if (i == 200)
			assert(y[i] > 0);
	}
	for (int j = 0; j < 2; j++) {
		struct section h = fixed[j].full;
		double impulse[N];
		for (int i = 0; i < N; i++) {
			impulse[i] = i == 0 ? h.b0 : i == 1 ? h.b1 : i == 2 ? h.b2 : 0;
			if (i)
				impulse[i] -= h.a1 * impulse[i - 1];
			if (i > 1)
				impulse[i] -= h.a2 * impulse[i - 2];
			double high = 0, low = 0;
			for (int k = 0; k <= i; k++) {
				double term = y[i - k] * impulse[k];
				high += fmax(0, term);
				low += fmin(0, term);
			}
			assert(high <= fixed[j].budget && low >= -fixed[j].budget);
		}
	}
}

static void stops(void)
{
	struct stream s;
	struct reading loads[2] = {fixed[0], fixed[1]};
	for (int c = 0; c < 4; c++) {
		assert(stream_start(&s, loads));
		double y[2] = {0}, z[2] = {0}, x1 = 0, x2 = 0;
		bool limited = false;
		for (int t = 0; t < 2400; t++) {
			float a = t < 100 ? .01f : t < 500 ? .9f : .85*sin(.06*t);
			float x[4] = {0};
			x[c] = a;
			x[c^1] = -.25f*a;
			assert(stream_frame(&s, x));
			assert(x[c^1] == -.25f*x[c] && x[c^2] == 0 && x[c^3] == 0);
			assert(fabs(x[c]) <= fabs(a) && (t >= 100 || x[c] == a));
			limited |= fabs(x[c]) < .9*fabs(a);
			// Independent direct-form recurrence, then cut at every frame.
			for (int j = 0; j < 2; j++) {
				struct section h = loads[j].full;
				double b = y[j], d = z[j], u = x1, v = x2;
				for (int k = 0; k < 512; k++) {
					double w = k ? 0 : x[c];
					double q = h.b0*w + h.b1*u + h.b2*v - h.a1*b - h.a2*d;
					assert(fabs(q) <= loads[j].budget);
					d = b;
					b = q;
					v = u;
					u = w;
					if (!k) {
						y[j] = b;
						z[j] = d;
					}
				}
			}
			x2 = x1;
			x1 = x[c];
		}
		assert(limited);
	}
	float bad[4] = {1, .1, NAN, .1};
	assert(!stream_frame(&s, bad));
	for (int i = 0; i < 4; i++)
		assert(!bad[i]);
	assert(!stream_frame(&s, bad));
	loads[1].full.a1 = -1.999;
	loads[1].full.a2 = .9991;
	assert(!stream_start(&s, loads));
	assert(!stream_frame(&s, bad));
	loads[1].full = (struct section){0};
	assert(!stream_start(&s, loads));
	loads[1].full = identity;
	loads[1].budget = NAN;
	assert(!stream_start(&s, loads));
}

static void splices(int frames)
{
	// Preserve complete blocks, including after a limiter reset. Exercise
	// both signs and the full decay using a separate direct recurrence.
	struct reading loads[2] = {fixed[0], fixed[1]};
	struct splice s;
	assert(splice_start(&s, loads));
	float blocks[5][4][QUANTUM] = {0};
	float *x[4];
	bool limited = false;
	for (int n = 0; n < 5; n++) {
		if (n == 3)
			assert(splice_start(&s, loads));
		for (int c = 0; c < 4; c++)
			x[c] = blocks[n][c];
		for (int i = 0; i < frames; i++) {
			x[0][i] = n == 0 ? .01 : n == 4 ? 0 : .9 * cos(.09*i+n);
			x[3][i] = -.5f * x[0][i];
		}
		float first = x[0][0] * s.gain;
		assert(splice_block(&s, x, frames));
		assert(x[0][0] == first);
		limited |= s.gain < .9;
		for (int i = 0; i < frames; i++) {
			assert(x[3][i] == -.5f * x[0][i] && !x[1][i] && !x[2][i]);
			if (!n)
				assert(x[0][i] == .01f);
		}
	}
	assert(limited);
	enum { N = 5 * QUANTUM };
	for (int m = 0; m < 2; m++) {
		struct section h = loads[m].full;
		double impulse[N] = {h.b0, h.b1, h.b2};
		for (int i = 1; i < N; i++)
			impulse[i] -= h.a1*impulse[i-1] + (i > 1 ? h.a2*impulse[i-2] : 0);
		// At each offset, independently choose the worst possible block
		// for every position in the history, including repeats and gaps.
		for (int phase = 0; phase < frames; phase++) {
			double hi = 0, lo = 0;
			for (int end = phase; end < N; end += frames) {
				double high = 0, low = 0;
				for (int n = 0; n < 5; n++) {
					double pos = 0, neg = 0;
					for (int j = 0; j < frames && j <= end; j++) {
						double y = blocks[n][0][j] * impulse[end-j];
						pos += fmax(0, y);
						neg += fmin(0, y);
					}
					high = fmax(high, pos);
					low = fmin(low, neg);
				}
				hi += high;
				lo += low;
			}
			assert(hi <= loads[m].budget && lo >= -loads[m].budget);
		}
	}
	x[2][frames - 1] = NAN;
	x[0][1] = .1;
	assert(!splice_block(&s, x, frames) && !splice_block(&s, x, frames));
	assert(!x[0][1] && !x[2][frames - 1]);
	assert(splice_start(&s, loads));
	x[3][0] = .902f;
	assert(!splice_block(&s, x, frames) && !x[3][0]);
	assert(splice_start(&s, loads));
	assert(!splice_block(&s, x, frames - 1));
	loads[0].budget = 1e-9;
	assert(!splice_start(&s, loads));
	loads[0] = fixed[0];
	loads[1].full = identity;
	assert(!splice_start(&s, loads));
}

static void recovery(void)
{
	struct recovery s = { .gain = 1 };
	float x[4] = { .1f, 0, -.125f, 0 };
	assert(recovery_frame(&s, x, .125) && s.gain == 1);

	// Right burst, constant left reference. Measure the first 10 ms after it.
	double energy = 0;
	for (int i = 0; i < 3456 + 480; i++) {
		double w = i < 3456 ? sin(acos(-1) * i / 3456) : 0;
		float f[4] = { .1f, 0, .45 * w * w * sin(2 * acos(-1) * i / 72), 0 };
		assert(recovery_frame(&s, f, .125));
		assert(fabs(f[2]) <= .125 && f[1] == 0 && f[3] == 0);
		if (i >= 3456)
			energy += f[0] * f[0];
	}
	assert(energy > .8 * 480 * .01);

	// No gain recovery between the alternating peaks of a 20 Hz tone.
	s = (struct recovery){ .gain = 1 };
	for (int i = 0; i < 48000; i++) {
		float f[4] = { .5 * cos(acos(-1) * i / 1200), .125f, 0, 0 };
		assert(recovery_frame(&s, f, .125));
		assert(fabs(f[0]) <= .125 && f[1] == .03125f);
	}
	for (int i = 0; i < 14400; i++) {
		float quiet[4] = { 0 };
		assert(recovery_frame(&s, quiet, .125));
	}
	assert(s.gain > .99 && s.gain <= 1);
	// A peak can move between samples as the phase changes.
	s = (struct recovery){ .gain = 1 };
	for (int i = 0; i < 12000; i++) {
		float f[4] = { sin(2 * acos(-1) * i * 1333 / 48000 + .345) };
		assert(recovery_frame(&s, f, .125));
		if (i > 18)
			assert(s.gain >= .125 && s.gain <= .125 * 1.005);
	}
	x[3] = NAN;
	assert(!recovery_frame(&s, x, .125));
	for (int i = 0; i < 4; i++)
		assert(x[i] == 0);
	assert(!recovery_frame(&s, x, 0));
}

static void bursts(void)
{
	struct recovery s = { .gain = 1 };
	float x[PIECE][4] = {{0}};
	x[0][0] = 5000.f / 32768;
	assert(burst_block(&s, x, 4200, 800) && x[0][0] == 5000.f / 32768);
	for (int n = 0; n < 256; n++) {
		for (int i = 0; i < PIECE; i++) {
			x[i][0] = .9 * cos(.031 * (n*PIECE+i));
			x[i][1] = -.5f * x[i][0];
			x[i][3] = i == n % PIECE ? -.89f : .1f;
		}
		assert(burst_block(&s, x, 4200, 800));
		int used = 0;
		for (int i = 0; i < PIECE; i++) {
			assert(x[i][1] == -.5f * x[i][0] && x[i][2] == 0);
			double peak = fmax(fabs(x[i][0]), fabs(x[i][3]));
			used += fmax(0, ceil(32768 * peak) - 4200);
		}
		assert(used <= 800);
	}
	x[PIECE-1][2] = NAN;
	assert(!burst_block(&s, x, 4200, 800));
	for (int i = 0; i < PIECE; i++)
		for (int c = 0; c < 4; c++)
			assert(!x[i][c]);
	assert(!burst_block(&s, x, 32767, 1));
	assert(!burst_block(&s, x, -1, 0));
	assert(!burst_block(&s, x, 1, -1));
}

static void linked_gain(void)
{
	// The other channel's high band forces a cut that also covers
	// the alternate low-band load. Remove the high band mid-stream.
	for (int c = 0; c < 2; c++) {
		start();
		m.unmapped = true;
		p[1-c].other.b0 = -1;
		r[1-c].motion.b0 = 4;
		r[c].ceiling = .36;
		for (int t = 0; t < 420; t++) {
			for (int i = 0; i < 48; i++) {
				in[c][i] = .5;
				in[1-c][i] = t < 10 ? .9 : 0;
			}
			assert(render(&m, p, r, in, out));
			if (t <= 10)
				assert(m.bass == 1 && fabs(m.amplitude - .4) < 1e-8);
			else
				assert(fabs(m.bass - .4995) < 1e-7);
			for (int i = 0; i < 48; i++) {
				assert(fabs(out[c][i]) <= .25 && fabs(out[1-c][i]) <= .36);
				if (t > 0 && t <= 10)
					assert(fabs(out[c][i] - .2) < 1e-8);
			}
		}
		assert(m.amplitude > .999 && out[c][47] > .249);
	}
}

static void streaming_split(void)
{
	struct split_stream s;
	float expected[2][48 * 80 + 47] = {0};
	start();
	m.unmapped = true;
	r[1].budget = .125;
	split_start(&s, p, r);
	for (int t = 0; t < 80; t++) {
		for (int i = 0; i < 48; i++) {
			in[0][i] = t < 76 ? (float)(.6 * cos((48*t+i)*.07)) : 0;
			in[1][i] = t < 76 ? (float)(.1 * sin((48*t+i)*.13)) : 0;
		}
		assert(render(&m, p, r, in, out));
		for (int i = 0; i < 48; i++) {
			float x[2] = {in[0][i], in[1][i]};
			assert(split_frame(&s, x));
			for (int c = 0; c < 2; c++) {
				expected[c][48*t+i+47] = out[c][i];
				assert(x[c] == expected[c][48*t+i]);
			}
		}
		if (t == 2) {
			assert(expected[0][95] != 0 && s.model.bass < 1);
			struct split_stream broken = s;
			float x[2] = {.5, NAN};
			assert(!split_frame(&broken, x) && !x[0] && !x[1]);
			assert(!split_frame(&broken, x) && !x[0] && !x[1]);
		}
	}
	r[1].budget = 0;
	split_start(&s, p, r);
	float x[2] = {0};
	for (int i = 0; i < 47; i++)
		assert(split_frame(&s, x) && !x[0] && !x[1]);
	assert(!split_frame(&s, x) && !x[0] && !x[1]);
}

static void mute_split(void)
{
	struct split_stream s;
	start();
	for (int c = 0; c < 2; c++) {
		p[c].hp.a1 = -.5;
		r[c].full.a1 = -.5;
	}
	for (int side = 0; side < 2; side++) {
		for (int phase = 0; phase < 48; phase++) {
			split_start(&s, p, r);
			for (int i = 0; i < 192 + phase; i++) {
				float x[2] = {.125f, .125f};
				assert(split_frame(&s, x));
			}
			double prior = s.model.side[side].prediction[0].full.u;
			assert(prior > 0);
			split_mute(&s, side == 0, side == 1);
			assert(s.model.side[side].prediction[0].full.u == prior);
			float x[2] = {.25f, .25f};
			x[1-side] = .125f;
			assert(split_frame(&s, x) && x[side] == 0 && x[1-side] == .25f);
			split_mute(&s, false, false);
			for (int i = 0; i < 400; i++) {
				x[side] = i < 48 ? 0 : -.125f;
				x[1-side] = .125f;
				split_mute(&s, false, false);
				assert(split_frame(&s, x) && x[1-side] == .25f);
				if (i < 48 + 95)
					assert(x[side] == 0);
				else if (i == 48 + 95)
					assert(x[side] < 0 && x[side] > -.03f);
				else if (i == 399)
					assert(x[side] == -.25f);
			}
		}
	}
	for (int i = 0; i < 1024; i++) {
		split_mute(&s, true, true);
		float x[2] = {1, -1};
		assert(split_frame(&s, x) && !x[0] && !x[1]);
	}
	assert(fabs(s.model.side[0].prediction[0].full.u) < 1e-100);
	float x[2] = {NAN, 0};
	assert(!split_frame(&s, x));
	split_mute(&s, false, false);
	split_mute(&s, true, true);
	assert(!split_frame(&s, x) && !x[0] && !x[1]);
}

static void mute_eq(void)
{
	struct split_stream s;
	struct section eq[SPEAKER_BANDS];
	start();
	for (int i = 0; i < SPEAKER_BANDS; i++)
		eq[i] = identity;
	eq[SPEAKER_BANDS-1].a1 = -.99;
	for (int side = 0; side < 2; side++) {
		split_start(&s, p, r);
		for (int i = 0; i < 1024; i++) {
			bool mute = i == 256;
			split_mute(&s, !side && mute, side && mute);
			float x[2] = {.001f, .001f};
			x[side] = i <= 256 ? .005f : 0;
			assert(split_equalize(&s, eq, .5, x));
			if (i >= 256)
				assert(x[side] == 0);
			assert(split_frame(&s, x));
			if (i >= 256)
				assert(x[side] == 0 && x[1-side] > .03f);
		}
	}
	float x[2] = {.5f, INFINITY};
	split_mute(&s, false, true);
	assert(!split_equalize(&s, eq, .5, x) && !x[0] && !x[1]);
	assert(!split_frame(&s, x));
	split_start(&s, p, r);
	assert(!split_equalize(&s, eq, 1.1, x) && !s.model.valid);
}

static void bass_first(void)
{
	start();
	p[1].other.b0 = -1;
	r[1].ceiling = .125;
	struct split_stream s;
	split_start(&s, p, r);
	s.model.bass_first = true;
	for (int i = 0; i < 480; i++) {
		float x[2] = {i < 96 ? -.5f : 0, .0625f};
		assert(split_frame(&s, x));
		if (i >= 95) {
			assert(x[0] == (i < 191 ? -.125f : 0));
			assert(x[1] == .0625f);
		}
	}
	// A high-only peak must still engage the shared ceiling.
	split_start(&s, p, r);
	s.model.bass_first = true;
	for (int i = 0; i < 192; i++) {
		float x[2] = {.0625f, .5f};
		assert(split_frame(&s, x));
		if (i >= 95)
			assert(x[0] == .015625f && x[1] == .125f && s.model.bass == 1);
	}
	// The split alone may exceed the limit while the sum fits.
	p[0].other.b0 = 7;
	p[1].other = identity;
	split_start(&s, p, r);
	s.model.bass_first = true;
	for (int i = 0; i < 192; i++) {
		float x[2] = {.125f, 0};
		assert(split_frame(&s, x));
		if (i >= 95)
			assert(x[0] == .125f && s.model.bass == 1);
	}
	// Changing the linked bass gain can break cancellation on the other side.
	for (int i = 0; i < 960; i++) {
		float x[2] = {.125f, .5f};
		assert(split_frame(&s, x));
		assert(fabsf(x[0]) <= .125f && fabsf(x[1]) <= .125f);
	}
	assert(s.model.bass < .26 && s.model.amplitude < .51);
}

static void supply_recovery(void)
{
	// Synthetic block peaks reproduce the limiting channel of the DJ
	// replay. Check the factory gain after the eight-block maximum.
	const double peaks[] = {.813375, .567263, .481508, .325369};
	const int elapsed[] = {0, 5, 10, 20, 40, 80};
	const double reduction[2][6] = {
		{2.7645, 2.4308, 2.1424, 1.6739, 1.0387, .4145},
		{8.2865, 7.2785, 6.1625, 4.5453, 2.6387, .9958},
	};
	for (int low = 0; low <= 1; low++) {
		start();
		m.passive = m.unmapped = true;
		for (int c = 0; c < 2; c++) {
			p[c].other.b0 = -1;
			r[c].full = (struct section){.001, .002, .001, 0, 0};
			r[c].ceiling = low ? .313305 : .591649;
		}
		in[1][47] = .05;
		for (int t = 0; t <= 87; t++) {
			in[0][0] = t < 4 ? peaks[t] : 0;
			assert(render(&m, p, r, in, out));
			assert(m.bass == 1);
			if (t < 7)
				assert(fabs(20*log10(m.amplitude) + reduction[low][0]) < .001);
			for (int i = 0; i < 6; i++) {
				if (t != 7 + elapsed[i])
					continue;
				assert(fabs(20*log10(m.amplitude) + reduction[low][i]) < .001);
				assert(fabs(20*log10(out[1][47]/.05) + reduction[low][i]) < .001);
			}
		}
	}
}

static void aligned_supplies(void)
{
	// Synthetic 3 V and 4 V readings give bounds of 0.25 and 0.5.
	struct supply_table table = {0};
	for (int j = 0; j < 13; j++)
		table.volts[j] = 2.5 + j * .25;
	for (int i = 0; i < 14; i++) {
		table.degrees[i] = -30 + i * 15;
		for (int j = 0; j < 13; j++)
			table.dbfs[i][j] = table.volts[j] < 4 ? -12.04 : -6.02;
	}
	for (int side = 0; side < 2; side++) {
		uint32_t raw[960];
		for (int i = 0; i < 960; i++)
			raw[i] = (434u << 10) | (i / 480 == side && i % 480 >= 240 ? 558 : 744);
		double windows[20][2];
		assert(supply_windows(&table, raw, sizeof(raw), windows));
		for (int loud = 0; loud < 2; loud++) {
			struct split_stream s;
			start();
			split_start(&s, p, r);
			for (int i = 0; i < 960; i++) {
				if (i % 48 == 0) {
					double limits[2][2];
					for (int c = 0; c < 2; c++)
						limits[c][0] = limits[c][1] =
							floor(32768 * pow(10, windows[i/48][c] / 20)) / 32768;
					assert(split_limits(&s, limits));
				}
				float x[2];
				x[loud] = .375f;
				x[1-loud] = -.125f;
				assert(split_frame(&s, x));
				if (i >= 192) {
					assert(fabs(x[loud] + 3 * x[1-loud]) < 1e-6);
					if (loud != side || i < 480)
						assert(x[loud] == .375f);
					else
						assert(x[loud] > .24f && x[loud] < .251f);
				}
			}
		}
	}
}

static void separate_supplies(void)
{
	start();
	r[0].ceiling = .5;
	for (int side = 0; side < 2; side++)
		for (int load = 0; load < 2; load++) {
			struct split_stream s;
			split_start(&s, p, r);
			double limits[2][2] = {{1, 1}, {1, 1}};
			limits[side][load] = .125;
			for (int i = 0; i < 480; i++) {
				if (i == 211 || i == 305) {
					if (i == 305)
						limits[side][load] = .03125;
					assert(split_limits(&s, limits));
				}
				float x[2];
				x[side] = -.0625f;
				x[1-side] = .375f;
				assert(split_frame(&s, x));
				if (i >= 211) {
					double gain = i < 305 ? 1 : .5;
					assert(fabs(x[side] + .0625 * gain) < 1e-7);
					assert(fabs(x[1-side] - .375 * gain) < 1e-7);
				}
			}
			limits[side][load] = NAN;
			assert(!split_limits(&s, limits) && !split_limit(&s, 1));
			float x[2] = {1, 1};
			assert(!split_frame(&s, x) && !x[0] && !x[1]);
		}

	// One low sensor block at the end of the eight-block peak hold.
	// The stereo gain must recover gradually after the supply returns.
	start();
	m.unmapped = true;
	for (int c = 0; c < 2; c++)
		p[c].other.b0 = -1;
	for (int t = 0; t <= 47; t++) {
		in[0][0] = t == 0 ? .813375 : 0;
		r[0].ceiling = t == 7 ? .313306 : .5936;
		const double swapped[] = {.7, .7};
		assert(render_block(&m, p, r, swapped, in, out));
		if (t == 7 || t == 47)
			assert(fabs(20*log10(m.amplitude) + (t == 7 ? 8.2864 : 2.548)) < .001);
	}
	const double missing[] = {1, NAN};
	assert(!render_block(&m, p, r, missing, in, out));
	silent();
}

static void supply_drop(void)
{
	start();
	r[0].full.a1 = -.25;
	r[1].full.a1 = -.5;
	r[1].ceiling = .5;
	for (int phase = 0; phase < 48; phase++) {
		struct split_stream s;
		split_start(&s, p, r);
		double history[2][2] = {0};
		int cut = 240 + phase;
		for (int i = 0; i < 480; i++) {
			if (i == cut)
				assert(split_limit(&s, .0625));
			if (i == cut + 96) {
				assert(split_limit(&s, 1));
				assert(s.loads[0].ceiling == .5 && s.loads[1].ceiling == .5);
			}
			float x[2] = {.375f, -.1875f};
			assert(split_frame(&s, x));
			if (i >= cut && i < cut + 96)
				assert(x[0] > 0 && x[0] <= .0625f && x[1] == -.5f * x[0]);
			for (int c = 0; c < 2; c++)
				for (int j = 0; j < 2; j++) {
					double a = r[c ^ j].full.a1;
					history[c][j] = -a * (history[c][j] + x[c]);
					assert(s.emitted[c][j].full.u == history[c][j]);
				}
		}
		assert(!split_limit(&s, NAN) && !split_limit(&s, 1));
		float x[2] = {1, 1};
		assert(!split_frame(&s, x) && !x[0] && !x[1]);
	}
}

// Measurement reference only. A factory gain floor can exceed the requested
// travel budget. Keep this state and output separate from the guarded replay.
struct reference {
	struct model m;
	struct delay motion[2];
	double rise[24], carry[2][24], floor;
};

static bool reference_start(struct reference *s, double floor)
{
	*s = (struct reference){.floor = floor};
	if (!(floor >= 0 && floor <= 1))
		return false;
	reset(&s->m);
	for (int i = 0; i < 24; i++) {
		double w = sin(3.141592653589793 * (i + .5) / 48);
		s->rise[i] = round(65536 * w * w) / 65536;
	}
	return true;
}

static bool reference_block(struct reference *s, const struct profile p[2],
			    const struct reading r[2], const double in[2][48],
			    double out[2][48])
{
	struct model *m = &s->m;
	struct bands now[2];
	double request = 1, amp = 1;
	if (!m->valid)
		goto reject;
	m->valid = false;
	m->prior_amp = m->amplitude;
	for (int c = 0; c < 2; c++) {
		struct channel *ch = &m->side[c];
		if (!band_input(ch, p[c], r[c], in[c], &now[c]))
			goto reject;

		// Predict the next 24 samples from the falling and rising halves
		// separately. Only the previous block will actually be committed.
		struct delay past = s->motion[c], added = {0};
		for (int i = 0; i < 24; i++) {
			step(&past, r[c].motion, s->carry[c][i]);
			step(&added, r[c].motion, ch->prev.low[2*i] * s->rise[i]);
		}
		for (int i = 0; i < 24; i++) {
			double a = step(&past, r[c].motion, 0);
			double b = step(&added, r[c].motion, now[c].low[2*i]);
			if (!isfinite(a) || !isfinite(b))
				goto reject;
			if (b != 0)
				request = fmin(request, (r[c].budget - (b > 0 ? a : -a)) / fabs(b));
		}
	}

	double bass = bass_gain(m, fmax(s->floor, request));
	for (int c = 0; c < 2; c++) {
		struct channel *ch = &m->side[c];
		double peak = held_peak(ch, &now[c], bass, m->tick);
		ch->gain = smooth(ch->gain, peak > r[c].ceiling ? r[c].ceiling / peak : 1);
		amp = fmin(amp, ch->gain);
	}

	for (int c = 0; c < 2; c++) {
		struct bands *prev = &m->side[c].prev;
		for (int i = 0; i < 24; i++) {
			double x = s->carry[c][i] + bass * amp * prev->low[2*i] * s->rise[i];
			if (!isfinite(step(&s->motion[c], r[c].motion, x)))
				goto reject;
			s->carry[c][i] = bass * amp * now[c].low[2*i] * (1 - s->rise[i]);
		}
		for (int i = 0; i < 48; i++) {
			out[c][i] = overlap(m, &m->side[c], i, bass, amp);
			if (!isfinite(out[c][i]))
				goto reject;
		}
		*prev = now[c];
	}
	m->bass = bass;
	m->amplitude = amp;
	m->tick = (m->tick + 1) % 24;
	m->valid = true;
	return true;
reject:
	memset(out, 0, 2 * 48 * sizeof(double));
	return false;
}

static void comparison(void)
{
	struct reference ref;
	start();
	assert(!reference_start(&ref, NAN));
	assert(!reference_block(&ref, p, r, in, out));
	silent();
	assert(reference_start(&ref, .25));
	// A shared bass floor can preserve more bass than one load permits.
	r[0].budget = .125;
	p[1].other.b0 = -1;
	for (int i = 0; i < 48; i++) {
		in[0][i] = .75;
		in[1][i] = .25;
	}
	for (int t = 0; t < 30; t++) {
		assert(reference_block(&ref, p, r, in, out));
		if (!t)
			silent();
		else
			assert(out[0][0] == .1875 && out[1][0] == .25);
		assert(render(&m, p, r, in, out));
		assert(fabs(out[0][0]) <= r[0].budget);
		if (t)
			assert(fabs(out[1][0] - .25) < 1e-12);
	}
	// A falling supply must constrain even the old half of the overlap.
	r[1].ceiling = .125;
	assert(reference_block(&ref, p, r, in, out));
	assert(ref.m.amplitude == .5 && out[1][0] > .24);
	assert(render(&m, p, r, in, out));
	assert(out[1][0] <= .125);
	memset(in, 0, sizeof(in));
	r[1].ceiling = 1;
	for (int i = 0; i < 7; i++) {
		assert(reference_block(&ref, p, r, in, out));
		assert(ref.m.bass == .25);
	}
	assert(reference_block(&ref, p, r, in, out));
	assert(ref.m.bass > .26 && ref.m.bass < .27);
	in[1][47] = NAN;
	assert(!reference_block(&ref, p, r, in, out));
	silent();
	in[1][47] = 0;
	assert(!reference_block(&ref, p, r, in, out));
	silent();
}

static void stop_budget(void)
{
	// Only the alternate load resonates. Cut after each sample of a burst.
	start();
	m.unmapped = true;
	p[0].other.b0 = -1;
	r[1] = fixed[0];
	r[1].ceiling = 1;
	r[1].budget = .35;
	double a = 0, b = 0, x = 0, y = 0, peak = 0;
	for (int t = 0; t < 50; t++) {
		for (int i = 0; i < 48; i++)
			in[0][i] = t < 45 ? .85 * sin(.085 * (48*t+i)) : 0;
		assert(render(&m, p, r, in, out));
		for (int i = 0; i < 48; i++) {
			double u = a, v = b, z = x, w = y;
			for (int k = 0; k < 256; k++) {
				double sample = k ? 0 : round(32768 * (float)out[0][i]) / 32768;
				double next = .001 * (sample + 2*z + w) + 1.96*u - .964*v;
				peak = fmax(peak, fabs(next));
				v = u;
				u = next;
				w = z;
				z = sample;
				if (!k) {
					a = u;
					b = v;
					x = z;
					y = w;
				}
			}
		}
	}
	assert(peak <= r[1].budget && peak > .95 * r[1].budget);
	// Carried motion alone can cross the limit after a quiet first output.
	start();
	r[0].full = (struct section){.b0 = 1, .a1 = -1.999, .a2 = .9991};
	m.side[0].prediction[0].full.v = .1;
	reject();
}

static void damped_stop(void)
{
	// Compare the analytic peak with an independent time sweep over a half cycle.
	for (int i = -3; i <= 3; i++)
		for (int j = -3; j <= 3; j++) {
			double peak = 0;
			for (int n = 0; n <= 4096; n++) {
				double t = 3.141592653589793 * n / 4096;
				double x = i * cos(t) + (j + .6 * i) / .8 * sin(t);
				peak = fmax(peak, fabs(x) * exp(-.75 * t));
			}
			double exact = coast((struct delay){i, j / 2.}, 4, .6);
			assert(exact >= peak - 1e-12 && exact - peak < 1e-6);
		}
	start();
	m.damping = .08;
	reject();
	for (int c = 0; c < 2; c++) {
		r[c] = fixed[c];
		r[c].ceiling = 1;
	}
	for (int i = 0; i < 3; i++) {
		reset(&m);
		m.passive = true;
		m.damping = (double[]){NAN, -.1, .5}[i];
		reject();
	}
}

static void passive_stop(double damping)
{
	start();
	m.passive = true;
	reject(); // Identity is not a displacement model.
	start();
	m.passive = m.unmapped = true;
	m.damping = damping;
	for (int c = 0; c < 2; c++) {
		r[c] = fixed[c];
		r[c].ceiling = 1;
		p[c].other.b0 = -1; // Isolate the full-rate check.
	}
	double d[2] = {0}, w[2] = {0}, peak = 0;
	for (int t = 0; t < 80; t++) {
		// Change damping without changing mass or stiffness.
		double scale = t % 2 ? .99 : 1;
		struct section h = fixed[0].full;
		r[0].full = (struct section){scale * h.b0, scale * h.b1, scale * h.b2,
		                            scale * h.a1, scale * (1 + h.a2) - 1};
		for (int i = 0; i < 48; i++)
			in[0][i] = t < 60 ? .85 * sin(.10 * (48 * t + i)) : 0;
		assert(render(&m, p, r, in, out));
		for (int j = 0; j < 2; j++) {
			struct section h = r[j].full;
			double rho = sqrt((1 - h.a1 + h.a2) / (1 + h.a1 + h.a2));
			for (int i = 0; i < 48; i++) {
				double sample = round(32768 * (float)out[0][i]) / 32768;
				double end = ((1 - h.a1 - h.a2) * d[j] + (1 - h.a1 + h.a2) * w[j]) / 2
					+ 2 * h.b0 * sample;
				w[j] = end - d[j] - w[j];
				d[j] = end;
				assert(fabs(end + w[j]) <= r[j].budget);
				double extent = coast((struct delay){end, w[j]}, rho * rho, damping);
				assert(extent <= r[j].budget);
				peak = fmax(peak, hypot(end, rho * w[j]) / r[j].budget);
			}
		}
	}
	assert(damping ? peak > 1.01 : peak > .99 && peak <= 1);
	m.side[0].prediction[1].full.v = .1; // At rest position with excess speed.
	reject();
}

static void passive_split(void)
{
	for (int high = 0; high <= 1; high++) {
		for (int limited = 0; limited <= 1; limited++) {
			start();
			m.passive = m.unmapped = true;
			p[1-high].other.b0 = -1;
			double ceiling = limited ? .45 : 1;
			for (int c = 0; c < 2; c++) {
				r[c] = fixed[c];
				r[c].ceiling = ceiling;
			}
			for (int t = 0; t <= 100; t++) {
				for (int i = 0; i < 48; i++) {
					in[0][i] = .85 * sin(.10 * (48*t + i));
					in[1][i] = .03;
				}
				assert(render(&m, p, r, in, out));
				for (int i = 0; i < 48; i++)
					assert(fabs(out[0][i]) <= ceiling);
			}
			if (high) {
				// A bass cut cannot help a high-only overload.
				assert(m.bass == 1 && m.amplitude < .4);
			} else {
				double supply = fmin(1, ceiling / .85);
				assert(m.bass < .6 && m.nominal_bass == 1);
				assert(fabs(out[1][47] - .03 * supply) < 1e-5);
			}
		}
	}
}

static void rounded_overlap(void)
{
	// A sub-count input difference used to turn a small correction into a mute.
	start();
	for (int c = 0; c < 2; c++) {
		r[c] = fixed[0];
		r[c].ceiling = 1;
		r[c].motion = (struct section){.004, .008, .004, -1.91, .926};
	}
	struct split_stream a, b;
	split_start(&a, p, r);
	split_start(&b, p, r);
	for (int i = 0; i < 4800; i++) {
		float tone = .68 * sin(i * 500 * 6.283185307179586 / 48000);
		float x[2] = {tone, 0}, y[2] = {tone + 1e-6 * cos(i * .51), 0};
		assert(split_frame(&a, x) && split_frame(&b, y));
		assert(fabs(a.model.amplitude - b.model.amplitude) < .001);
		assert(fabs(a.model.bass - b.model.bass) < .001);
		assert(fabs(x[0] - y[0]) < .001);
	}
	assert(a.model.bass < .5 && a.model.amplitude > .9);
}

int main(void)
{
	damped_stop();
	passive_stop(0);
	passive_stop(.08);
	passive_split();
	rounded_overlap();
	comparison();
	stop_budget();
	supply_recovery();
	separate_supplies();
	aligned_supplies();
	supply_drop();
	mute_eq();
	mute_split();
	bass_first();
	linked_gain();
	streaming_split();
	recovery();
	bursts();
	splices(QUANTUM);
	splices(PIECE);
	stops();
	unmute();
	const double expected = .999 * (1 - FLT_EPSILON);
	// A peak in either phase of either speaker must affect both.
	for (int c = 0; c < 2; c++) {
		for (int i = 0; i < 48; i++) {
			start();
			r[c].budget = .125;
			in[c][i] = -.875;
			in[1-c][i] = .25;
			assert(render(&m, p, r, in, out));
			silent();
			memset(in, 0, sizeof(in));
			assert(render(&m, p, r, in, out));
			assert(fabs(m.amplitude - 1) < 1e-12 && fabs(m.bass - expected/7) < 1e-9);
			assert(fabs(out[c][i] + .125 * expected) < 1e-9);
			assert(fabs(out[1-c][i] - .25 * expected/7) < 1e-9);
			for (int j = 0; j < 8; j++)
				assert(render(&m, p, r, in, out));
			assert(m.bass > 1./7 && m.bass < .2);
		}
	}

	// A cut to bass on the first side leaves the second high band intact.
	start();
	p[1].other.b0 = -1;
	r[0].budget = .1;
	in[0][10] = in[1][10] = .5;
	assert(render(&m, p, r, in, out) && render(&m, p, r, in, out));
	assert(fabs(out[0][10] - .1 * expected) < 1e-9 && out[1][10] == .5);

	// A high-only input escapes both bass phases but drives the full model.
	start();
	p[0].other.b0 = -1;
	r[0].budget = .1;
	in[0][47] = in[1][47] = .5;
	assert(render(&m, p, r, in, out) && render(&m, p, r, in, out));
	assert(m.bass == 1 && fabs(m.amplitude - .2 * expected) < 1e-9);
	assert(out[0][47] <= .1 && out[1][47] == out[0][47]);

	// Mid-overlap supply drop, then repeated steps across history wraps.
	start();
	for (int i = 0; i < 48; i++) {
		in[0][i] = .5;
		in[1][i] = -.25;
	}
	for (int t = 0; t < 200; t++) {
		r[1].ceiling = t % 11 == 1 ? .0625 : 1;
		assert(render(&m, p, r, in, out));
		for (int i = 0; i < 48; i++) {
			assert(fabs(out[1][i]) <= r[1].ceiling);
			assert(out[0][i] == -2*out[1][i]);
			if (t == 1)
				assert(fabs(out[1][i] + .0625) < 1e-9);
		}
	}

	// Check actual delayed load response against an independent recurrence.
	start();
	for (int c = 0; c < 2; c++)
		r[c] = (struct reading){{.b0 = .25, .a1 = -.875}, {.b0 = .125, .a1 = -.9375}, .2, .9};
	double history[2][2] = {{0}}, whole[2] = {0};
	for (int t = 0; t < 500; t++) {
		for (int i = 0; i < 48; i++) {
			in[0][i] = sin((t*48+i) * .05);
			in[1][i] = .4*cos((t*48+i) * .07);
		}
		assert(render(&m, p, r, in, out));
		for (int c = 0; c < 2; c++)
			for (int i = 0; i < 48; i++) {
				double *y = &history[c][i%2];
				*y = .25*out[c][i] + .875 * *y;
				assert(fabs(*y) <= r[c].budget);
				whole[c] = .125*out[c][i] + .9375*whole[c];
				assert(fabs(whole[c]) <= r[c].budget);
			}
	}

	// Only the other load constrains this waveform. Exercise both
	// stages, unequal supply limits and independent filter histories.
	for (int c = 0; c < 2; c++) {
		start();
		m.unmapped = true;
		r[1-c].motion.b0 = 2;
		r[1-c].full = (struct section){.b0 = 2, .a1 = -.75};
		for (int i = 0; i < 48; i++)
			in[c][i] = .75;
		double y = 0;
		for (int t = 0; t < 10; t++) {
			if (t == 5)
				r[1-c].ceiling = .0625;
			assert(render(&m, p, r, in, out));
			assert(m.amplitude < .26);
			if (t < 5)
				assert(m.bass < .67);
			else
				assert(fabs(m.bass * m.amplitude - 1./12) < 1e-8);
			for (int i = 0; i < 48; i++) {
				assert(out[1-c][i] == 0 && out[c][i] <= r[1-c].ceiling);
				y = 2*out[c][i] + .75*y;
				assert(fabs(y) <= 1);
			}
		}
		assert(y > .49);
		m.side[c].prediction[1].full.u = 2;
		reject();
	}

	// Impossible carried motion rejects both sides and latches.
	start();
	m.side[1].prediction[0].motion[1].u = 2;
	reject();
	m.side[1].prediction[0].motion[1].u = 0;
	reject();
	start();
	in[1][47] = NAN;
	reject();
	start();
	r[0].budget = 0;
	reject();
	start();
	r[1].ceiling = INFINITY;
	reject();
	start();
	p[0].first.a2 = 1;
	reject();
	start();
	r[1].full.a1 = -1;
	reject();
	start();
	assert(render(&m, p, r, in, out));
	silent();
}
