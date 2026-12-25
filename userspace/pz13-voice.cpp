// SPDX-License-Identifier: MIT
#include <ladspa.h>
#include <modules/audio_processing/include/audio_processing.h>
#include <algorithm>
#include <memory>

namespace {
struct Voice {
	rtc::scoped_refptr<webrtc::AudioProcessing> apm{webrtc::AudioProcessingBuilder().Create()};
	webrtc::StreamConfig format{48000, 1};
	float *in = nullptr, *out = nullptr;
	// WebRTC takes 10 ms frames. Keep one frame of delay across graph quanta.
	float frame[480]{};
	unsigned pos = 0;
};

LADSPA_Handle create(const LADSPA_Descriptor *, unsigned long rate)
{
	if (rate != 48000)
		return nullptr;
	try {
		auto voice = std::make_unique<Voice>();
		if (!voice->apm)
			return nullptr;
		webrtc::AudioProcessing::Config config;
		config.high_pass_filter.enabled = true;
		config.noise_suppression.enabled = true;
		config.noise_suppression.level =
			webrtc::AudioProcessing::Config::NoiseSuppression::kModerate;
		voice->apm->ApplyConfig(config);
		return voice.release();
	} catch (...) {
		return nullptr;
	}
}

void connect_port(LADSPA_Handle h, unsigned long port, float *data)
{
	auto &v = *static_cast<Voice *>(h);
	// PipeWire queries latency before run(). Speech lag includes WebRTC 1.3's filter bank.
	if (port == 2)
		*data = 808;
	else
		(port ? v.out : v.in) = data;
}

void activate(LADSPA_Handle h)
{
	auto &v = *static_cast<Voice *>(h);
	v.pos = 0;
	std::fill_n(v.frame, 480, 0.0f);
	v.apm->Initialize();
}

void run(LADSPA_Handle h, unsigned long frames)
{
	auto &v = *static_cast<Voice *>(h);
	for (unsigned long i = 0; i < frames; ++i) {
		float x = v.in[i];
		v.out[i] = v.frame[v.pos];
		v.frame[v.pos++] = x;
		if (v.pos == 480) {
			float *channel = v.frame;
			if (v.apm->ProcessStream(&channel, v.format, v.format, &channel))
				std::fill_n(v.frame, 480, 0.0f);
			v.pos = 0;
		}
	}
}
}

extern "C" const LADSPA_Descriptor *ladspa_descriptor(unsigned long index)
{
	static const LADSPA_PortDescriptor ports[] = {
		LADSPA_PORT_INPUT | LADSPA_PORT_AUDIO,
		LADSPA_PORT_OUTPUT | LADSPA_PORT_AUDIO,
		LADSPA_PORT_OUTPUT | LADSPA_PORT_CONTROL
	};
	static const char *const names[] = { "In", "Out", "latency" };
	static const LADSPA_PortRangeHint hints[3] = {};
	static const LADSPA_Descriptor desc = {
		41314, "pz13_voice", 0, "PZ13 Voice", "PZ13 Linux", "MIT",
		3, ports, names, hints, nullptr, create, connect_port, activate,
		run, nullptr, nullptr, nullptr,
		[](LADSPA_Handle h) { delete static_cast<Voice *>(h); }
	};
	return index ? nullptr : &desc;
}
