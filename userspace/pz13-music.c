// SPDX-License-Identifier: MIT
// Stereo Music processing for the PZ13 speakers. The amplifier feedback loop
// is separate. Never use a digital peak check as a substitute for that loop.
#include <ladspa.h>
#include <math.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

enum { STEP = 256, LAP = 64, WIN = STEP + LAP, LEAD = 48, TAPS = LEAD + 513,
       BANDS = 20, GROUPS = 3, TAIL = WIN + TAPS - 1 };
static const double pi = 3.141592653589793;
// Measured with a flat response through the Windows Music limiter.
static const float ceiling = .9999f;

// Fit to tone and impulse measurements. Each row describes a tapered sinc
// crossover and a piecewise linear power meter on the 37.5 + 75n Hz grid.
// The last band takes the residual. Meter knots are in thousandths.
static const struct {
	double hz, width, exponent;
	unsigned int first, stride, count;
	unsigned short weight[24];
} band[BANDS] = {
	{    84.2,  148.1, 0.386,   0, 1, 10, { 734, 118, 36, 19, 10, 5, 2, 2, 1, 0 } },
	{   192.4,  124.3, 1.350,   0, 1, 11, { 253, 751, 295, 57, 25, 12, 5, 1, 0, 1, 1 } },
	{   297.9,  133.3, 2.033,   0, 1, 12, { 8, 108, 590, 457, 88, 25, 11, 6, 5, 3, 1, 0 } },
	{   404.8,  152.8, 2.187,   0, 1, 13, { 1, 12, 54, 396, 546, 192, 36, 14, 6, 3, 3, 2, 1 } },
	{   564.4,  288.7, 0.816,   0, 1, 16, { 0, 8, 17, 52, 294, 671, 610, 287, 79, 28, 14, 6, 3, 3, 2, 2 } },
	{   779.7,  277.8, 1.534,   1, 1, 18, { 2, 5, 11, 29, 85, 315, 641, 767, 596, 319, 115, 39, 17, 9, 5, 3, 1, 1 } },
	{   992.1,  293.6, 2.116,   2, 1, 20, { 1, 2, 5, 8, 16, 37, 125, 346, 599, 684, 525, 284, 111, 38, 16, 9, 5, 3, 1, 0 } },
	{  1206.0,  345.9, 2.032,   4, 1, 20, { 0, 1, 3, 5, 11, 22, 57, 169, 382, 575, 596, 439, 241, 104, 39, 16, 8, 4, 2, 1 } },
	{  1526.8,  417.4, 2.127,   6, 1, 24, { 0, 1, 4, 7, 13, 22, 44, 109, 263, 489, 685, 762, 694, 526, 337, 183, 86, 38, 19, 11, 6, 3, 1, 0 } },
	{  1954.5,  518.5, 2.120,  11, 2, 13, { 1, 4, 18, 111, 441, 781, 779, 478, 179, 40, 7, 2, 0 } },
	{  2594.6,  664.0, 2.171,  14, 3, 12, { 1, 7, 6, 167, 689, 943, 727, 272, 36, 7, 2, 0 } },
	{  3448.6,  861.7, 2.165,  24, 3, 11, { 0, 3, 75, 417, 828, 999, 839, 474, 146, 19, 0 } },
	{  4304.0, 1050.7, 2.221,  34, 3, 13, { 0, 3, 42, 227, 597, 885, 848, 570, 260, 72, 11, 1, 0 } },
	{  5371.8, 1284.3, 2.277,  46, 3, 14, { 0, 9, 78, 279, 600, 860, 893, 713, 439, 198, 60, 8, 0, 0 } },
	{  6653.5, 1569.9, 2.292,  57, 4, 13, { 0, 1, 44, 237, 601, 879, 840, 559, 253, 70, 8, 0, 0 } },
	{  8149.0, 1894.7, 2.344,  71, 5, 12, { 1, 2, 31, 216, 602, 871, 758, 421, 142, 25, 3, 1 } },
	{ 10286.1, 2439.2, 2.203,  90, 5, 14, { 0, 2, 36, 176, 472, 802, 956, 862, 600, 305, 100, 17, 0, 0 } },
	{ 12849.6, 3210.0, 1.928, 120, 6, 13, { 0, 0, 84, 339, 699, 919, 872, 633, 343, 126, 25, 0, 0 } },
	{ 15840.7, 3957.7, 1.913, 150, 7, 14, { 0, 1, 60, 265, 601, 860, 874, 672, 392, 162, 41, 2, 0, 0 } },
	{     0.0,    0.0, 0.000, 180, 7, 14, { 0, 2, 9, 52, 179, 407, 672, 875, 978, 990, 989, 992, 992, 998 } },
};

static const double eq[BANDS] = {
	-.125, -.5, -1.25, -7, -10, -1.5, -2.75, -3.0625, 1.5, -1.6875,
	.875, 4.375, 2.3125, -.3125, 1.5, 2.625, 4.5, 3.375, 3, -2.1875
};

struct peak {
	float delay[2][64], recent[16], envelope[15], slow, fast, gain[2];
};

struct tone {
	float bass[2][3*STEP];
	double db[BANDS], env[BANDS], gain[BANDS], previous[BANDS], memory;
};

struct bank {
	float input[2][WIN], mix[2][TAIL];
};

struct stream_peak {
	float delay[2][64], peak, demand, gain, release, scale;
};

static const struct stream_peak unity = {
	.demand = 1, .gain = 1, .release = 1, .scale = 1
};

struct state {
	struct tone tone;
	struct bank stream, mode;
	struct stream_peak early;
	double history[2][2][2], group[2][GROUPS], meter[BANDS];
	double reduction[GROUPS], linked[GROUPS], cut[BANDS];
	float io[2][STEP];
	struct peak peak;
	unsigned int pos;
	bool buffered, started, adaptive;
};

struct music {
	bool unsupported_rate;
	float *port[6], crossover[BANDS-1][TAPS], window[LAP], smooth[15];
	float hann[3*STEP], fade[64];
	double peq[2][5], power[BANDS][WIN];
	struct state s;
};

static void bell(double *b, double hz, double q, double db)
{
	double w = 2*pi*hz/48000, a = pow(10, db/40), v = sin(w)/(2*q);
	double scale = 1/(1+v/a);
	b[0] = (1+v*a)*scale;
	b[1] = b[3] = -2*cos(w)*scale;
	b[2] = (1-v*a)*scale;
	b[4] = (1-v/a)*scale;
}

static void activate(LADSPA_Handle handle)
{
	struct state *s = &((struct music *)handle)->s;
	memset(s, 0, sizeof(*s));
	s->early = unity;
	for (int k = 0; k < BANDS; k++)
		s->meter[k] = -130;
	for (int c = 0; c < 2; c++) {
		s->peak.gain[c] = 1;
		for (int j = 0; j < GROUPS; j++)
			s->group[c][j] = -130;
	}
}

static LADSPA_Handle create(const LADSPA_Descriptor *d, unsigned long rate)
{
	(void)d;
	struct music *p = calloc(1, sizeof(*p));
	if (!p)
		return NULL;
	// A failed activation can drop this filter even when 48 kHz returns.
	if (rate != 48000) {
		p->unsupported_rate = true;
		return p;
	}
	for (int i = 0; i < 3*STEP; i++)
		p->hann[i] = .5-.5*cos(pi*(2*i+1)/(3*STEP));
	bell(p->peq[0], 550, 3, -5);
	bell(p->peq[1], 4410, 5, 4);
	for (int i = 0; i < LAP; i++)
		p->window[i] = .5 - .5*cos(pi*(i+1)/(LAP+1));
	for (int i = 0; i < 64; i++)
		p->fade[i] = .5 - .5*cos(pi*(i+.5)/64);
	for (int i = 0; i < 15; i++)
		p->smooth[i] = sin(pi*(i+1)/16)*tan(pi/32);

	for (int k = 0; k < BANDS-1; k++) {
		double f = band[k].hz/24000;
		for (int n = -LEAD; n < TAPS-LEAD; n++) {
			double phase = abs(n)*band[k].width/48000;
			if (phase >= pi/2)
				continue;
			double v = n ? sin(pi*n*f)/(pi*n) : f;
			if (k < 16)
				v *= 1 + erf(n/(16*sqrt(2.)));
			p->crossover[k][n+LEAD] = v*pow(cos(phase), band[k].exponent);
		}
	}
	// Precompute the power of each band as a weighted autocorrelation.
	// The callback needs no FFT library, allocations or plans.
	for (int k = 0; k < BANDS; k++) {
		for (unsigned int i = band[k].first; i < WIN; i++) {
			double t = (double)(i-band[k].first)/band[k].stride;
			int j = (int)t;
			int last = (int)band[k].count-1;
			if (t > last && k != BANDS-1)
				break;
			double value = band[k].weight[last];
			if (j < last)
				value = (1-t+j)*band[k].weight[j] + (t-j)*band[k].weight[j+1];
			double w = value * 1.0875e-8;
			p->power[k][0] += w;
			for (int n = 1; n < WIN; n++)
				p->power[k][n] += 2*w*cos(pi*(i+.5)*n/WIN);
		}
	}
	activate(p);
	return p;
}

static void analyze(struct music *p, int c, double db[BANDS], double total[BANDS])
{
	struct state *s = &p->s;
	float *x = total ? s->stream.input[c] : s->mode.input[c];
	float *bass = s->tone.bass[c];
	if (total)
		memmove(bass, bass+STEP, 2*STEP*sizeof(*bass));
	for (int i = 0; i < STEP; i++) {
		double v = s->io[c][i];
		if (!(fabs(v) <= 64))
			v = 0;
		if (total) {
			bass[2*STEP+i] = v;
			x[i+LAP] = v;
			continue;
		}
		for (int j = 0; j < 2; j++) {
			double *b = p->peq[j], *h = s->history[c][j];
			double y = b[0]*v + h[0];
			h[0] = b[1]*v - b[3]*y + h[1];
			h[1] = b[2]*v - b[4]*y;
			v = fabs(y) < 1e-24 ? 0 : y;
		}
		x[i+LAP] = v;
	}
	for (int i = 0; i < LAP; i++) {
		float v = x[i+STEP];
		x[i+STEP] = v*(1-p->window[i]);
		// The following block will use the other half of this overlap.
		s->io[c][i] = v*p->window[i];
	}

	double corr[WIN] = {0};
	// Vectorize across lags while preserving the sum order for each lag.
	for (int i = 0; i < WIN; i++)
		for (int n = 0; n < WIN-i; n++)
			corr[n] += (double)x[i]*x[i+n];
	for (int k = 0; k < BANDS; k++) {
		double power = 0;
		for (int i = 0; i < WIN; i++)
			power += corr[i]*p->power[k][i];
		power = fmax(power, 1e-13);
		if (db)
			db[k] = 10*log10(power) + eq[k];
		if (total && k >= 4)
			total[k] += power;
	}
	if (!total)
		return;
	// The four bass meters need a narrower passband. Project three
	// blocks of history onto 46.875 + 93.75k Hz with no lookahead.
	for (int k = 0; k < 4; k++) {
		double a = 2*cos(pi*(2*k+1)/(2*STEP)), b = 0, d = 0;
		for (int i = 0; i < 3*STEP; i++) {
			double v = bass[i]*p->hann[i] + a*b-d;
			d = b;
			b = v;
		}
		total[k] += fmax(1e-13, b*b+d*d-a*b*d);
	}
}

// Slow near equilibrium, jump to within 11.47 dB on a large attack.
// The release is bounded in dB per 256 frames.
static double follow(double *state, double level)
{
	double d = level - *state;
	*state += d < 0 ? fmax(-.160549, .018314*d) :
		  d > 22.88 ? d-11.471018 : .02179389*d*d;
	return *state;
}

// Use the same knots in both directions so zero gain is neutral.
static double loudness(int k, double v, bool inverse)
{
	static const double bass[BANDS] = { 1, .5, .27, .14, .064, .015 };
	// Band power, low bass loudness, midrange loudness.
	static const double knot[][3] = {
		{ -40,-130,-79.5 }, { -18,-60.5,-13.5 }, { 0,-8.9,26.9 },
		{ 12,18.4,45.8 }, { 20,33.3,53 }, { 30,46.4,59.2 },
		{ 44,59,66.6 }, { 55,66.9,71.9 }, { 65,73.7,76.6 },
		{ 77,81.6,82.1 }, { 92,91.3,88.8 }, { 103,97.2,93.7 }, { 120,105.1,101.3 }
	};
	double x = 0, y = 0;
	for (unsigned i = 0; i < sizeof(knot)/sizeof(*knot); i++) {
		double db = knot[i][0], l = knot[i][2] + bass[k]*(knot[i][1]-knot[i][2]);
		double a = inverse ? l : db, b = inverse ? db : l;
		if (v <= a)
			return i ? y + (v-x)*(b-y)/(a-x) : b;
		x = a;
		y = b;
	}
	return y;
}

// shortcut: one stream per mix. Separate the meters for independent players.
static void adapt(struct tone *t, const double power[BANDS], double gain[BANDS])
{
	// Meter offsets, reference spectrum, floor shape and attack per block.
	static const struct { double offset, target, floor, attack; } fit[BANDS] = {
		{ 35.58,.801,.132,.677 }, { 42.98,.836,.273,.692 }, { 46.86,1.042,.337,.708 },
		{ 50.32,1.042,.377,.722 }, { 103,.976,.410,.738 }, { 101,.915,.432,.756 },
		{ 102.5,.931,.431,.771 }, { 103,.931,.447,.784 }, { 105,.985,.455,.800 },
		{ 105,1.019,.482,.817 }, { 109,1.042,.531,.839 }, { 108.5,1.002,.571,.862 },
		{ 108,.935,.554,.880 }, { 106.4,.807,.517,.899 }, { 106,.725,.461,.918 },
		{ 105.2,.618,.409,.930 }, { 103.5,.552,.355,.930 }, { 100,.447,.298,.930 },
		{ 97,.276,.234,.930 }, { 80,.120,.122,.930 }
	};
	static const double spread[] = { 1, .756, .326, .081, .011 };
	bool rising[BANDS];
	double level[BANDS], weight[BANDS], sum = 0, norm = 0;
	for (int k = 0; k < BANDS; k++)
		sum += power[k];
	if (sum < 1e-11) {
		memset(t, 0, sizeof(*t));
		return;
	}
	sum = 0;
	for (int k = 0; k < BANDS; k++) {
		double db = 10*log10(.5*power[k]) + fit[k].offset;
		if (!t->memory)
			t->db[k] = db;
		double d = db-t->db[k];
		if (d > 10)
			t->db[k] = db-fmin(6.607, .611*d);
		else
			t->db[k] += fmax(-.321, (d > 0 ? .1375 : .0449)*d);
		level[k] = loudness(k, t->db[k], false);
		// Relative loudness, with a faster attack in the low bands.
		double fresh = exp2(.179*(level[k]-135.38));
		rising[k] = fresh >= t->env[k];
		double keep = rising[k] ? fit[k].attack : .992634;
		double w = fresh + keep*(t->env[k]-fresh);
		t->env[k] = w;
		sum += w*w*w;
		norm += fit[k].floor*w*w;
	}
	// Keep empty bands from chasing noise during narrow-band passages.
	double floor = .5*sum/norm;
	sum = 0;
	for (int k = 0; k < BANDS; k++) {
		weight[k] = fmax(t->env[k], fit[k].floor*floor);
		sum += weight[k];
	}
	for (int k = 0; k < BANDS; k++) {
		double g = 1.396*log2(fit[k].target*sum/(16*weight[k]));
		// Falling energy recovers faster than an established level.
		double keep = t->memory;
		if (g < t->gain[k] && rising[k])
			keep = 0;
		else if (g > t->gain[k] && !rising[k])
			keep *= 1+.000655/log(fit[k].attack);
		t->gain[k] = g + keep*(t->gain[k]-g);
	}
	t->memory += .01468*(1-t->memory);
	for (int k = 0; k < BANDS; k++) {
		double v = 0, n = 0;
		for (int j = k-4; j <= k+4; j++) {
			if (j < 0 || j >= BANDS)
				continue;
			v += spread[abs(j-k)]*t->gain[j];
			n += spread[abs(j-k)];
		}
		double db = loudness(k, level[k]+2.5*(.2014+v/n), true);
		double before = fmax(-40, fmin(120, t->db[k]));
		gain[k] = fmin(8, fmax(-8, db-before));
	}
}

static void response(struct music *p, double weight[BANDS])
{
	static const int edges[] = { 0, 6, 14, 20 };
	static const double threshold[] = { -10, -9, -10.5 };
	static const double slope[] = { 1-7270./32768, 1-10912./32768, 1./32768 };
	// Half-lives for bass, midrange and treble in ms. Attack 10, 351,
	// 452. Release 299, 249, 382.
	static const double attack[] = { .69096, .989521, .991847 };
	static const double release[] = { .987723, .985260, .990380 };
	static const double makeup[] = { .25, 2.5, 0 };
	static const double knee[BANDS] = {
		-10.0625, -15, -20.4375, -25.0625, -28.5, -30, -28.125, -16, -25
	};
	struct state *s = &p->s;
	double level[2][BANDS], gain[GROUPS];
	// The mixer owns volume. This control only moves the regulator knees.
	double attenuation = p->port[4] ? *p->port[4] : 0;
	if (!(attenuation >= 0 && attenuation <= 75))
		attenuation = 0;
	for (int c = 0; c < 2; c++)
		analyze(p, c, level[c], NULL);

	for (int j = 0; j < GROUPS; j++) {
		double loudest = -130;
		for (int c = 0; c < 2; c++) {
			double sum = level[c][edges[j]];
			for (int k = edges[j]+1; k < edges[j+1]; k++) {
				double d = fabs(sum-level[c][k]);
				sum = fmax(sum, level[c][k]);
				if (d < 20)
					sum += 10*log10(1+pow(10, -.1*d));
			}
			loudest = fmax(loudest, follow(&s->group[c][j], sum));
		}
		double target = slope[j]*fmin(0, threshold[j]-fmin(0, loudest));
		double keep = target < s->linked[j] ? attack[j] : release[j];
		s->reduction[j] = target + keep*(s->reduction[j]-target);
	}
	double mean = .3*s->reduction[0] + .4*s->reduction[1] + .3*s->reduction[2];
	for (int j = 0; j < GROUPS; j++) {
		s->linked[j] = fmin(s->reduction[j], mean);
		gain[j] = makeup[j] + s->linked[j];
	}
	for (int k = 0; k < BANDS; k++) {
		int j = k < 9 ? 0 : 1;
		double t = fmin(1, fmax(0, (k-2-7*j)/7.));
		double db = gain[j] + (gain[j+1]-gain[j])*(t+t*t*(1-t));
		double v = fmax(level[0][k], level[1][k]) + db;
		bool rising = v > s->meter[k];
		double d = follow(&s->meter[k], v) - knee[k] - attenuation;
		double cut = d <= -12 ? 0 : d >= 12 ? d : (d+12)*(d+12)/48;
		// Ease changes against the signal trend when the endpoint moves.
		if ((cut > s->cut[k]) != rising)
			cut = s->cut[k] + .00919938646*(cut-s->cut[k]);
		s->cut[k] = cut;
		weight[k] = pow(10, (eq[k]+db-cut)/20);
	}
}

// Linked four-frame peak groups, a 64-frame lookahead and two recovery
// timescales. The up/down ramp spans each entire group, including its peak.
static void limit(struct music *p)
{
	struct peak *q = &p->s.peak;
	for (int i = 0; i < STEP; i += 4) {
		float peak = 0, sum = 0;
		memmove(q->recent+1, q->recent, 15*sizeof(float));
		for (int c = 0; c < 2; c++)
			for (int j = i; j < i+4; j++)
				peak = fmaxf(peak, fabsf(p->s.io[c][j]));
		q->recent[0] = peak;
		for (int j = 1; j < 16; j++)
			peak = fmaxf(peak, q->recent[j]);

		q->fast += .008298695f*(peak-q->fast);
		q->slow += (peak > q->slow ? .00277394f : .00020832f)*(peak-q->slow);
		memmove(q->envelope+1, q->envelope, 14*sizeof(float));
		q->envelope[0] = fmaxf(peak, fmaxf(q->slow, q->fast));
		for (int j = 0; j < 15; j++)
			sum += p->smooth[j]*q->envelope[j];

		for (int j = i; j < i+4; j++) {
			float g = q->gain[0] + (j-i)*.25f*(q->gain[1]-q->gain[0]);
			for (int c = 0; c < 2; c++) {
				float *ptr = &q->delay[c][j%64];
				float y = *ptr*g;
				*ptr = p->s.io[c][j];
				p->s.io[c][j] = fminf(ceiling, fmaxf(-ceiling, y));
			}
		}
		q->gain[0] = q->gain[1];
		q->gain[1] = ceiling/fmaxf(sum, ceiling);
	}
}

static void apply(struct music *p, struct bank *bank, const double weight[BANDS])
{
	struct state *s = &p->s;
	float kernel[TAPS] = {0};
	// Merge the low-pass differences once for both sides.
	kernel[LEAD] = weight[BANDS-1];
	for (int k = 0; k < BANDS-1; k++) {
		float scale = weight[k]-weight[k+1];
		for (int j = 0; j < TAPS; j++)
			kernel[j] += scale*p->crossover[k][j];
	}
	for (int c = 0; c < 2; c++) {
		float *mix = bank->mix[c];
		for (int i = 0; i < WIN; i++) {
			float x = bank->input[c][i];
			if (x != 0)
				for (int n = 0; n < TAPS; n++)
					mix[i+n] += x*kernel[n];
		}
		memcpy(bank->input[c], s->io[c], LAP*sizeof(float));
		memcpy(s->io[c], mix, STEP*sizeof(float));
		memmove(mix, mix+STEP, (TAIL-STEP)*sizeof(float));
		memset(mix+TAIL-STEP, 0, STEP*sizeof(float));
	}
}

// Music's stream effect catches peaks before the mode EQ sees them.
// Interpolate across the held group using both adjacent peak readings.
static void stream_limit(struct music *p)
{
	struct stream_peak *q = &p->s.early;
	const float threshold = .99986938f, knee = .84140015f;
	for (int i = 0; i < STEP; i += 64) {
		float peak = 0;
		for (int c = 0; c < 2; c++)
			for (int j = 0; j < 64; j++)
				peak = fmaxf(peak, fabsf(p->s.io[c][i+j]));
		float top = fmaxf(peak, q->peak);
		float demand = threshold/fmaxf(threshold, top*q->scale);
		float hold = fminf(demand, q->demand);
		// A held peak must give the same cap even as the scale changes.
		float cap = fminf(q->scale, threshold/fmaxf(threshold, top));
		float previous = q->gain;
		q->peak = peak;
		q->demand = demand;
		q->release = cap < previous ? demand : hold + .83123779f*(q->release-hold);
		q->gain = fminf(cap, fmaxf(previous, q->release*q->scale));
		// Sustained reduction changes the baseline for subsequent groups.
		if (q->release < knee)
			q->scale *= 1 + .02282715f*(q->release/knee-1);
		else
			q->scale += .00576782f*(1-q->scale);
		for (int j = 0; j < 64; j++) {
			float g = previous + p->fade[j]*(q->gain-previous);
			for (int c = 0; c < 2; c++) {
				float x = p->s.io[c][i+j];
				p->s.io[c][i+j] = q->delay[c][j]*g;
				q->delay[c][j] = x;
			}
		}
	}
}

static void block(struct music *p)
{
	struct state *s = &p->s;
	double weight[BANDS];
	bool on = p->port[5] && *p->port[5] > 0 && isfinite(*p->port[5]);
	if (on || s->adaptive) {
		double power[BANDS] = {0}, tone[BANDS] = {0};
		bool changing = s->started && on != s->adaptive;
		float dry[2][STEP];
		if (changing)
			memcpy(dry, s->io, sizeof(dry));
		for (int c = 0; c < 2; c++)
			analyze(p, c, NULL, power);
		adapt(&s->tone, power, tone);
		// Center the correction between blocks so an onset cannot take
		// the new bass boost across the entire overlap.
		for (int k = 0; k < BANDS; k++) {
			weight[k] = pow(10, (tone[k]+s->tone.previous[k])/40);
			s->tone.previous[k] = tone[k];
		}
		apply(p, &s->stream, weight);
		stream_limit(p);
		if (changing) {
			// The paths have different delays. Fade after the stream has filled.
			for (int i = 0; i < STEP; i++) {
				float f = i < STEP-64 ? 0 : p->fade[i-(STEP-64)];
				for (int c = 0; c < 2; c++)
					s->io[c][i] += (on ? 1-f : f)*(dry[c][i]-s->io[c][i]);
			}
		}
		if (!on) {
			memset(&s->stream, 0, sizeof(s->stream));
			memset(&s->tone, 0, sizeof(s->tone));
			s->early = unity;
		}
	}
	s->started = true;
	s->adaptive = on;
	response(p, weight);
	apply(p, &s->mode, weight);
	limit(p);
}

static void connect_port(LADSPA_Handle h, unsigned long port, float *data)
{
	((struct music *)h)->port[port] = data;
}

static void run(LADSPA_Handle h, unsigned long frames)
{
	struct music *p = h;
	struct state *s = &p->s;
	unsigned long i = 0;
	if (p->unsupported_rate) {
		for (int c = 2; c < 4; c++)
			memset(p->port[c], 0, frames * sizeof(float));
		return;
	}
	// The speaker graph provides whole 256-frame blocks. If it splits one,
	// buffer a full block from that point until reactivation. Never discard
	// part of an input block or rerun the detector on fabricated samples.
	while (!s->buffered && frames-i >= STEP) {
		for (int c = 0; c < 2; c++)
			memcpy(s->io[c], p->port[c]+i, STEP*sizeof(float));
		block(p);
		for (int c = 0; c < 2; c++)
			memcpy(p->port[c+2]+i, s->io[c], STEP*sizeof(float));
		i += STEP;
	}
	if (i < frames && !s->buffered) {
		memset(s->io, 0, sizeof(s->io));
		s->buffered = true;
	}
	for (; i < frames; i++) {
		float l = p->port[0][i], r = p->port[1][i];
		p->port[2][i] = s->io[0][s->pos];
		p->port[3][i] = s->io[1][s->pos];
		s->io[0][s->pos] = l;
		s->io[1][s->pos] = r;
		if (++s->pos == STEP) {
			block(p);
			s->pos = 0;
		}
	}
}

const LADSPA_Descriptor *ladspa_descriptor(unsigned long index)
{
	static const LADSPA_PortDescriptor ports[] = {
		LADSPA_PORT_INPUT | LADSPA_PORT_AUDIO, LADSPA_PORT_INPUT | LADSPA_PORT_AUDIO,
		LADSPA_PORT_OUTPUT | LADSPA_PORT_AUDIO, LADSPA_PORT_OUTPUT | LADSPA_PORT_AUDIO,
		LADSPA_PORT_INPUT | LADSPA_PORT_CONTROL, LADSPA_PORT_INPUT | LADSPA_PORT_CONTROL
	};
	static const char *const names[] = {
		"In FL", "In FR", "Out FL", "Out FR", "Endpoint attenuation (dB)", "Adaptive tone"
	};
	static const LADSPA_PortRangeHint hints[] = {
		[4] = { LADSPA_HINT_BOUNDED_BELOW | LADSPA_HINT_BOUNDED_ABOVE |
			LADSPA_HINT_DEFAULT_MINIMUM, -1, 75 },
		[5] = { LADSPA_HINT_TOGGLED | LADSPA_HINT_DEFAULT_0, 0, 1 }
	};
	static const LADSPA_Descriptor d = {
		.UniqueID = 41489, .Label = "pz13_music",
		.Properties = LADSPA_PROPERTY_HARD_RT_CAPABLE,
		.Name = "PZ13 Music (stereo, 48 kHz)", .Maker = "PZ13 Linux",
		.Copyright = "MIT", .PortCount = 6, .PortDescriptors = ports,
		.PortNames = names, .PortRangeHints = hints, .instantiate = create,
		.connect_port = connect_port, .activate = activate, .run = run,
		.cleanup = free
	};
	return index == 0 ? &d : NULL;
}
