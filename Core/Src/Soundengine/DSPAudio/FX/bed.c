/*
 * bed.c
 *
 * LICHOMAT v0.14: the bed's chord, colour, movement and sounds; see bed.h.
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

static volatile uint8_t bed_knob[BED_KNOBS] = { BED_COLOUR_HOME };

static INDTCMZ uint8_t bed_stays;	/* LICHOMAT v0.15: over a change of kit or pattern */
static INDTCMZ uint8_t bed_past;	/* and its sounds go past the room, which is held */
void bed_keep(uint8_t stays) { bed_stays = stays; }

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
static inline float decibels(float x) { return expf(0.11512925f * x); }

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

/* ---- the phrase ------------------------------------------------------------------------------------- */

/* Sixteen bars, counted from the sequencer's start, and from where a kick came back after a break */
#define PHRASE 16.f
static struct
{
	float line;			/* the bar it counts from */
	float at, in;			/* the bar the sequencer is in, and which of the phrase's that is */
	int16_t n;			/* the phrases since the line */
	uint16_t count;			/* and since the start: no line sets that back */
	uint8_t anew;			/* the sequencer has started since the last look; from power-on it is about to */
} phrase = { .anew = 1 };

void bed_started(void) { phrase.anew = 1; }

/* returns 1 when a new one begins */
static uint8_t bed_phrase(float at, uint8_t back)
{
	const uint8_t again = phrase.anew || (at < phrase.at);
	phrase.anew = 0;
	if(again)
	{
		phrase.line = 0.f;
		phrase.n = 0;
		phrase.count = 0;
	}
	if(back)
		phrase.line = floorf(at + 0.5f);
	phrase.at = at;
	const float bar = fmaxf(at - phrase.line, 0.f);
	const int16_t n = (int16_t)(bar * (1.f / PHRASE));
	const uint8_t fresh = again || back || (n != phrase.n);
	phrase.count += back ? 1u : (uint16_t)(n - phrase.n);
	phrase.n = n;
	phrase.in = bar - PHRASE * (float)n;
	return fresh;
}

/* ---- the strings ---------------------------------------------------------------------------------- */

typedef struct { float least, most; } Span;

/* a kind of string. A string has all its harmonics, a pipe only the odd ones and nothing at 0 Hz */
typedef struct
{
	Span hz;			/* where its pitches are at the colour's low end */
	float octaves;			/* and how much higher at its high end */
	uint8_t pipe;
	uint8_t tuned;			/* to the kick's note, one of bed_ratio; 0: any pitch */
	uint8_t lives;			/* in a phrase, each in its own part of it */
	Span at;			/* and where in that it begins, 0..1 */
	Span rise, hold, fall;		/* its life, seconds */
	float ring;			/* seconds to -60 dB */
	float soft;			/* the low-pass each round goes through, Hz */
	float top;			/* one after it, in times of the pitch, 0: none */
	float hoarse;			/* how much its breath trembles */
	float air, groove;		/* what feeds it: breath, and breath in the groove's hits */
	float wander;			/* semitones a second */
	float level, more;		/* measured, so that all are as loud as each other: at the colour's low end, and the
					 * decibels more at its high end */
} Kind;

static const Kind bed_kinds[BED_KINDS] =
{
	/* a low tone that stands for half a phrase and more */
	[BED_HUM] = { .hz = { 105.f, 250.f }, .octaves = .8f, .tuned = 1, .lives = 1, .at = { 0.f, .2f },
		.rise = { 4.f, 7.f }, .hold = { 10.f, 14.f }, .fall = { 5.f, 8.f },
		.ring = 5.f, .soft = 1400.f, .top = 2.f, .air = .25f, .groove = 1.f, .wander = .005f, .level = 310.f, .more = -15.f },
	/* noise that swells up into the next line of eight bars and breaks there */
	[BED_WASH] = { .hz = { 700.f, 1400.f }, .octaves = 1.f, .pipe = 1, .lives = 2, .at = { .78f, .86f },
		.rise = { 1.1f, 1.9f }, .hold = { .1f, .4f }, .fall = { 2.5f, 4.5f },
		.ring = .005f, .soft = 7000.f, .top = 1.5f, .hoarse = .1f, .air = 1.f, .wander = 1.5f, .level = 17.1f, .more = -12.5f },
	/* a tone far away: it stands still and has no beginning */
	[BED_CALL] = { .hz = { 700.f, 1400.f }, .octaves = 1.2f, .pipe = 1, .tuned = 3, .lives = 5, .at = { 0.f, .85f },
		.rise = { .5f, .9f }, .hold = { .4f, 1.f }, .fall = { .8f, 1.6f },
		.ring = .7f, .soft = 6000.f, .top = 1.5f, .hoarse = .15f, .air = 1.f, .wander = .01f, .level = 40.4f, .more = -8.5f },
	/* metal that the groove's hits keep ringing */
	[BED_STEEL] = { .hz = { 380.f, 1200.f }, .octaves = 1.f, .tuned = 2, .lives = 1, .at = { 0.f, .2f },
		.rise = { 3.f, 5.f }, .hold = { 10.f, 14.f }, .fall = { 4.f, 7.f },
		.ring = 5.f, .soft = 5000.f, .air = .05f, .groove = 1.f, .wander = .004f, .level = 26.6f, .more = -4.5f },
};

/* the pitches they take, times the kick's: root and fifth; steel's own; a dark scale's */
static const float bed_ratio[3][6] =
{
	{ 1.f, 1.5f, 1.f, 1.5f, 1.f, 1.5f },
	{ 1.f, 1.483f, 1.932f, 2.546f, 2.63f, 3.51f },
	{ 1.f, 1.0595f, 1.1892f, 1.4983f, 1.5874f, 1.7818f },
};

/* which four live in the room, from the darkest colour to the brightest */
static const uint8_t bed_who[5][STRINGS] =
{
	{ BED_HUM, BED_WASH, BED_HUM, BED_HUM },
	{ BED_HUM, BED_WASH, BED_CALL, BED_HUM },
	{ BED_HUM, BED_WASH, BED_CALL, BED_STEEL },
	{ BED_STEEL, BED_WASH, BED_CALL, BED_STEEL },
	{ BED_STEEL, BED_WASH, BED_CALL, BED_STEEL },
};
#define PAIR 3u				/* this one enters half a phrase later, a semitone over the first if that is of its kind */

enum { REST, RISE, HOLD, FALL };

typedef struct
{
	const Kind *k;
	uint8_t life, nth, soon;	/* soon: it is new and does not wait */
	float t, dur, peak;		/* the time in this part of its life and its length, seconds; how loud this life is */
	float from;			/* the bar this life has in the score */
	float hz, drift, breath;	/* its pitch, how that moves, and the tremble */
	float late;			/* how much of a round the low-pass takes, samples */
	float len, dLen, feed, dFeed;	/* its length and what feeds it, and their steps a sample */
	float back, soft, top, out;	/* of the blocks until the next look: what comes back of a round, the filters, its level */
	float lp, tl;			/* the filters */
} String;

static INDTCMZ struct
{
	String s[STRINGS];
	uint8_t on, turn, kit, late;	/* late: they came in over a bed that stays */
	float knob;			/* smoothed */
	float vol;			/* the level the last block ended on */
	uint16_t age;			/* blocks, to 700 */
	float loud, sendMs;		/* the groove's mean square to the ear, held in a break, and as it is */
	float low, last;		/* what the ear does not hear of it; the last noise */
	float hit, hitMs, fed;		/* its peaks, their mean square, and how much of that there has just been */
	float note, up;
} bed;

/* The score. What a string does in a phrase is drawn by lot, and each kit has its own: the same way through every time
 * the sequencer starts. On records of this kind a sound comes back at its place in one phrase of six, so a string plays
 * now and then what it played in the phrase before, and otherwise something new */
static uint32_t bed_lot;

static uint32_t bed_hash(uint32_t x)
{
	x = (x + 1u) * 0x9E3779B1u;
	x = (x ^ (x >> 16)) * 0x85EBCA6Bu;
	x = (x ^ (x >> 13)) * 0xC2B2AE35u;
	return x ^ (x >> 16);
}

static void bed_turnTo(uint32_t string, uint32_t nth, uint32_t life)
{
	const uint32_t mine = ((uint32_t)bed.kit << 8) ^ (string << 6);
	const uint32_t again = phrase.count && (bed_hash((phrase.count << 16) ^ mine ^ 63u) < 0xFFFFFFFFu / 6u);
	bed_lot = bed_hash(((phrase.count - again) << 16) ^ mine ^ (nth << 3) ^ life);
}
static float bed_drawn(Span s)
{
	bed_lot = bed_lot * 1664525u + 1013904223u;
	return s.least + (s.most - s.least) * (float)(bed_lot >> 8) * (1.f / 16777216.f);
}

/* the nearest pitch of a set to hz within lo..hi, at most two strings on each */
static float bed_tune(const String *own, uint8_t set, float hz, float lo, float hi)
{
	float best = 1e9f, at = hz;
	for(uint8_t i = 0; i < 6; i++)
		for(float x = bed.note * bed_ratio[set - 1u][i]; x <= 1.1f * hi; x *= 2.f)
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
	return at * bed_drawn((Span){ 0.996f, 1.004f });	/* two on one pitch beat slowly */
}

/* what a string is now, the room's colour tells: it changes with its lives, never while it sounds */
static const Kind *bed_kind(uint32_t string) { return &bed_kinds[bed_who[(uint32_t)(4.f * bed.up + 0.5f)][string]]; }

/* which of its lives in this phrase began last, and how many bars ago */
static uint8_t bed_due(uint32_t string, float *ago)
{
	const Kind *const k = bed_kind(string);
	uint8_t last = 0;
	*ago = PHRASE;
	for(uint8_t n = 0; n < k->lives; n++)
	{
		bed_turnTo(string, n, REST);
		const float in = phrase.in - PHRASE / (float)k->lives * ((float)n + bed_drawn(k->at)) - ((string == PAIR) ? 0.5f * PHRASE : 0.f);
		if((in >= 0.f) && (in < *ago))
		{
			*ago = in;
			last = n;
		}
	}
	return last;
}

/* the next part of a string's life */
static void bed_live(String *s)
{
	const uint32_t i = (uint32_t)(s - bed.s);
	const Kind *k = s->k;
	s->t = 0.f;
	s->life = (s->life + 1u) & 3u;
	bed_turnTo(i, s->nth, s->life);
	switch(s->life)
	{
	case RISE:
	{
		k = s->k = bed_kind(i);
		const float up = octaves(k->octaves * bed.up), lo = k->hz.least * up, hi = k->hz.most * up;
		const float hz = lo * expf(bed_drawn((Span){ 0.f, 1.f }) * logf(hi / lo));
		const uint8_t pair = (i == PAIR) && (bed.s[0].k == k) && (bed.s[0].life != REST);
		s->hz = pair ? 1.0595f * bed.s[0].hz : k->tuned ? bed_tune(s, k->tuned, hz, lo, hi) : hz;
		s->soft = 1.f - expf(-PI2 * k->soft / FS_HALF);
		s->late = 1.f / s->soft - 1.f;
		s->drift = 0.f;
		s->peak = bed_drawn((Span){ 0.5f, 1.f }) * decibels(k->more * bed.up);
		s->dur = bed_drawn(k->rise) * (s->soon ? 0.3f : 1.f);	/* the hand on the knob hears it soon */
		s->soon = 0;
		s->len = fmaxf((k->pipe ? 0.5f : 1.f) * FS_HALF / s->hz - s->late, 1.f);
		break;
	}
	case HOLD: s->dur = bed_drawn(k->hold); break;
	case FALL: s->dur = bed_drawn(k->fall) * (bed_past ? 1.8f : 1.f); break;	/* past a room that stays there is no tail after it */
	default: s->dur = 0.2f; break;	/* long enough for the last pitch to be gone */
	}
}

/* where a string goes until the next look, dt seconds and 1 / n1 samples from here */
static void bed_lookAfter(String *s, float dt, float n1)
{
	s->t += dt;
	if(s->t >= s->dur)
	{
		if(s->life != REST)
			bed_live(s);
		else
		{	/* at rest until a place in the score comes by; it may be late for it */
			float ago;
			const uint8_t nth = bed_due((uint32_t)(s - bed.s), &ago);
			const float from = phrase.at - ago;
			if(s->from > phrase.at)
				s->from = -PHRASE;	/* the sequencer began anew */
			if(s->soon || ((ago < 0.25f * PHRASE) && (from > s->from + 0.1f)))
			{
				s->nth = nth;
				s->from = from;
				bed_live(s);
			}
		}
	}
	const Kind *const k = s->k;
	const float u = fminf(s->t / fmaxf(s->dur, 0.01f), 1.f), way = u * u * (3.f - 2.f * u);
	float feed = (s->life == REST) ? 0.f : (s->life == RISE) ? way : (s->life == HOLD) ? 1.f : 1.f - way;
	s->breath += 0.7f * (2.f * bed_chance() - 1.f - s->breath);
	feed *= s->peak * fmaxf(1.f + 1.6f * k->hoarse * s->breath, 0.f);

	/* the pitch wanders */
	s->drift += 0.08f * ((bed_chance() - 0.5f) * 12.f * k->wander - s->drift);
	s->hz = fminf(fmaxf(s->hz * (1.f + 0.231f * dt * s->drift), LOWEST), 7000.f);
	const float round = (k->pipe ? 0.5f : 1.f) * FS_HALF / s->hz;
	const float ring = (s->life == REST) ? fminf(k->ring, 0.15f) : k->ring;	/* silent before its next pitch */
	const float back = expf(-6.9078f * round / (FS_HALF * ring));
	/* the first time it only clears what others left in its memory */
	s->back = (s->peak <= 0.f) ? 0.f : k->pipe ? -back : back;
	s->dLen = (fmaxf(round - s->late, 1.f) - s->len) * n1;
	s->dFeed = (feed - s->feed) * n1;
	const float w = PI2 * s->hz / FS_HALF;
	s->top = (k->top > 0.f) ? k->top * w / (1.f + k->top * w) : 1.f;
	s->out = k->level * sqrtf(1.f - back * back);
}

/* n samples of a string, added to sum. ring: the allpass's memory, w: where the string writes in it. in: the breath and,
 * N_HALF further on, that in the groove's hits */
static void bed_string(String *s, __fp16 *ring, uint32_t w, const float *in, float gone, float *sum, uint32_t n)
{
	const float back = s->back, soft = s->soft, top = s->top, dLen = s->dLen, dFeed = s->dFeed, gain = s->out;
	const float keep = 1.f - soft, stay = 1.f - top;
	const float groove = s->k->groove, air = s->k->air + gone * groove;
	/* over a block the length stays between the same two samples, or so near them that the line through them holds */
	const uint32_t whole = (uint32_t)s->len;
	float part = s->len - (float)whole, feed = s->feed, lp = s->lp, tl = s->tl;
	float b = (float)ring[(w - whole - 1u) & MASK];
	uint32_t i = 0;
	/* two samples at a time, so that the processor has something to do while it waits for the filters; but not where
	 * the second one's round begins with the first */
	if(whole >= 2)
		for(; i + 1 < n; i += 2)
		{
			const uint32_t to = w + i;
			const float a0 = (float)ring[(to - whole) & MASK], a1 = (float)ring[(to - whole + 1u) & MASK];
			const float part1 = part + dLen, feed1 = feed + dFeed;
			part = part1 + dLen;
			feed = feed1 + dFeed;
			const float x0 = a0 + part1 * (b - a0), x1 = a1 + part * (a0 - a1);
			const float e0 = groove * in[N_HALF + i] + air * in[i], e1 = groove * in[N_HALF + i + 1] + air * in[i + 1];
			b = a1;
			const float lp1 = soft * x0 + keep * lp;
			lp = soft * x1 + keep * lp1;
			ring[to & MASK] = (__fp16)(feed1 * e0 + back * lp1);
			ring[(to + 1u) & MASK] = (__fp16)(feed * e1 + back * lp);
			const float tl1 = top * lp1 + stay * tl;
			tl = top * lp + stay * tl1;
			sum[i] += gain * tl1;
			sum[i + 1] += gain * tl;
		}
	for(; i < n; i++)
	{
		const float a = (float)ring[(w + i - whole) & MASK];
		part += dLen;
		feed += dFeed;
		const float x = a + part * (b - a);
		b = a;
		lp = soft * x + keep * lp;
		ring[(w + i) & MASK] = (__fp16)(feed * (groove * in[N_HALF + i] + air * in[i]) + back * lp);
		tl = top * lp + stay * tl;
		sum[i] += gain * tl;
	}
	s->len += dLen * (float)n;
	s->feed = feed;
	s->lp = lp;
	s->tl = tl;
}

void bed_set(bed_knob_t knob, uint8_t value)
{
	if(knob < BED_KNOBS)
		bed_knob[knob] = (value > 127) ? 127 : value;
}

float bed_colour(void)
{
	const int32_t d = (int32_t)bed_knob[BED_COLOUR] - BED_COLOUR_HOME;
	return 0.5f + (float)d * ((d < 0) ? 0.5f / BED_COLOUR_HOME : 0.5f / (127 - BED_COLOUR_HOME));
}

uint8_t bed_sounding(void) { return (bed_knob[BED_SOUND] != 0) || bed.on; }

void bed_cut(void) { bed.on = 0; }

float bed_soundKnob(void) { return bed.knob; }

static void bed_start(void)
{
	memset(&bed, 0, sizeof bed);
	bed.on = 1;
	bed.late = bed_stays;
	for(uint8_t i = 0; i < STRINGS; i++)
	{	/* they come one after another */
		String *const s = &bed.s[i];
		s->k = &bed_kinds[BED_HUM];
		s->hz = 300.f;
		s->soft = 1.f;
		s->len = 64.f;
		s->dur = 0.1f + 0.4f * (float)i;
		s->soon = 1;
	}
}

#define SLOW 0.0007f			/* 2 s */
#define EAR 0.157f			/* 600 Hz: what an ear hears of a low end, roughly */

void bed_play(const float *send, float note, uint8_t kit, uint8_t running, float *out, float *side, uint32_t n)
{
	if(!bed.on)
	{
		if(bed_knob[BED_SOUND] == 0)
		{
			memset(out, 0, n * sizeof *out);
			if(side)
				memset(side, 0, n * sizeof *side);
			return;
		}
		bed_start();
	}
	const float block = (float)n / FS_HALF, n1 = 1.f / (float)n;
	bed_past = bed_stays && side;
	const float wide = bed_past ? 0.15f : 0.6f;	/* the return makes its sides wider: 0.6 is all the way to one side there */
	bed.knob += 0.05f * (bed_knob[BED_SOUND] * (1.f / 127.f) - bed.knob);
	bed.up = bed_colour();
	bed.kit = kit;

	/* the kick's note, in the octave from C1 */
	while(note > 65.4f)
		note *= 0.5f;
	while((note < 32.7f) && (note > 1.f))
		note *= 2.f;
	bed.note = (note > 1.f) ? note : 55.f;

	/* How loud the groove is to the ear, which hears little of its low end, and its hits. One that gets thinner strikes
	 * them as hard; and they stay as loud when it goes away */
	float in[2 * N_HALF], *const noise = in, *const struck = in + N_HALF, ms = 0.f, hs = 0.f, low = bed.low, hit = bed.hit;
	for(uint32_t i = 0; i < n; i++)
	{
		low += EAR * (send[i] - low);
		const float x = send[i] - low;
		hit = fmaxf(fabsf(send[i]), 0.985f * hit);	/* 3 ms */
		struck[i] = hit;
		ms += x * x;
		hs += hit * hit;
	}
	bed.low = low;
	bed.hit = hit;
	if(bed.age < 700u)
		bed.age++;
	const float slow = fmaxf(2.f * SLOW, 1.f / (float)bed.age);
	bed.sendMs += slow * (ms * n1 - bed.sendMs);
	bed.hitMs += slow * (hs * n1 - bed.hitMs);
	/* LICHOMAT v0.15: in their first second it is the mean as that comes about: taken from the one block they began with, a hit
	 * in it made them 11 dB too loud for bars. Over a bed that stays it stands, but for sounds that came in later */
	if(!bed_stays)
		bed.late = 0;
	if(bed.age < 700u)
		bed.loud = bed.sendMs;
	else if(!bed_stays || bed.late)
		bed.loud += ((bed.sendMs > bed.loud) ? slow : (bed.sendMs > 0.05f * bed.loud) ? 0.0002f : 0.f) * (bed.sendMs - bed.loud);
	const float hits = 1.f / sqrtf(bed.hitMs + 0.03f * bed.loud + 100.f);
	bed.fed += 0.003f * (hs * n1 * hits * hits - bed.fed);
	const float gone = clamp01(1.f - bed.fed);	/* where hits are missing they have their breath */

	/* one of them in each block */
	String *const s = &bed.s[bed.turn];
	bed.turn = (bed.turn + 1u) % LOOK;
	bed_lookAfter(s, block * LOOK, n1 / LOOK);

	/* breath, and that in the hits: not the hits themselves, for a stab at a string's own pitch would make it howl */
	float last = bed.last;
	for(uint32_t i = 0; i < n; i++)
	{	/* none at 0 Hz, where a string would ring as well */
		const float r = (float)(int32_t)bed_bits() * (1.f / 2147483648.f);
		noise[i] = r - last;
		struck[i] *= hits * (r - last);
		last = r;
	}
	bed.last = last;
	float sum[2][N_HALF] = { { 0.f } };	/* every other one is a little to the left, the others to the right */
	for(uint8_t i = 0; i < STRINGS; i++)
	{
		uint32_t w;
		__fp16 *const ring = atmo_spare(i, &w);
		bed_string(&bed.s[i], ring, w + STRING_AT, in, gone, sum[i & 1u], n);
	}

	/* their level against the groove's; without the sequencer they go in some seconds */
	const float k = bed.knob;
	const float to = running ? 0.42f * k * (1.f + k) * sqrtf(bed.loud) : 0.f;
	const float vol = bed.vol + (running ? 0.05f : 0.003f) * (to - bed.vol), dVol = (vol - bed.vol) * n1;
	float v = bed.vol;
	for(uint32_t i = 0; i < n; i++)
	{
		v += dVol;
		out[i] = v * (sum[0][i] + sum[1][i]);
		if(side)
			side[i] = wide * v * (sum[0][i] - sum[1][i]);
	}
	bed.vol = vol;
	if((bed_knob[BED_SOUND] == 0) && (k < 0.001f))
		bed.on = 0;
}

/* ---- the gate ---------------------------------------------------------------------------------------- */

/* How the beat cuts the bed, as measured on the background of records of this kind: its floor gives way to the beat and
 * is back by the off-beat, and what stands over it moves by less; at the end only the off-beat is left. Single tones in
 * it go in loops of three sixteenths, against the bar. A table has a value for each 1/64 of a beat, in quarters of a
 * decibel down, and runs on its own length from the start of the sequencer: it goes on when the kick is out */
static const uint8_t gate_pump[64] =
{
	48, 48, 48, 48, 48, 45, 42, 39, 37, 34, 32, 30, 28, 26, 24, 22,
	21, 20, 18, 17, 16, 15, 14, 13, 12, 11, 11, 10, 9, 8, 8, 8,
	7, 7, 6, 6, 5, 5, 5, 4, 4, 4, 4, 3, 3, 3, 3, 2,
	2, 2, 2, 2, 2, 2, 2, 2, 1, 1, 1, 1, 1, 1, 1, 1,
};
static const uint8_t gate_off[64] =
{
	48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48,
	48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 48, 46, 44, 38, 32,
	23, 14, 9, 4, 3, 2, 3, 4, 4, 5, 6, 8, 9, 10, 12, 13,
	14, 9, 4, 2, 0, 0, 1, 1, 1, 2, 2, 3, 4, 5, 6, 10,
};
static const uint8_t gate_3[48] =
{
	56, 28, 0, 0, 0, 1, 1, 1, 2, 2, 2, 3, 4, 4, 5, 6,
	7, 8, 9, 10, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 25,
	31, 36, 46, 56, 56, 56, 56, 56, 56, 56, 56, 56, 56, 56, 56, 56,
};

/* the knob's start, middle and end: how much of the tables' decibels the floor, the top and the sounds take, and what they
 * get back for it, so that it is no volume knob; and how much of the sounds comes past the room, which would fill
 * their gaps */
static const struct { float share[3], back[3], past; } gate_place[3] =
{
	{ { 0.f, 0.f, 0.f }, { 0.f, 0.f, 0.f }, 0.f },
	{ { 1.f, 0.6f, 1.f }, { 2.4f, 1.6f, 2.4f }, 0.f },
	{ { 1.25f, 0.8f, 1.f }, { 4.6f, 3.6f, 3.6f }, 1.f },
};

static struct { float knob, dB[3]; } gate;

/* a table at tick, in decibels */
static float gate_at(const uint8_t *table, uint32_t length, double tick)
{
	const uint32_t whole = (tick > 0.) ? (uint32_t)tick : 0, in = whole % (6u * length), slot = in / 6u;
	const float a = table[slot], b = table[(slot + 1u < length) ? slot + 1u : 0u];
	return -0.25f * (a + (b - a) * ((float)(in % 6u) + (float)(tick - (double)whole)) * (1.f / 6.f));
}

void bed_gate(double tick, uint8_t running, bed_gate_t *p)
{
	gate.knob += 0.05f * (bed_knob[BED_GATE] * (2.f / 127.f) - gate.knob);
	if((bed_knob[BED_GATE] == 0) && (gate.knob < 0.001f))
	{
		memset(&gate, 0, sizeof gate);
		memset(p, 0, sizeof *p);
		return;
	}
	/* from nothing to the pump, and from the pump to the off-beat and the loop of three */
	const uint32_t i = (gate.knob < 1.f) ? 0 : 1;
	const float u = gate.knob - (float)i, w = i ? u : 0.f, pump = gate_at(gate_pump, 64, tick);
	const float room = i ? pump + w * (gate_at(gate_off, 64, tick) - pump) : pump;
	const float loop = i ? pump + w * (gate_at(gate_3, 48, tick) - pump) : pump;
	for(uint32_t k = 0; k < 3; k++)
	{	/* no step is steeper than the records' own edges, whatever the knob or the start do */
		const float share = gate_place[i].share[k] + u * (gate_place[i + 1].share[k] - gate_place[i].share[k]);
		const float to = running ? share * ((k < 2) ? room : loop) : 0.f;
		gate.dB[k] += fminf(fmaxf(to - gate.dB[k], -2.6f), 2.6f);
		p->down[k] = gate.dB[k];
		p->back[k] = gate_place[i].back[k] + u * (gate_place[i + 1].back[k] - gate_place[i].back[k]);
	}
	p->past = gate_place[i].past + u * (gate_place[i + 1].past - gate_place[i].past);
}

/* ---- the colour and the movement ------------------------------------------------------------------ */

/* The colour's places, from a cellar whose floor rumbles alone to a room that is all air: the top's corner, and the
 * floor, the top and the air in decibels. The middle has the voice of 0.13's void and the balance of the background of
 * records of this kind; along the way from their darkest to their brightest it is the top, from some 500 Hz up, that
 * opens, and only at the end does the floor give way */
static const struct { float hz, soft, floor, top, air; } shade[5] =
{
	{ 2000.f, 300.f, 5.5f, -28.f, -31.f },
	{ 3600.f, 640.f, 2.5f, -13.5f, -23.f },
	{ 6500.f, 6000.f, -0.5f, -4.3f, -15.f },	/* from here on the floor has one pole only */
	{ 8500.f, 6000.f, -3.f, -2.2f, -2.f },
	{ 6300.f, 6000.f, -7.5f, -1.5f, 13.5f },
};

/* a value that goes from one place between -1 and 1 to another, smoothly, now sooner and now later */
typedef struct { float from, to, t, d; } Walk;

static struct
{
	bed_way_t way;
	float colour, move;
	float sound, groove, lift;		/* the sounds' knob; how much of the room is the groove's; how far the chord
						 * stands out of it, decibels */
	float open;				/* how far the bed has come up since the kick went */
	float last, gap;			/* the bars without a kick at the last look, and the longest the pattern has of them */
	uint8_t off;				/* a hand has taken it away */
	float from, to, high;			/* how high it was when the phrase began, how high this one goes, and how high it is */
	float fall;				/* the bars it goes down in */
	Walk left, right;
} look = { .colour = 0.5f, .groove = 1.f, .gap = 0.5f };

static float smooth(float x)
{
	x = clamp01(x);
	return x * x * (3.f - 2.f * x);
}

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
	return w->from + (w->to - w->from) * smooth(w->t);
}

/* The tide: over a phrase the top comes up to its last bars and lets go from the line on, each time to another height. LICHOMAT
 * v0.15: within two bars when the kick comes back, as on records, and over six by itself: a deep one would be a step */
static float tide(float at, uint8_t back)
{
	if(bed_phrase(at, back))
	{
		look.fall = back ? 2.f : 6.f;
		look.from = look.high;		/* no jump: the kick may come back when it is halfway up */
		look.to = (look.to > 0.7f) ? bed_from(0.35f, 0.8f) : bed_from(0.6f, 1.f);
	}
	const float in = phrase.in, fall = fmaxf(look.fall, 2.f);
	return look.high = (in < fall) ? look.from * (1.f - smooth(in / fall)) : look.to * smooth((in - fall) / (14.5f - fall));
}

#define CHORD_LIFT 4.f			/* dB: a third of the bed is in the chord's lines, as on the records under a kick */
#define GAP_MOST 4.5f			/* bars: what is longer is a break, and no pattern of 64 steps */

void bed_forget(void) { look.open = look.last = 0.f; }

const bed_way_t *bed_look(float bars, float without, uint8_t off, float at, float groove)
{
	look.colour += 0.2f * (bed_colour() - look.colour);
	look.move += 0.2f * (bed_knob[BED_MOVE] * (1.f / 127.f) - look.move);
	const float c = 2.f * look.colour, m = look.move;

	/* A kick that a hand has taken away, or that is away for longer than its pattern has it, and the bed comes up: most
	 * of the way in the first bar, the rest by the fourth. The kick is back and takes half of that at once, and the rest
	 * over two. One on every second bar is a pattern too: that is no break; but a gap that a hand has made is not the
	 * pattern's. After four bars a phrase begins with it; after a fill the one goes on that plays. A clock that slows down
	 * makes the bars without it a little fewer, a kick hardly any */
	const uint8_t came = without < 0.5f * look.last, bars4 = look.last > 3.5f;
	if(came && !look.off && (look.last < GAP_MOST))
		look.gap = fmaxf(look.last, 0.96f * look.gap);
	look.last = without;
	look.off = off || (look.off && !came);
	const uint8_t away = without > (off ? 0.3f : fmaxf(1.2f * look.gap, 0.3f)), back = came && (look.open > 0.5f);
	look.open = clamp01(fminf(look.open, back ? 0.5f : 1.f) + (away ? ((look.open < 0.75f) ? 1.3f : 0.08f) : -0.25f) * bars);
	const float open = look.open;

	const uint32_t i = (uint32_t)fminf(2.f * c, 3.f);
	const float u = 2.f * c - (float)i;
	const float hz = logf(shade[i].hz) + u * logf(shade[i + 1].hz / shade[i].hz);
	const float t = tide(at, back && bars4), l = walk(&look.left, 0.1f * bars), r = walk(&look.right, 0.146f * bars);
	/* the chord stands out more when the kick is gone, in the bright, and with the sounds, whose knob it answers at once;
	 * but it is made of the groove: a sound of the bed's own that meets one of its lines is not to howl. By that knob it
	 * comes up in the first half of its way: any further and one line alone rings. The bed is not to be louder for it by
	 * more than an ear takes for the chord */
	look.sound += 0.2f * (bed_knob[BED_SOUND] * (1.f / 127.f) - look.sound);
	look.groove += 0.1f * (groove - look.groove);
	const float lift = look.lift = 2.5f * open + 2.f * fmaxf(c - 1.f, 0.f) + look.groove * (CHORD_LIFT + 6.f * fminf(look.sound, 0.5f)) + 4.f * fminf(c - 1.f, 0.f);
	/* LICHOMAT v0.15: 22 dB of it at the knob's end, a third of them down after the line and two thirds up before the next. Without
	 * the kick it is nothing under the middle: a break that begins on the line is to open, and not to close */
	const float swell = 22.f * m * (fmaxf(t, 0.35f * open) - 0.35f) * (1.f - 0.35f * open);
	const float up = 3.f * open + swell - 0.25f * lift;
	look.way.open = open;
	/* what voi leaves free is the tide's and the bright end's as well, but 6 dB of it at most: both together made a riser of it */
	look.way.rise = decibels(fminf(2.f * fmaxf(swell + 4.f * fmaxf(c - 1.f, 0.f), 0.f), 12.f));
	look.way.soft = (c < 1.f) ? expf(logf(shade[i].soft) + u * logf(shade[i + 1].soft / shade[i].soft)) : 0.f;
	look.way.floor = decibels(shade[i].floor + u * (shade[i + 1].floor - shade[i].floor));
	look.way.top = decibels(shade[i].top + u * (shade[i + 1].top - shade[i].top) + up);
	look.way.air = decibels(shade[i].air + u * (shade[i + 1].air - shade[i].air) + up);
	look.way.lowL = expf(hz + 0.35f * open + 0.9f * m * l);
	look.way.lowR = expf(hz + 0.35f * open + 0.9f * m * r);
	return &look.way;
}

/* ---- the chord --------------------------------------------------------------------------------------- */

/* What stands behind records of this kind is seldom noise alone: it is a chord that does not move, some eight thin lines
 * over a floor, and what moves is its inside, each line and each part of the floor by itself. The room has both of its
 * own here. Narrow resonances on what the groove leaves in it ring in the key of the kick, and stand still; four broad
 * ones are the parts of its floor; and the level of each wanders at random, at four speeds from a quarter of a minute to
 * a tenth of a second. So there is no sound here that is not the groove's own, and nothing in it comes round again */
#define CHORD_OWN 4.f			/* dB rms: how far each wanders */
#define CHORD_STOOD 9700u		/* blocks, 14 s: a kick's pitch that has stood so long is another key */
#define CHORD_NEW 2800u			/* blocks: in its first four seconds the chord takes it after half a second */
#define SPEEDS 4u

/* dark minor. A line: how many times the root, how wide in Hz, how far it stands over the room at no lift, dB. The root and
 * the fifth are on both sides. A part of the floor has no times, and where it is instead of how wide */
static const struct { float times, wide, dB; } chord_reso[] =
{
	/* left */
	{ 1.f, 3.6f, 7.9f }, { 1.5f, 4.5f, 10.9f }, { 1.1892f, 10.f, 5.f }, { 2.f, 4.f, 0.f }, { 0.f, 330.f, 0.f }, { 0.f, 1500.f, 0.f },
	/* right */
	{ 1.f, 3.6f, 7.9f }, { 1.5f, 4.5f, 10.9f }, { 0.7937f, 4.f, 1.4f }, { 1.1225f, 2.f, 5.3f }, { 1.489f, 2.f, 3.9f }, { 2.8284f, 2.f, -3.8f },
	{ 0.f, 700.f, 0.f }, { 0.f, 3200.f, 0.f },
};
#define RESOS (sizeof chord_reso / sizeof *chord_reso)
#define LEFTS 6u
_Static_assert((LEFTS == 6u) && (RESOS - LEFTS == 8u), "as bed_chord() rings them");

typedef struct
{
	float a1, a2, g;		/* the resonance; times g it is 1 in its middle */
	float y1, y2;			/* its last two samples */
	float u, du;			/* its level, g in it, and the step of that a sample */
	float w[SPEEDS];		/* where its level wanders, at each speed */
	float hz, up;			/* a line's pitch, and how far it is there: it goes before it takes another */
} Reso;

static INDTCMZ struct
{
	Reso r[RESOS];
	float last[2][2];		/* the last two samples of the room, left and right */
	float root, heard;		/* the chord's key, and the note that may become it */
	uint16_t stood, age;		/* how long that has stood, and how old the chord is, blocks */
	uint8_t on, turn;
} chord;

/* w 0..1 */
static float cosine(float w)
{
	const float q = w * w;
	return 1.f - q * (0.5f - q * (1.f / 24.f - q * (1.f / 720.f - q * (1.f / 40320.f))));
}

static void chord_tune(Reso *q, float hz, float wide)
{
	const float r = expf(-0.5f * PI2 * wide / FS_HALF);
	q->a1 = 2.f * r * cosine(PI2 * hz / FS_HALF);
	q->a2 = -r * r;
	q->g = 0.5f * (1.f - r * r);
	q->hz = hz;
}

/* 0.06, 0.3, 1.5 and 7.5 Hz, for one look in eight blocks; all four together 1 rms */
static float chord_walk(float *w)
{
	static const float c[SPEEDS] = { 0.00437f, 0.0216f, 0.1036f, 0.421f }, s[SPEEDS] = { 0.0809f, 0.179f, 0.384f, 0.706f };
	float sum = 0.f;
	for(uint32_t i = 0; i < SPEEDS; i++)
	{
		w[i] += s[i] * bed_from(-1.f, 1.f) - c[i] * w[i];
		sum += w[i];
	}
	return fminf(fmaxf(sum, -2.2f), 2.2f);
}

void bed_chordClear(void) { chord.on = 0; }

/* the root: the kick's note some octaves up, between 494 and 988 Hz */
static float chord_root(float note)
{
	if(!(note > 1.f))
		note = 55.f;
	while(note >= 988.f)
		note *= 0.5f;
	while(note < 494.f)
		note *= 2.f;
	return note;
}

static void chord_start(float note)
{
	memset(&chord, 0, sizeof chord);
	chord.on = 1;
	chord.heard = note;
	chord.root = chord_root(note);
	for(uint32_t k = 0; k < RESOS; k++)
	{
		Reso *const q = &chord.r[k];
		const float times = chord_reso[k].times, wide = chord_reso[k].wide;
		if(times > 0.f)
			chord_tune(q, chord.root * times, wide);
		else
			chord_tune(q, wide, 0.7f * wide);
		q->up = 1.f;
		for(uint32_t i = 0; i < SPEEDS; i++)
			q->w[i] = bed_from(-0.87f, 0.87f);
	}
}

/* where the level of one goes in the next eight blocks, n1: 1 / their samples */
static void chord_look(Reso *q, uint32_t k, float part, float n1)
{
	const float walk = CHORD_OWN * chord_walk(q->w), times = chord_reso[k].times;
	float to;
	if(times > 0.f)
	{
		const float hz = chord.root * times;
		const uint8_t there = fabsf(q->hz - hz) < 0.001f * hz;
		q->up += (0.015f + 0.01f * bed_chance()) * ((there ? 1.f : 0.f) - q->up);
		if(!there && (q->up < 0.003f))
		{
			chord_tune(q, hz, chord_reso[k].wide);
			q->y1 = q->y2 = 0.f;
		}
		to = q->up * decibels(look.lift + chord_reso[k].dB + walk);
	}
	else
		to = decibels(walk) - 1.f;	/* a broad one takes from the room as well */
	q->du = (part * to * q->g - q->u) * n1;
}

/* some of them at once, for they hear the same side of the room and add to it, x: every other of its samples. in: what
 * they hear of it */
#define RESO(k) const float a1##k = q[k].a1, a2##k = q[k].a2, du##k = 2.f * q[k].du; float y1##k = q[k].y1, y2##k = q[k].y2, u##k = q[k].u;
#define RESO_ON(k) u##k += du##k; y2##k = s + a2##k * y2##k + a1##k * y1##k;
#define RESO_ON2(k) y1##k = t + a2##k * y1##k + a1##k * y2##k;
#define RESO_OFF(k) q[k].y1 = y1##k; q[k].y2 = y2##k; q[k].u = u##k;

static void chord_ring3(Reso *q, const float *in, float *x, uint32_t n)
{
	RESO(0) RESO(1) RESO(2)
	for(uint32_t i = 0; i < n; i += 2, x += 4)
	{
		const float s = in[i], t = in[i + 1];
		RESO_ON(0) RESO_ON(1) RESO_ON(2)
		RESO_ON2(0) RESO_ON2(1) RESO_ON2(2)
		x[0] += u0 * y20 + u1 * y21 + u2 * y22;
		x[2] += u0 * y10 + u1 * y11 + u2 * y12;
	}
	RESO_OFF(0) RESO_OFF(1) RESO_OFF(2)
}

static void chord_ring2(Reso *q, const float *in, float *x, uint32_t n)
{
	RESO(0) RESO(1)
	for(uint32_t i = 0; i < n; i += 2, x += 4)
	{
		const float s = in[i], t = in[i + 1];
		RESO_ON(0) RESO_ON(1)
		RESO_ON2(0) RESO_ON2(1)
		x[0] += u0 * y20 + u1 * y21;
		x[2] += u0 * y10 + u1 * y11;
	}
	RESO_OFF(0) RESO_OFF(1)
}

void bed_chord(float *l, float *r, float note, float part, uint32_t n)
{
	if(!chord.on)
		chord_start(fabsf(note));
	/* Another kick, another key, and one line after the other goes there; one that has a tune of its own leaves the chord
	 * where it is */
	if(!(note > 1.f))
	{
		chord.age = 0;
		if(note < 0.f)
			chord.root = chord_root(-note);	/* so the lines are there when the sequencer starts */
	}
	else if(chord.age == 0)
	{
		chord.heard = note;
		chord.root = chord_root(note);
		chord.stood = 0;
	}
	else if(fabsf(note - chord.heard) > 0.01f * chord.heard)
	{
		chord.heard = note;
		chord.stood = 0;
	}
	else if(chord.stood < CHORD_STOOD)
		chord.stood++;
	if((chord.stood == CHORD_STOOD) || ((chord.age < CHORD_NEW) && (chord.stood == CHORD_NEW / 8u)))
		chord.root = chord_root(chord.heard);
	if((note > 1.f) && (chord.age < CHORD_NEW))
		chord.age++;
	for(uint32_t k = chord.turn & 7u; k < RESOS; k += 8u)
		chord_look(&chord.r[k], k, part, 1.f / (float)(8u * n));
	/* they all hear the difference of two samples, two apart: that has nothing at 0 Hz, and none lifts what is under it */
	for(uint32_t c = 0; c < 2; c++)
	{
		float *const x = c ? r : l, d[N_HALF], x0 = chord.last[c][0], x1 = chord.last[c][1];
		for(uint32_t i = 0; i < n; i += 2)
		{
			const float a = x[2 * i], b = x[2 * i + 2];
			d[i] = a - x0;
			d[i + 1] = b - x1;
			x0 = a;
			x1 = b;
		}
		chord.last[c][0] = x0;
		chord.last[c][1] = x1;
		Reso *const q = &chord.r[c ? LEFTS : 0u];
		chord_ring3(q, d, x, n);
		chord_ring3(q + 3, d, x, n);
		if(c)
			chord_ring2(q + 6, d, x, n);
	}
	chord.turn++;
}
