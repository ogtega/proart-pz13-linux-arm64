// SPDX-License-Identifier: MIT
// 48 kHz test replay. Supply aligned S16 waveforms or tag the corresponding
// output frames in an uninterrupted stream. Receipt times cannot supply tags.
#include "pz13-feedback.c"
#include "pz13-split.c"

struct vi_packet {
	uint64_t sequence;
	const int16_t *pcm, *program, *vi;
	size_t frames, bytes;
	uint32_t top_cfg1;
};

enum { HISTORY_FRAMES = 4096 };
struct paired_history {
	int64_t end, next;
	int16_t input[HISTORY_FRAMES][2], output[HISTORY_FRAMES][2];
	bool preroll, post_mix;
	struct replay_tail tail;
};

struct playback_edge {
	uint64_t before_us, after_us, before_frame, after_frame;
};

// FIVE1222, before starting the graph, while the PCM owner sends only zeros.
// Discard both prefixes on one late pair. Never use this to rearm playback.
static inline int paired_start_skip(const uint64_t vi[16], const uint64_t cps[16])
{
	int skip = 0;
	for (int d = 0; d < 2; d++) {
		const uint64_t *t = d ? cps : vi;
		if (!t || !t[0] || t[15] > INT64_MAX)
			return -1;
		for (int i = 1; i < 16; i++) {
			if (t[i] <= t[i-1])
				return -1;
			uint64_t dt = t[i] - t[i-1];
			if (dt >= 2500 && dt < 7500)
				continue;
			// Require catch-up over two periods and another ordinary interval.
			if (skip || dt < 7500 || i > 13 || t[i+1] <= t[i] ||
			    t[i+1] - t[i] >= 2500 || t[i+1] - t[i-1] < 9000 ||
			    t[i+1] - t[i-1] > 11000)
				return -1;
			skip = 16;
			i++;
		}
	}
	return skip;
}

static int compare_us(const void *a, const void *b)
{
	uint64_t x = *(const uint64_t *)a, y = *(const uint64_t *)b;
	return (x > y) - (x < y);
}

// FIVE1222 only. Run outside the audio callback during silent startup.
// Estimate ALSA start on the host clock. Zero means stop.
static inline uint64_t paired_playback_us(const struct playback_edge edges[24])
{
	uint64_t play[24];
	if (!edges)
		return 0;
	for (int i = 0; i < 24; i++) {
		const struct playback_edge *e = &edges[i];
		uint64_t n = i + 5, dt = e->after_us - e->before_us;
		// This driver reports the last completed frame, including on wrap.
		if (e->after_frame != n * 480 - 1 || e->before_frame != n * 480 - 481 ||
		    e->before_us < n * 10000 || e->after_us > INT64_MAX ||
		    e->after_us < e->before_us || dt >= 2000 ||
		    (i && e->before_us < edges[i-1].after_us))
			return 0;
		play[i] = e->before_us + dt / 2 - n * 10000;
	}
	qsort(play, 24, sizeof *play, compare_us);
	return play[23] - play[0] < 1100 ? play[12] : 0;
}

// 480-frame PCM periods. The pointer reports the last completed frame.
static uint64_t paired_period(uint64_t submitted, int pending, uint64_t before, uint64_t after)
{
	if (after < before || after > INT64_MAX || after - before >= 2000 ||
	    pending <= 480 || pending > 1920 || submitted < (uint64_t)pending)
		return 0;
	uint64_t frames = submitted - pending + 1;
	return frames % 480 ? 0 : frames / 480;
}

// Short 960-frame lead trial only. Bracket avail_update on the same clock.
static inline bool paired_position_ok(uint64_t start, uint64_t submitted, int pending,
				      uint64_t before, uint64_t after)
{
	uint64_t period = paired_period(submitted, pending, before, after);
	if (!start || start > before || !period || period > INT64_MAX / 10000)
		return false;
	// The pointer is constant for a whole period. Allow the startup spread
	// on either edge, including a query that straddles a period boundary.
	uint64_t elapsed = period * 10000;
	return after - start + 1100 >= elapsed && before - start < elapsed + 11100;
}

// Independent playback check for clock-following replay. Initialize both
// bounds to paired_playback_us(). A zero lower bound latches failure.
struct paired_cursor {
	uint64_t earliest, latest, period, submitted, after;
};

static inline bool paired_follow(struct paired_cursor *c, uint64_t submitted, int pending,
				 uint64_t before, uint64_t after)
{
	uint64_t n = paired_period(submitted, pending, before, after);
	if (!c->earliest || c->latest < c->earliest || c->latest > INT64_MAX ||
	    !n || n < c->period || before < c->after ||
	    (!c->period && (c->earliest != c->latest || c->earliest > before ||
			    submitted > 110 * 480 + 24 * 256)) ||
	    (c->period && (submitted != c->submitted + 256 || n - c->period > 2 ||
			   before - c->after >= 12000)))
		goto stop;
	// Bound each elapsed period to 10 ms ± 10 µs in simulation. Repeated
	// queries of the same period earn no new drift allowance.
	uint64_t steps = n - c->period;
	uint64_t lo = c->earliest + steps * 9990, hi = c->latest + steps * 10010;
	// Do not add the growing uncertainty to the query's edge margin.
	uint64_t predicted = lo + (hi - lo) / 2;
	if (after + 1100 < predicted || before >= predicted + 11100)
		goto stop;
	// Intersect with the observed period, retaining the 1.1 ms edge margin.
	if (before >= 11110 && lo <= before - 11110)
		lo = before - 11110 + 1;
	if (hi > after + 1100)
		hi = after + 1100;
	if (lo > hi)
		goto stop;
	*c = (struct paired_cursor){lo, hi, n, submitted, after};
	return true;
stop:
	c->earliest = 0;
	return false;
}

// Estimate output frame zero relative to VI packet zero. Zero means stop.
static inline uint64_t paired_origin_us(const struct playback_edge edges[24],
					const uint64_t vi_us[80], uint64_t prefix_frames)
{
	uint64_t play = paired_playback_us(edges), vi[72];
	if (!play || !vi_us || prefix_frames % 480 || prefix_frames < 28 * 480 ||
	    prefix_frames > 110 * 480)
		return 0;
	for (int i = 0; i < 80; i++) {
		uint64_t end = (i + 1) * 5000, dt = i ? vi_us[i] - vi_us[i-1] : 5000;
		if (vi_us[i] < end || vi_us[i] > INT64_MAX || dt < 2500 || dt >= 7500)
			return 0;
		if (i >= 8)
			vi[i-8] = vi_us[i] - end;
	}
	qsort(vi, 72, sizeof *vi, compare_us);
	if (vi[68] - vi[3] >= 1000)
		return 0;
	// Empirical offset from two marker trials on this PCM geometry.
	uint64_t first = play + prefix_frames / 480 * 10000 + 6150;
	if (first < vi[3] + 50000 || first > vi[3] + 480000)
		return 0;
	return first - vi[3];
}

// Tag replay packet zero from its absolute VI index. Zero means stop.
static inline int64_t paired_first_frame(uint64_t origin_us, uint64_t first_vi)
{
	if (origin_us < 50000 || origin_us > 480000 || first_vi >= 480000 / 5000)
		return 0;
	int64_t frame = (int64_t)first_vi * 240 - (int64_t)((origin_us + 500) / 1000) * 48 - 1;
	// Keep the whole first packet in silence and within the measured setup's lag bound.
	return frame >= -3200 && frame <= -240 ? frame : 0;
}

static bool save_stereo(int16_t dst[][2], float *const src[2], double gain, bool silent,
			bool require_s16)
{
	for (int i = 0; i < 256; i++)
		for (int c = 0; c < 2; c++) {
			if (silent && src[c][i] != 0)
				return false;
			double sample = nearbyint(src[c][i] * 32768.0 / gain);
			if (!(sample >= INT16_MIN && sample <= INT16_MAX) ||
			    (require_s16 && sample != src[c][i] * 32768.0))
				return false;
			dst[i][c] = sample;
		}
	return true;
}

// The thermal replay must see the same fade as the post-mixer file.
static void fade_program(struct replay_tail *tail, int16_t dry[256][2], float *const out[2])
{
	for (int i = 0; i < 256; i++) {
		float g = tail_gain(tail, !dry[i][0] && !dry[i][1]);
		out[0][i] *= g;
		out[1][i] *= g;
	}
}

static bool aligned_stereo(struct paired_history *h, int64_t frame, uint64_t sequence,
			   int16_t input[480], int16_t output[480])
{
	// Only known silence can be matched before the PCM origin is available.
	if (h->preroll && frame == INT64_MIN) {
		memset(input, 0, 480 * sizeof *input);
		memset(output, 0, 480 * sizeof *output);
		return true;
	}
	if (h->end < 0 || frame < h->end - HISTORY_FRAMES + SPLIT_DELAY ||
	    frame > h->end - 240 || (frame - SPLIT_DELAY) % 48 ||
	    (sequence ? !h->preroll && frame != h->next : h->end != 0))
		return false;
	h->preroll = false;
	for (int j = 0; j < 240; j++) {
		int64_t y = frame + j, x = y - SPLIT_DELAY;
		for (int c = 0; c < 2; c++) {
			input[2*j+c] = x < 0 ? 0 : h->input[x % HISTORY_FRAMES][c];
			output[2*j+c] = y < 0 ? 0 : h->output[y % HISTORY_FRAMES][c];
		}
	}
	h->next = frame + 240;
	return true;
}

struct paired_replay {
	struct coil_replay coils;
	struct supply_replay supply;
	uint64_t received;
	bool held;
	struct paired_history *history;
	int64_t mixer_end;
	bool tracking, post_mix;
	uint64_t opened_us;
	struct paired_heat *owner;
};

// One trusted replay owner. Zero is terminal, including a missing handoff.
struct paired_heat {
	_Atomic uint64_t epoch;
	unsigned unrecovered_ms;
	struct thermal_channel heat[2][2];
	struct power_history power[2];
	struct coil_history history[2];
	double gain;
};

static inline bool paired_active(const struct paired_replay *s)
{
	return !s->owner || heat_active(&s->owner->epoch, s->opened_us);
}

// The pilot follows input delayed by SPLIT_DELAY. Check both histories
// because the last attack may not have reached the program output yet.
static bool paired_program_complete(const struct paired_replay *s)
{
	const struct paired_history *h = s->history;
	if (!h || !h->post_mix || h->preroll || h->end <= 0 || h->end != s->mixer_end ||
	    h->next < h->end - HISTORY_FRAMES + SPLIT_DELAY || h->next > h->end ||
	    s->coils.gate.ramp)
		return false;
	for (int64_t i = h->next < SPLIT_DELAY ? 0 : h->next - SPLIT_DELAY; i < h->end; i++) {
		unsigned slot = i % HISTORY_FRAMES;
		if (h->input[slot][0] || h->input[slot][1] ||
		    (i >= h->next && (h->output[slot][0] || h->output[slot][1])))
			return false;
	}
	return true;
}

static inline bool paired_save_heat(struct paired_heat *m, const struct replay *p,
				    const struct paired_replay *s, uint64_t closed_us)
{
	uint64_t active = HEAT_BUSY | s->opened_us;
	if (s->owner != m || p->session != s || closed_us >= HEAT_BUSY ||
	    !atomic_compare_exchange_strong(&m->epoch, &active, HEAT_BUSY) ||
	    (s->mixer_end && !paired_program_complete(s)) ||
	    !p->started || !p->stream.model.valid || p->source != PACKET_POWER || !p->thermal_ticks ||
	    !s->opened_us || s->received <= s->opened_us || s->supply.received <= s->opened_us ||
	    !s->supply.next || s->supply.next == UINT64_MAX || !s->supply.checked ||
	    closed_us < s->supply.checked || closed_us < s->received ||
	    closed_us < s->supply.received || !(p->thermal > 0 && p->thermal <= 1) ||
	    !(p->packet_gain > 0 && p->packet_gain <= 1)) {
		atomic_store(&m->epoch, 0);
		return false;
	}
	m->gain = fmin(p->thermal, p->packet_gain);
	m->unrecovered_ms = s->coils.unrecovered_ms;
	memcpy(m->power, p->power, sizeof m->power);
	memcpy(m->history, s->coils.history, sizeof m->history);
	memcpy(m->heat, p->heat, sizeof m->heat);
	// The next packet starts at tick zero. Preserve the delayed heating order.
	unsigned slot = p->thermal_ticks % HEAT_DELAY_MS;
	for (int c = 0; c < 2; c++)
		for (int r = 0; r < 2; r++)
			for (unsigned j = 0; j < HEAT_DELAY_MS; j++)
				m->heat[c][r].delayed[j] = p->heat[c][r].delayed[(slot + j) % HEAT_DELAY_MS];
	uint64_t busy = HEAT_BUSY;
	return atomic_compare_exchange_strong(&m->epoch, &busy, closed_us);
}

static inline bool paired_restore_heat(struct paired_heat *m, struct replay *p,
				       struct paired_replay *s)
{
	uint64_t closed = atomic_load(&m->epoch);
	if (!s->opened_us || s->opened_us >= INT64_MAX || s->owner || p->session ||
	    !closed || (closed != HEAT_FIRST && closed >= s->opened_us) ||
	    p->started || !p->stream.model.valid || p->thermal_ticks ||
	    s->supply.checked || s->supply.next || s->received || s->supply.received ||
	    !atomic_compare_exchange_strong(&m->epoch, &closed, HEAT_BUSY))
		goto reject;
	if (closed != HEAT_FIRST) {
		if (!(m->gain > 0 && m->gain <= 1) || m->unrecovered_ms >= PILOT_MISS_LIMIT_MS)
			goto reject;
		s->coils.unrecovered_ms = m->unrecovered_ms;
		memcpy(p->heat, m->heat, sizeof p->heat);
		memcpy(p->power, m->power, sizeof p->power);
		memcpy(s->coils.history, m->history, sizeof m->history);
		p->thermal = p->packet_gain = m->gain;
		s->coils.reacquire[0] = s->coils.reacquire[1] = METER_WARMUP_MS;
	}
	s->owner = m;
	p->session = s;
	uint64_t busy = HEAT_BUSY;
	if (atomic_compare_exchange_strong(&m->epoch, &busy, HEAT_BUSY | s->opened_us))
		return true;
reject:
	atomic_store(&m->epoch, 0);
	s->supply.next = UINT64_MAX;
	p->stream.model.valid = false;
	return false;
}

struct paired_pilot {
	struct pilot_reference reference;
	int64_t end;
	double tick[48];
};

// Analysis only. Read after paired_render, when the entire input tick
// behind the 143-frame mixer delay is already in the history ring.
static inline bool paired_pilot_block(struct paired_pilot *p, const struct paired_replay *s,
				      double wave[256])
{
	const struct paired_history *h = s->history;
	if (!h || !s->tracking || !paired_active(s) || s->supply.next == UINT64_MAX || p->end < 0 ||
	    h->end < 256 || h->end - 256 != p->end)
		goto reject;
	for (int j = 0; j < 256; j++) {
		int64_t x = p->end + j - SPLIT_DELAY;
		if (x >= 0 && x % 48 == 0) {
			int16_t pcm[96];
			for (int i = 0; i < 48; i++)
				memcpy(pcm + 2*i, h->input[(x+i) % HISTORY_FRAMES], 2 * sizeof(*pcm));
			if (!predict_pilot(&p->reference, pcm, p->tick))
				goto reject;
		}
		wave[j] = x < 0 ? 0 : p->tick[x % 48];
	}
	p->end = h->end;
	return true;
reject:
	if (s->owner)
		atomic_store(&s->owner->epoch, 0);
	p->end = -1;
	memset(wave, 0, 256 * sizeof(*wave));
	return false;
}

// Recheck at handoff. A completed callback can expire while waiting for the sink.
static inline bool paired_fresh(const struct paired_replay *s, uint64_t now)
{
	return paired_active(s) && s->supply.next != UINT64_MAX && s->received && s->supply.received &&
	       now - s->received < 7500 && now - s->supply.received < 7500;
}

// Sample once during silent startup. The writer still checks every transfer.
static inline bool paired_start_ready(const struct replay *p, const struct paired_replay *s,
				      uint64_t now)
{
	return s->owner && p->session == s && p->started && p->stream.model.valid &&
	       p->source == PACKET_POWER && s->tracking && s->post_mix &&
	       s->supply.checked && now >= s->supply.checked && paired_fresh(s, now) &&
	       s->supply.next >= METER_WARMUP_MS / 5 && p->thermal_ticks >= METER_WARMUP_MS &&
	       s->coils.meter[0].next == p->thermal_ticks && s->coils.meter[1].next == p->thermal_ticks &&
	       paired_program_complete(s);
}

// Only after the owner verifies drop, amplifier idle and both sensor streams.
// A discarded block must be entirely beyond the estimator's last power update.
static inline bool paired_save_stop(struct paired_heat *m, const struct replay *p,
				    const struct paired_replay *s, const struct probe_queue *q,
				    const struct probe_clock *clock, uint64_t stop_us,
				    uint64_t offered, uint64_t written, uint64_t last_write_us,
				    const int16_t *tail, size_t bytes)
{
	if (s->mixer_end <= 0 || (uint64_t)s->mixer_end != offered ||
	    last_write_us > stop_us || clock->published <= s->opened_us ||
	    !probe_quiet_tail(clock, stop_us, written, tail, bytes))
		goto reject;
	if (offered == written) {
		if (!probe_accounted(q, &m->epoch, s->opened_us, offered, written) ||
		    last_write_us < s->supply.checked || !paired_fresh(s, last_write_us))
			goto reject;
	} else {
		const size_t quiet = 512 * 4 * sizeof(*tail);
		if (!probe_silent_discard(q, &m->epoch, s->opened_us, offered, written,
					  last_write_us, stop_us) ||
		    !s->history || s->history->next > (int64_t)written || bytes < quiet ||
		    !valid_probe(tail + (bytes - quiet) / sizeof(*tail), quiet, true))
			goto reject;
		const struct probe_block *b = &q->slot[(written / 256) % 2];
		if (b->vtime != s->received || b->ctime != s->supply.received ||
		    b->finish < s->supply.checked)
			goto reject;
	}
	return paired_save_heat(m, p, s, stop_us);
reject:
	atomic_store(&m->epoch, 0);
	return false;
}

static bool packet_heat(struct replay *p, const struct coil_packet *packet,
			const int16_t *program, int32_t *linked)
{
	for (int i = 0; i < 5; i++) {
		struct thermal_input input = {.tick = packet->tick[i].tick};
		memcpy(input.coil_q22, packet->tick[i].coil_q22, sizeof(input.coil_q22));
		if (!thermal_step(p, &input, linked))
			return false;
		for (int c = 0; c < 2; c++) {
			double samples[48];
			for (int j = 0; j < 48; j++)
				samples[j] = program[96 * i + 2 * j + c] / 32768.0;
			power_step(&p->power[c], samples);
		}
	}
	return true;
}

struct paired_batch {
	struct vi_packet vi[2];
	struct cps_packet cps[2];
	uint64_t vt[2], ct[2];
	size_t nv, nc;
	int64_t output_frame[2];
};

static bool paired_reject(struct replay *p, struct paired_replay *s, unsigned long frames)
{
	if (s->owner)
		atomic_store(&s->owner->epoch, 0);
	s->supply.next = UINT64_MAX;
	p->stream.model.valid = false;
	for (int c = 4; c < 8; c++)
		memset(p->port[c], 0, frames * sizeof(float));
	return false;
}

// One post-mixer S16 transfer after the ALSA silence prefix. The four
// connected input and output planes each hold a full 256-frame block.
static inline bool paired_mixer_input(struct replay *p, struct paired_replay *s,
				     uint64_t first, const int16_t *pcm, size_t bytes)
{
	const struct paired_history *h = s->history;
	if (!s->owner || p->session != s || !paired_active(s) || !p->stream.model.valid ||
	    !h || !h->post_mix || h->end != s->mixer_end || first != (uint64_t)h->end ||
	    first > INT64_MAX - 256 ||
	    !pcm || (uintptr_t)pcm % _Alignof(int16_t) || bytes != 256 * 4 * sizeof(*pcm))
		return paired_reject(p, s, 256);
	for (int i = 0; i < 256; i++, pcm += 4) {
		if (pcm[1] || pcm[3])
			return paired_reject(p, s, 256);
		p->port[0][i] = pcm[0] * 0x1p-15f;
		p->port[1][i] = pcm[2] * 0x1p-15f;
		p->port[2][i] = p->port[3][i] = 0;
	}
	s->mixer_end += 256;
	return true;
}

// Poll a nonblocking source at each mixer boundary. A late arrival
// can tighten, but never relax, the current callback's new requests.
static inline bool paired_render(struct replay *p, unsigned long frames, struct paired_replay *s,
				const struct section bank[6], const struct pilot_scale scale[2],
				const struct supply_table tables[2],
				uint64_t (*poll_inputs)(void *, struct paired_batch *), void *context,
				uint64_t (*clock_us)(void))
{
	struct paired_history *h = s->history;
	bool silent = h && h->preroll;
	int16_t dry[256][2];
	if (frames != 256 || p->session != (s->owner ? s : NULL) || !paired_active(s) ||
	    (s->mixer_end && (!h || !h->post_mix || h->end != s->mixer_end - 256)) ||
	    !p->stream.model.valid || p->started != !!s->supply.checked ||
	    (p->started && p->source != PACKET_POWER) || !clock_us || !poll_inputs || !tables)
		goto reject;
	// LADSPA may reuse input buffers for output. Publish only complete blocks.
	if (p->started && (s->tracking != !!h || (h && s->post_mix != h->post_mix)))
		goto reject;
	s->tracking = !!h;
	s->post_mix = h && h->post_mix;
	if (h && (h->end < 0 || h->end % 256 || h->end > INT64_MAX - 256 ||
		  !!h->end != p->started || !save_stereo(dry, p->port, 1, silent, s->post_mix)))
		goto reject;
	p->source = PACKET_POWER;
	int32_t linked = 0;
	uint64_t end = 0;
	bool have_supply = false;
	for (unsigned pos = 0; pos < frames;) {
		struct paired_batch b = {0};
		uint64_t now = poll_inputs(context, &b);
		// Both feeds can restart at sequence zero while an old packet is still fresh.
		if ((b.nv && b.vt[0] <= s->opened_us) || (b.nc && b.ct[0] <= s->opened_us))
			goto reject;
		if (now < end || (pos && !paired_fresh(s, now)))
			goto reject;
		uint64_t checked = pos ? 0 : s->supply.checked;
		if ((!pos || b.nv) && !replay_receipts(now, checked, b.vt, b.nv,
						      &s->received, &s->held))
			goto reject;
		if ((!pos || b.nc) && !replay_receipts(now, checked, b.ct, b.nc,
						      &s->supply.received, &s->supply.held))
			goto reject;
		if (!pos)
			s->supply.checked = now;
		if (b.nc) {
			double limits[2][2];
			if (!short_supply(tables, &s->supply.next, b.cps, b.nc, limits))
				goto reject;
			for (int c = 0; c < 2; c++)
				for (int r = 0; r < 2; r++)
					if (!have_supply || limits[c][r] < s->supply.limits[c][r])
						s->supply.limits[c][r] = limits[c][r];
			have_supply = true;
			if (!replay_limits(p, s->supply.limits))
				goto reject;
		}
		for (size_t i = 0; i < b.nv; i++) {
			struct vi_packet *v = b.vi + i;
			int16_t input[480], output[480];
			if (h) {
				if (v->pcm || v->program ||
				    !aligned_stereo(h, b.output_frame[i], v->sequence, input, output))
					goto reject;
				v->pcm = input;
				v->program = output;
			}
			struct coil_packet packet;
			if (!v->program || (uintptr_t)v->program % _Alignof(int16_t) ||
			    !replay_coils(&s->coils, bank, scale, v->sequence, v->pcm, v->frames,
					  v->vi, v->bytes, v->top_cfg1, &packet) ||
			    s->coils.unrecovered_ms >= PILOT_MISS_LIMIT_MS ||
			    !packet_heat(p, &packet, v->program, &linked))
				goto reject;
		}
		if (b.nv) {
			double gain = pow(10, linked / (20.0 * (1 << 23)));
			bool settling = s->coils.reacquire[0] || s->coils.reacquire[1];
			p->packet_gain = settling ? fmin(gain, p->packet_gain) : gain;
		}

		unsigned n = 48 - p->stream.used;
		if (n > frames - pos)
			n = frames - pos;
		for (int c = 0; c < 8; c++)
			p->port[c] += pos;
		split_render(p, n, PACKET_POWER, NULL, NULL, 0);
		for (int c = 0; c < 8; c++)
			p->port[c] -= pos;
		end = clock_us();
		if (!p->stream.model.valid || end < now || !paired_fresh(s, end))
			goto reject;
		pos += n;
	}
	if (h) {
		unsigned slot = h->end % HISTORY_FRAMES;
		if (s->post_mix)
			fade_program(&h->tail, dry, p->port + 4);
		if (!save_stereo(h->output + slot, p->port + 4, split_headroom, silent, false))
			goto reject;
		memcpy(h->input + slot, dry, sizeof dry);
		uint64_t now = clock_us();
		if (now < end || !paired_fresh(s, now))
			goto reject;
		h->end += 256;
	}
	return true;
reject:
	return paired_reject(p, s, frames);
}
