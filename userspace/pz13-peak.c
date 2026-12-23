// SPDX-License-Identifier: MIT
// Digital sample peaks only. No speaker telemetry or electrical protection.
#include <ladspa.h>
#include <limits.h>
#include <math.h>
#include <stdlib.h>

struct peak {
	float *port[8];
	unsigned int rate, phase;
	double gain, target, limit, release, ceiling;
};

static void activate(LADSPA_Handle h)
{
	struct peak *p = h;
	p->gain = p->target = p->limit = 1;
	p->phase = 0;
}

static LADSPA_Handle create(const LADSPA_Descriptor *desc, unsigned long rate)
{
	struct peak *p;

	(void)desc;
	// The graph clock can change even on the fixed 48 kHz speaker PCM.
	if (rate < 1000 || rate > UINT_MAX - 1000)
		return NULL;
	p = calloc(1, sizeof(*p));
	if (p) {
		p->rate = rate;
		p->release = 0.00045988572;
		p->ceiling = 0.901;
		if (rate != 48000) {
			p->release = -expm1(log1p(-p->release) * 48000 / rate);
			// Reserve 4 dB for the final resampler. This is not a true-peak bound.
			p->ceiling *= pow(10, -4.0 / 20);
		}
		activate(p);
	}
	return p;
}

static void connect_port(LADSPA_Handle h, unsigned long port, float *data)
{
	struct peak *p = h;
	p->port[port] = data;
}

// Reject corrupt samples before they enter the recursive EQ. Allow 36 dB
// above full scale for summed players. This threshold is a data sanity check.
static void clean(LADSPA_Handle h, unsigned long frames)
{
	struct peak *p = h;
	for (unsigned int c = 0; c < 4; c++) {
		for (unsigned long i = 0; i < frames; i++) {
			float x = p->port[c][i];
			p->port[c + 4][i] = fabsf(x) <= 64 ? x : 0;
		}
	}
}

static void run(LADSPA_Handle h, unsigned long frames)
{
	struct peak *p = h;
	for (unsigned long i = 0; i < frames; i++) {
		float sample[4], level = 0;
		for (unsigned int c = 0; c < 4; c++) {
			float x = p->port[c][i];
			sample[c] = isfinite(x) ? x : 0;
			level = fmaxf(level, fabsf(sample[c]));
		}

		// Per-sample equivalent of the measured 0.021837622 release per ms.
		if (p->gain < p->target)
			p->gain += p->release * (p->target - p->gain);
		if (level > (float)p->ceiling)
			p->limit = fmin(p->limit, p->ceiling / level);
		p->gain = fmin(p->gain, p->limit);
		for (unsigned int c = 0; c < 4; c++)
			p->port[c + 4][i] = p->gain * sample[c];

		// Retain the most restrictive gain for the next ms, across callbacks.
		p->phase += 1000;
		if (p->phase >= p->rate) {
			p->target = p->limit;
			p->limit = 1;
			p->phase -= p->rate;
		}
	}
}

const LADSPA_Descriptor *ladspa_descriptor(unsigned long index)
{
	static const LADSPA_PortDescriptor ports[] = {
		LADSPA_PORT_INPUT | LADSPA_PORT_AUDIO,
		LADSPA_PORT_INPUT | LADSPA_PORT_AUDIO,
		LADSPA_PORT_INPUT | LADSPA_PORT_AUDIO,
		LADSPA_PORT_INPUT | LADSPA_PORT_AUDIO,
		LADSPA_PORT_OUTPUT | LADSPA_PORT_AUDIO,
		LADSPA_PORT_OUTPUT | LADSPA_PORT_AUDIO,
		LADSPA_PORT_OUTPUT | LADSPA_PORT_AUDIO,
		LADSPA_PORT_OUTPUT | LADSPA_PORT_AUDIO
	};
	static const char *const names[] = {
		"In FL", "In AUX0", "In FR", "In AUX1",
		"Out FL", "Out AUX0", "Out FR", "Out AUX1"
	};
	static const LADSPA_PortRangeHint hints[8] = { { 0 } };
	static const LADSPA_Descriptor input = {
		.UniqueID = 41316, .Label = "pz13_clean",
		.Properties = LADSPA_PROPERTY_HARD_RT_CAPABLE,
		.Name = "PZ13 speaker input check", .Maker = "PZ13 Linux",
		.Copyright = "MIT", .PortCount = 8, .PortDescriptors = ports,
		.PortNames = names, .PortRangeHints = hints, .instantiate = create,
		.connect_port = connect_port, .run = clean, .cleanup = free
	};
	static const LADSPA_Descriptor desc = {
		.UniqueID = 41315, .Label = "pz13_peak",
		.Properties = LADSPA_PROPERTY_HARD_RT_CAPABLE,
		.Name = "PZ13 linked peak limiter", .Maker = "PZ13 Linux",
		.Copyright = "MIT", .PortCount = 8, .PortDescriptors = ports,
		.PortNames = names, .PortRangeHints = hints, .instantiate = create,
		.connect_port = connect_port, .activate = activate, .run = run,
		.cleanup = free
	};
	return index == 0 ? &desc : index == 1 ? &input : NULL;
}
