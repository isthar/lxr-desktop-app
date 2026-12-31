/*
 * bed.c
 *
 * LICHOMAT v0.14: the bed's colour, movement and sounds; see bed.h.
 *
 * Copyright (C) 2026 Tomasz Krzywicki
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * Licensed under the GNU General Public License version 3, with the additional
 * permission and terms in NOTICE.md. See LICENSE and NOTICE.md in the root of
 * the repository.
 */
#include "Soundengine/DSPAudio/FX/bed.h"
#include "Soundengine/DSPAudio/FX/atmo.h"
#include "Soundengine/DSPAudio/FX/Reverb.h"	/* REVERB_INPUT_MOST */
#include "Soundengine/DSPAudio/FX/VerbTools/VerbKernels.h"
#include "Soundengine/config.h"	/* REAL_FS, OUTPUT_DMA_SIZE */
#include <math.h>
#include <string.h>

#define PI2 6.28318531f
#define FS_HALF (REAL_FS * 0.5f)
#define N_HALF (OUTPUT_DMA_SIZE / 2)
#define STRINGS 4u
#define LOOK STRINGS			/* a string is looked after once in so many blocks, one in each */
#define MASK (MAX_ALLPASS_SIZE - 1u)
#define LOWEST 30.f			/* Hz: the longest string is then well under half a ring */

static volatile uint8_t bed_knob[BED_KNOBS] = { BED_COLOUR_HOME, 0, 0, 0 };

/* ---- chance --------------------------------------------------------------------------------------- */

static uint32_t bed_seed = 7u;

static inline uint32_t bed_bits(void)
{
	bed_seed = bed_seed * 1664525u + 1013904223u;
	return bed_seed;
}
static float bed_chance(void) { return (float)(bed_bits() >> 8) * (1.f / 16777216.f); }
static float bed_from(float a, float b) { return a + (b - a) * bed_chance(); }

static inline float clamp01(float x) { return fminf(fmaxf(x, 0.f), 1.f); }
static inline float octaves(float x) { return expf(0.69314718f * x); }	/* 2^x */

/* ---- the groove on its way into the room ----------------------------------------------------------- */

/* Four allpasses in a row, 9 to 25 ms, so that no hit is heard as a hit in the room any more, nor as its echoes */
#define SMEAR_MOST 557u
static const uint8_t smear_ring[4] = { 3, 1, 2, 0 };
static const uint16_t smear_len[4] = { 241, SMEAR_MOST, 191, 463 };

/* Each of the reverb's four input rings has three users, which write so far apart that what one wrote is no longer
 * needed when the next one comes by: the reverb at w, a string half a turn on, and an allpass of the smear */
#define STRING_AT (MAX_ALLPASS_SIZE / 2u)
#define SMEAR_AT 1620u
_Static_assert(FS_HALF / LOWEST + N_HALF + 2.f < STRING_AT, "a string's memory is its own until the reverb comes");
_Static_assert(SMEAR_MOST + N_HALF <= SMEAR_AT - STRING_AT, "the smear's until the string comes");
_Static_assert(REVERB_INPUT_MOST + N_HALF <= MAX_ALLPASS_SIZE - SMEAR_AT, "the reverb's until the smear comes");
_Static_assert(ATMO_REVERB_DECIM == 2, "all of them take half a block's samples in a block");

void bed_smear(float *x, uint32_t n)
{
	for(uint32_t i = 0; i < 4; i++)
	{
		uint32_t w;
		__fp16 *const ring = atmo_spare(smear_ring[i], &w);
		w += SMEAR_AT;
		verb_allpass(ring, (w - smear_len[i]) & MASK, w & MASK, 0.62f, x, n);
	}
}

void bed_smearClear(void)
{
	for(uint32_t i = 0; i < 4; i++)
	{
		uint32_t w;
		__fp16 *const ring = atmo_spare(smear_ring[i], &w);
		for(uint32_t k = 1; k <= smear_len[i]; k++)
			ring[(w + SMEAR_AT - k) & MASK] = 0;
	}
}

/* ---- the strings ---------------------------------------------------------------------------------- */

typedef struct { float least, most; } Span;

/* a kind of string. A string has all its harmonics, a pipe only the odd ones and nothing at 0 Hz */
typedef struct
{
	Span hz;			/* where its pitches are at the colour's low end */
	float octaves;			/* and how much higher at its high end */
	uint8_t pipe;
	uint8_t tuned;			/* to the kit: 1 its note and the fifth, 2 steel's ratios; 0: any pitch */
	float ring;			/* seconds to -60 dB */
	float soft;			/* the low-pass each round goes through, Hz */
	float top;			/* one after it, in times of the pitch, 0: none */
	float narrow;			/* a band-pass at the pitch instead, its Q, 0: none */
	float hoarse;			/* how much its breath trembles */
	float air, groove;		/* what feeds it: breath, and breath in the groove's hits */
	Span rise, hold, fall, rest;	/* its life, seconds */
	float glide, wander;		/* semitones a second */
	float level;			/* measured: all as loud as each other */
} Kind;

static const Kind bed_kinds[BED_KINDS] =
{
	[BED_HUM] = { .hz = { 105.f, 330.f }, .octaves = 1.2f, .tuned = 1, .ring = 5.f, .soft = 1400.f, .air = .25f, .groove = 1.f,
		.rise = { 4.f, 8.f }, .hold = { 4.f, 9.f }, .fall = { 5.f, 9.f }, .rest = { .4f, 2.f }, .wander = .005f, .level = 41.f },
	[BED_WIND] = { .hz = { 220.f, 620.f }, .octaves = 1.f, .pipe = 1, .ring = .1f, .soft = 2600.f, .top = 3.f, .hoarse = .1f, .air = 1.f,
		.rise = { 2.f, 5.f }, .hold = { .5f, 2.f }, .fall = { 3.f, 6.f }, .rest = { .2f, 2.f }, .wander = 2.5f, .level = 25.f },
	[BED_CALL] = { .hz = { 1300.f, 2400.f }, .octaves = .6f, .pipe = 1, .ring = .035f, .soft = 6000.f, .narrow = 5.f, .hoarse = .75f, .air = 1.f,
		.rise = { .45f, .65f }, .hold = { .6f, 1.2f }, .fall = { 1.f, 1.8f }, .rest = { 2.f, 8.f }, .glide = -11.f, .wander = .5f, .level = 13.5f },
	[BED_STEEL] = { .hz = { 380.f, 1200.f }, .octaves = 1.f, .tuned = 2, .ring = 5.f, .soft = 5000.f, .air = .05f, .groove = 1.f,
		.rise = { 1.f, 3.f }, .hold = { 3.f, 8.f }, .fall = { 3.f, 6.f }, .rest = { .4f, 3.f }, .wander = .004f, .level = 28.f },
	[BED_STEAM] = { .hz = { 1900.f, 3600.f }, .octaves = .8f, .pipe = 1, .ring = .006f, .soft = 9000.f, .hoarse = .1f, .air = 1.f,
		.rise = { 3.f, 6.f }, .hold = { 2.f, 5.f }, .fall = { 4.f, 8.f }, .rest = { .2f, 2.f }, .wander = 1.f, .level = 4.5f },
};

enum { REST, RISE, HOLD, FALL };

typedef struct
{
	const Kind *k;			/* what it is, and what it is to be from its next rise on */
	uint8_t next, life, soon;	/* soon: it is new, or has to change: it does not wait */
	float t, dur, peak;		/* the time in this part of its life and its length, seconds; how loud this life is */
	float hz, glide, drift, breath;	/* its pitch, how that moves, and the tremble */
	float late;			/* how much of a round the low-pass takes, samples */
	float len, dLen, feed, dFeed;	/* its length and what feeds it, and their steps a sample */
	float back, soft, top, band, bandG, out;	/* of the blocks until the next look: what comes back of a round, the filters, its level */
	float lp, tl, bp, lo;		/* the filters */
} String;

static struct
{
	String s[STRINGS];
	uint8_t on, turn;
	float knob;			/* smoothed */
	float vol;			/* the level the last block ended on */
	uint16_t age;			/* blocks, to 700 */
	float loud, sendMs;		/* the groove's mean square above the bass, held in a break, and as it is */
	float last, hit;		/* the last noise; the groove's peaks */
	float note, up;
} bed;

/* the nearest pitch of a set to hz within lo..hi, at most two strings on each */
static float bed_tune(const String *own, uint8_t set, float hz, float lo, float hi)
{
	static const float ratio[2][6] = { { 1.f, 1.5f, 1.f, 1.5f, 1.f, 1.7818f }, { 1.f, 1.483f, 1.932f, 2.546f, 2.63f, 3.51f } };
	float best = 1e9f, at = hz;
	for(uint8_t i = 0; i < 6; i++)
		for(float x = bed.note * ratio[set - 1u][i]; x <= 1.1f * hi; x *= 2.f)
		{
			uint8_t on = 0;
			for(uint8_t j = 0; j < STRINGS; j++)
				on += (&bed.s[j] != own) && (bed.s[j].life != REST) && (fabsf(bed.s[j].hz - x) < 0.03f * x);
			const float far = fabsf(x - hz) / x;
			if((x >= 0.9f * lo) && (on < 2) && (far < best))
			{
				best = far;
				at = x;
			}
		}
	return at * bed_from(0.996f, 1.004f);	/* two on one pitch beat slowly */
}

/* the next part of a string's life */
static void bed_live(String *s)
{
	const Kind *k = s->k;
	s->t = 0.f;
	s->life = (s->life + 1u) & 3u;
	switch(s->life)
	{
	case REST:
		s->dur = s->soon ? 0.15f : bed_from(k->rest.least, k->rest.most) * (1.6f - bed.knob);
		break;
	case RISE:
	{
		k = s->k = &bed_kinds[s->next];
		const float up = octaves(k->octaves * bed.up), lo = k->hz.least * up, hi = k->hz.most * up;
		const float hz = lo * expf(bed_chance() * logf(hi / lo));
		s->hz = k->tuned ? bed_tune(s, k->tuned, hz, lo, hi) : hz;
		s->soft = 1.f - expf(-PI2 * k->soft / FS_HALF);
		s->late = 1.f / s->soft - 1.f;
		s->glide = k->glide * bed_from(0.6f, 1.2f);
		s->drift = 0.f;
		s->peak = bed_from(0.45f, 1.f);
		s->dur = bed_from(k->rise.least, k->rise.most) * (s->soon ? 0.3f : 1.f);	/* the hand on the knob hears it soon */
		s->soon = 0;
		s->len = fmaxf((k->pipe ? 0.5f : 1.f) * FS_HALF / s->hz - s->late, 1.f);
		break;
	}
	case HOLD: s->dur = bed_from(k->hold.least, k->hold.most); break;
	default: s->dur = bed_from(k->fall.least, k->fall.most); break;
	}
}

/* where a string goes until the next look, dt seconds and 1 / n1 samples from here */
static void bed_lookAfter(String *s, float dt, float n1)
{
	s->t += dt;
	if(s->t >= s->dur)
		bed_live(s);
	const Kind *const k = s->k;
	const float u = fminf(s->t / s->dur, 1.f), way = u * u * (3.f - 2.f * u);
	float feed = (s->life == REST) ? 0.f : (s->life == RISE) ? way : (s->life == HOLD) ? 1.f : 1.f - way;
	s->breath += 0.7f * (2.f * bed_chance() - 1.f - s->breath);
	feed *= s->peak * fmaxf(1.f + 1.6f * k->hoarse * s->breath, 0.f);

	/* the pitch glides while it is there and wanders */
	s->drift += 0.08f * ((bed_chance() - 0.5f) * 12.f * k->wander - s->drift);
	const float hz = s->hz, slide = (s->life < FALL) ? s->glide : 0.15f * s->glide;
	s->hz = fminf(fmaxf(hz * (1.f + 0.05776f * dt * (slide + 4.f * s->drift)), LOWEST), 7000.f);
	const float round = (k->pipe ? 0.5f : 1.f) * FS_HALF / s->hz;
	const float ring = (s->life == REST) ? fminf(k->ring, 0.15f) : k->ring;	/* silent before its next pitch */
	const float back = expf(-6.9078f * round / (FS_HALF * ring));
	/* the first time it only clears what others left in its memory */
	s->back = (s->peak <= 0.f) ? 0.f : k->pipe ? -back : back;
	s->dLen = (fmaxf(round - s->late, 1.f) - s->len) * n1;
	s->dFeed = (feed - s->feed) * n1;
	const float w = PI2 * s->hz / FS_HALF;
	s->top = (k->top > 0.f) ? k->top * w / (1.f + k->top * w) : 1.f;
	s->bandG = (k->narrow > 0.f) ? 1.f / k->narrow : 0.f;
	s->band = w * (1.f - w * w * (1.f / 24.f));	/* 2 sin(w / 2) */
	s->out = k->level * sqrtf(1.f - back * back);
}

/* n samples of a string, added to out. ring: the allpass's memory, w: where the string writes in it */
static void bed_string(String *s, __fp16 *ring, uint32_t w, const float *noise, const float *hits, float gone, float *out, uint32_t n)
{
	const float back = s->back, soft = s->soft, top = s->top, dLen = s->dLen, dFeed = s->dFeed, gain = s->out;
	const float groove = s->k->groove, air = s->k->air + 0.7f * gone * groove;
	/* over a block the length stays between the same two samples, or so near them that the line through them holds */
	const uint32_t whole = (uint32_t)s->len;
	float part = s->len - (float)whole, feed = s->feed, lp = s->lp, tl = s->tl, y[N_HALF];
	float b = (float)ring[(w - whole - 1u) & MASK];
	for(uint32_t i = 0; i < n; i++, w++)
	{
		const float a = (float)ring[(w - whole) & MASK];
		part += dLen;
		feed += dFeed;
		lp += soft * (a + part * (b - a) - lp);
		b = a;
		ring[w & MASK] = (__fp16)(feed * (groove * hits[i] + air * noise[i]) + back * lp);
		tl += top * (lp - tl);
		y[i] = tl;
	}
	s->len += dLen * (float)n;
	s->feed = feed;
	s->lp = lp;
	s->tl = tl;
	if(s->bandG > 0.f)
	{
		const float band = s->band, q = s->bandG;
		float bp = s->bp, lo = s->lo;
		for(uint32_t i = 0; i < n; i++)
		{
			lo += band * bp;
			bp += band * (q * y[i] - lo - q * bp);
			out[i] += gain * bp;
		}
		s->bp = bp;
		s->lo = lo;
	}
	else
		for(uint32_t i = 0; i < n; i++)
			out[i] += gain * y[i];
}

/* the kinds of the strings at this place of the knob: from one kind to the next string by string */
static uint8_t bed_kindOf(uint8_t string, uint8_t value)
{
	static const uint8_t order[STRINGS] = { 1, 3, 0, 2 };
	const uint32_t at = value * (uint32_t)((BED_KINDS - 1) * STRINGS) + 63u;	/* in 127ths of a string */
	return (uint8_t)((at / 127u + STRINGS - 1u - order[string]) / STRINGS);
}

bed_kind_t bed_kindAt(uint8_t value)
{
	return (bed_kind_t)((value * (uint32_t)(BED_KINDS - 1) + 63u) / 127u);
}

void bed_set(bed_knob_t knob, uint8_t value)
{
	if(knob < BED_KNOBS)
		bed_knob[knob] = (value > 127) ? 127 : value;
}

/* the colour's place, 0..1: its home is the exact middle */
static float bed_colour(void)
{
	const int32_t d = (int32_t)bed_knob[BED_COLOUR] - BED_COLOUR_HOME;
	return 0.5f + (float)d * ((d < 0) ? 0.5f / BED_COLOUR_HOME : 0.5f / (127 - BED_COLOUR_HOME));
}

uint8_t bed_sounding(void) { return (bed_knob[BED_SOUND] != 0) || bed.on; }

void bed_cut(void) { bed.on = 0; }

static void bed_start(void)
{
	memset(&bed, 0, sizeof bed);
	bed.on = 1;
	for(uint8_t i = 0; i < STRINGS; i++)
	{	/* they come one after another */
		String *const s = &bed.s[i];
		s->next = bed_kindOf(i, bed_knob[BED_KIND]);
		s->k = &bed_kinds[s->next];
		s->hz = 300.f;
		s->soft = 1.f;
		s->len = 64.f;
		s->dur = 0.1f + 0.4f * (float)i;
		s->soon = 1;
	}
}

#define SLOW 0.0007f			/* 2 s */

void bed_play(const float *send, float note, uint8_t running, float *out, uint32_t n)
{
	memset(out, 0, n * sizeof *out);
	if(!bed.on)
	{
		if(bed_knob[BED_SOUND] == 0)
			return;
		bed_start();
	}
	const float block = (float)n / FS_HALF, n1 = 1.f / (float)n;
	bed.knob += 0.05f * (bed_knob[BED_SOUND] * (1.f / 127.f) - bed.knob);
	bed.up = bed_colour();

	/* the kick's note, in the octave from C1 */
	while(note > 65.4f)
		note *= 0.5f;
	while((note < 32.7f) && (note > 1.f))
		note *= 2.f;
	bed.note = (note > 1.f) ? note : 55.f;

	/* a groove that gets thinner strikes them as hard; and they stay as loud when it goes away */
	float ms = 0.f;
	for(uint32_t i = 0; i < n; i++)
		ms += send[i] * send[i];
	if(bed.age < 700u)
		bed.age++;
	const float slow = fmaxf(2.f * SLOW, 1.f / (float)bed.age);
	bed.sendMs += slow * (ms * n1 * (1.f / 1073741824.f) - bed.sendMs);
	bed.loud += ((bed.sendMs > bed.loud) ? slow : (bed.sendMs > 0.05f * bed.loud) ? 0.0002f : 0.f) * (bed.sendMs - bed.loud);
	const float hits = 1.f / (32768.f * sqrtf(bed.sendMs + 0.03f * bed.loud + 1e-7f));
	const float gone = clamp01(1.f - 5.f * bed.sendMs / (bed.loud + 1e-9f));	/* and with no groove at all they have their breath */

	/* one of them in each block */
	String *const s = &bed.s[bed.turn];
	bed.turn = (bed.turn + 1u) % LOOK;
	const uint8_t kind = bed_kindOf((uint8_t)(s - bed.s), bed_knob[BED_KIND]);
	if(kind != s->next)
	{	/* another kind: it goes, and comes back as that */
		s->next = kind;
		s->soon = 1;
		if(s->life != REST)
		{
			s->life = FALL;
			s->peak = s->feed;
		}
		s->dur = 0.3f;
		s->t = 0.f;
	}
	bed_lookAfter(s, block * LOOK, n1 / LOOK);

	/* breath, and that in the hits: not the hits themselves, for a stab at a string's own pitch would make it howl */
	float noise[N_HALF], struck[N_HALF], last = bed.last, hit = bed.hit;
	for(uint32_t i = 0; i < n; i++)
	{	/* none at 0 Hz, where a string would ring as well */
		const float r = (float)(int32_t)bed_bits() * (1.f / 2147483648.f);
		hit = fmaxf(hits * fabsf(send[i]), 0.985f * hit);	/* 3 ms */
		noise[i] = r - last;
		struck[i] = hit * (r - last);
		last = r;
	}
	bed.last = last;
	bed.hit = fminf(hit, 20.f);
	for(uint8_t i = 0; i < STRINGS; i++)
	{
		uint32_t w;
		__fp16 *const ring = atmo_spare(i, &w);
		bed_string(&bed.s[i], ring, w + STRING_AT, noise, struck, gone, out, n);
	}

	/* their level against the groove without its bass: from 30 dB under it to about as loud. Without the sequencer they go
	 * in some seconds */
	const float k = bed.knob;
	const float to = running ? expf(-3.05f + 3.f * k) * clamp01(12.f * k) * sqrtf(bed.loud) * 32768.f : 0.f;
	const float vol = bed.vol + (running ? 0.05f : 0.003f) * (to - bed.vol), dVol = (vol - bed.vol) * n1;
	float v = bed.vol;
	for(uint32_t i = 0; i < n; i++)
	{
		v += dVol;
		out[i] *= v;
	}
	bed.vol = vol;
	if((bed_knob[BED_SOUND] == 0) && (k < 0.001f))
		bed.on = 0;
}

/* ---- the colour and the movement ------------------------------------------------------------------ */

/* a value that goes from one place between -1 and 1 to another, smoothly, now sooner and now later */
typedef struct { float from, to, t, d; } Walk;

static struct
{
	bed_way_t way;
	float colour, move, open;
	Walk both, left, right;
} look = { .colour = 0.5f };

static float walk(Walk *w, float far)
{
	w->t += far * w->d;
	if((w->t >= 1.f) || (w->d <= 0.f))
	{	/* mostly over to the other side */
		const float r = bed_from(0.35f, 1.f);
		w->t = 0.f;
		w->from = w->to;
		w->to = ((w->from > 0.f) == (bed_chance() < 0.8f)) ? -r : r;
		w->d = 1.f / bed_from(0.7f, 1.5f);
	}
	return w->from + (w->to - w->from) * w->t * w->t * (3.f - 2.f * w->t);
}

const bed_way_t *bed_look(float bars, float without)
{
	look.colour += 0.2f * (bed_colour() - look.colour);
	look.move += 0.2f * (bed_knob[BED_MOVE] * (1.f / 127.f) - look.move);
	const float c = look.colour, m = look.move;

	/* most of a bar without a kick and it opens, over two; with the first one it is out of its way in a beat */
	const float open = (without > 0.8f) ? 1.f : 0.f;
	look.open += fminf(((open > look.open) ? 1.f : 6.f) * bars, 1.f) * (open - look.open);

	/* a way in 8 bars at first, in less than one at the end */
	const float slow = fminf(m * (1.f / 0.6f), 1.f), far = 0.125f * bars * octaves(3.3f * slow);
	const float a = walk(&look.both, far), l = walk(&look.left, 0.83f * far), r = walk(&look.right, 1.21f * far);
	const float deep = (m > 0.f) ? 0.25f + 0.75f * slow : 0.f;
	const float mid = 0.35f * look.open + ((c < 0.5f) ? 6.05f + 4.6f * c : 8.35f + 2.1f * (c - 0.5f));	/* ln Hz */
	/* the colours one as loud as the other, measured with five kits; the air a little softer */
	const float air = 2.f * c - 1.f, even = (c < 0.5f) ? -2.f * fminf(-2.f * air, 1.f) : 13.f * air * air;
	look.way.gain = expf(0.1151f * (even + deep * (6.f * a - 2.5f) + 4.5f * look.open));
	look.way.lowL = expf(mid + deep * (0.55f * a + 0.4f * l));
	look.way.lowR = expf(mid + deep * (0.55f * a + 0.4f * r));
	look.way.high = 60.f * octaves(((c > 0.5f) ? 9.2f : 2.5f) * (c - 0.5f));
	look.way.send = (c < 0.5f) ? 90.f + 300.f * c : 240.f;
	return &look.way;
}
