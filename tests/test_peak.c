// SPDX-License-Identifier: MIT
#include <assert.h>
#include <float.h>
#include "../userspace/pz13-peak.c"

enum { N = 15000 };
static float input[4][N], output[4][N];

static void graph_rate(const LADSPA_Descriptor *d, unsigned int rate)
{
	LADSPA_Handle p = d->instantiate(d, rate);
	assert(p);
	// Peak on the last frame before 10 ms. Recovery starts at 11 ms,
	// including the fractional 44.1 frames per ms case.
	int peak = rate / 100 - 1, release = (11 * rate + 999) / 1000;
	for (int i = 0; i < N; i++) {
		input[0][i] = 0.25f;
		input[2][i] = i == peak ? -2 : 0;
	}
	for (int i = 0; i < N; i += 127) {
		for (int c = 0; c < 4; c++) {
			d->connect_port(p, c, input[c] + i);
			d->connect_port(p, c + 4, output[c] + i);
		}
		d->run(p, N - i < 127 ? N - i : 127);
	}
	double ceiling = 0.901 * pow(10, -4.0 / 20);
	assert(fabs(output[2][peak] + ceiling) < 1e-7);
	for (int i = 0; i < N; i++) {
		double ms = fmax(0, i + 1 - release) * 1000 / rate;
		double gain = i < peak ? 1 : 1 - (1 - ceiling / 2) * pow(1 - 0.021837622, ms);
		assert(fabs(output[0][i] - 0.25 * gain) < 1e-7);
	}
	d->cleanup(p);
}

static void burst(const LADSPA_Descriptor *d, LADSPA_Handle p, int ms)
{
	// A loud right burst must leave a quiet left channel intact below
	// threshold. Doubling the burst should limit it without a long dip.
	const double pi = acos(-1);
	int length = ms * 48;
	for (int phase = 0; phase < 48; phase++) {
		int start = 2400 + phase, end = start + length;
		assert(end + 4800 < N);
		for (int copies = 0; copies <= 2; copies++) {
			for (int i = 0; i < N; i++) {
				int j = i - start;
				double w = i >= start && i < end ? sin(pi * j / length) : 0;
				input[0][i] = .125f;
				input[2][i] = copies * .52 * w * w * sin(2 * pi * j / 72);
			}
			d->activate(p);
			d->run(p, N);
			double energy = 0;
			for (int i = 0; i < N; i++) {
				if (copies < 2 || i < start) {
					assert(output[0][i] == input[0][i]);
					assert(output[2][i] == input[2][i]);
				}
				assert(fabsf(output[2][i]) <= .901f);
				if (i >= end && i < end + 480)
					energy += output[0][i] * output[0][i];
			}
			double ratio = energy / (480 * .125 * .125);
			assert(ratio > pow(10, -.1) && (copies < 2 || ratio < 1));
			assert(output[0][end + 4800] > .98 * .125);
		}
	}
}

static void check_input(void)
{
	const LADSPA_Descriptor *d = ladspa_descriptor(1);
	assert(d && d->PortCount == 8 && !ladspa_descriptor(2));
	LADSPA_Handle p = d->instantiate(d, 48000);
	assert(p);
	float x[4][8] = {
		{NAN, -INFINITY, INFINITY, FLT_MAX, -FLT_MAX, 1e20f, -1e6f, 65},
		{-64, -2, -.5f, 0, .5f, 1, 2, 64},
		{.25f, .25f, .25f, .25f, .25f, .25f, .25f, .25f},
		{0}
	};
	float original[8];
	for (int i = 0; i < 8; i++)
		original[i] = x[1][i];
	for (int c = 0; c < 4; c++) {
		d->connect_port(p, c, x[c]);
		d->connect_port(p, c + 4, x[c]);
	}
	d->run(p, 8);
	for (int i = 0; i < 8; i++) {
		assert(x[0][i] == 0 && x[3][i] == 0 && x[2][i] == .25f);
		assert(x[1][i] == original[i]);
	}
	d->cleanup(p);
}

int main(void)
{
	check_input();
	const LADSPA_Descriptor *d = ladspa_descriptor(0);
	assert(!d->instantiate(d, 0));
	graph_rate(d, 44100);
	graph_rate(d, 96000);
	LADSPA_Handle p = d->instantiate(d, 48000);
	assert(p && d->PortCount == 8);
	for (int c = 0; c < 4; c++) {
		d->connect_port(p, c, input[c]);
		d->connect_port(p, c + 4, output[c]);
	}
	burst(d, p, 40);
	burst(d, p, 72);
	burst(d, p, 110);
	burst(d, p, 160);
	d->activate(p);

	// One over on the right reduces both slots at the same sample.
	for (int i = 0; i < N; i++) {
		input[0][i] = 0.25f;
		input[2][i] = 0;
	}
	input[2][47] = -1.802f;
	d->run(p, N);
	assert(output[0][46] == 0.25f && output[0][47] == 0.125f);
	assert(output[2][47] == -0.901f && output[2][48] == 0);
	assert(output[0][95] == 0.125f);
	for (int i = 96; i < N; i++) {
		double expected = 0.25 - 0.125 * pow(1 - 0.021837622, (i - 95) / 48.0);
		assert(fabs(output[0][i] - expected) < 1e-7);
	}
	d->activate(p);
	d->run(p, 1);
	assert(output[0][0] == 0.25f);

	for (int i = 0; i < N; i++) {
		input[0][i] = 1.5f * sinf(0.00013f * i * i);
		input[2][i] = -input[0][i] * 0.25f;
	}
	input[0][10] = INFINITY;
	input[0][11] = NAN;
	input[0][12] = FLT_MAX;
	d->activate(p);
	d->run(p, N);
	for (int i = 0; i < N; i++) {
		assert(fabsf(output[0][i]) <= 0.901f);
		assert(output[1][i] == 0 && output[3][i] == 0);
		if (i < 10 || i > 12)
			assert(fabsf(output[2][i] + 0.25f * output[0][i]) < 1e-7f);
	}
	assert(output[0][10] == 0 && output[0][11] == 0);

	// In-place with irregular callback boundaries must be sample-identical.
	d->activate(p);
	const int sizes[] = { 1, 7, 31, 32, 47, 48, 49, 127, 256, 480, 1024 };
	for (int i = 0, k = 0; i < N; k++) {
		int n = sizes[k % (sizeof sizes / sizeof sizes[0])];
		if (n > N - i)
			n = N - i;
		for (int c = 0; c < 4; c++) {
			d->connect_port(p, c, input[c] + i);
			d->connect_port(p, c + 4, input[c] + i);
		}
		d->run(p, n);
		i += n;
	}
	for (int c = 0; c < 4; c++)
		for (int i = 0; i < N; i++)
			assert(input[c][i] == output[c][i]);
	d->cleanup(p);
}
