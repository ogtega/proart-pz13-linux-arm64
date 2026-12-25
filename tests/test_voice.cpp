// SPDX-License-Identifier: MIT
#include "../userspace/pz13-voice.cpp"
#include <cassert>
#include <cmath>

int main()
{
	auto d = ladspa_descriptor(0);
	assert(!ladspa_descriptor(1) && !d->instantiate(d, 44100));
	auto h = d->instantiate(d, 48000);
	assert(h);
	float buf[127];
	d->connect_port(h, 0, buf);
	d->connect_port(h, 1, buf);
	float latency = 0;
	d->connect_port(h, 2, &latency);
	d->activate(h);
	float peak = 0;
	for (int k = 0; k < 400; ++k) {
		for (int i = 0; i < 127; ++i)
			buf[i] = 0.1f * std::sin(0.083f * (127*k + i));
		d->run(h, 127);
		for (int i = 0; i < 127; ++i) {
			assert(std::isfinite(buf[i]));
			if (127*k + i < 480)
				assert(buf[i] == 0);
			peak = std::max(peak, std::abs(buf[i]));
		}
	}
	assert(peak > 0.001f && peak < 1);
	assert(latency == 808);
	d->activate(h);
	for (int k = 0; k < 16; ++k) {
		std::fill_n(buf, 127, 0.0f);
		d->run(h, 127);
		for (float x : buf)
			assert(std::abs(x) < 0.0001f);
	}
	d->cleanup(h);
}
