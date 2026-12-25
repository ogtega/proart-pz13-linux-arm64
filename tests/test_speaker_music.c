// SPDX-License-Identifier: MIT
#include <assert.h>
#include <float.h>
#include "../userspace/pz13-music.c"

enum { N = 256*160, LAG = 176 };
static float x[2][N], y[2][N], ref[2][N];
static const LADSPA_Descriptor *d;

static void play(void *p, int start, int frames)
{
	for (int c = 0; c < 2; c++) {
		d->connect_port(p, c, x[c]+start);
		d->connect_port(p, c+2, y[c]+start);
	}
	d->run(p, frames);
	for (int i = start; i < start+frames; i++)
		for (int c = 0; c < 2; c++)
			assert(isfinite(y[c][i]) && fabsf(y[c][i]) <= .9999f);
}

static void factory_peak(struct music *p)
{
	// The flat Windows reference passes .95 and limits both channels together.
	activate(p);
	p->s.io[0][32] = .95f;
	p->s.io[0][160] = -1.5f;
	p->s.io[1][160] = .06f;
	limit(p);
	assert(p->s.io[0][96] == .95f);
	assert(fabsf(p->s.io[0][224] + .9999f) < 1e-6f);
	assert(fabsf(p->s.io[1][224] - .039996f) < 1e-6f);
}

static void stream_peak_response(struct music *p)
{
	// Measured on the stream effect with EQ and band regulation off.
	// The right reference follows the left peak, then recovers in two stages.
	const int at[] = { -64, -32, 0, 128, 256, 512, 1024, 4096 };
	const double ratio[] = { 1, .8296, .6663, .6663, .7565, .8723, .9564, .9856 };
	activate(p);
	int k = 0;
	for (int start = 0; start <= 4096+STEP; start += STEP) {
		for (int i = 0; i < STEP; i++) {
			p->s.io[0][i] = start+i == 192 ? 1.5f : 0;
			p->s.io[1][i] = .06f;
		}
		stream_limit(p);
		for (int i = 0; i < STEP; i++) {
			int t = start+i-256;
			if (t == 0)
				assert(fabs(p->s.io[0][i]-.9998693) < .0001);
			if (k < 8 && t == at[k]) {
				assert(fabs(p->s.io[1][i]/.06-ratio[k]) < .002);
				k++;
			}
		}
	}
	assert(k == 8);
	// A held peak stays level as the slower scale changes underneath it.
	activate(p);
	for (int i = 0; i < STEP; i++) {
		p->s.io[0][i] = 1.4f;
		p->s.io[1][i] = .5f;
	}
	stream_limit(p);
	assert(p->s.early.scale < 1);
	for (int i = 65; i < STEP; i++)
		assert(p->s.io[1][i] == p->s.io[1][64]);
}

static void impulse(void *p)
{
	// Small-signal reference at each Music band and the PEQ notch.
	const int hz[] = { 47, 141, 234, 328, 469, 550, 656, 844, 1031, 1313,
		1688, 2250, 3000, 3750, 4688, 5813, 7125, 9000, 11250, 13875, 19688 };
	const double db[] = { .1, -.2, -.8, -4.2, -10.8, -7.6, -2.1, -1.3, -.8, 3.5,
		1., 3.1, 6.2, 4.8, 3.5, 2.1, 2.8, 4.5, 3.5, 3., -2.2 };
	x[0][512] = .001f;
	for (int enabled = 1; enabled >= 0; enabled--) {
		float on = enabled;
		d->connect_port(p, 5, &on);
		d->activate(p);
		play(p, 0, 4096);
		int peak = 0;
		for (int i = 0; i < 4096; i++) {
			assert(y[1][i] == 0);
			if (fabsf(y[0][i]) > fabsf(y[0][peak]))
				peak = i;
		}
		assert(peak == 512+(1+enabled)*LAG);
	}
	d->connect_port(p, 5, NULL);
	for (int k = 0; k < 21; k++) {
		double re = 0, im = 0;
		for (int i = 0; i < 4096; i++) {
			double t = 2*pi*hz[k]*i/48000;
			re += y[0][i]*cos(t);
			im += y[0][i]*sin(t);
		}
		assert(fabs(20*log10(hypot(re, im)/.001)-db[k]) < .14);
	}
}

static void dynamics(void *p)
{
	// A bass step on one side also changes the other side's gain.
	const double amp[] = { .02, .5, .98, .25, .125 };
	const int ms[] = { 160, 210, 360, 420, 490, 720 };
	const double expected[6][2] = {
		{-.388, 2.978}, {-1.754, 2.795}, {-2.946, 2.798},
		{-5.179, 2.458}, {-6.919, 1.909}, {-5.206, 2.159}
	};
	for (int i = 0; i < N; i++) {
		x[0][i] = amp[i/9600]*sin(2*pi*187.5*i/48000);
		x[1][i] = amp[i/9600]*.6*sin(2*pi*2100*i/48000);
	}
	d->activate(p);
	play(p, 0, N);
	for (int k = 0; k < 6; k++)
		for (int c = 0; c < 2; c++) {
			double in = 0, out = 0;
			for (int i = 48*ms[k]; i < 48*(ms[k]+40); i++) {
				in += x[c][i]*x[c][i];
				out += y[c][i+LAG]*y[c][i+LAG];
			}
			assert(fabs(10*log10(out/in)-expected[k][c]) < .12);
		}
}

static void endpoint(void *p)
{
	// Factory Music response before the fader, including changes against the meter trend.
	const float atten[] = { 0, 6, 18.0625, 1.5, 0 };
	const int block[] = { 22, 33, 48, 66, 89, 97, 114, 129, 147 };
	const double bass[] = { -3.477, -3.547, -3.317, -3.043, -2.606, -3.330, -3.345, -3.995, -4.008 };
	float value = 0;
	for (int i = 0; i < N; i++) {
		x[0][i] = .61*sin(2*pi*187.5*i/48000);
		x[1][i] = .31*sin(2*pi*2100*i/48000);
	}
	d->connect_port(p, 4, &value);
	d->activate(p);
	for (int k = 0; k < 5; k++) {
		value = atten[k];
		play(p, k*32*STEP, 32*STEP);
	}
	for (int k = 0; k < 9; k++) {
		double in = 0, out = 0;
		for (int i = block[k]*STEP; i < (block[k]+4)*STEP; i++) {
			in += x[0][i]*x[0][i];
			out += y[0][i+LAG]*y[0][i+LAG];
		}
		assert(fabs(10*log10(out/in)-bass[k]) < .05);
	}
	d->connect_port(p, 4, NULL);
	d->activate(p);
	play(p, 0, N);
	memcpy(ref, y, sizeof(ref));
	d->connect_port(p, 4, &value);
	const float invalid[] = { -1, 76, NAN, INFINITY };
	for (int k = 0; k < 4; k++) {
		value = invalid[k];
		d->activate(p);
		play(p, 0, N);
		assert(!memcmp(ref, y, sizeof(ref)));
	}
	d->connect_port(p, 4, NULL);
}

static void adaptive(void *p)
{
	// Constant partials under two decaying bass bursts. Project out the
	// partials before, during and after each kick, aligned to both effects.
	const double hz[] = { 750, 2250 }, bass[] = { 0, .5, 0, .7, 0 };
	const int window[] = { 8, 10, 15, 23, 25, 30, 36 };
	const double reference[][2] = {
		{ -1.934, 2.161 }, { -1.812, 3.273 }, { -1.864, 3.257 },
		{ -1.950, 3.096 }, { -2.296, 3.454 }, { -1.885, 3.688 },
		{ -1.979, 3.566 }
	};
	for (int i = 0; i < N; i++) {
		double t = 2*pi*i/48000;
		double kick = bass[i/8192]*exp(-(i%8192)/1800.)*sin(93.75*t);
		for (int c = 0; c < 2; c++)
			x[c][i] = kick + .065*sin(hz[c]*t);
	}
	d->activate(p);
	play(p, 0, N);
	memcpy(ref, y, sizeof(ref));
	float value = 1;
	d->connect_port(p, 5, &value);
	d->activate(p);
	play(p, 0, N);
	for (int k = 0; k < 7; k++)
		for (int c = 0; c < 2; c++) {
			double re = 0, im = 0;
			for (int i = 0; i < 1024; i++) {
				double t = 2*pi*hz[c]*i/48000;
				double sample = y[c][2*LAG+window[k]*1024+i];
				re += sample*cos(t);
				im += sample*sin(t);
			}
			double db = 20*log10(hypot(re, im)/(.065*512));
			assert(fabs(db-reference[k][c]) < .5);
		}
	const float off[] = { 0, -1, NAN, INFINITY };
	for (int k = 0; k < 4; k++) {
		value = off[k];
		d->activate(p);
		play(p, 0, N);
		assert(!memcmp(ref, y, sizeof(ref)));
	}
	d->connect_port(p, 5, NULL);
}

static void fragments(void *p)
{
	for (int i = 0; i < N; i++) {
		x[0][i] = i%137 == 1 ? -64 : .12;
		x[1][i] = i%191 == 3 ? 1.4 : -.2;
	}
	x[0][4] = NAN;
	x[0][100] = FLT_MAX;
	x[1][289] = INFINITY;
	d->activate(p);
	play(p, 0, N);
	memcpy(ref, y, sizeof(ref));
	// A 64-frame peak group can cross a callback boundary.
	const int chunk[] = {64, 97, 480, 1024};
	for (int start = 0; start <= 512; start += 512) {
		d->activate(p);
		play(p, 0, start);
		for (int i = start, j = 0; i < N; j++) {
			int n = chunk[j%4];
			play(p, i, N-i < n ? N-i : n);
			i += n;
		}
		for (int c = 0; c < 2; c++) {
			assert(!memcmp(ref[c], y[c], start*sizeof(float)));
			for (int i = start; i < start+STEP; i++)
				assert(y[c][i] == 0);
			assert(!memcmp(ref[c]+start, y[c]+start+STEP, (N-start-STEP)*sizeof(float)));
		}
	}
	memset(x, 0, sizeof(x));
	d->activate(p);
	play(p, 0, 1024);
	for (int i = 0; i < 1024; i++)
		assert(y[0][i] == 0 && y[1][i] == 0);
}

int main(void)
{
	d = ladspa_descriptor(0);
	assert(d && !ladspa_descriptor(1) && d->PortCount == 6);
	assert(d->PortDescriptors[4] == (LADSPA_PORT_INPUT | LADSPA_PORT_CONTROL));
	assert(!strcmp(d->PortNames[4], "Endpoint attenuation (dB)"));
	assert(d->PortDescriptors[5] == (LADSPA_PORT_INPUT | LADSPA_PORT_CONTROL));
	assert(!strcmp(d->PortNames[5], "Adaptive tone"));
	assert(d->PortRangeHints[5].HintDescriptor == (LADSPA_HINT_TOGGLED | LADSPA_HINT_DEFAULT_0));
	assert(!strcmp(d->Label, "pz13_music"));
	for (int k = 0; k < 2; k++) {
		void *silent = d->instantiate(d, k ? 44100 : 96000);
		assert(silent);
		d->activate(silent);
		x[0][0] = x[1][0] = y[0][0] = y[1][0] = 1;
		play(silent, 0, 513);
		for (int i = 0; i < 513; i++)
			assert(y[0][i] == 0 && y[1][i] == 0);
		d->cleanup(silent);
	}
	memset(x, 0, sizeof(x));
	void *p = d->instantiate(d, 48000);
	assert(p);
	factory_peak(p);
	stream_peak_response(p);
	impulse(p);
	dynamics(p);
	endpoint(p);
	adaptive(p);
	fragments(p);
	float on = 1;
	d->connect_port(p, 5, &on);
	fragments(p);
	d->cleanup(p);
	return 0;
}
