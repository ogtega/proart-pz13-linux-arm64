// SPDX-License-Identifier: MIT
// PZ13 diagnostics only. One owner per pair of open sensor PCMs.
// Times are host observations in microseconds, not DSP acquisition times.
#include <math.h>
#include <stdbool.h>
#include <stdatomic.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

enum decision { STOP = -1, WAIT, WRITE };
struct period { int16_t lane[4][160]; };
struct vi_run {
	int16_t last[8];
	unsigned int count;
	int32_t bins[10];
	unsigned int prior_periods;
};
struct vi_history {
	struct period blocks[24];
	struct vi_run run[4];
	unsigned int next, count;
};
struct feedback {
	struct vi_history vi;
	uint64_t start, last[2], now;
	unsigned int quiet, credit, probe_writes;
	bool released, failed, replay;
};

static inline void begin(struct feedback *f, uint64_t now)
{
	memset(f, 0, sizeof(*f));
	f->now = f->start = now;
	f->last[0] = f->last[1] = now;
}

static enum decision fail(struct feedback *f)
{
	f->failed = true;
	return STOP;
}

// Compare both polarities independently of DC bias.
static bool copied(const int16_t *a, const int16_t *b, int span)
{
	int lo = a[0] - b[0], hi = lo, low = a[0] + b[0], high = low;
	for (int i = 1; i < 160; i++) {
		int d = a[i] - b[i], s = a[i] + b[i];
		if (d < lo) lo = d;
		if (d > hi) hi = d;
		if (s < low) low = s;
		if (s > high) high = s;
		if (hi - lo > span && high - low > span)
			return false;
	}
	return true;
}

enum sample_state { INVALID, PARTIAL, COMPLETE };
enum vi_check { BASELINE, LOW_LEVEL, MONITOR, QUIET_START };

// One millisecond on one raw 8 kHz lane. A failed lane may retain its
// bias. Require exact repetition to distinguish a slow bass trough.
static bool repeated_ms(struct vi_run *run, const int16_t *x)
{
	int lo = x[0], hi = x[0];
	bool same = run->count != 0;
	for (int i = 0; i < 8; i++) {
		if (x[i] < lo) lo = x[i];
		if (x[i] > hi) hi = x[i];
		if (x[i] != run->last[i]) same = false;
		run->last[i] = x[i];
	}
	run->count = hi - lo > 8 ? 0 : same ? run->count + 1 : 1;
	return run->count >= 8;
}

// Compare only the two inputs of one amplifier. A single transient
// can dominate a period, and resonance can raise V/I above four.
static bool sustained(const int16_t *lane)
{
	for (int i = 0; i < 160; i += 40) {
		int64_t sum = 0, squares = 0;
		// Average adjacent samples to suppress alternating tails near 4 kHz.
		for (int j = i; j < i + 40; j += 2) {
			int64_t x = lane[j] + lane[j + 1];
			sum += x;
			squares += x * x;
		}
		if (20 * squares - sum * sum < 20 * 20 * (2 * 24) * (2 * 24))
			return false;
	}
	return true;
}

enum pilot_level { UNCERTAIN, WEAK, STRONG };

// The reduced 40 Hz pilot can be weaker than the sustained activity test.
// Compare two full cycles. Each 5 ms sum cancels the 800/1200 Hz test tones.
static enum pilot_level pilot_level(struct vi_run *run, const int16_t *lane)
{
	int32_t *x = run->bins;
	memmove(x, x + 4, 6 * sizeof(*x));
	for (int i = 0; i < 4; i++) {
		x[6 + i] = 0;
		for (int j = 0; j < 40; j++)
			x[6 + i] += lane[40 * i + j];
	}
	if (run->prior_periods < 2) {
		run->prior_periods++;
		return UNCERTAIN;
	}

	// Five-point fundamental, zero-sum weights scaled by 256. Power
	// is 200^2 / 2 times the squared RMS of the averaged component.
	int64_t a[2], b[2], power[2], drift = 0;
	for (int i = 0; i < 5; i++)
		drift += x[i] - x[i + 5];
	for (int i = 0; i < 2; i++, x += 5) {
		a[i] = (256LL * x[0] + 79LL * (x[1] + x[4]) - 207LL * (x[2] + x[3])) / 256;
		b[i] = (243LL * (x[1] - x[4]) + 150LL * (x[2] - x[3])) / 256;
		power[i] = a[i] * a[i] + b[i] * b[i];
	}
	if (power[0] <= 20000 * 4 * 4 && power[1] <= 20000 * 4 * 4)
		return WEAK;
	// A linear ramp also repeats its phase. Bound the change in cycle means.
	int64_t dot = a[0] * a[1] + b[0] * b[1];
	if (power[0] >= 20000 * 21 * 21 && power[1] >= 20000 * 21 * 21 &&
	    4 * dot >= 3 * power[0] && 4 * dot >= 3 * power[1] &&
	    drift * drift <= dot)
		return STRONG;
	return UNCERTAIN;
}

// A 20 ms replay at any offset contains an aligned 10 ms half.
// Compare the change between its two 5 ms slices. This cancels bias
// and any repeating 1 or 5 ms offset while preserving sensor noise.
static bool replayed_half(const struct vi_history *h, int c, const int16_t *lane)
{
	int16_t prior[240];
	for (unsigned int n = 1; n <= h->count; n++) {
		unsigned int k = (h->next + 24 - n) % 24;
		memcpy(prior, h->blocks[k].lane[c], 160 * sizeof(*prior));
		if (n > 1)
			memcpy(prior + 160, h->blocks[(k + 1) % 24].lane[c], 80 * sizeof(*prior));
		for (int start = 0; start < 160; start += 80) {
			const int16_t *x = lane + start;
			// Bound the lag to 160..3840 samples, including ring wrap.
			int end = n == 1 ? start : 159;
			for (int j = n == 24 ? start : 0; j <= end; j++) {
				const int16_t *y = prior + j;
				bool same = true, inverse = true;
				for (int i = 0; i < 40 && (same || inverse); i++) {
					int a = x[i + 40] - x[i], b = y[i + 40] - y[i];
					same &= a == b;
					inverse &= a == -b;
				}
				if (same || inverse)
					return true;
			}
		}
	}
	return false;
}

static enum sample_state check_vi(struct vi_history *h, const int16_t *vi, enum vi_check check)
{
	struct period block;
	int64_t ac[4];
	// Near matches can be legitimate with correlated stereo material.
	int span = check == MONITOR || check == QUIET_START ? 0 : 2;
	bool quiet = true;

	for (int c = 0; c < 4; c++) {
		int16_t *lane = block.lane[c];
		int64_t total = 0, squares = 0;
		for (int i = 0; i < 160; i++) {
			// TOP_CFG1 = 0. Each speaker plane contains current then voltage.
			int x = vi[320 * (c / 2) + 2 * i + c % 2];
			if (x == INT16_MIN || x == INT16_MAX)
				return INVALID;
			if (x <= -512 || x >= 512) {
				if (check == BASELINE || check == LOW_LEVEL)
					return INVALID;
				quiet = false;
			}
			lane[i] = x;
			total += x;
			squares += x * x;
		}
		int64_t scatter = 160 * squares - total * total;
		// Raw quiet offsets were 108–189 counts. A disconnected lane
		// can still vary near zero. Include DC in this check.
		if (!scatter || squares < 160 * 8 * 8 || replayed_half(h, c, lane))
			return INVALID;
		ac[c] = scatter;
		for (int i = 0; i < 160; i += 8)
			if (repeated_ms(&h->run[c], lane + i))
				return INVALID;
		if (scatter >= 160 * 160 * 8 * 8 || total < 64 * 160 || total > 240 * 160) {
			if (check == BASELINE)
				return INVALID;
			quiet = false;
		}
		for (int j = 0; j < c; j++)
			if (copied(lane, block.lane[j], span))
				return INVALID;
		for (unsigned int k = 0; k < h->count; k++)
			for (int j = 0; j < 4; j++)
				if (copied(lane, h->blocks[k].lane[j], span))
					return INVALID;
	}
	for (int c = 0; c < 4; c++)
		if (ac[c] <= 160 * 160 * 8 * 8 && ac[c ^ 1] >= 160 * 160 * 48 * 48 &&
		    sustained(block.lane[c ^ 1]))
			return INVALID;
	for (int c = 0; c < 4; c += 2) {
		enum pilot_level current = pilot_level(&h->run[c], block.lane[c]);
		enum pilot_level voltage = pilot_level(&h->run[c+1], block.lane[c+1]);
		if ((current == WEAK && voltage == STRONG) ||
		    (voltage == WEAK && current == STRONG))
			return INVALID;
	}
	h->blocks[h->next] = block;
	h->next = (h->next + 1) % 24;
	if (h->count < 24)
		h->count++;
	// Retain the transient in history so its replay cannot qualify as fresh.
	return check == QUIET_START && !quiet ? PARTIAL : COMPLETE;
}

// The two codes can legitimately repeat. Check the observed quiet-test format
// and model input ranges only. Neither code measures coil temperature.
static bool in_domain(uint32_t word)
{
	unsigned int v = word & 1023, die = word >> 10;
	return v >= 465 && v <= 930 && die >= 223 && die <= 728;
}

static bool valid_period(const void *data, size_t bytes, bool supply)
{
	return data && bytes == (supply ? 3840u : 1280u) &&
	       (uintptr_t)data % (supply ? _Alignof(uint32_t) : _Alignof(int16_t)) == 0;
}

static bool valid_cps(const uint32_t *cps)
{
	for (int i = 0; i < 960; i++)
		if (!in_domain(cps[i]))
			return false;
	return true;
}

// Offline replay only. Entries are the lower envelope in dBFS across
// load and calibration assignments at each corner, before interpolation.
struct supply_table {
	double volts[13], degrees[14], dbfs[14][13];
};

static bool increasing(const double *axis, int n)
{
	for (int i = 1; i < n; i++)
		if (!isfinite(axis[i] - axis[i - 1]) || axis[i] <= axis[i - 1])
			return false;
	return true;
}

static bool bracket(const double *axis, int n, double x, int *index, double *fraction)
{
	for (int i = 1; i < n; i++)
		if (axis[i - 1] <= x && x <= axis[i]) {
			*index = i - 1;
			*fraction = (x - axis[i - 1]) / (axis[i] - axis[i - 1]);
			return true;
		}
	return false;
}

// Aligned offline replay only. Each packet starts a new pair of TX2 planes.
static bool supply_packet(const struct supply_table *t, const uint32_t *cps,
			  size_t bytes, int ms, double dbfs[][2])
{
	if (!t || !dbfs || (ms != 5 && ms != 20) || !cps ||
	    bytes != 48 * ms * sizeof(*cps) || (uintptr_t)cps % _Alignof(uint32_t) ||
	    !increasing(t->volts, 13) || !increasing(t->degrees, 14))
		return false;
	double windows[20][2];
	for (int j = 0; j < 48 * ms; j += 24) {
		double limit = 0;
		unsigned int sum = 0, unknown = 0, die = 1023;
		for (int k = j; k < j + 24; k++) {
			if (!in_domain(cps[k]))
				return false;
			unsigned int v = cps[k] & 1023;
			// Reference 52 fills byte zero with 0xa3. Only code 675
			// can match in the active range, even on a genuine reading.
			if (v == 675) {
				v = 512;
				unknown++;
			}
			sum += v;
			if ((cps[k] >> 10) < die)
				die = cps[k] >> 10;
		}
		int first, last, row;
		double left, right, y;
		double low = sum / (24. * 186), high = (sum + 255 * unknown) / (24. * 186);
		if (!bracket(t->volts, 13, low, &first, &left) ||
		    !bracket(t->volts, 13, high, &last, &right) ||
		    !bracket(t->degrees, 14, (4096. * die - 1171456) / 12953 - 10, &row, &y))
			return false;
		// The voltage curve can turn inside the interval. Its minimum
		// lies at an endpoint or a crossed knot of the linear segments.
		for (int col = first; col <= last; col++) {
			const double *a = &t->dbfs[row][col], *b = &t->dbfs[row + 1][col];
			if (!(a[0] <= 0 && a[1] <= 0 && b[0] <= 0 && b[1] <= 0))
				return false;
			double start = (1 - y) * a[0] + y * b[0];
			double end = (1 - y) * a[1] + y * b[1];
			double x = col == first ? left : 0;
			if (end < start)
				x = col == last ? right : 1;
			double value = (1 - x) * start + x * end;
			if (!isfinite(value) || value > 0)
				return false;
			if (value < limit)
				limit = value;
		}
		windows[j / 24 % ms][j / 24 / ms] = limit;
	}
	// Publish neither side if the last reading fails.
	memcpy(dbfs, windows, ms * sizeof(*windows));
	return true;
}

static inline bool supply_windows(const struct supply_table *t, const uint32_t *cps,
				  size_t bytes, double dbfs[20][2])
{
	return supply_packet(t, cps, bytes, 20, dbfs);
}

struct cps_packet {
	uint64_t sequence;
	const uint32_t *words;
	size_t bytes;
};

// Fold a nonempty batch. Keep the lower ceiling even when the second
// packet has recovered.
static inline bool short_supply(const struct supply_table tables[2], uint64_t *next,
				const struct cps_packet *packets, size_t count, double limits[2][2])
{
	double db[2][2] = {0};
	if (!tables || !next || !packets || !limits || !count || count > 2 ||
	    *next >= UINT64_MAX - count)
		goto reject;
	for (size_t i = 0; i < count; i++) {
		const struct cps_packet *p = &packets[i];
		if (p->sequence != *next + i)
			goto reject;
		for (int r = 0; r < 2; r++) {
			double windows[5][2];
			if (!supply_packet(&tables[r], p->words, p->bytes, 5, windows))
				goto reject;
			for (int j = 0; j < 5; j++)
				for (int c = 0; c < 2; c++)
					db[c][r] = fmin(db[c][r], windows[j][c]);
		}
	}
	for (int c = 0; c < 2; c++)
		for (int r = 0; r < 2; r++) {
			limits[c][r] = floor(32768 * pow(10, db[c][r] / 20)) / 32768;
			if (!limits[c][r])
				goto reject;
		}
	*next += count;
	return true;
reject:
	if (limits)
		memset(limits, 0, 4 * sizeof(double));
	if (next)
		*next = UINT64_MAX;
	return false;
}

// Offline replay of 256-frame callbacks at 48 kHz. A callback can arrive
// before the next packet. Carry the limit once without renewing its age.
struct supply_replay {
	uint64_t next, received, checked;
	double limits[2][2];
	bool held;
};

static inline bool replay_receipts(uint64_t now, uint64_t checked, const uint64_t *receipts,
				   size_t count, uint64_t *received, bool *held)
{
	if (now <= checked || (checked && now - checked >= 7500) || count > 2 ||
	    (!count && *held) || (count && !receipts))
		return false;
	// Publication can follow the previous callback even for an earlier read.
	uint64_t last = *received;
	for (size_t i = 0; i < count; i++) {
		uint64_t gap = receipts[i] - last;
		if (!receipts[i] || receipts[i] > now || now - receipts[i] >= 7500 ||
		    (last && (gap < 2500 || gap >= 7500)))
			return false;
		last = receipts[i];
	}
	if (!last || now - last >= 7500)
		return false;
	*received = last;
	*held = !count;
	return true;
}

static inline bool replay_supply(struct supply_replay *s, const struct supply_table tables[2],
				 uint64_t now, const struct cps_packet *packets,
				 const uint64_t *receipts, size_t count)
{
	if (!s)
		return false;
	if (!tables || s->next == UINT64_MAX ||
	    !replay_receipts(now, s->checked, receipts, count, &s->received, &s->held) ||
	    (count && !short_supply(tables, &s->next, packets, count, s->limits)))
		goto reject;
	s->checked = now;
	return true;
reject:
	*s = (struct supply_replay){ .next = UINT64_MAX };
	return false;
}

// Keep the conservative bound when timing or channel assignment is unknown.
static inline bool supply_limit(const struct supply_table *t, const uint32_t *cps,
				size_t bytes, double *dbfs)
{
	double windows[20][2], limit = 0;
	if (!dbfs || !supply_windows(t, cps, bytes, windows))
		return false;
	for (int i = 0; i < 20; i++)
		for (int c = 0; c < 2; c++)
			limit = fmin(limit, windows[i][c]);
	*dbfs = limit;
	return true;
}

static bool timely(struct feedback *f, uint64_t now, uint64_t vi, uint64_t cps)
{
	uint64_t limit = f->quiet ? 30000 : 60000;
	if (f->failed || !f->start || now < f->now ||
	    vi - f->last[0] >= limit || cps - f->last[1] >= limit ||
	    (!f->released && now - f->start >= 840000))
		return false;
	f->now = now;
	return true;
}

// Exactly one complete period from each input. Reject reordering and backlog.
static enum decision accept_pair(struct feedback *f, uint64_t now,
			     const void *vi, size_t vi_bytes, uint64_t vi_time,
			     const void *cps, size_t cps_bytes, uint64_t cps_time, bool replay)
{
	uint64_t skew = vi_time > cps_time ? vi_time - cps_time : cps_time - vi_time;

	// Live checks age both previous readings at the decision time. In a
	// recording, measure gaps on each stream's own receipt timeline.
	if ((f->quiet && f->replay != replay) ||
	    (replay && (vi_time <= f->now || cps_time <= f->now ||
			now - vi_time >= 20000 || now - cps_time >= 20000)) ||
	    !timely(f, now, replay ? vi_time : now, replay ? cps_time : now) ||
	    vi_time <= f->last[0] || cps_time <= f->last[1] ||
	    vi_time - f->last[0] < 10000 || cps_time - f->last[1] < 10000 ||
	    vi_time > now || cps_time > now || skew >= 20000 ||
	    !valid_period(vi, vi_bytes, false) || !valid_period(cps, cps_bytes, true) ||
	    !valid_cps(cps) || check_vi(&f->vi, vi, f->released ? LOW_LEVEL : BASELINE) != COMPLETE)
		return fail(f);

	f->last[0] = vi_time;
	f->last[1] = cps_time;
	if (f->quiet < 36)
		f->quiet++;
	if (replay) {
		f->replay = true;
		if (f->quiet == 36 && vi_time - f->start >= 720000 &&
		    cps_time - f->start >= 720000)
			f->released = true;
		return WAIT;
	}
	// A new pair replaces unused credit. Never save up writes during a pause.
	f->credit = 2;
	return WAIT;
}

static inline enum decision observe(struct feedback *f, uint64_t now,
			     const void *vi, size_t vi_bytes, uint64_t vi_time,
			     const void *cps, size_t cps_bytes, uint64_t cps_time)
{
	return accept_pair(f, now, vi, vi_bytes, vi_time, cps, cps_bytes, cps_time, false);
}

// TICK1221 capture planes to the disconnected DSP's interleaved inputs.
// Use separate, owned buffers. The caller must read TOP_CFG1 while active.
struct dsp_period {
	uint32_t vi[320], cps[960];
};

static void pack_planes(const int16_t *vi, const uint32_t *cps, int frames,
			uint32_t *v, uint32_t *c)
{
	for (int side = 0; side < 2; side++) {
		for (int i = 0; i < frames; i++) {
			const int16_t *pair = vi + 2 * (frames * side + i);
			// Current occupies the high half in the DSP input.
			v[2*i + side] = (uint32_t)(uint16_t)pair[0] << 16 | (uint16_t)pair[1];
		}
		for (int i = 0; i < 3 * frames; i++)
			c[2*i + side] = cps[3 * frames * side + i];
	}
}

static inline enum decision observe_for_replay(struct feedback *f, uint64_t now,
		const int16_t *vi, size_t vi_bytes, uint64_t vi_time,
		const uint32_t *cps, size_t cps_bytes, uint64_t cps_time,
		uint32_t top_cfg1, struct dsp_period *out)
{
	if (!out)
		return fail(f);
	if (top_cfg1 != 0 || accept_pair(f, now, vi, vi_bytes, vi_time,
					cps, cps_bytes, cps_time, true) != WAIT) {
		memset(out, 0, sizeof(*out));
		return fail(f);
	}
	pack_planes(vi, cps, 160, out->vi, out->cps);
	return WAIT;
}

struct short_pair {
	struct cps_packet cps;
	uint64_t vi_sequence, vi_time, cps_time;
	const int16_t *vi;
	size_t vi_bytes;
};

static bool short_format(const struct short_pair *p)
{
	return p->vi && p->vi_bytes == 320 && p->cps.words && p->cps.bytes == 960 &&
	       !((uintptr_t)p->vi % _Alignof(int16_t)) && !((uintptr_t)p->cps.words % _Alignof(uint32_t));
}

struct dsp_short {
	uint32_t vi[80], cps[240];
};

// Memory graph only. The caller owns alignment, freshness and continuity.
static inline bool short_dsp_inputs(const struct short_pair *p, uint32_t top_cfg1,
				    struct dsp_short *out)
{
	if (!out)
		return false;
	memset(out, 0, sizeof(*out));
	if (!p || top_cfg1 || !short_format(p))
		return false;
	for (int i = 0; i < 160; i++)
		if (p->vi[i] == INT16_MIN || p->vi[i] == INT16_MAX)
			return false;
	for (int i = 0; i < 240; i++)
		if (!in_domain(p->cps.words[i]))
			return false;
	pack_planes(p->vi, p->cps.words, 40, out->vi, out->cps);
	return true;
}

static void unpack_vi(int16_t *vi, const struct short_pair *p, int i)
{
	for (int side = 0; side < 2; side++)
		memcpy(vi + 320 * side + 80 * i, p->vi + 80 * side, 80 * sizeof(*vi));
}

// During silent startup, outside the callback. Each reader supplies its
// own latest eight periods. Their sequence numbers need not match.
static inline bool short_baseline(const struct short_pair *pairs, size_t count,
				  uint64_t now, uint32_t top_cfg1)
{
	struct vi_history h = {0};
	int16_t vi[640];
	if (!pairs || count != 8 || top_cfg1 || now > INT64_MAX || !pairs->vi_time || !pairs->cps_time ||
	    pairs->vi_sequence > UINT64_MAX - 8 || pairs->cps.sequence > UINT64_MAX - 8)
		return false;
	for (int i = 0; i < 8; i++) {
		const struct short_pair *p = pairs + i;
		if (!short_format(p) || p->vi_sequence != pairs->vi_sequence + i ||
		    p->cps.sequence != pairs->cps.sequence + i ||
		    p->vi_time > now || p->cps_time > now)
			return false;
		if (i) {
			uint64_t v = p->vi_time - p[-1].vi_time, c = p->cps_time - p[-1].cps_time;
			if (v < 2500 || v >= 7500 || c < 2500 || c >= 7500)
				return false;
		}
		for (int j = 0; j < 240; j++)
			if (!in_domain(p->cps.words[j]))
				return false;
		unpack_vi(vi, p, i % 4);
		if (i % 4 == 3 && check_vi(&h, vi, BASELINE) != COMPLETE)
			return false;
	}
	// One frozen lane can hide in an otherwise changing 20 ms block.
	for (int c = 0; c < 4; c++) {
		const int16_t *lane[8];
		for (int i = 0; i < 8; i++) {
			lane[i] = h.blocks[i/4].lane[c] + 40 * (i%4);
			if (!memcmp(lane[i], lane[i]+1, 39 * sizeof(int16_t)))
				return false;
			for (int j = 0; j < i; j++)
				if (!memcmp(lane[i], lane[j], 40 * sizeof(int16_t)))
					return false;
		}
	}
	return now - pairs[7].vi_time < 7500 && now - pairs[7].cps_time < 7500;
}

// FIVE1222, VI first. Count from zero after discarding any startup prefix.
// The first check permits silent callbacks only. Neither check grants a write.
enum short_phase { SHORT_FAILED = -1, SHORT_WAIT, SHORT_SILENCE, SHORT_CHECKED };
struct short_start {
	enum short_phase phase;
	uint64_t vi, cps;
};

static inline enum short_phase short_prime(struct short_start *s, const struct short_pair *pairs,
					    size_t count, uint32_t top_cfg1, uint64_t (*clock_us)(void))
{
	if (!pairs || count != 8 || !clock_us || top_cfg1 ||
	    (s->phase != SHORT_WAIT && s->phase != SHORT_SILENCE))
		goto fail;
	const struct short_pair *last = pairs + 7;
	uint64_t vi = last->vi_sequence + 1, cps = last->cps.sequence + 1;
	if (!vi || !cps || vi < s->vi || cps < s->cps)
		goto fail;
	if (s->phase == SHORT_WAIT ? vi < 55 || cps < 45 : vi < 58 || cps < 54)
		return s->phase;
	if (vi == s->vi || cps == s->cps)
		goto fail;
	uint64_t start = clock_us();
	if (!short_baseline(pairs, count, start, top_cfg1))
		goto fail;
	uint64_t end = clock_us();
	if (end < start || end - last->vi_time >= 7500 || end - last->cps_time >= 7500)
		goto fail;
	s->vi = vi;
	s->cps = cps;
	return s->phase = s->phase == SHORT_WAIT ? SHORT_SILENCE : SHORT_CHECKED;
fail:
	return s->phase = SHORT_FAILED;
}

// Offline only. Rebuild each plane before running the existing 20 ms
// history checks. Concatenating packets would alternate left and right.
static inline enum decision replay_short_pairs(struct feedback *f, uint64_t *next,
		const struct short_pair *pairs, size_t count, uint32_t top_cfg1, struct dsp_period *out)
{
	int16_t vi[640];
	uint32_t cps[960];
	uint64_t v = f->last[0], c = f->last[1], now = f->now;
	if (!out || !pairs || !next || *next > UINT64_MAX - 4 || count != 4 || f->failed)
		goto reject;
	for (int i = 0; i < 4; i++) {
		const struct short_pair *p = pairs + i;
		if (p->vi_sequence != *next + i || p->cps.sequence != *next + i ||
		    !short_format(p) ||
		    p->vi_time <= now || p->cps_time <= now ||
		    p->vi_time - v < 2500 || p->cps_time - c < 2500 ||
		    p->vi_time - v >= 7500 || p->cps_time - c >= 7500)
			goto reject;
		v = p->vi_time;
		c = p->cps_time;
		now = v > c ? v : c;
		if (now - v >= 5000 || now - c >= 5000)
			goto reject;
		unpack_vi(vi, p, i);
		for (int side = 0; side < 2; side++)
			memcpy(cps + 480 * side + 120 * i, p->cps.words + 120 * side, 120 * sizeof(*cps));
	}
	if (observe_for_replay(f, now, vi, sizeof(vi), v, cps, sizeof(cps), c, top_cfg1, out) != WAIT)
		return STOP;
	*next += 4;
	return WAIT;
reject:
	if (out)
		memset(out, 0, sizeof(*out));
	return fail(f);
}

static enum decision reserve_write(struct feedback *f, uint64_t now, bool probe)
{
	if (f->replay || !timely(f, now, now, now) ||
	    (f->released && probe != (f->probe_writes != 0)))
		return fail(f);
	if (probe && (f->probe_writes >= 16 ||
		      (!f->released && now - f->start >= 100000)))
		return fail(f);
	if (f->quiet < (probe ? 2u : 36u) ||
	    now - f->start < (probe ? 40000u : 720000u) || !f->credit ||
	    now - f->last[0] >= 20000 || now - f->last[1] >= 20000)
		return WAIT;
	f->released = true;
	if (probe)
		f->probe_writes++;
	f->credit--;
	return WRITE;
}

// Call immediately before each 480-frame write. WAIT leaves the source untouched.
// Before the first release the caller feeds zeros. After release WAIT means hold.
static inline enum decision permit(struct feedback *f, uint64_t now)
{
	return reserve_write(f, now, false);
}

static bool valid_probe(const int16_t *pcm, size_t bytes, bool silent)
{
	int limit = silent ? 0 : 96;
	if (!pcm || (uintptr_t)pcm % _Alignof(int16_t) || !bytes || bytes % (4 * sizeof(*pcm)))
		return false;
	for (size_t i = 0; i < bytes / sizeof(*pcm); i++)
		if (pcm[i] < -limit || pcm[i] > limit || (i % 2 && pcm[i]))
			return false;
	return true;
}

// The sink pins opened_us independently, before the first sensor receipt.
#define HEAT_FIRST UINT64_MAX
#define HEAT_BUSY (UINT64_C(1) << 63)
static inline bool heat_active(const _Atomic uint64_t *epoch, uint64_t opened_us)
{
	return opened_us && opened_us < INT64_MAX && atomic_load(epoch) == (HEAT_BUSY | opened_us);
}

// Private diagnostic handoff. One renderer and one sink per open.
struct probe_block {
	uint64_t seq, vi, cps, vtime, ctime, finish;
	int16_t pcm[256 * 4];
};

struct probe_queue {
	_Atomic uint64_t produced, consumed;
	_Atomic bool stopped;
	struct probe_block slot[2];
};

// ALSA Stop can race the last transfer. Freeze the publication count and
// revoke forwarded blocks in the same operation. A fault remains separate.
#define PROBE_ENDED (UINT64_C(1) << 63)
static inline void probe_end(struct probe_queue *q)
{
	atomic_fetch_or(&q->produced, PROBE_ENDED);
}

// After all three participants have stopped. A match says nothing about
// samples left in the device or the reason the application stopped.
static inline bool probe_accounted(const struct probe_queue *q, const _Atomic uint64_t *epoch,
				  uint64_t opened_us, uint64_t offered_frames, uint64_t written_frames)
{
	uint64_t count = offered_frames / 256;
	return count && !(offered_frames % 256) && offered_frames == written_frames &&
	       atomic_load(&q->produced) == (PROBE_ENDED | count) &&
	       atomic_load(&q->consumed) == count && heat_active(epoch, opened_us) &&
	       !atomic_load(&q->stopped);
}

// Private PCM only. High word is the unwrapped last frame relative to
// the graph, low word the owner's monotonic query time in microseconds.
struct probe_clock {
	uint64_t checked, published, advanced;
	uint32_t frame;
};

static inline bool probe_playhead(struct probe_clock *c, uint64_t word, uint64_t now,
				  uint64_t written)
{
	uint32_t frame = word >> 32, age = (uint32_t)now - (uint32_t)word;
	if (now < c->checked || now > INT64_MAX || age >= 7500 || now < age ||
	    now - age < c->published || (c->frame && now - c->checked >= 12000) ||
	    frame < 63 || (frame - 63) % 480 || frame >= written ||
	    frame < c->frame || frame - c->frame > 960 ||
	    (frame == c->frame && now - c->advanced >= 20000)) {
		c->checked = UINT64_MAX;
		return false;
	}
	if (frame != c->frame)
		c->advanced = now;
	c->checked = now;
	c->published = now - age;
	c->frame = frame;
	return true;
}

// ALSA wants the next ring position. The driver gives the last completed index.
static inline uint32_t probe_position(const struct probe_clock *c)
{
	return (c->frame + 1) % 3840;
}

// After probe_accounted, inspect the writer's final PCM including the pilot.
// The clock includes 1,024 prefill frames and reports the last completed index.
static inline bool probe_quiet_tail(const struct probe_clock *c, uint64_t stop_us,
				    uint64_t written, const int16_t *tail, size_t bytes)
{
	const size_t stride = 4 * sizeof(*tail);
	if (!tail || (uintptr_t)tail % _Alignof(int16_t) || bytes % stride ||
	    !written || written % 256 || written > UINT32_MAX - 1024 || bytes / stride > written ||
	    c->frame < 1023 || !c->published || c->published > c->checked ||
	    c->checked > stop_us || stop_us - c->published >= 7500 || stop_us - c->advanced >= 20000)
		return false;
	uint64_t completed = c->frame - 1023;
	if (completed > written || written - completed > 3840 || written - completed > bytes / stride)
		return false;
	size_t pending = (written - completed) * stride;
	return !pending || valid_probe(tail + (bytes - pending) / sizeof(*tail), pending, true);
}

static bool probe_current(const struct probe_block *b, uint64_t now)
{
	return b->vi && b->cps && b->vtime && b->ctime &&
	       b->vtime <= b->finish && b->ctime <= b->finish && b->finish <= now &&
	       now - b->vtime < 7500 && now - b->ctime < 7500;
}

// After quiescence only. Stop can overtake a single published block before
// relay or before write. Both that block and its predecessor must still exist.
static inline bool probe_silent_discard(const struct probe_queue *q, const _Atomic uint64_t *epoch,
				       uint64_t opened_us, uint64_t offered, uint64_t written,
				       uint64_t last_write_us, uint64_t stop_us)
{
	uint64_t n = written / 256, relayed = atomic_load(&q->consumed);
	if (written < 512 || written % 256 || offered <= written || offered - written != 256 ||
	    atomic_load(&q->produced) != (PROBE_ENDED | (n + 1)) || relayed < n || relayed > n + 1 ||
	    atomic_load(&q->stopped) || !heat_active(epoch, opened_us) || last_write_us > stop_us)
		return false;
	const struct probe_block *a = &q->slot[(n - 1) % 2], *b = &q->slot[n % 2];
	return a->seq == n - 1 && b->seq == n && a->vtime > opened_us && a->ctime > opened_us &&
	       b->vi >= a->vi && b->cps >= a->cps && b->vtime >= a->vtime && b->ctime >= a->ctime &&
	       b->finish >= a->finish && probe_current(a, last_write_us) && probe_current(b, stop_us) &&
	       valid_probe(a->pcm, sizeof a->pcm, true) && valid_probe(b->pcm, sizeof b->pcm, true);
}

// Repeat on the forwarded copy immediately before and after the sink write.
static inline bool probe_live(const struct probe_queue *q, const struct probe_block *b,
			      const _Atomic uint64_t *epoch, uint64_t opened_us, uint64_t now)
{
	return b->vtime > opened_us && b->ctime > opened_us && probe_current(b, now) &&
	       heat_active(epoch, opened_us) && !atomic_load(&q->stopped) &&
	       !(atomic_load(&q->produced) & PROBE_ENDED);
}

static inline bool probe_push(struct probe_queue *q, const struct probe_block *b)
{
	uint64_t n = atomic_load(&q->produced);
	if (atomic_load(&q->stopped) || n >= PROBE_ENDED - 1 || n - atomic_load(&q->consumed) >= 2 ||
	    b->seq != n || !probe_current(b, b->finish) ||
	    !valid_probe(b->pcm, sizeof(b->pcm), false)) {
		atomic_store(&q->stopped, true);
		return false;
	}
	q->slot[n % 2] = *b;
	if (!atomic_compare_exchange_strong(&q->produced, &n, n + 1)) {
		atomic_store(&q->stopped, true);
		return false;
	}
	return true;
}

// Copy before releasing the slot. A newer reading cannot extend this block.
static inline enum decision probe_pop(struct probe_queue *q, struct probe_block *out,
				       uint64_t (*clock_us)(void), const _Atomic uint64_t *epoch,
				       uint64_t opened_us)
{
	uint64_t n = atomic_load(&q->consumed), end = atomic_load(&q->produced);
	if (end & PROBE_ENDED) {
		memset(out, 0, sizeof(*out));
		return STOP;
	}
	if (!atomic_load(&q->stopped) && n == end && heat_active(epoch, opened_us)) {
		memset(out, 0, sizeof(*out));
		return WAIT;
	}
	if (end > n && end - n <= 2 && !atomic_load(&q->stopped)) {
		*out = q->slot[n % 2];
		if (out->seq == n && valid_probe(out->pcm, sizeof(out->pcm), false) &&
		    probe_live(q, out, epoch, opened_us, clock_us())) {
			atomic_store(&q->consumed, n + 1);
			return WRITE;
		}
	}
	atomic_store(&q->stopped, true);
	memset(out, 0, sizeof(*out));
	return STOP;
}

// Short onset measurement only. Never promote this open to ordinary playback.
static inline enum decision permit_probe(struct feedback *f, uint64_t now,
					const int16_t *pcm, size_t bytes)
{
	if (bytes != 480 * 4 * sizeof(*pcm) || !valid_probe(pcm, bytes, false))
		return fail(f);
	return reserve_write(f, now, true);
}

// Observe an independently owned playback PCM. No playback authorization.
enum monitor_state { SETTLING, IDLE, STARTING, TRACKING, LOST };
enum monitor_event { TICK, SENSE_VI, SENSE_CPS };
enum { FEED_TIMEOUT_US = 30000 };
enum loss { NONE, CLOCK_ERROR, GAP, EDGE_TIMEOUT, RESTART, FORMAT, BACKLOG, BAD_VI, BAD_CPS };
struct monitor {
	struct vi_history vi;
	uint64_t now, edge, last[2];
	unsigned int good[2];
	enum monitor_state state;
	enum loss reason;
	bool silent_start, stopping;
	unsigned int die_only[2], incomplete, idle_lanes;
};

static inline void arm(struct monitor *m, uint64_t now)
{
	memset(m, 0, sizeof(*m));
	m->now = m->edge = now;
}

static inline void arm_silent(struct monitor *m, uint64_t now)
{
	arm(m, now);
	m->silent_start = true;
}

// Schedule only the silent PCM trigger. A late trigger can split the
// wake transient across VI periods, leaving a rail in an active block.
enum trigger_window { TRIGGER_ABORT, TRIGGER_DEFER, TRIGGER_SILENCE };
static inline enum trigger_window silent_trigger(uint64_t requested, uint64_t idle_vi,
						 uint64_t now)
{
	if (!requested || !idle_vi || now < requested || now < idle_vi ||
	    now - requested >= FEED_TIMEOUT_US || now - idle_vi >= FEED_TIMEOUT_US)
		return TRIGGER_ABORT;
	return now - idle_vi <= 9000 ? TRIGGER_SILENCE : TRIGGER_DEFER;
}

// A VI transition can touch either numeric rail even in silence.
static enum sample_state vi_edge(struct monitor *m, bool running, const int16_t *vi)
{
	unsigned int idle = 0;
	for (int j = 0; j < 640; j++) {
		unsigned int bit = 1u << (2 * (j / 320) + j % 2);
		if (vi[j] == INT16_MIN) {
			idle++;
			if (!running)
				m->idle_lanes |= bit;
		} else if (!running && (m->idle_lanes & bit)) {
			return INVALID;
		}
	}
	if (!running || idle)
		memset(m->vi.run, 0, sizeof(m->vi.run));
	if (!running)
		return idle == 640 ? COMPLETE : PARTIAL;
	if (idle)
		return PARTIAL;
	return check_vi(&m->vi, vi, m->silent_start && m->state == STARTING ? QUIET_START : MONITOR);
}

static enum sample_state cps_edge(struct monitor *m, bool running, const uint32_t *cps)
{
	bool full = true;
	for (int c = 0; c < 2; c++) {
		// Zero means no change yet, 1..8 count leading die-only samples,
		// 9 means the new state has already appeared on this side.
		unsigned int *n = &m->die_only[c];
		for (int j = 0; j < 480; j++) {
			uint32_t x = cps[480 * c + j];
			if (!x) {
				if (!running)
					*n = 9;
				else if (*n)
					return INVALID;
				else
					full = false;
			} else if (in_domain(x)) {
				if (!running && *n)
					return INVALID;
				if (!running)
					full = false;
				else if (*n && *n < 8)
					return INVALID;
				else
					*n = 9;
			} else if (running && *n < 8 && !(x & 1023) &&
				   (x >> 10) >= 223 && (x >> 10) <= 728) {
				(*n)++;
				full = false;
			} else {
				return INVALID;
			}
		}
	}
	return full ? COMPLETE : PARTIAL;
}

static enum monitor_state lost(struct monitor *m, enum loss why)
{
	m->reason = why;
	m->state = LOST;
	return LOST;
}

// Serialize playback edges, reads and periodic ticks on one monotonic clock.
// Losing a feed latches across playback stops until both readers reopen.
static inline enum monitor_state monitor_step(struct monitor *m, uint64_t now,
		bool running, enum monitor_event event, const void *data, size_t bytes)
{
	if (m->state == LOST)
		return LOST;
	if (!m->edge || now < m->now)
		return lost(m, CLOCK_ERROR);
	m->now = now;
	for (int i = 0; i < 2; i++)
		if (m->last[i] && now - m->last[i] >= FEED_TIMEOUT_US)
			return lost(m, GAP);
	if ((m->state == STARTING && now - m->edge >= 80000) ||
	    (m->state == SETTLING && (!m->good[0] || !m->good[1]) &&
	     now - m->edge >= 60000))
		return lost(m, EDGE_TIMEOUT);

	if (running != (m->state == STARTING || m->state == TRACKING)) {
		if (running && m->state != IDLE)
			return lost(m, RESTART);
		m->state = running ? STARTING : SETTLING;
		m->stopping = !running;
		m->edge = now;
		m->good[0] = m->good[1] = 0;
		m->idle_lanes = 0;
		m->incomplete = m->die_only[0] = m->die_only[1] = 0;
	}
	if (event == TICK) {
		if (data || bytes)
			return lost(m, FORMAT);
		return m->state;
	}

	if ((event != SENSE_VI && event != SENSE_CPS) ||
	    !valid_period(data, bytes, event == SENSE_CPS))
		return lost(m, FORMAT);
	int i = event == SENSE_CPS;
	if (m->last[i] && now - m->last[i] < 10000)
		return lost(m, BACKLOG);
	m->last[i] = now;

	enum sample_state sample = i ? cps_edge(m, running, data) : vi_edge(m, running, data);
	if (sample == INVALID || (sample == PARTIAL &&
	    (m->good[i] || (!i && ++m->incomplete > 2))))
		return lost(m, i ? BAD_CPS : BAD_VI);
	// Host receipt time can exclude an early block, never prove acquisition time.
	if (sample == PARTIAL || (m->stopping && now - m->edge < 20000))
		return m->state;
	if (m->good[i] < 2)
		m->good[i]++;
	unsigned int required = running || m->stopping ? 2 : 1;
	if (m->good[0] >= required && m->good[1] >= required) {
		m->state = running ? TRACKING : IDLE;
		m->stopping = false;
	}
	return m->state;
}

// One playback owner and one observer. The high 16 bits identify a
// prepare, the low 48 hold the older receipt time in microseconds.
// Zero permits a new prepare. An all-ones time reserves the current
// prepare during shutdown. An all-ones word latches a fault.
typedef _Atomic uint64_t cutoff;
#define RECEIPT_MASK ((UINT64_C(1) << 48) - 1)
#define STOP_PENDING RECEIPT_MASK

// Private diagnostic handoff. Publish this word before the corresponding
// feedback receipt. A CPS update alone never grants permission to write.
static inline uint64_t supply_word(const struct supply_table tables[2],
				   const uint32_t *cps, size_t bytes, uint64_t received)
{
	double limit = 0;
	if (!tables || !received || received >= STOP_PENDING)
		return 0;
	for (int i = 0; i < 2; i++) {
		double db;
		if (!supply_limit(&tables[i], cps, bytes, &db))
			return 0;
		limit = fmin(limit, db);
	}
	uint64_t counts = (uint64_t)floor(32768 * pow(10, limit / 20));
	return counts ? (counts << 48) | received : 0;
}

// Require the current prepare and a CPS receipt at least as recent as
// the older of its two feeds. The caller must also check the stop owner.
static inline unsigned supply_counts(uint64_t word, uint64_t feedback,
				     uint16_t id, uint64_t now)
{
	uint64_t stamp = word & RECEIPT_MASK, older = feedback & RECEIPT_MASK;
	unsigned counts = word >> 48;
	if (!id || id == UINT16_MAX || id != feedback >> 48 ||
	    !older || stamp < older || stamp == STOP_PENDING || counts > 32768 ||
	    now < stamp || now - older >= FEED_TIMEOUT_US)
		return 0;
	return counts;
}

// The older receipt can stay unchanged across a CPS publication. The
// single writer increments sequence before and after updating both words.
static inline unsigned read_supply(const cutoff *sequence, const cutoff *sample,
				   const cutoff *gate, uint16_t id, uint64_t (*clock_us)(void))
{
	for (int retry = 0; retry < 2; retry++) {
		uint64_t version = atomic_load(sequence);
		// Finish the read before retrying so a busy writer has time to publish.
		uint64_t word = atomic_load(sample);
		uint64_t receipt = atomic_load(gate);
		uint64_t now = clock_us();
		if (!(version & 1) && version == atomic_load(sequence) &&
		    receipt == atomic_load(gate))
			return supply_counts(word, receipt, id, now);
	}
	return 0;
}

static inline enum decision trip(cutoff *gate)
{
	atomic_store(gate, UINT64_MAX);
	return STOP;
}

static inline uint16_t prepare_output(cutoff *gate)
{
	uint64_t old = atomic_load(gate);
	uint64_t next = (old >> 48) + 1;
	// A new owner must not displace tracking or a pending stop.
	if ((old & RECEIPT_MASK) || next >= UINT16_MAX ||
	    !atomic_compare_exchange_strong(gate, &old, next << 48)) {
		trip(gate);
		return 0;
	}
	return next;
}

// Bind the observer to the prepare seen at the start of playback.
// Never refresh the timestamp using a tick or the faster feed alone.
static inline bool publish_feedback(cutoff *gate, uint16_t id, const struct monitor *m)
{
	uint64_t old = atomic_load(gate);
	if (!id || id == UINT16_MAX || id != old >> 48)
		return false;
	uint64_t previous = old & RECEIPT_MASK;
	uint64_t stamp = m->stopping ? STOP_PENDING : 0;
	if (m->state == TRACKING)
		stamp = m->last[0] < m->last[1] ? m->last[0] : m->last[1];
	if (!m->silent_start || m->state == LOST ||
	    (previous == STOP_PENDING && !m->stopping && m->state != IDLE) ||
	    (m->state == TRACKING &&
	    (!stamp || stamp >= STOP_PENDING || stamp > m->now ||
	     stamp < previous || m->now - stamp >= FEED_TIMEOUT_US))) {
		trip(gate);
		return false;
	}
	uint64_t update = ((uint64_t)id << 48) | stamp;
	return atomic_compare_exchange_strong(gate, &old, update);
}

// Bound a wait for PCM space by the older sensor receipt. A refresh during
// the clock read can cause an early wake. Always recheck before writing.
static inline enum decision check_output_until(cutoff *gate, uint16_t id,
		uint64_t (*clock_us)(void), uint64_t *deadline_us)
{
	*deadline_us = 0;
	uint64_t value = atomic_load(gate);
	uint64_t stamp;
	for (int retry = 0; ; retry++) {
		if (!id || id == UINT16_MAX || id != value >> 48)
			return STOP;
		stamp = value & RECEIPT_MASK;
		if (!stamp || stamp == STOP_PENDING)
			return WAIT;
		uint64_t now = clock_us();
		if (now >= stamp && now - stamp < FEED_TIMEOUT_US)
			break;
		// Expire only the receipt we timed. A newer pair or a new
		// prepare may have arrived while this thread was asleep.
		if (atomic_compare_exchange_strong(gate, &value, UINT64_MAX))
			return STOP;
		if (retry || now < stamp)
			return id == value >> 48 ? WAIT : STOP;
	}
	// The observer can stop or withdraw this prepare during the clock read.
	value = atomic_load(gate);
	if (id != value >> 48)
		return STOP;
	uint64_t current = value & RECEIPT_MASK;
	if (!current || current == STOP_PENDING)
		return WAIT;
	*deadline_us = stamp + FEED_TIMEOUT_US;
	return WRITE;
}

// Recheck after copying into a private buffer. WAIT and STOP must emit zeros.
static inline enum decision check_output(cutoff *gate, uint16_t id, uint64_t (*clock_us)(void))
{
	uint64_t deadline;
	return check_output_until(gate, id, clock_us, &deadline);
}

// Validate the entire four-slot diagnostic transfer before sampling the clock.
static inline enum decision check_probe_output(cutoff *gate, uint16_t id,
		uint64_t (*clock_us)(void), const int16_t *pcm, size_t bytes, bool silent)
{
	if (!valid_probe(pcm, bytes, silent))
		return trip(gate);
	return check_output(gate, id, clock_us);
}

// Independent stop owner. Forward only the receipt actually checked, never
// the wake time. Use a separate, initially zero confirmation per prepare.
static inline enum decision confirm_output(cutoff *gate, cutoff *confirmed, uint16_t id,
		uint64_t (*clock_us)(void), uint64_t *deadline_us)
{
	uint64_t deadline;
	*deadline_us = 0;
	if (gate == confirmed)
		return STOP;
	enum decision d = check_output_until(gate, id, clock_us, &deadline);
	if (d != WRITE)
		return d;
	uint64_t old = atomic_load(confirmed);
	uint64_t receipt = ((uint64_t)id << 48) | (deadline - FEED_TIMEOUT_US);
	// A late wake must not revive an expired confirmation, even if the
	// reader kept publishing while both the stop owner and writer slept.
	if (old && (old > receipt || check_output(confirmed, id, clock_us) != WRITE))
		return STOP;
	if (!atomic_compare_exchange_strong(confirmed, &old, receipt))
		return STOP;
	*deadline_us = deadline;
	return WRITE;
}

// The startup coordinator can check readiness before the player has
// samples. A transfer must still check its actual buffer on both sides.
static inline enum decision check_confirmed_output(cutoff *gate, cutoff *confirmed,
		uint16_t id, uint64_t (*clock_us)(void))
{
	if (gate == confirmed)
		return trip(gate);
	enum decision d = check_output(gate, id, clock_us);
	if (d != WRITE)
		return d;
	if (!atomic_load(confirmed))
		return WAIT;
	// Time the older receipt last. A newer sensor reading must not
	// extend a confirmation that expired while we sampled the clock.
	uint64_t deadline;
	d = check_output_until(confirmed, id, clock_us, &deadline);
	if (d != WRITE)
		return d;
	uint64_t current = atomic_load(gate);
	if (current >> 48 != id)
		return STOP;
	uint64_t stamp = current & RECEIPT_MASK;
	if (!stamp || stamp == STOP_PENDING)
		return WAIT;
	return stamp >= deadline - FEED_TIMEOUT_US ? WRITE : STOP;
}

static inline enum decision check_confirmed_probe(cutoff *gate, cutoff *confirmed,
		uint16_t id, uint64_t (*clock_us)(void), const int16_t *pcm, size_t bytes, bool silent)
{
	if (!valid_probe(pcm, bytes, silent))
		return trip(gate);
	return check_confirmed_output(gate, confirmed, id, clock_us);
}

// Offline or passive diagnostics. Compare one 8 kHz sensor lane with its
// predicted response at the fixed alignment, never realigning on suspect data.
enum program_result { PROGRAM_UNKNOWN, PROGRAM_AGREES, PROGRAM_MISMATCH };

// One 20 ms reading against 280 ms of predicted sensor counts ending
// at the same sample. Compare against silence and 20–260 ms of delay.
static inline enum program_result program_response(const double reference[2240],
						  const int16_t lane[160])
{
	double sn[160], cs[160], error[160];
	double sum = 0, ss = 0, cc = 0;

	for (int i = 0; i < 2240; i++)
		if (!(fabs(reference[i]) <= 32768))
			return PROGRAM_UNKNOWN;

	for (int i = 0; i < 160; i++) {
		double t = (i - 79.5) * acos(-1) / 100;
		sn[i] = sin(t);
		cs[i] = cos(t);
		sum += cs[i];
	}
	// Remove bias and the 40 Hz pilot using three orthogonal vectors.
	for (int i = 0; i < 160; i++) {
		cs[i] -= sum / 160;
		ss += sn[i] * sn[i];
		cc += cs[i] * cs[i];
	}
	for (int i = 0; i < 160; i++) {
		sn[i] /= sqrt(ss);
		cs[i] /= sqrt(cc);
	}

	for (int i = 0; i < 160; i++) {
		if (lane[i] == INT16_MIN || lane[i] == INT16_MAX)
			return PROGRAM_MISMATCH;
		error[i] = lane[i] - reference[i + 2080];
	}

	// Process error first, then silence and each earlier reference.
	double e = 0;
	for (int j = -2; j <= 1920; j++) {
		double dc = 0, a = 0, b = 0, norm = 0, dot = 0;
		double *block = error;
		double x[160];

		if (j != -2) {
			block = x;
			for (int i = 0; i < 160; i++)
				x[i] = (j < 0 ? 0 : reference[j + i]) - reference[2080 + i];
		}
		// Suppress the band where the two sample-rate converters differ most.
		double prior = block[0];
		for (int i = 0; i < 160; i++) {
			double v = (prior + 2 * block[i] + block[i < 159 ? i + 1 : i]) / 4;
			prior = block[i];
			dc += v;
			a += v * sn[i];
			b += v * cs[i];
			norm += v * v;
			if (j == -2)
				error[i] = v;
			else
				dot += v * error[i];
		}
		// Subtract the three projections to obtain residual mean square.
		double d = (norm - dc * dc / 160 - a * a - b * b) / 160;
		if (j == -2) {
			e = d;
			for (int i = 0; i < 160; i++)
				error[i] -= dc / 160 + a * sn[i] + b * cs[i];
			continue;
		}
		// Below 3 counts RMS the two predictions are too similar.
		if (d < 9)
			return PROGRAM_UNKNOWN;
		// The silence comparison gives the expected signal power.
		if (j < 0) {
			if (e > 9 + 0.16 * d)
				return PROGRAM_MISMATCH;
			if (e > 9 + 0.09 * d)
				return PROGRAM_UNKNOWN;
		}
		if (e >= 0.5 * d)
			return PROGRAM_UNKNOWN;
		// The error may cover at most a quarter of the way to a stale reading.
		if (fabs(dot) > 0.25 * 160 * d)
			return PROGRAM_UNKNOWN;
	}
	return PROGRAM_AGREES;
}
