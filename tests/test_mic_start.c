// SPDX-License-Identifier: MIT
#include <assert.h>
#include "../userspace/pz13-mic-start.c"

int main(void)
{
	const LADSPA_Descriptor *d = ladspa_descriptor(0);
	assert(!ladspa_descriptor(1) && !d->instantiate(d, 0));
	for (unsigned long rate = 16000; rate <= 48000; rate += 32000) {
		LADSPA_Handle h = d->instantiate(d, rate);
		assert(h);
		float buf[127];
		d->connect_port(h, 0, buf);
		d->connect_port(h, 1, buf);
		for (int cold = 0; cold <= 1; cold++) {
			long ms = rate / 1000;
			d->activate(h);
			for (long i = -cold * 320 * ms; i < 600 * ms; i += 127) {
				for (long j = 0; j < 127; j++)
					buf[j] = i+j < 0 ? 0 : -1;
				d->run(h, 127);
				for (long j = 0; j < 127; j++) {
					long t = i+j;
					float expected = t <= 15*ms ? 0 : t >= 20*ms ? -1 :
						-(float)(t - 15*ms) / (5*ms);
					assert(buf[j] == expected);
				}
			}
		}
		d->cleanup(h);
	}
}
