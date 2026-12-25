// SPDX-License-Identifier: MIT
// PZ13 VA capture. Cold starts can deliver silence before the ADC settles.
#include <ladspa.h>
#include <math.h>
#include <stdlib.h>

struct mic {
	float *input, *output;
	unsigned long ms, waiting, remaining;
};

static LADSPA_Handle create(const LADSPA_Descriptor *desc, unsigned long rate)
{
	struct mic *m;

	(void)desc;
	if (rate < 8000 || rate > 384000)
		return NULL;
	m = calloc(1, sizeof(*m));
	if (m)
		m->ms = (rate + 999) / 1000;
	return m;
}

static void connect_port(LADSPA_Handle h, unsigned long port, float *data)
{
	struct mic *m = h;
	if (port == 0)
		m->input = data;
	else
		m->output = data;
}

static void activate(LADSPA_Handle h)
{
	struct mic *m = h;
	m->waiting = 500 * m->ms;
	m->remaining = 0;
}

static void run(LADSPA_Handle h, unsigned long frames)
{
	struct mic *m = h;

	for (unsigned long i = 0; i < frames; i++) {
		float x = m->input[i];

		if (m->waiting) {
			m->waiting--;
			if (fabsf(x) > 4.0f / 32768) {
				m->waiting = 0;
				m->remaining = 20 * m->ms;
			}
		}
		if (m->remaining) {
			// Gate the first 15 ms of ADC data, then fade up over 5 ms.
			unsigned long fade = 5 * m->ms;
			x *= m->remaining >= fade ? 0.0f :
				(float)(fade - m->remaining) / fade;
			m->remaining--;
		}
		m->output[i] = x;
	}
}

const LADSPA_Descriptor *ladspa_descriptor(unsigned long index)
{
	static const LADSPA_PortDescriptor ports[] = {
		LADSPA_PORT_INPUT | LADSPA_PORT_AUDIO,
		LADSPA_PORT_OUTPUT | LADSPA_PORT_AUDIO
	};
	static const char *const names[] = { "In", "Out" };
	static const LADSPA_PortRangeHint hints[2] = { { 0 } };
	static const LADSPA_Descriptor desc = {
		.UniqueID = 41313, .Label = "pz13_mic_start",
		.Properties = LADSPA_PROPERTY_HARD_RT_CAPABLE,
		.Name = "PZ13 microphone startup", .Maker = "PZ13 Linux",
		.Copyright = "MIT", .PortCount = 2, .PortDescriptors = ports,
		.PortNames = names, .PortRangeHints = hints, .instantiate = create,
		.connect_port = connect_port, .activate = activate, .run = run,
		.cleanup = free
	};
	return index ? NULL : &desc;
}
