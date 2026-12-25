// SPDX-License-Identifier: MIT
#include <assert.h>
#include "../userspace/pz13-feedback.c"

static struct feedback f;
static int16_t vi[640];
static uint32_t cps[960];
static uint64_t now;
static uint32_t random_state = 23;

static void fresh(void)
{
	now += 20000;
	for (int i = 0; i < 640; i++) {
		random_state = random_state * 1664525u + 1013904223u;
		vi[i] = 120 + (random_state >> 29);
	}
	for (int i = 0; i < 960; i++)
		cps[i] = (430u << 10) | 785;
}

static enum decision pair(void)
{
	return observe(&f, now, vi, sizeof(vi), now - 100, cps, sizeof(cps), now);
}

static void prime(void)
{
	now = 1;
	begin(&f, now);
	for (int i = 0; i < 36; i++) {
		assert(permit(&f, now) == WAIT);
		fresh();
		assert(pair() == WAIT && !f.released);
	}
}

static enum decision replay_at(uint64_t v, uint64_t c, uint64_t decision)
{
	struct dsp_period out;
	return observe_for_replay(&f, decision, vi, sizeof(vi), v, cps, sizeof(cps), c, 0, &out);
}

static void replay_timing(void)
{
	for (int side = 0; side < 2; side++) {
		now = 1;
		begin(&f, now);
		for (int i = 0; i < 150; i++) {
			fresh();
			uint64_t late = now + 17139;
			assert(replay_at(side ? late : now, side ? now : late, late) == WAIT);
			assert(f.released == (i >= 35) && !f.credit);
		}
		assert(permit(&f, now + 17139) == STOP);
	}
	// Receipt and decision times relative to the first VI, in microseconds.
	static const unsigned bad[][3] = {
		{30000, 32000, 32000}, // VI gap
		{20000, 21000, 21000}, // CPS burst
		{20000, 40000, 40000}, // skew
		{20000, 32000, 40000}, // stale decision
		{12000, 31000, 31000}, // overlapping pairs
		{20000, 32000, 31000}, // future receipt
	};
	for (size_t i = 0; i < sizeof(bad) / sizeof(*bad); i++) {
		now = 1;
		begin(&f, now);
		fresh();
		assert(replay_at(now, now + 12000, now + 12000) == WAIT);
		uint64_t t = now;
		fresh();
		assert(replay_at(t + bad[i][0], t + bad[i][1], t + bad[i][2]) == STOP);
		assert(f.failed);
	}
	prime();
	fresh();
	assert(replay_at(now, now, now) == STOP);
	begin(&f, now);
	fresh();
	assert(replay_at(now, now, now) == WAIT);
	fresh();
	assert(pair() == STOP);
	// A live decision 32 ms after the previous VI still stops.
	now = 1;
	begin(&f, now);
	fresh();
	assert(observe(&f, now + 12000, vi, sizeof(vi), now, cps, sizeof(cps), now + 12000) == WAIT);
	fresh();
	assert(observe(&f, now + 12000, vi, sizeof(vi), now, cps, sizeof(cps), now + 12000) == STOP);
}

static uint64_t baseline_time(void)
{
	return now++;
}

static void independent_start(void)
{
	struct short_pair p[8];
	int16_t v[8][160];
	uint32_t c[8][240];
	for (int i = 0; i < 8; i++) {
		fresh();
		memcpy(v[i], vi, sizeof(v[i]));
		memcpy(c[i], cps, sizeof(c[i]));
		uint64_t t = 5000 * (i+1);
		p[i] = (struct short_pair){{52+i, c[i], sizeof(c[i])},
			43+i, t, t+3500, v[i], sizeof(v[i])};
	}
	assert(short_baseline(p, 8, 47499, 0));
	assert(!short_baseline(p, 7, 44000, 0));
	assert(!short_baseline(p, 8, 44000, 1));
	assert(!short_baseline(p, 8, 47500, 0));
	assert(!short_baseline(p, 8, 43499, 0));
	for (int bad = 0; bad < 9; bad++) {
		struct short_pair saved = p[4];
		if (bad == 0) p[4].vi_sequence++;
		if (bad == 1) p[4].cps.sequence--;
		if (bad == 2) p[4].vi_time += 2500;
		if (bad == 3) p[4].cps_time -= 2501;
		if (bad == 4) p[4].vi_bytes--;
		if (bad == 5) p[4].cps.words = NULL;
		if (bad == 6) p[4].vi = v[0];
		if (bad == 7) p[4].vi = NULL;
		if (bad == 8) p[4].cps.bytes--;
		assert(!short_baseline(p, 8, 44000, 0));
		p[4] = saved;
	}
	c[7][239] = 0;
	assert(!short_baseline(p, 8, 44000, 0));
	c[7][239] = cps[0];
	v[0][159] = INT16_MIN;
	assert(!short_baseline(p, 8, 44000, 0));
	v[0][159] = 122;
	assert(short_baseline(p, 8, 44000, 0));
	for (int channel = 0; channel < 4; channel++) {
		int16_t saved[160];
		memcpy(saved, v[7], sizeof(saved));
		for (int flat = 0; flat <= 1; flat++) {
			int start = 80 * (channel/2) + channel%2;
			for (int j = start; j < start+80; j += 2)
				v[7][j] = flat ? 120 : v[2][j];
			assert(!short_baseline(p, 8, 44000, 0));
		}
		memcpy(v[7], saved, sizeof(saved));
	}
	for (int fault = 0; fault <= 6; fault++) {
		struct short_start s = {0};
		for (int i = 0; i < 8; i++) {
			p[i].vi_sequence = 46 + i;
			p[i].cps.sequence = 37 + i;
			p[i].vi_time = 5000 * (i+1);
			p[i].cps_time = p[i].vi_time + 3500;
		}
		now = 44000;
		assert(short_prime(&s, p, 8, 0, baseline_time) == SHORT_WAIT);
		for (int i = 0; i < 8; i++)
			p[i].vi_sequence++;
		assert(short_prime(&s, p, 8, 0, baseline_time) == SHORT_SILENCE);
		assert(short_prime(&s, p, 8, 0, baseline_time) == SHORT_SILENCE);
		for (int i = 0; i < 8; i++) {
			p[i].vi_sequence += 8;
			p[i].cps.sequence += 9;
			p[i].vi_time += 40000;
			p[i].cps_time += 40000;
		}
		now = fault == 1 ? 87499 : 84000;
		if (fault == 2) p[7].vi = v[6];
		if (fault == 3) p[5].cps.sequence--;
		if (fault == 4) p[7].vi_sequence = UINT64_MAX;
		if (fault == 5) p[7].cps.sequence = 42;
		assert(short_prime(&s, p, 8, fault == 6, baseline_time) ==
		       (fault ? SHORT_FAILED : SHORT_CHECKED));
		p[7].vi = v[7];
		p[5].cps.sequence = 51;
		p[7].vi_sequence = 62;
		p[7].cps.sequence = 53;
		now = 84000;
		assert(short_prime(&s, p, 8, 0, baseline_time) == SHORT_FAILED);
	}
}

static void short_replay(void)
{
	struct feedback other;
	struct dsp_period expected, out, empty = {0};
	struct short_pair pairs[4];
	int16_t v[4][160];
	uint32_t c[4][240];
	uint64_t next = 0;
	now = 1;
	begin(&f, now);
	begin(&other, now);
	for (int block = 0; block < 37; block++) {
		fresh();
		for (int i = 0; i < 960; i++)
			cps[i] = ((430u + i / 400) << 10) | (500u + i % 400);
		for (int i = 0; i < 4; i++) {
			uint64_t t = now - (3-i)*5000;
			for (int k = 0; k < 2; k++) {
				memcpy(v[i] + 80*k, vi + 320*k + 80*i, 80*sizeof(*vi));
				memcpy(c[i] + 120*k, cps + 480*k + 120*i, 120*sizeof(*cps));
			}
			pairs[i] = (struct short_pair){{next+i, c[i], sizeof(c[i])},
				next+i, t-100, t, v[i], sizeof(v[i])};
		}
		assert(observe_for_replay(&f, now, vi, sizeof(vi), now-100, cps, sizeof(cps),
					  now, 0, &expected) == WAIT);
		for (int i = 0; i < 4; i++) {
			struct dsp_short part;
			assert(short_dsp_inputs(&pairs[i], 0, &part));
			assert(!memcmp(expected.vi + 80*i, part.vi, sizeof(part.vi)));
			assert(!memcmp(expected.cps + 240*i, part.cps, sizeof(part.cps)));
		}
		assert(replay_short_pairs(&other, &next, pairs, 4, 0, &out) == WAIT);
		assert(!memcmp(&expected, &out, sizeof(out)) && !other.credit);
	}
	assert(next == 148 && other.released && permit(&other, now) == STOP);
	struct dsp_short part, zero = {0};
	assert(!short_dsp_inputs(pairs, 0, NULL));
	for (int bad = 0; bad < 7; bad++) {
		struct short_pair p = pairs[3];
		if (bad == 2) p.vi_bytes--;
		if (bad == 3) p.cps.bytes--;
		if (bad == 4) c[3][239] = 0;
		if (bad >= 5) v[3][159] = bad == 5 ? INT16_MAX : INT16_MIN;
		memset(&part, 0xff, sizeof(part));
		assert(!short_dsp_inputs(bad ? &p : NULL, bad == 1, &part));
		assert(!memcmp(&part, &zero, sizeof(part)));
		c[3][239] = cps[959];
		v[3][159] = vi[639];
	}
	for (int bad = 0; bad < 10; bad++) {
		struct short_pair saved = pairs[2];
		begin(&other, now-20000);
		next = 144;
		if (bad == 0) pairs[2].vi_sequence--;
		if (bad == 1) pairs[2].cps.sequence++;
		if (bad == 2) pairs[2].vi_time += 2500;
		if (bad == 3) pairs[2].cps_time -= 2501;
		if (bad == 4) pairs[2].vi_bytes--;
		if (bad == 5) pairs[2].cps.bytes--;
		if (bad == 6) v[2][159] = INT16_MAX;
		if (bad == 7) c[2][239] = 0;
		memset(&out, 0xff, sizeof(out));
		assert(replay_short_pairs(&other, &next, pairs, bad == 8 ? 3 : 4, bad == 9, &out) == STOP);
		assert(other.failed && next == 144 && !memcmp(&out, &empty, sizeof(out)));
		pairs[2] = saved;
		v[2][159] = vi[559];
		c[2][239] = cps[839];
		assert(replay_short_pairs(&other, &next, pairs, 4, 0, &out) == STOP);
	}
}

static void dsp_packing(void)
{
	struct dsp_period out, empty = {0};
	now = 1;
	begin(&f, now);
	for (int i = 0; i < 36; i++) {
		fresh();
		assert(replay_at(now, now, now) == WAIT);
	}
	fresh();
	vi[0] = -45;
	vi[1] = 60;
	vi[638] = 48;
	vi[639] = -59;
	for (int i = 0; i < 960; i++)
		cps[i] = ((430u + i / 400) << 10) | (500u + i % 400);
	assert(observe_for_replay(&f, now, vi, sizeof(vi), now, cps, sizeof(cps),
				  now, 0, &out) == WAIT);
	assert(out.vi[0] == 0xffd3003cu && out.vi[319] == 0x0030ffc5u);
	for (int i = 0; i < 320; i++) {
		int k = 320 * (i % 2) + 2 * (i / 2);
		assert((int16_t)out.vi[i] == vi[k+1]);
		assert((int16_t)(out.vi[i] >> 16) == vi[k]);
	}
	for (int i = 0; i < 960; i++)
		assert(out.cps[i] == cps[480 * (i % 2) + i / 2]);

	for (int n = 0; n < 6; n++) {
		begin(&f, now);
		fresh();
		if (n == 0) vi[639] = INT16_MIN;
		if (n == 1) cps[959] = 0;
		memset(&out, 0xff, sizeof(out));
		assert(observe_for_replay(&f, now, vi, sizeof(vi) - (n == 2), now,
					  cps, sizeof(cps) - (n == 3), now,
					  n == 4 ? 3 : 0, n == 5 ? NULL : &out) == STOP);
		if (n != 5)
			assert(!memcmp(&out, &empty, sizeof(out)));
		assert(permit(&f, now) == STOP);
	}
}

static void rejected(void)
{
	assert(pair() == STOP);
	assert(permit(&f, now) == STOP);
	fresh();
	assert(pair() == STOP);
}

static void probes(void)
{
	int16_t pcm[480 * 4] = {96, 0, -96, 0};
	now = 1;
	begin(&f, now);
	for (int n = 0; n < 9; n++) {
		fresh();
		assert(pair() == WAIT);
		if (!n) {
			assert(permit_probe(&f, now, pcm, sizeof(pcm)) == WAIT);
			continue;
		}
		assert(permit_probe(&f, now, pcm, sizeof(pcm)) == WRITE);
		assert(permit_probe(&f, now + 10000, pcm, sizeof(pcm)) == WRITE);
	}
	fresh();
	assert(pair() == WAIT);
	assert(permit_probe(&f, now, pcm, sizeof(pcm)) == STOP);
	assert(permit(&f, now) == STOP);

	prime();
	assert(permit_probe(&f, now, pcm, sizeof(pcm)) == STOP);
	prime();
	assert(permit(&f, now) == WRITE);
	assert(permit_probe(&f, now, pcm, sizeof(pcm)) == STOP);
	begin(&f, now);
	fresh();
	assert(pair() == WAIT);
	fresh();
	assert(pair() == WAIT);
	assert(permit_probe(&f, now, pcm, sizeof(pcm)) == WRITE);
	assert(permit(&f, now) == STOP);

	for (int i = 0; i < 4; i++) {
		begin(&f, now);
		pcm[479 * 4 + i] = (i & 1) ? 1 : (i ? -97 : 97);
		assert(permit_probe(&f, now, pcm, sizeof(pcm)) == STOP);
		pcm[479 * 4 + i] = 0;
	}
	begin(&f, now);
	assert(permit_probe(&f, now, NULL, sizeof(pcm)) == STOP);
	begin(&f, now);
	assert(permit_probe(&f, now, pcm, sizeof(pcm) - 2) == STOP);
}

static struct monitor m;
static uint32_t zero[960];
static int16_t off[640];

static enum monitor_state tick(bool running)
{
	return monitor_step(&m, now, running, TICK, NULL, 0);
}

static void idle_period(enum monitor_state first, enum monitor_state both)
{
	now += 20000;
	assert(monitor_step(&m, now, false, SENSE_CPS, zero, sizeof(zero)) == first);
	assert(monitor_step(&m, now + 300, false, SENSE_VI, off, sizeof(off)) == both);
}

static void tracking(void)
{
	now = 1;
	arm_silent(&m, now);
	idle_period(SETTLING, IDLE);
	now += 500;
	assert(tick(true) == STARTING);
	fresh();
	assert(monitor_step(&m, now, true, SENSE_VI, off, sizeof(off)) == STARTING);
	assert(monitor_step(&m, now, true, SENSE_CPS, zero, sizeof(zero)) == STARTING);
	for (int n = 0; n < 2; n++) {
		fresh();
		assert(monitor_step(&m, now, true, SENSE_CPS, cps, sizeof(cps)) == STARTING);
		assert(monitor_step(&m, now + 1000, true, SENSE_VI, vi, sizeof(vi)) ==
		       (n ? TRACKING : STARTING));
	}
}

static void repeated_milliseconds(void)
{
	struct vi_run run = {0};
	int16_t frame[8] = {120, 128, 121, 123, 124, 125, 126, 127};

	for (int n = 0; n < 7; n++)
		assert(!repeated_ms(&run, frame));
	frame[7]--;
	for (int n = 0; n < 7; n++)
		assert(!repeated_ms(&run, frame));
	assert(repeated_ms(&run, frame));
	frame[1]++;
	for (int n = 0; n < 12; n++)
		assert(!repeated_ms(&run, frame));

	for (int c = 0; c < 4; c++) {
		int pos = c / 2 * 320 + c % 2;
		for (int offset = 0; offset <= 144; offset += 144) {
			tracking();
			fresh();
			for (int k = 96; k < 160; k++)
				vi[pos + 2*k] = offset + k%8 - 4;
			assert(monitor_step(&m, now, true, SENSE_VI, vi, sizeof(vi)) == LOST);
			assert(m.reason == BAD_VI);
		}
		// Seven copies at the end of one period, the eighth in the next.
		prime();
		assert(permit(&f, now) == WRITE);
		fresh();
		for (int k = 104; k < 160; k++)
			vi[pos + 2*k] = 140 + k%8;
		assert(pair() == WAIT);
		fresh();
		for (int k = 0; k < 8; k++)
			vi[pos + 2*k] = 140 + k%8;
		rejected();

		// Do not join identical fragments across an idle edge.
		arm(&m, now);
		fresh();
		for (int k = 104; k < 160; k++)
			vi[pos + 2*k] = 140 + k%8;
		assert(vi_edge(&m, true, vi) == COMPLETE);
		assert(vi_edge(&m, false, off) == COMPLETE);
		fresh();
		for (int k = 0; k < 8; k++)
			vi[pos + 2*k] = 140 + k%8;
		assert(vi_edge(&m, true, vi) == COMPLETE);
	}
}

static void unpaired_activity(void)
{
	for (int c = 0; c < 4; c++) {
		int pos = 320 * (c / 2) + c % 2;
		tracking();
		fresh();
		for (int k = 0; k < 160; k++)
			vi[pos + 2*k] += k % 4 < 2 ? 80 : -80;
		assert(monitor_step(&m, now, true, SENSE_VI, vi, sizeof(vi)) == LOST);
		assert(m.reason == BAD_VI);

		prime();
		assert(permit(&f, now) == WRITE);
		fresh();
		for (int k = 0; k < 160; k++)
			vi[pos + 2*k] += k % 4 < 2 ? 80 : -80;
		rejected();
	}

	// Single spikes, bursts, alternating tails and a plausible resonance ratio.
	for (int n = 0; n < 4; n++) {
		tracking();
		fresh();
		for (int k = 0; k < 160; k++) {
			int sign = k % 4 < 2 ? 1 : -1;
			if (n == 0 && k == 0) vi[2*k] = 30000;
			if (n == 1 && k < 120) vi[2*k] += sign * 100;
			if (n == 2) vi[2*k] += k % 2 ? 30000 : -30000;
			if (n == 3) {
				vi[2*k] += sign * 7;
				vi[2*k+1] += sign * 30;
			}
		}
		assert(monitor_step(&m, now, true, SENSE_VI, vi, sizeof(vi)) == TRACKING);
	}

	// A driven pair alongside a silent speaker must not trip across speakers.
	tracking();
	fresh();
	for (int k = 0; k < 160; k++) {
		vi[2*k] += k % 4 < 2 ? 70 : -70;
		vi[2*k+1] += k % 4 < 2 ? 90 : -90;
	}
	assert(monitor_step(&m, now, true, SENSE_VI, vi, sizeof(vi)) == TRACKING);
}

static void monitoring(void)
{
	for (int i = 0; i < 640; i++)
		off[i] = INT16_MIN;
	tracking();
	for (int n = 0; n < 300; n++) {
		fresh();
		assert(monitor_step(&m, now, true, SENSE_VI, vi, sizeof(vi)) == TRACKING);
		assert(monitor_step(&m, now, true, SENSE_CPS, cps, sizeof(cps)) == TRACKING);
	}
	assert(tick(false) == SETTLING);
	idle_period(SETTLING, SETTLING);
	assert(m.state == SETTLING);
	idle_period(SETTLING, IDLE);
	idle_period(IDLE, IDLE);
	assert(monitor_step(&m, now + 20000, false, SENSE_CPS, cps, sizeof(cps)) == LOST);

	for (int c = 0; c < 4; c++) {
		tracking();
		fresh();
		int pos = c / 2 * 320 + c % 2;
		for (int k = 0; k < 160; k++)
			vi[pos+2*k] = 333 - m.vi.blocks[0].lane[3-c][k];
		assert(monitor_step(&m, now, true, SENSE_VI, vi, sizeof(vi)) == LOST);
		assert(tick(false) == LOST);
		// A lost input can still vary around numeric zero.
		tracking();
		fresh();
		for (int k = 0; k < 160; k++)
			vi[pos+2*k] = k%8 - 4;
		assert(monitor_step(&m, now, true, SENSE_VI, vi, sizeof(vi)) == LOST);
		assert(m.reason == BAD_VI);
		fresh();
		assert(monitor_step(&m, now, true, SENSE_VI, vi, sizeof(vi)) == LOST);
		// A centered waveform at the raw RMS boundary still qualifies.
		tracking();
		fresh();
		for (int k = 0; k < 160; k++)
			vi[pos+2*k] = k%2 ? 8 : -8;
		assert(monitor_step(&m, now, true, SENSE_VI, vi, sizeof(vi)) == TRACKING);
		tracking();
		fresh();
		vi[pos+318] = INT16_MIN;
		assert(monitor_step(&m, now, true, SENSE_VI, vi, sizeof(vi)) == LOST);
	}
	for (int i = 0; i < 2; i++) {
		tracking();
		fresh();
		cps[480*i+479] = 0;
		assert(monitor_step(&m, now, true, SENSE_CPS, cps, sizeof(cps)) == LOST);
		tracking();
		fresh();
		if (i)
			assert(monitor_step(&m, now, true, SENSE_VI, vi, sizeof(vi)) == TRACKING);
		else
			assert(monitor_step(&m, now, true, SENSE_CPS, cps, sizeof(cps)) == TRACKING);
		now += i ? 9999 : 10999;
		assert(tick(true) == TRACKING);
		now++;
		assert(tick(true) == LOST && m.reason == GAP);
	}
	tracking();
	now += 20000;
	assert(monitor_step(&m, now, true, SENSE_VI, vi, sizeof(vi)-2) == LOST);
	assert(m.reason == FORMAT);
	arm(&m, now);
	assert(monitor_step(&m, now, false, SENSE_CPS, (char *)cps + 1, sizeof(cps)) == LOST);
	assert(m.reason == FORMAT);
	arm(&m, now);
	assert(monitor_step(&m, now, false, TICK, vi, 0) == LOST && m.reason == FORMAT);
	tracking();
	now += 1000;
	assert(monitor_step(&m, now, true, SENSE_CPS, cps, sizeof(cps)) == LOST);
	tracking();
	now += 20000;
	assert(tick(true) == TRACKING);
	now--;
	assert(tick(true) == LOST);
	arm(&m, now);
	assert(tick(true) == LOST);
	arm(&m, now);
	now += 60000;
	assert(tick(false) == LOST);
	arm(&m, now);
	idle_period(SETTLING, IDLE);
	now += 500;
	assert(tick(true) == STARTING);
	for (int i = 0; i < 3; i++) {
		fresh();
		assert(monitor_step(&m, now, true, SENSE_VI, vi, sizeof(vi)) == STARTING);
		assert(monitor_step(&m, now, true, SENSE_CPS, zero, sizeof(zero)) == STARTING);
	}
	now += 19999;
	assert(tick(true) == STARTING);
	now++;
	assert(tick(true) == LOST && m.reason == EDGE_TIMEOUT);

	arm(&m, now);
	idle_period(SETTLING, IDLE);
	now += 500;
	assert(tick(true) == STARTING);
	for (int n = 0; n < 3; n++) {
		fresh();
		vi[0] = INT16_MIN;
		vi[2] = INT16_MAX;
		assert(monitor_step(&m, now, true, SENSE_CPS, cps, sizeof(cps)) == STARTING);
		assert(monitor_step(&m, now, true, SENSE_VI, vi, sizeof(vi)) ==
		       (n < 2 ? STARTING : LOST));
	}
	assert(tick(false) == LOST && m.reason == BAD_VI);
}

static uint64_t sample_time(void)
{
	return now;
}

static void playhead(void)
{
	uint64_t t = UINT32_MAX - 5000;
	struct probe_clock c = {0};
	uint64_t first = (UINT64_C(63) << 32) | t;
	assert(probe_playhead(&c, first, t, 1280));
	assert(probe_position(&c) == 64);
	assert(probe_playhead(&c, first, t + 7499, 1280));
	uint64_t next = (UINT64_C(543) << 32) | (uint32_t)(t + 10000);
	assert(probe_playhead(&c, next, t + 10000, 1280));
	assert(c.frame == 543 && c.published == t + 10000);
	assert(probe_playhead(&c, next + 10000, t + 20000, 1280));
	for (unsigned i = 0; i < 9; i++) {
		struct probe_clock bad = c;
		uint64_t word = next + 10000, at = t + 20001;
		switch (i) {
		case 0: word--; break;
		case 1: word += 2; break;
		case 2: at += 7499; break;
		case 3: word += UINT64_C(1) << 32; break;
		case 4: word -= UINT64_C(480) << 32; break;
		case 5: word += UINT64_C(3840) << 32; break;
		case 6: word += 10000; at += 9999; break;
		case 7: word += (UINT64_C(480) << 32) + 12000; at += 11999; break;
		case 8: word = 0; break;
		}
		assert(!probe_playhead(&bad, word, at, 8192));
		assert(!probe_playhead(&bad, next + 10001, t + 20001, 1280));
	}
	uint64_t jump = next + 10001 + (UINT64_C(960) << 32);
	struct probe_clock short_write = c;
	assert(!probe_playhead(&short_write, jump, t + 20001, 1503));
	assert(probe_playhead(&c, jump, t + 20001, 1504));
	// A late third period must not put the queue one frame over 1,536.
	struct probe_clock startup = {0};
	for (unsigned i = 0; i <= 8; i++) {
		uint64_t at = t + i * 10000;
		uint64_t word = ((uint64_t)(63 + i * 480) << 32) | (uint32_t)at;
		assert(probe_playhead(&startup, word, at, 4096));
		if (i == 2) assert(1024 + 6 * 256 - probe_position(&startup) == 1536);
	}
	assert(probe_position(&startup) == 64);

	// Frame 1503 includes prefill and completes program frame 479.
	int16_t tail[512 * 4] = {0};
	uint64_t stop = t + 20001;
	tail[(479 - 256) * 4] = 96;
	assert(probe_quiet_tail(&c, stop + 7499, 768, tail, sizeof tail));
	for (int ch = 0; ch < 4; ch++) {
		tail[224 * 4 + ch] = 1;
		assert(!probe_quiet_tail(&c, stop, 768, tail, sizeof tail));
		tail[224 * 4 + ch] = 0;
	}
	tail[511 * 4 + 2] = -1;
	assert(!probe_quiet_tail(&c, stop, 768, tail, sizeof tail));
	tail[511 * 4 + 2] = 0;
	assert(!probe_quiet_tail(&short_write, stop, 768, tail, sizeof tail));
	assert(!probe_quiet_tail(&c, stop - 1, 768, tail, sizeof tail));
	assert(!probe_quiet_tail(&c, stop + 7500, 768, tail, sizeof tail));
	assert(!probe_quiet_tail(&c, stop, 768, tail, sizeof tail - 1));
	assert(!probe_quiet_tail(&c, stop, 768, tail, 287 * 8));
	assert(!probe_quiet_tail(&c, stop, 256, tail, 256 * 8));
	assert(!probe_quiet_tail(&c, stop, 768, NULL, sizeof tail));

	// Recorded Stop position. Keep one buffer and no source audio.
	int16_t ring[3840 * 4] = {0};
	for (int advance = 0; advance < 172; advance++) {
		stop += 10000;
		jump = ((uint64_t)(c.frame + 480) << 32) | (uint32_t)stop;
		assert(probe_playhead(&c, jump, stop, 85504));
	}
	assert(c.frame == 84063);
	ring[2399 * 4 + 2] = 1;
	assert(probe_quiet_tail(&c, stop + 1016, 84480, ring, sizeof ring));
	ring[2400 * 4 + 2] = -1;
	assert(!probe_quiet_tail(&c, stop + 1016, 84480, ring, sizeof ring));
	memset(ring, 0, sizeof ring);
	assert(!probe_quiet_tail(&c, stop, 87040, ring, sizeof ring));
	assert(!probe_quiet_tail(&c, stop, 82944, ring, sizeof ring));
}

static void probe_handoff(void)
{
	_Atomic uint64_t epoch = HEAT_BUSY | 999;
	struct probe_queue q = {0};
	struct probe_block out, empty = {0};
	struct probe_block b = {.vi = 5, .cps = 1, .vtime = 1000, .ctime = 1400, .finish = 1800};
	struct probe_queue unopened = {0};
	probe_end(&unopened);
	assert(!probe_accounted(&unopened, &epoch, 999, 0, 0));
	assert(probe_pop(&unopened, &out, sample_time, &epoch, 999) == STOP);
	// Stop either side of the last relay. Never infer silence from a count.
	for (int fault = 0; fault < 14; fault++) {
		struct probe_queue run = {0};
		struct probe_block last = b;
		for (unsigned i = 0; i < 3; i++) {
			last.seq = i;
			now = last.finish;
			assert(probe_push(&run, &last));
			if (i < 2 || fault == 1)
				assert(probe_pop(&run, &out, sample_time, &epoch, 999) == WRITE);
			last.finish += 5000;
			last.vtime += 5000;
			last.ctime += 5000;
		}
		if (fault != 2) probe_end(&run);
		if (fault == 3) run.stopped = true;
		if (fault == 4) run.slot[0].pcm[1022] = 1;
		if (fault == 5) run.slot[1].pcm[0] = -1;
		if (fault == 6) run.slot[0].seq = 0;
		if (fault == 7) run.consumed = 1;
		if (fault == 8) run.consumed = 4;
		if (fault == 9) run.slot[0].vtime = 4300;
		if (fault == 10) run.slot[1].ctime = 7000;
		assert(probe_silent_discard(&run, &epoch, fault == 11 ? 900 : 999, 768,
		       fault == 12 ? 511 : 512, 6800, fault == 13 ? 18500 : 11800) == (fault < 2));
		assert(!probe_accounted(&run, &epoch, 999, 768, 512));
	}
	for (int i = 0; i < 4096; i++) {
		assert(probe_push(&q, &b));
		now = b.vtime + 7499;
		assert(probe_pop(&q, &out, sample_time, &epoch, 999) == WRITE && !memcmp(&b, &out, sizeof b));
		assert(probe_pop(&q, &out, sample_time, &epoch, 999) == WAIT && !memcmp(&out, &empty, sizeof out));
		b.seq++;
		b.vi++;
		b.cps++;
		b.vtime += 5000;
		b.ctime += 5000;
		b.finish += 5000;
		b.pcm[1022] = i % 193 - 96;
	}
	b.seq = 0;
	b.pcm[0] = 96;
	// Stop before relay, after relay, during write, or after the final write.
	for (int written = -1; written <= 256; written++) {
		struct probe_queue run = {0};
		now = b.finish;
		assert(probe_push(&run, &b));
		if (written >= 0) {
			assert(probe_pop(&run, &out, sample_time, &epoch, 999) == WRITE);
			assert(probe_live(&run, &out, &epoch, 999, now));
		}
		assert(!probe_accounted(&run, &epoch, 999, 256, 256));
		probe_end(&run);
		probe_end(&run);
		if (written >= 0)
			assert(!probe_live(&run, &out, &epoch, 999, now));
		assert(probe_pop(&run, &out, sample_time, &epoch, 999) == STOP);
		assert(!memcmp(&out, &empty, sizeof out) && !run.stopped);
		assert(probe_accounted(&run, &epoch, 999, 256, written < 0 ? 0 : written) ==
		       (written == 256));
		assert(!probe_accounted(&run, &epoch, 999, 257, 257));
		assert(!probe_accounted(&run, &epoch, 998, 256, 256));
		struct probe_block late = b;
		late.seq = 1;
		assert(!probe_push(&run, &late) && run.stopped);
		assert(!probe_accounted(&run, &epoch, 999, 256, 256));
	}
	struct probe_queue old = {0};
	struct probe_block pending = b;
	now = b.finish;
	assert(probe_push(&old, &b));
	pending.seq++;
	assert(probe_push(&old, &pending));
	assert(probe_pop(&old, &out, sample_time, &epoch, 999) == WRITE);
	assert(probe_live(&old, &out, &epoch, 999, now));
	assert(!probe_live(&old, &out, &epoch, 999, b.vtime + 7500));
	epoch = 0;
	epoch = HEAT_BUSY | (now + 1);
	assert(!probe_live(&old, &out, &epoch, 999, now + 2));
	assert(!probe_live(&old, &out, &epoch, now + 1, now + 2));
	assert(probe_pop(&old, &out, sample_time, &epoch, 999) == STOP);
	assert(!memcmp(&out, &empty, sizeof out) && old.consumed == 1);
	epoch = HEAT_BUSY | 999;
	// A producer fault revokes a forwarded copy even with fresh readings and the same owner.
	struct probe_queue failed = {0};
	assert(probe_push(&failed, &b));
	assert(probe_pop(&failed, &out, sample_time, &epoch, 999) == WRITE);
	assert(probe_live(&failed, &out, &epoch, 999, now));
	assert(!probe_push(&failed, &b)); // Repeated sequence.
	assert(!probe_live(&failed, &out, &epoch, 999, now));
	for (int fault = 0; fault < 9; fault++) {
		struct probe_queue test = {0};
		struct probe_block next = b;
		now = b.finish;
		assert(probe_push(&test, &b));
		next.seq++;
		next.vi++;
		next.cps++;
		next.vtime += 5000;
		next.ctime += 5000;
		next.finish += 5000;
		if (fault == 0) next.seq++;
		if (fault == 1) next.pcm[0] = 97;
		if (fault == 2) next.pcm[1023] = 1;
		if (fault == 3) next.ctime = next.finish + 1;
		assert(probe_push(&test, &next) == (fault >= 4));
		if (fault == 4) {
			next.seq++;
			assert(!probe_push(&test, &next));
		}
		if (fault == 5) now = b.vtime + 7500;
		if (fault == 6) test.slot[0].seq++;
		if (fault == 7) test.slot[0].pcm[1022] = -97;
		if (fault == 8) now--;
		assert(probe_pop(&test, &out, sample_time, &epoch, 999) == STOP);
		assert(!memcmp(&out, &empty, sizeof out) && !probe_push(&test, &next));
	}
	const uint64_t lost[] = {0, HEAT_FIRST, HEAT_BUSY, 999, HEAT_BUSY | 998};
	for (size_t i = 0; i < sizeof lost / sizeof *lost; i++) {
		struct probe_queue test = {0};
		now = b.finish;
		assert(probe_push(&test, &b));
		epoch = lost[i];
		assert(probe_pop(&test, &out, sample_time, &epoch, 999) == STOP);
		assert(!memcmp(&out, &empty, sizeof out) && !test.consumed && test.stopped);
	}
	assert(!heat_active(&epoch, HEAT_BUSY | 998));
	epoch = HEAT_FIRST;
	assert(!heat_active(&epoch, INT64_MAX));
	assert(probe_pop(&q, &out, sample_time, &epoch, 999) == STOP);
	for (int i = 0; i < 2; i++) {
		struct probe_queue test = {0};
		uint64_t opened = b.vtime;
		epoch = HEAT_BUSY | opened;
		if (i) {
			b.ctime = opened;
			b.vtime++;
		}
		assert(probe_push(&test, &b));
		assert(probe_pop(&test, &out, sample_time, &epoch, opened) == STOP);
		assert(!memcmp(&out, &empty, sizeof out) && !test.consumed && test.stopped);
	}
}

static void unaligned_replay(void)
{
	// Keep a chronological copy independent of the monitor's wrapped ring.
	int16_t history[4][3840];
	tracking();
	for (int n = 0; n < 24; n++) {
		fresh();
		for (int c = 0; c < 4; c++)
			for (int j = 0; j < 160; j++)
				history[c][160*n+j] = vi[320*(c/2) + 2*j + c%2];
		assert(monitor_step(&m, now, true, SENSE_CPS, cps, sizeof(cps)) == TRACKING);
		assert(monitor_step(&m, now, true, SENSE_VI, vi, sizeof(vi)) == TRACKING);
	}
	struct monitor saved = m;
	uint64_t start = now;
	const int delay[] = { 160, 173, 3840 };
	for (int phase = 0; phase < 160; phase++) {
		for (int d = 0; d < 3; d++) {
			int c = phase % 4, pos = 320*(c/2) + c%2;
			cutoff gate = 0;
			uint16_t id = prepare_output(&gate);
			m = saved;
			now = start;
			assert(publish_feedback(&gate, id, &m));
			assert(check_output(&gate, id, sample_time) == WRITE);
			fresh();
			int16_t source[160];
			for (int j = 0; j < 160; j++) {
				int k = 3840 + phase + j - delay[d];
				source[j] = k < 3840 ? history[c][k] : vi[pos + 2*(k-3840)];
			}
			for (int n = 0; n < 2; n++) {
				if (n)
					fresh();
				for (int j = 0; j < 160; j++) {
					int k = n*160 + j - phase;
					if (k >= 0 && k < 160)
						vi[pos + 2*j] = d == 0 ? source[k] :
							d == 1 ? 300 - source[k] : source[k] + k%8;
				}
				assert(monitor_step(&m, now, true, SENSE_CPS, cps, sizeof(cps)) == TRACKING);
				if (monitor_step(&m, now, true, SENSE_VI, vi, sizeof(vi)) == LOST)
					break;
				assert(publish_feedback(&gate, id, &m));
			}
			assert(m.state == LOST && m.reason == BAD_VI);
			assert(!publish_feedback(&gate, id, &m));
			assert(check_output(&gate, id, sample_time) == STOP);
		}
	}
}

// Keep the program tones and independent sensor noise even when one
// lane loses its pilot. An energy-only check can accept all four lanes.
static void pilot_block(int period, int missing)
{
	fresh();
	for (int c = 0; c < 4; c++) {
		int pos = 320 * (c / 2) + c % 2;
		for (int j = 0; j < 160; j++) {
			double phase = 6.283185307179586 * (period * 160 + j) / 200;
			double tone = 13 * sin((c < 2 ? 20 : 30) * phase);
			if (c != missing)
				tone += (c % 2 ? 45 : 37) * sin(phase);
			vi[pos + 2*j] += (int16_t)lround(tone);
		}
	}
}

static void missing_pilot(void)
{
	// A ramp repeats the fundamental phase, and nearby hum leaks into the bin.
	for (int hz = 0; hz <= 60; hz += 10) {
		if (hz && hz < 40)
			continue;
		struct vi_run run = {0};
		for (int n = 0; n < 6; n++) {
			int16_t lane[160];
			for (int j = 0; j < 160; j++) {
				int t = 160*n + j;
				lane[j] = hz ? 150 + lround(60 * sin(6.283185307179586 * hz * t / 8000))
					     : t / 2;
			}
			enum pilot_level level = pilot_level(&run, lane);
			assert((level == STRONG) == (hz == 40 && n >= 2));
		}
	}
	for (int c = 0; c < 4; c++) {
		tracking();
		cutoff gate = 0;
		uint16_t id = prepare_output(&gate);
		for (int n = 0; n < 28; n++) {
			pilot_block(n, n < 25 ? -1 : c);
			assert(monitor_step(&m, now, true, SENSE_CPS, cps, sizeof(cps)) == TRACKING);
			if (monitor_step(&m, now, true, SENSE_VI, vi, sizeof(vi)) == LOST) {
				assert(n >= 25 && m.reason == BAD_VI);
				assert(!publish_feedback(&gate, id, &m));
				break;
			}
			assert(publish_feedback(&gate, id, &m));
			assert(check_output(&gate, id, sample_time) == WRITE);
		}
		assert(m.state == LOST && check_output(&gate, id, sample_time) == STOP);

		// Partial idle periods break continuity even with the same owner.
		arm(&m, now);
		for (int n = 0; n < 4; n++) {
			pilot_block(n, c);
			assert(vi_edge(&m, true, vi) == COMPLETE);
			if (n == 1)
				assert(vi_edge(&m, true, off) == PARTIAL);
		}

		prime();
		assert(permit(&f, now) == WRITE);
		for (int n = 0; n < 3; n++) {
			pilot_block(n, c);
			if (pair() == STOP)
				break;
		}
		assert(f.failed && permit(&f, now) == STOP);
	}
}

static void silent_start(void)
{
	assert(silent_trigger(0, 1, 1) == TRIGGER_ABORT);
	assert(silent_trigger(1, 0, 1) == TRIGGER_ABORT);
	assert(silent_trigger(2, 1, 1) == TRIGGER_ABORT);
	assert(silent_trigger(1, 2, 1) == TRIGGER_ABORT);
	assert(silent_trigger(1, 1, 9001) == TRIGGER_SILENCE);
	assert(silent_trigger(1, 1, 9002) == TRIGGER_DEFER);
	assert(silent_trigger(14537, 1, 14537) == TRIGGER_DEFER);
	assert(silent_trigger(14537, 20001, 24001) == TRIGGER_SILENCE);
	assert(silent_trigger(14537, 1, 30001) == TRIGGER_ABORT);
	assert(silent_trigger(14537, 40001, 44537) == TRIGGER_ABORT);

	// TICK1221 late trigger. A mixed block must not excuse a rail in
	// the next fully active block, even if the player sent only zeros.
	now = 1;
	arm_silent(&m, now);
	idle_period(SETTLING, IDLE);
	assert(monitor_step(&m, now + 16914, true, TICK, NULL, 0) == STARTING);
	fresh();
	memcpy(vi, off, sizeof(vi));
	vi[318] = 8549;
	vi[319] = -11712;
	assert(monitor_step(&m, now, true, SENSE_CPS, cps, sizeof(cps)) == STARTING);
	assert(monitor_step(&m, now, true, SENSE_VI, vi, sizeof(vi)) == STARTING);
	assert(m.incomplete == 1 && !m.good[0]);
	fresh();
	vi[320] = INT16_MAX;
	assert(monitor_step(&m, now, true, SENSE_CPS, cps, sizeof(cps)) == STARTING);
	assert(monitor_step(&m, now, true, SENSE_VI, vi, sizeof(vi)) == LOST);
	assert(m.reason == BAD_VI);

	for (int lane = 0; lane < 4; lane++) {
		cutoff gate = 0;
		uint16_t id = prepare_output(&gate);
		now = 1;
		arm_silent(&m, now);
		idle_period(SETTLING, IDLE);
		now += 16000;
		assert(tick(true) == STARTING);
		now -= 16000;
		for (int n = 0; n < 5; n++) {
			fresh();
			int pos = 320 * (lane / 2) + lane % 2;
			if (!n)
				vi[pos] = INT16_MIN;
			if (n == 1 || n == 4)
				vi[pos + 318] = 2775;
			assert(monitor_step(&m, now, true, SENSE_CPS, cps, sizeof(cps)) ==
			       (n < 4 ? STARTING : TRACKING));
			assert(monitor_step(&m, now, true, SENSE_VI, vi, sizeof(vi)) ==
			       (n < 3 ? STARTING : TRACKING));
			assert(publish_feedback(&gate, id, &m));
			assert(check_output(&gate, id, sample_time) == (n < 3 ? WAIT : WRITE));
		}
	}

	// Passive playback can already contain audio. It cannot authorize a write.
	arm(&m, now);
	idle_period(SETTLING, IDLE);
	for (int i = 0; i < 2; i++) {
		fresh();
		vi[33] = 1500 + i;
		assert(monitor_step(&m, now, true, SENSE_CPS, cps, sizeof(cps)) == STARTING);
		assert(monitor_step(&m, now, true, SENSE_VI, vi, sizeof(vi)) ==
		       (i ? TRACKING : STARTING));
	}
	cutoff gate = 0;
	uint16_t id = prepare_output(&gate);
	assert(!publish_feedback(&gate, id, &m) && gate == UINT64_MAX);

	arm_silent(&m, now);
	idle_period(SETTLING, IDLE);
	fresh();
	for (int i = 0; i < 160; i++)
		vi[2*i] += 130;
	assert(monitor_step(&m, now, true, SENSE_CPS, cps, sizeof(cps)) == STARTING);
	assert(monitor_step(&m, now, true, SENSE_VI, vi, sizeof(vi)) == STARTING);
	assert(!m.good[0]);
	now += 20000;
	for (int i = 0; i < 160; i++)
		vi[2*i] -= 130;
	assert(monitor_step(&m, now, true, SENSE_VI, vi, sizeof(vi)) == LOST && m.reason == BAD_VI);
}

static cutoff interrupted;
static uint64_t trip_during_read(void)
{
	trip(&interrupted);
	return now;
}

static uint64_t withdraw_during_read(void)
{
	now += 1000;
	assert(tick(false) == SETTLING);
	assert(publish_feedback(&interrupted, 1, &m));
	return now;
}

static uint64_t refresh_at_expiry(void)
{
	if (now == m.last[1]) {
		fresh();
		assert(monitor_step(&m, now, true, SENSE_CPS, cps, sizeof(cps)) == TRACKING);
		assert(monitor_step(&m, now + 1000, true, SENSE_VI, vi, sizeof(vi)) == TRACKING);
		assert(publish_feedback(&interrupted, 1, &m));
		now += 10000;
	}
	return now;
}

static uint64_t delayed_twice(void)
{
	now = m.last[1];
	return refresh_at_expiry();
}

static uint64_t reopen_during_read(void)
{
	withdraw_during_read();
	idle_period(SETTLING, SETTLING);
	idle_period(SETTLING, IDLE);
	assert(publish_feedback(&interrupted, 1, &m));
	assert(prepare_output(&interrupted) == 2);
	return now + 300;
}

static void startup_deadlines(void)
{
	static const unsigned gaps[] = { 9999, 10000, 29999, 30000 };
	for (unsigned i = 0; i < sizeof(gaps) / sizeof(gaps[0]); i++) {
		cutoff gate = 0;
		uint16_t id = prepare_output(&gate);
		now = 1;
		arm_silent(&m, now);
		idle_period(SETTLING, IDLE);
		now += 500;
		assert(tick(true) == STARTING);
		fresh();
		assert(monitor_step(&m, now, true, SENSE_VI, vi, sizeof(vi)) == STARTING);
		assert(monitor_step(&m, now, true, SENSE_CPS, cps, sizeof(cps)) == STARTING);
		assert(publish_feedback(&gate, id, &m));
		assert(check_output(&gate, id, sample_time) == WAIT);
		uint64_t first = now;
		fresh();
		now = first + gaps[i];
		enum monitor_state state = monitor_step(&m, now, true, SENSE_VI, vi, sizeof(vi));
		if (gaps[i] == 9999 || gaps[i] == 30000) {
			assert(state == LOST && m.reason == (gaps[i] == 9999 ? BACKLOG : GAP));
			assert(!publish_feedback(&gate, id, &m));
			assert(check_output(&gate, id, sample_time) == STOP && !prepare_output(&gate));
		} else {
			assert(state == STARTING);
			assert(monitor_step(&m, now, true, SENSE_CPS, cps, sizeof(cps)) == TRACKING);
			assert(publish_feedback(&gate, id, &m));
			assert(check_output(&gate, id, sample_time) == WRITE);
		}
	}
}

static void output_deadlines(void)
{
	// A descheduled check wakes at the old deadline after a fresh pair or reopen.
	tracking();
	now = m.last[1];
	interrupted = 0;
	assert(prepare_output(&interrupted) == 1 && publish_feedback(&interrupted, 1, &m));
	uint64_t updated;
	assert(check_output_until(&interrupted, 1, refresh_at_expiry, &updated) == WRITE);
	assert(updated == m.last[1] + 30000 && updated == now + 20000);
	// Bound the callback even if every clock read spans another publication.
	assert(check_output_until(&interrupted, 1, delayed_twice, &updated) == WAIT && !updated);
	assert(check_output(&interrupted, 1, sample_time) == WRITE);

	tracking();
	now = m.now;
	interrupted = 0;
	assert(prepare_output(&interrupted) == 1 && publish_feedback(&interrupted, 1, &m));
	assert(check_output(&interrupted, 1, reopen_during_read) == STOP);
	assert(check_output(&interrupted, 2, sample_time) == WAIT);

	for (int missing = 0; missing < 2; missing++) {
		cutoff gate = 0;
		uint16_t id = prepare_output(&gate);
		uint64_t deadline = UINT64_MAX;
		assert(check_output_until(&gate, id, sample_time, &deadline) == WAIT && !deadline);
		tracking();
		now = m.now;
		assert(publish_feedback(&gate, id, &m));
		assert(check_output_until(&gate, id, sample_time, &deadline) == WRITE);
		assert(deadline == m.last[1] + 30000);
		uint64_t expires = m.last[missing] + 30000;
		fresh();
		if (missing)
			assert(monitor_step(&m, now, true, SENSE_VI, vi, sizeof(vi)) == TRACKING);
		else
			assert(monitor_step(&m, now, true, SENSE_CPS, cps, sizeof(cps)) == TRACKING);
		assert(publish_feedback(&gate, id, &m));
		now = expires - 1;
		assert(check_output_until(&gate, id, sample_time, &deadline) == WRITE);
		assert(deadline == expires);
		now++;
		assert(check_output_until(&gate, id, sample_time, &deadline) == STOP && !deadline);
		assert(!prepare_output(&gate));
	}
}

static unsigned int reads;
static uint64_t trip_on_confirmation(void)
{
	if (++reads == 2)
		trip(&interrupted);
	return now;
}

static void stop_owner(void)
{
	int16_t pcm[4] = {80, 0, -80, 0};
	cutoff ack = 0;
	uint64_t until;
	tracking();
	now = m.now;
	interrupted = 0;
	assert(prepare_output(&interrupted) == 1 && publish_feedback(&interrupted, 1, &m));
	assert(confirm_output(&interrupted, &interrupted, 1, sample_time, &until) == STOP && !until);
	assert(confirm_output(&interrupted, &ack, 1, sample_time, &until) == WRITE);
	assert(check_confirmed_output(&interrupted, &ack, 1, trip_on_confirmation) == STOP);
	assert(reads == 2 && interrupted == UINT64_MAX);
	reads = 0;
	interrupted = 0;
	assert(prepare_output(&interrupted) == 1 && publish_feedback(&interrupted, 1, &m));
	assert(check_confirmed_probe(&interrupted, &ack, 1, trip_on_confirmation, pcm, 8, false) == STOP);
	assert(reads == 2 && interrupted == UINT64_MAX);
	interrupted = 0;
	assert(prepare_output(&interrupted) == 1 && prepare_output(&interrupted) == 2);
	assert(publish_feedback(&interrupted, 2, &m));
	assert(check_confirmed_output(&interrupted, &ack, 2, sample_time) == STOP);
	assert(check_confirmed_probe(&interrupted, &ack, 2, sample_time, pcm, 8, false) == STOP);
	assert(confirm_output(&interrupted, &ack, 2, sample_time, &until) == STOP && !until);
	assert(check_confirmed_probe(&interrupted, &ack, 2, sample_time, pcm, 8, true) == STOP);
	assert(interrupted == UINT64_MAX);

	for (int awake = 0; awake <= 1; awake++) {
		cutoff gate = 0, confirmed = 0;
		uint16_t id = prepare_output(&gate);
		uint64_t deadline;
		tracking();
		now = m.now;
		assert(confirm_output(&gate, &confirmed, id, sample_time, &deadline) == WAIT);
		assert(!deadline && !confirmed);
		assert(publish_feedback(&gate, id, &m));
		assert(check_confirmed_output(&gate, &confirmed, id, sample_time) == WAIT);
		assert(check_confirmed_probe(&gate, &confirmed, id, sample_time, pcm, 8, false) == WAIT);
		assert(confirm_output(&gate, &confirmed, id, sample_time, &deadline) == WRITE);
		assert(deadline == m.last[1] + 30000 && confirmed == gate);
		assert(check_confirmed_output(&gate, &confirmed, id, sample_time) == WRITE);
		assert(check_confirmed_probe(&gate, &confirmed, id, sample_time, pcm, 8, false) == WRITE);
		// The sensor reader is alive. Only the stop owner has gone quiet.
		now = m.last[1];
		fresh();
		assert(monitor_step(&m, now, true, SENSE_CPS, cps, sizeof(cps)) == TRACKING);
		assert(monitor_step(&m, ++now, true, SENSE_VI, vi, sizeof(vi)) == TRACKING);
		assert(publish_feedback(&gate, id, &m));
		now = deadline - 1;
		assert(check_confirmed_probe(&gate, &confirmed, id, sample_time, pcm, 8, false) == WRITE);
		now++;
		if (awake)
			assert(check_confirmed_probe(&gate, &confirmed, id, sample_time, pcm, 8, false) == STOP);
		assert(confirm_output(&gate, &confirmed, id, sample_time, &deadline) == STOP);
		assert(!deadline && confirmed == UINT64_MAX);
		assert(check_output(&gate, id, sample_time) == WRITE);
		assert(check_confirmed_probe(&gate, &confirmed, id, sample_time, pcm, 8, false) == STOP);
		// The owner latches the fault before Drop. Recovery must not
		// prepare the device even with a fresh confirmation word.
		trip(&gate);
		confirmed = 0;
		assert(!prepare_output(&gate) && !prepare_output(&gate));
		assert(confirm_output(&gate, &confirmed, id, sample_time, &deadline) == STOP);
		assert(gate == UINT64_MAX && !confirmed && !deadline);
	}
}

static void output_cutoff(void)
{
	interrupted = 0;
	uint16_t interrupted_id = prepare_output(&interrupted);
	tracking();
	assert(publish_feedback(&interrupted, interrupted_id, &m));
	assert(check_output(&interrupted, interrupted_id, withdraw_during_read) == WAIT);
	interrupted = 0;
	interrupted_id = prepare_output(&interrupted);
	tracking();
	assert(publish_feedback(&interrupted, interrupted_id, &m));
	assert(check_output(&interrupted, interrupted_id, trip_during_read) == STOP);

	cutoff gate = 0;
	assert(check_output(&gate, 0, sample_time) == STOP);
	uint16_t id = prepare_output(&gate);
	assert(id && check_output(&gate, id, sample_time) == WAIT);
	tracking();
	assert(publish_feedback(&gate, id, &m));
	// Only the voltage/current stream advances. The older supply wins.
	fresh();
	assert(monitor_step(&m, now, true, SENSE_VI, vi, sizeof(vi)) == TRACKING);
	assert(publish_feedback(&gate, id, &m));
	now += 9999;
	assert(tick(true) == TRACKING && publish_feedback(&gate, id, &m));
	assert(check_output(&gate, id, sample_time) == WRITE);
	now++;
	assert(check_output(&gate, id, sample_time) == STOP);
	assert(!publish_feedback(&gate, id, &m) && !prepare_output(&gate));

	gate = 0;
	id = prepare_output(&gate);
	tracking();
	assert(publish_feedback(&gate, id, &m));
	assert(!prepare_output(&gate) && gate == UINT64_MAX);
	assert(!publish_feedback(&gate, id, &m));

	gate = 0;
	id = prepare_output(&gate);
	tracking();
	assert(publish_feedback(&gate, id, &m));
	cutoff first_ack = 0;
	uint64_t until;
	assert(confirm_output(&gate, &first_ack, id, sample_time, &until) == WRITE);
	now += 1000;
	assert(tick(false) == SETTLING && publish_feedback(&gate, id, &m));
	assert(check_confirmed_output(&gate, &first_ack, id, sample_time) == WAIT);
	idle_period(SETTLING, SETTLING);
	assert(m.state == SETTLING && publish_feedback(&gate, id, &m));
	assert(check_output(&gate, id, sample_time) == WAIT);
	idle_period(SETTLING, IDLE);
	assert(m.state == IDLE && publish_feedback(&gate, id, &m));
	uint16_t next = prepare_output(&gate);
	assert(next && next != id);
	assert(!publish_feedback(&gate, id, &m));
	assert(check_output(&gate, next, sample_time) == WAIT);
	assert(check_output(&gate, id, sample_time) == STOP);
	tracking();
	assert(publish_feedback(&gate, next, &m));
	// Reopening with the same receipt time still requires a new Stop owner.
	cutoff stale = gate, second_ack = 0;
	assert(check_confirmed_output(&stale, &first_ack, next, sample_time) == STOP);
	assert(check_confirmed_output(&gate, &second_ack, next, sample_time) == WAIT);
	assert(confirm_output(&gate, &second_ack, next, sample_time, &until) == WRITE);
	assert(check_confirmed_output(&gate, &second_ack, next, sample_time) == WRITE);
	now += 1000;
	assert(tick(false) == SETTLING && publish_feedback(&gate, next, &m));
	assert(check_output(&gate, next, sample_time) == WAIT);
	assert(tick(true) == LOST && !publish_feedback(&gate, next, &m));
	assert(!prepare_output(&gate));

	// Running PCM with both feeds still returning their idle codes.
	gate = 0;
	id = prepare_output(&gate);
	arm_silent(&m, now);
	idle_period(SETTLING, IDLE);
	now += 500;
	assert(tick(true) == STARTING);
	for (int n = 0; n < 3; ++n) {
		now += 20000;
		assert(monitor_step(&m, now, true, SENSE_CPS, zero, sizeof(zero)) == STARTING);
		assert(monitor_step(&m, now, true, SENSE_VI, off, sizeof(off)) ==
		       (n < 2 ? STARTING : LOST));
		assert(publish_feedback(&gate, id, &m) == (n < 2));
		assert(check_output(&gate, id, sample_time) == (n < 2 ? WAIT : STOP));
	}
	assert(m.reason == BAD_VI && !prepare_output(&gate));

	gate = 0;
	id = prepare_output(&gate);
	tracking();
	assert(publish_feedback(&gate, id, &m));
	now--;
	assert(check_output(&gate, id, sample_time) == STOP);
	assert(!prepare_output(&gate));
	gate = (uint64_t)(UINT16_MAX - 1) << 48;
	assert(!prepare_output(&gate) && gate == UINT64_MAX);
}

static void stopping(void)
{
	tracking();
	now += 1000;
	assert(tick(false) == SETTLING);
	struct monitor saved = m;
	for (int lane = 0; lane < 4; lane++) {
		int pos = 320 * (lane / 2) + lane % 2;
		for (int j = 1; j < 160; j++) {
			m = saved;
			off[pos + 2*j] = 145;
			assert(monitor_step(&m, now+20000, false, SENSE_VI, off, sizeof(off)) == LOST);
			assert(m.reason == BAD_VI);
			off[pos + 2*j] = INT16_MIN;
		}
		// A lane can go idle one period before its peer.
		m = saved;
		memcpy(vi, off, sizeof(vi));
		vi[pos ^ 1] = 154;
		assert(vi_edge(&m, false, vi) == PARTIAL);
		vi[pos] = 145;
		assert(vi_edge(&m, false, vi) == INVALID);
	}

	// An early idle receipt does not count. A second full period
	// confirms the first even if the hold straddles 60 ms.
	for (unsigned int delay = 19999; delay <= 20000; delay++) {
		m = saved;
		now = m.edge + delay;
		assert(monitor_step(&m, now, false, SENSE_VI, off, sizeof(off)) == SETTLING);
		assert(monitor_step(&m, now, false, SENSE_CPS, zero, sizeof(zero)) == SETTLING);
		assert(m.good[0] == (delay == 20000) && m.good[1] == m.good[0]);
		cutoff gate = 0;
		uint16_t id = prepare_output(&gate);
		assert(publish_feedback(&gate, id, &m));
		assert(check_output(&gate, id, sample_time) == WAIT);
		assert(!prepare_output(&gate) && gate == UINT64_MAX);
		if (delay < 20000) {
			idle_period(SETTLING, SETTLING);
			now = m.edge + 41000;
			assert(tick(false) == SETTLING);
			idle_period(SETTLING, IDLE);
		}
	}

	m = saved;
	now = m.edge + 20000;
	assert(monitor_step(&m, now, false, SENSE_VI, off, sizeof(off)) == SETTLING);
	assert(monitor_step(&m, now, false, SENSE_CPS, zero, sizeof(zero)) == SETTLING);
	assert(monitor_step(&m, now+20000, false, SENSE_VI, off, sizeof(off)) == SETTLING);
	now += 30000;
	assert(tick(false) == LOST && m.reason == GAP);

	// A healthy VI lane cannot extend the deadline for the first idle CPS period.
	m = saved;
	now = m.edge;
	fresh();
	for (int i = 0; i < 2; i++) {
		assert(monitor_step(&m, now, false, SENSE_CPS, cps, sizeof(cps)) == SETTLING);
		assert(monitor_step(&m, now, false, SENSE_VI, off, sizeof(off)) == SETTLING);
		now += 20000;
	}
	assert(monitor_step(&m, now, false, SENSE_CPS, zero, sizeof(zero)) == LOST);
	assert(m.reason == EDGE_TIMEOUT);
}

static void transfer_limits(void)
{
	int16_t pcm[256 * 4] = {0};
	for (int silent = 0; silent <= 1; silent++) {
		int limit = silent ? 0 : 96;
		pcm[0] = limit;
		pcm[2] = -limit;
		for (int i = 0; i < 8; i++) {
			cutoff gate = 0;
			uint16_t id = prepare_output(&gate);
			assert(check_probe_output(&gate, id, sample_time, pcm, sizeof(pcm), silent) == WAIT);
			tracking();
			assert(publish_feedback(&gate, id, &m));
			assert(check_probe_output(&gate, id, sample_time, pcm, sizeof(pcm), silent) == WRITE);
			int slot = 255 * 4 + i % 4;
			int bad = (i % 2 ? 0 : limit) + 1;
			pcm[slot] = i < 4 ? bad : -bad;
			assert(check_probe_output(&gate, id, sample_time, pcm, sizeof(pcm), silent) == STOP);
			pcm[slot] = 0;
			assert(check_probe_output(&gate, id, sample_time, pcm, sizeof(pcm), silent) == STOP);
			assert(!publish_feedback(&gate, id, &m) && !prepare_output(&gate));
		}
	}
	for (size_t n = 0; n < 8; n++) {
		cutoff gate = 0;
		uint16_t id = prepare_output(&gate);
		assert(check_probe_output(&gate, id, sample_time, pcm, n, true) == STOP);
		assert(gate == UINT64_MAX);
	}
	assert(!valid_probe(NULL, sizeof(pcm), false));
}

static void transitions(void)
{
	// Shift the eight-word startup sequence through every block boundary.
	for (int start = 0; start < 480; start++) {
		arm(&m, 1);
		for (int block = 0; block < 3; block++) {
			for (int c = 0; c < 2; c++)
				for (int j = 0; j < 480; j++) {
					int k = 480 * block + j - start - 2 * c;
					cps[480*c+j] = k < 0 ? 0 : (426u << 10) | (k < 8 ? 0 : 785);
				}
			assert(cps_edge(&m, true, cps) ==
			       (480 * block >= start + 10 ? COMPLETE : PARTIAL));
		}
		cps[0] = 426u << 10;
		assert(cps_edge(&m, true, cps) == INVALID);
	}

	for (int bad = 0; bad < 4; bad++) {
		arm(&m, 1);
		fresh();
		for (int i = 0; i < 8; i++)
			cps[i] = 426u << 10;
		uint32_t invalid[] = { 0, (426u << 10) | 785, 1u << 22, 729u << 10 };
		cps[6] = invalid[bad];
		assert(cps_edge(&m, true, cps) == INVALID);
	}
	arm(&m, 1);
	fresh();
	for (int j = 0; j < 9; j++)
		cps[j] = 426u << 10;
	assert(cps_edge(&m, true, cps) == INVALID);
	fresh();
	arm(&m, 1);
	cps[958] = 0;
	assert(cps_edge(&m, false, cps) == INVALID);
	arm(&m, 1);
	fresh();
	for (int j = 0; j < 102; j++)
		for (int c = 0; c < 4; c++)
			vi[320*(c/2)+2*j+c%2] = INT16_MIN;
	assert(vi_edge(&m, true, vi) == PARTIAL);
	fresh();
	assert(vi_edge(&m, true, vi) == COMPLETE);
	assert(vi_edge(&m, true, vi) == INVALID);
	arm(&m, 1);
	vi[0] = INT16_MIN;
	vi[4] = INT16_MAX;
	assert(vi_edge(&m, true, vi) == PARTIAL);
	vi[0] = 120;
	assert(vi_edge(&m, true, vi) == INVALID);
}

static cutoff sequence, supply_sample, supply_gate;
static uint64_t change_supply(void)
{
	sequence++;
	supply_sample = (UINT64_C(3000) << 48) | 96000;
	sequence++;
	return 97000;
}

static uint64_t finish_supply(void)
{
	if (sequence & 1) {
		supply_sample = (UINT64_C(3000) << 48) | 96000;
		sequence++;
	}
	return now;
}

static uint64_t interrupt_supply(void)
{
	if (!(sequence & 1))
		sequence++;
	return 97000;
}

static void short_packets(struct supply_table t)
{
	struct supply_table tables[2] = {t, t};
	for (int i = 0; i < 14; i++)
		for (int j = 0; j < 13; j++)
			tables[1].dbfs[i][j] -= 3;
	uint32_t steady[240], dip[240];
	for (int i = 0; i < 240; i++)
		steady[i] = (412u << 10) | 744;
	double normal[2][2], limits[2][2];
	uint64_t next = 0;
	struct cps_packet pair[2] = {{0, steady, sizeof(steady)}, {1, steady, sizeof(steady)}};
	assert(short_supply(tables, &next, pair, 1, normal));
	assert(normal[0][1] < normal[0][0]);
	// One dip in the older of two packets, then an early callback.
	memcpy(dip, steady, sizeof dip);
	for (int i = 0; i < 24; i++)
		dip[i] = (412u << 10) | 558;
	struct supply_replay s = {0};
	uint64_t times[] = {5000, 10000};
	pair[0].words = dip;
	assert(replay_supply(&s, tables, 10100, pair, times, 2));
	assert(s.limits[0][0] < normal[0][0] && s.limits[1][0] == normal[1][0]);
	memcpy(limits, s.limits, sizeof limits);
	struct supply_replay prior = s;
	assert(replay_supply(&s, tables, 15433, NULL, NULL, 0));
	assert(s.held && s.received == 10000 && s.next == 2);
	assert(!memcmp(limits, s.limits, sizeof limits));
	struct cps_packet fresh_pair[] = {{2, steady, sizeof steady}, {3, steady, sizeof steady}};
	uint64_t fresh_times[] = {15500, 20400};
	assert(replay_supply(&s, tables, 20766, fresh_pair, fresh_times, 2));
	assert(!s.held && s.next == 4 && !memcmp(normal, s.limits, sizeof normal));
	// The reader got a dip just before the callback but the callback
	// could not see it yet. Do not erase it with the next steady packet.
	for (unsigned lag = 0; lag <= 448; lag++) {
		s = prior;
		uint64_t receipt[] = {15000 - lag, 20000};
		struct cps_packet delayed[] = {{2, dip, sizeof dip}, fresh_pair[1]};
		assert(replay_supply(&s, tables, 15000, NULL, NULL, 0));
		assert(replay_supply(&s, tables, 20333, delayed, receipt, 2));
		assert(!s.held && s.received == 20000 && s.next == 4);
		assert(!memcmp(limits, s.limits, sizeof limits));
	}
	s = prior;
	uint64_t stale[] = {13000, 18000};
	assert(replay_supply(&s, tables, 15100, NULL, NULL, 0));
	assert(!replay_supply(&s, tables, 20500, fresh_pair, stale, 2));
	for (int bad = 0; bad < 10; bad++) {
		s = prior;
		struct cps_packet packet = fresh_pair[0];
		uint64_t t = 15000, call = 15500;
		size_t n = 1;
		switch (bad) {
		case 0: n = 0; s = (struct supply_replay){0}; break;
		case 1: n = 0; call = 17500; break;
		case 2: t = 12499; break;
		case 3: t = 17500; call = t; break;
		case 4: t = call + 1; break;
		case 5: packet.sequence++; break;
		case 6: call = s.checked; break;
		case 7: n = 0; assert(replay_supply(&s, tables, 15000, NULL, NULL, 0)); break;
		case 8: s = (struct supply_replay){0}; packet.sequence = 0; t = 8000; break;
		case 9: call = 17600; break;
		}
		assert(!replay_supply(&s, tables, call, &packet, &t, n));
		assert(s.next == UINT64_MAX && !s.received);
		for (int c = 0; c < 2; c++)
			assert(!s.limits[c][0] && !s.limits[c][1]);
		assert(!replay_supply(&s, tables, 20766, fresh_pair, fresh_times, 2));
	}
	// One alignment cycle has 16 packets but only 15 callbacks.
	for (int side = 0; side < 2; side++)
		for (int tick = 0; tick < 80; tick++) {
			memcpy(dip, steady, sizeof(dip));
			for (int i = 0; i < 24; i++)
				dip[120*side + 24*(tick%5) + i] = (412u << 10) | 558;
			next = 0;
			int seen = 0;
			for (int call = 1; call <= 15; call++) {
				size_t count = call * 256 / 240 - next;
				for (size_t i = 0; i < count; i++)
					pair[i] = (struct cps_packet){next+i,
						next+i == (unsigned)tick/5 ? dip : steady, sizeof(dip)};
				assert(short_supply(tables, &next, pair, count, limits));
				for (int r = 0; r < 2; r++) {
					assert(limits[1-side][r] == normal[1-side][r]);
					assert((limits[side][r] < normal[side][r]) ==
					       (call == ((tick/5+1)*240 + 255)/256));
				}
				seen += limits[side][0] < normal[side][0];
			}
			assert(next == 16 && seen == 1);
		}
	for (int bad = 0; bad < 7; bad++) {
		next = 0;
		pair[0] = (struct cps_packet){0, steady, sizeof(steady)};
		pair[1] = (struct cps_packet){1, steady, sizeof(steady)};
		if (bad == 0) pair[0].sequence++;
		if (bad == 1) pair[1].sequence--;
		if (bad == 2) pair[1].sequence++;
		if (bad == 3) pair[1].bytes--;
		if (bad == 4) next = UINT64_MAX - 1;
		assert(!short_supply(tables, &next, pair, bad == 5 ? 0 : bad == 6 ? 3 : 2, limits));
		assert(next == UINT64_MAX && !short_supply(tables, &next, pair, 1, limits));
		for (int c = 0; c < 2; c++)
			assert(!limits[c][0] && !limits[c][1]);
	}
}

static void supply(void)
{
	struct supply_table t = {0};
	for (int i = 0; i < 13; i++)
		t.volts[i] = 2.5 + .25 * i;
	for (int i = 0; i < 14; i++) {
		t.degrees[i] = -30 + 15 * i;
		for (int j = 0; j < 13; j++)
			t.dbfs[i][j] = t.volts[j] - .01 * t.degrees[i] - 12;
	}
	short_packets(t);
	double db, windows[20][2];
	for (int n = 0; n < 960; n += 24) {
		for (int i = 0; i < 960; i++)
			cps[i] = (412u << 10) | 930;
		for (int i = 0; i < 24; i++)
			cps[n+i] = ((i == 23 ? 440u : 450u) << 10) | (i < 12 ? 465 : 558);
		assert(supply_limit(&t, cps, sizeof(cps), &db));
		double die = (4096. * 440 - 1171456) / 12953 - 10;
		assert(fabs(db - (2.75 - .01 * die - 12)) < 1e-12);
		assert(supply_windows(&t, cps, sizeof(cps), windows));
		// The left and right planes restart in every short packet.
		for (int q = 0; q < 4; q++) {
			uint32_t packet[240];
			double part[5][2];
			for (int c = 0; c < 2; c++)
				memcpy(packet + 120*c, cps + 480*c + 120*q, 120*sizeof(*cps));
			assert(supply_packet(&t, packet, sizeof(packet), 5, part));
			assert(!memcmp(part, windows + 5*q, sizeof(part)));
			assert(!supply_windows(&t, packet, sizeof(packet), windows));
			assert(!supply_packet(&t, packet, sizeof(packet)-1, 5, part));
			assert(!supply_packet(&t, cps, sizeof(cps), 5, part));
			assert(!supply_packet(&t, packet, 48*sizeof(*packet), 1, part));
			packet[239] = 0xfffffca3u;
			memset(part, 0, sizeof(part));
			assert(!supply_packet(&t, packet, sizeof(packet), 5, part));
			for (int i = 0; i < 5; i++)
				assert(!part[i][0] && !part[i][1]);
		}
		double steady = 5 - .01 * ((4096. * 412 - 1171456) / 12953 - 10) - 12;
		for (int i = 0; i < 20; i++)
			for (int c = 0; c < 2; c++)
				assert(fabs(windows[i][c] - (480*c + 24*i == n ? db : steady)) < 1e-12);
	}
	struct supply_table tables[2] = {t, t};
	uint64_t receipt = (UINT64_C(7) << 48) | 90000;
	for (int load = 0; load < 2; load++) {
		tables[load] = t;
		for (int i = 0; i < 14; i++)
			for (int j = 0; j < 13; j++)
				tables[load].dbfs[i][j] = -18;
		uint64_t word = supply_word(tables, cps, sizeof(cps), 95000);
		sequence = 0;
		supply_sample = word;
		supply_gate = receipt;
		now = 97000;
		assert(read_supply(&sequence, &supply_sample, &supply_gate, 7, sample_time) == 4125);
		assert(!read_supply(&sequence, &supply_sample, &supply_gate, 7, change_supply));
		assert(read_supply(&sequence, &supply_sample, &supply_gate, 7, sample_time) == 3000);
		// Begin mid-update. Only the second snapshot can be coherent.
		supply_sample = word;
		sequence++;
		assert(read_supply(&sequence, &supply_sample, &supply_gate, 7, finish_supply) == 3000);
		sequence++;
		now = 120000;
		assert(!read_supply(&sequence, &supply_sample, &supply_gate, 7, finish_supply));
		now = 97000;
		assert(!read_supply(&sequence, &supply_sample, &supply_gate, 7, interrupt_supply));
		assert(!read_supply(&sequence, &supply_sample, &supply_gate, 7, sample_time));
		sequence++;
		trip(&supply_gate);
		assert(!read_supply(&sequence, &supply_sample, &supply_gate, 7, sample_time));
		assert(supply_counts(word, receipt, 7, 119999) == 4125);
		assert(!supply_counts(word, receipt, 7, 120000));
		assert(!supply_counts(word, receipt, 7, 94999));
		assert(!supply_counts(word, receipt, 8, 95000));
		assert(!supply_counts(word, receipt + 5001, 7, 96000));
		assert(!supply_counts(word, receipt - 90000, 7, 95000));
		assert(!supply_counts(word, receipt | STOP_PENDING, 7, 95000));
		assert(!supply_counts(UINT64_MAX, receipt, 7, 95000));
		assert(!supply_word(tables, cps, sizeof(cps), STOP_PENDING));
		assert(!supply_word(tables, cps, sizeof(cps) - 1, 95000));
		tables[load] = t;
	}
	assert(!supply_windows(&t, cps, sizeof(cps), NULL));
	assert(!supply_limit(&t, cps, sizeof(cps)-1, &db));
	cps[959] |= 1u << 22;
	assert(!supply_limit(&t, cps, sizeof(cps), &db));
	cps[959] = (728u << 10) | 465;
	t.dbfs[3][10] = NAN;
	assert(!supply_limit(&t, cps, sizeof(cps), &db));
	t.dbfs[3][10] = -5;
	// Fail inside the last window, after processing the first plane.
	memset(windows, 0, sizeof(windows));
	for (int i = 936; i < 960; i++)
		cps[i] = (728u << 10) | 465;
	t.dbfs[11][0] = NAN;
	assert(!supply_windows(&t, cps, sizeof(cps), windows));
	for (int i = 0; i < 20; i++)
		assert(!windows[i][0] && !windows[i][1]);
	t.dbfs[11][0] = -5;
	assert(supply_windows(&t, cps, sizeof(cps), windows));
	t.volts[12] = t.volts[11];
	assert(!supply_limit(&t, cps, sizeof(cps), &db));
}

static void ambiguous_supply(void)
{
	struct supply_table t = {0};
	double db;
	// Exhaust the packed fields, including idle and out-of-range codes.
	// Only the low byte can be absent in an accepted active word.
	for (unsigned mask = 1; mask < 16; mask++) {
		uint32_t missing = 0;
		for (int byte = 0; byte < 4; byte++)
			if (mask & (1u << byte))
				missing |= 255u << (8 * byte);
		for (uint32_t w = 0; w < (1u << 20); w++) {
			uint32_t x = (w & ~missing) | (0xfffffca3u & missing);
			if (in_domain(x)) {
				assert(mask == 1 && (x & 1023) == 675);
				assert(in_domain(w) && (w & 1023) >= 512 && (w & 1023) <= 767);
				assert((w >> 10) == (x >> 10));
			}
		}
	}
	for (int i = 0; i < 13; i++)
		t.volts[i] = 2.5 + .25 * i;
	for (int i = 0; i < 14; i++)
		t.degrees[i] = -30 + 15 * i;

	// A single unwritten low byte widens just its own window's mean.
	for (int slope = -1; slope <= 1; slope += 2) {
		for (int i = 0; i < 14; i++)
			for (int j = 0; j < 13; j++)
				t.dbfs[i][j] = slope * t.volts[j] - 10;
		for (int i = 0; i < 960; i++)
			cps[i] = (412u << 10) | 674;
		for (int i = 0; i < 960; i++) {
			cps[i]++;
			assert(supply_limit(&t, cps, sizeof(cps), &db));
			int endpoint = slope > 0 ? 512 : 767;
			double mean = (674 * 23 + endpoint) / (24. * 186);
			assert(fabs(db - (slope * mean - 10)) < 1e-12);
			cps[i]--;
		}
	}
	// All 24 bytes can be ambiguous, with the minimum at an interior knot.
	for (int i = 0; i < 24; i++)
		cps[i]++;
	for (int i = 0; i < 14; i++)
		t.dbfs[i][3] = -30;
	assert(supply_limit(&t, cps, sizeof(cps), &db) && fabs(db + 30) < 1e-12);
	for (int j = 0; j < 13; j++)
		t.volts[j] = 2.5 + .125 * j;
	assert(!supply_limit(&t, cps, sizeof(cps), &db));
}

static void music_feedback(void)
{
	double ref[2240];
	int16_t lane[160];
	uint32_t seed = 23;

	for (int i = 0; i < 2240; i++) {
		seed = seed * 1664525u + 1013904223u;
		ref[i] = (int)(seed >> 26) - 32;
	}
	for (int i = 0; i < 160; i++)
		lane[i] = lround(145 + ref[2080 + i] + 40 * cos(i * acos(-1) / 100));
	assert(program_response(ref, lane) == PROGRAM_AGREES);
	lane[10] = INT16_MAX;
	assert(program_response(ref, lane) == PROGRAM_MISMATCH);
	lane[10] = INT16_MIN;
	assert(program_response(ref, lane) == PROGRAM_MISMATCH);

	for (int lag = 160; lag <= 2080; lag++) {
		for (int i = 0; i < 160; i++)
			lane[i] = 145 + ref[2080 + i - lag] + (i % 5 - 2);
		assert(program_response(ref, lane) != PROGRAM_AGREES);
	}
	for (int i = 0; i < 160; i++)
		lane[i] = 145;
	assert(program_response(ref, lane) == PROGRAM_MISMATCH);
	for (int i = 0; i < 160; i++)
		lane[i] += ref[2080 + i];
	ref[0] = NAN;
	assert(program_response(ref, lane) == PROGRAM_UNKNOWN);
	ref[0] = INFINITY;
	assert(program_response(ref, lane) == PROGRAM_UNKNOWN);
	ref[0] = 0;
	// An exact repeat 173 samples back falls between the old 5 ms steps.
	memcpy(ref + 2080 - 173, ref + 2080, 160 * sizeof(*ref));
	assert(program_response(ref, lane) == PROGRAM_UNKNOWN);
	memset(ref, 0, sizeof(ref));
	memset(lane, 0, sizeof(lane));
	assert(program_response(ref, lane) == PROGRAM_UNKNOWN);
	for (int i = 0; i < 160; i++)
		lane[i] = lround(ref[2080 + i] = 40 * sin(i * acos(-1) / 100));
	assert(program_response(ref, lane) == PROGRAM_UNKNOWN);
}

int main(void)
{
	music_feedback();
	ambiguous_supply();
	supply();
	assert(permit(&f, 1) == STOP);
	dsp_packing();
	replay_timing();
	independent_start();
	short_replay();
	probes();
	playhead();
	probe_handoff();
	monitoring();
	unaligned_replay();
	missing_pilot();
	unpaired_activity();
	repeated_milliseconds();
	silent_start();
	startup_deadlines();
	output_deadlines();
	stop_owner();
	output_cutoff();
	stopping();
	transfer_limits();
	transitions();
	begin(&f, 1);
	assert(permit(&f, 60000) == WAIT);
	assert(permit(&f, 60001) == STOP);

	// Thirty-six early receipts cannot shorten the quiet interval.
	now = 1;
	begin(&f, now);
	for (int k = 0; k < 36; k++) {
		fresh();
		now -= 100;
		assert(pair() == WAIT);
	}
	assert(permit(&f, 720000) == WAIT);
	assert(permit(&f, 720001) == WRITE);
	// An unused write must not accumulate across a fresh pair.
	fresh();
	assert(pair() == WAIT);
	assert(permit(&f, now) == WRITE && permit(&f, now + 10000) == WRITE);
	assert(permit(&f, now + 10001) == WAIT);

	prime();
	assert(permit(&f, now) == WRITE && permit(&f, now + 10000) == WRITE);
	assert(permit(&f, now + 10001) == WAIT);
	fresh();
	assert(pair() == WAIT && permit(&f, now) == WRITE);
	assert(permit(&f, now + 19900) == WAIT);
	assert(permit(&f, now + 29900) == STOP);

	// Repeated supply codes can be legitimate. A copied VI lane after
	// release must still stop both sides, even with the polarity flipped.
	prime();
	assert(permit(&f, now) == WRITE);
	fresh();
	for (int k = 0; k < 160; k++)
		vi[321+2*k] = 250 - f.vi.blocks[f.vi.next].lane[0][k];
	rejected();

	for (int c = 0; c < 4; c++) {
		prime();
		assert(permit(&f, now) == WRITE);
		int offset = 320 * (c / 2) + c % 2;
		fresh();
		for (int k = 0; k < 160; k++)
			vi[offset + 2*k] = k%8 - 4;
		rejected();
		prime();
		fresh();
		for (int k = 0; k < 160; k++)
			vi[offset + 2*k] = 125;
		rejected();
		prime();
		fresh();
		for (int k = 0; k < 160; k++)
			vi[offset + 2*k] = 300 - f.vi.blocks[f.vi.next].lane[3-c][k] + k%3;
		rejected();
		prime();
		fresh();
		vi[offset] = -32768;
		rejected();
	}
	uint32_t invalid[] = {0, 1u << 22 | (430u << 10) | 785,
		(430u << 10) | 464, (430u << 10) | 931,
		(222u << 10) | 785, (729u << 10) | 785};
	for (int c = 0; c < 2; c++) {
		for (size_t j = 0; j < sizeof(invalid)/sizeof(invalid[0]); j++) {
			prime();
			fresh();
			cps[480*c+479] = invalid[j];
			rejected();
		}
	}
	prime();
	fresh();
	for (int k = 0; k < 160; k++) vi[320+2*k] = vi[2*k];
	rejected();
	prime();
	fresh();
	vi[21] = 300;
	rejected();
	begin(&f, now);
	fresh();
	for (int k = 0; k < 160; k++) vi[2*k] += 300;
	rejected();
	prime();
	now -= 10001;
	fresh();
	rejected();
	prime();
	fresh();
	assert(observe(&f, now, vi, 1279, now, cps, 3840, now) == STOP);
	prime();
	fresh();
	assert(observe(&f, now, vi, 1280, now, cps, 3839, now) == STOP);
	// A complete but misaligned read must latch Stop before decoding.
	_Alignas(uint32_t) unsigned char raw[sizeof(cps) + 4];
	for (size_t offset = 1; offset < _Alignof(uint32_t); offset++) {
		prime();
		fresh();
		memcpy(raw + offset, cps, sizeof(cps));
		assert(observe(&f, now, vi, sizeof(vi), now, raw + offset,
			       sizeof(cps), now) == STOP);
		assert(permit(&f, now) == STOP);
	}
	prime();
	fresh();
	memcpy(raw + 1, vi, sizeof(vi));
	assert(observe(&f, now, raw + 1, sizeof(vi), now,
		       cps, sizeof(cps), now) == STOP);
	assert(permit(&f, now) == STOP);
	prime();
	assert(permit(&f, now-1) == STOP);
	prime();
	assert(pair() == STOP);
	prime();
	fresh();
	assert(observe(&f, now, vi, 1280, now+1, cps, 3840, now) == STOP);
	prime();
	now++;
	fresh();
	assert(observe(&f, now, vi, 1280, now-20000, cps, 3840, now) == STOP);
	prime();
	now += 40000;
	fresh();
	assert(pair() == STOP);
	prime();
	for (int k = 0; k < 5; k++) { fresh(); assert(pair() == WAIT); }
	fresh();
	assert(pair() == STOP);
	return 0;
}
