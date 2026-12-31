/*
 * perfFx.c
 *
 * LICHOMAT v0.10: the macro effects of the PLAY screen; see perfFx.h.
 *
 * LICHOMAT v0.12: each effect is computed only while it is used, on the output the mix is on, and what
 * none of them touches never leaves its 16 bits. The void is a room of its own behind the mix.
 * LICHOMAT v0.13: and what that room is made of can be another thing: it screeches, clangs or roars.
 *
 * Copyright (C) 2026 Tomasz Krzywicki
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * Licensed under the GNU General Public License version 3, with the additional
 * permission and terms in NOTICE.md. See LICENSE and NOTICE.md in the root of
 * the repository.
 */
#include "Soundengine/DSPAudio/FX/perfFx.h"
#include "Soundengine/DSPAudio/FX/fxsync.h"
#include "Soundengine/Sequencer/seq_core.h"	/* seqc_currentBpm() */
#include "Soundengine/config.h"	/* REAL_FS, OUTPUT_DMA_SIZE */
#include "Soundengine/cpuMeter.h"	/* the guard */
#include "stm32f7xx_hal.h"	/* __SSAT */
#include <math.h>
#include <stddef.h>
#include <string.h>

#define PI2 6.28318531f
#define N_MAX OUTPUT_DMA_SIZE
#define FS_HALF (REAL_FS * 0.5f)		/* the echo and the void run at half the rate */
#define BLOCKS(ms) ((uint32_t)((ms) * REAL_FS / (1000.f * N_MAX) + 0.5f))
#define LINE 12288u				/* 0.557 s: a dotted 1/8 from 81 BPM */
#define LINE_MAX (LINE - 128.f)			/* room for the wow */
#define LINE_PARTS 12u				/* a cut line is cleared in so many blocks */
#define SILENT 3e-5f				/* under one step of 16 bits */

static int16_t pfx_line[LINE];

/* four allpasses in z^-2 in a row: what went in and came out of each two samples ago, for the even and
 * the odd samples, which do not meet */
typedef struct { float v[2][5]; } Chain;
typedef struct { Chain a, b; float d; } Hilbert;
typedef struct { float lo, prevHi, sat; } Chan;

static volatile uint8_t pfx_knob[PERFFX_KNOBS] = { 0, PERFFX_WARP_OFF, 0, 0 };
static volatile uint8_t pfx_throwOn, pfx_dropNow;

static struct
{
	uint8_t pair;				/* the output the returns go to, 0 or 1, and the blocks it may be silent */
	uint16_t pairLeft;
	float dub, warp, dirt;			/* the knobs, smoothed per block, the guard's fade in them */

	/* what the echo and the warp hear */
	uint8_t hearOn;
	float hp1, hp2, hp3, hp4;		/* the warp's low cut, then the echo's */
	float env, sendEnv, sendGain;		/* the mix's peak; the echo's send and its leveller */
	float kick, kickMax, ref;		/* the bottom's peak, its loudest of the last seconds; the mix's mean square */

	uint8_t echoOn, clear;			/* the parts of a cut line that still hold it */
	uint32_t w, quiet;			/* the write position; the samples of silence written last */
	float send, wet, echoMs;
	float upL, upR;
	float time, lfo1, lfo2;
	float loopHp, loopLp, decLp;
	float fling;				/* a throw's own long tail, 1 while thrown, then about 1.5 s */
	float oscLoop;

	float warpFb, warpG, warpC;		/* the warp's return and what it takes from the mix */
	float warpAt, rc, rs, oc, os;		/* the shifter's turn a sample at warpAt, and where it is */

	float dirtIn, dirtOut, dirtG;		/* the dirt's before and after, and its make-up */
	float drive, norm, driveK;		/* the drive at driveK */
	Chan ch[2][2];
	Hilbert hMix, hLoop;
} s = { .dirtG = 1.f, .driveK = -1.f, .oc = 1.f };

/* the void, in FxBus_process()'s place; its return waits here for perfFx_process() */
static struct
{
	float k, level, levelK, norm;		/* the knob, slewed; its level at levelK; the room's own loudness */
	float gain, toMix;			/* the return's gain and the send's, as the last block left them */
	float hp1, hp2, busLow;			/* the send's low cut; the bottom of what it does not have of the bus */
	int32_t fir, toKit, share;		/* the bus on the kit's own way and in the send, 65536 is whole */
	float lowMean, kickMax, duck;		/* the bottom's mean and loudest; how far the space is down */
	float open, mixMs, wetMs, held;		/* the mean squares of what the ducking leaves, of the mix and of the space;
						 * what they make of the level */
	uint16_t since;				/* the blocks since a kick */
	uint8_t on, turn, got, kitIn;		/* kitIn: the kit's bass is in the room */
	float drift, cl, cr, lp[4], hp[4];	/* the slow low-pass, left and right, and the low cut against that bass */
	int16_t last[2], out[N_MAX];		/* the return at half the rate, L and R in turn */
} v = { .norm = 1.f, .levelK = -1.f, .open = 0.5f, .held = 1.f };

/* LICHOMAT v0.13: the void's other kinds: what the room's return goes through on its way under the mix */
static struct
{
	uint8_t kind, turn, struck;		/* the one computed, 0 the room as it is; its block of 4; 1: a kick has begun, 2: a hit */
	uint16_t ran, last;			/* its turns so far; the blocks since a kick or a hit */
	float mix;				/* how much of the room's place it has */
	float env, inv, dInv;			/* the return's level, one over it, and its step a sample */
	float size, dSize;			/* how loud the kind is after its own hits, and its step a block */
	float up, slide, bloom, shake, high;	/* the pitch a kick throws and where it is; how the voice opens after a hit; a
						 * tremble; 1 with room under the mix's top */
	float sum[3], roomMs, ownMs, ownTop;	/* the squares of the room, the kind and its top: a turn's, and their means */
	float make, cap;			/* what brings it to the room's loudness, and its top under the mix's */
	float room, all, low;			/* the gains as the last block left them: the room's, the kind's, and more for its lows */
	float f, df, f2, df2, lo, bp, lo2, bp2, q;	/* the resonances: pitch, its step a sample, state, damping */
	union
	{
		struct { float c, s, rc, rs; };	/* the metal: a turning pair and its step */
		struct { float p, d, a; };	/* the roar: its place in a round, and the step and the size of this round */
	};
	float deep;				/* the screech's damping without a sound, the roar's depth */
	float split, tl, tr;			/* the split of the top */
	/* what they hear goes on from one kind to the next */
	float call, sendMs, topMs;	/* a hit, 1 falling to 0; the send's mean square; the mix between 1.5 and 5 kHz */
	uint32_t rnd;
} vk = { .rnd = 1u };

static inline float wrap(float p) { return (p > PI2) ? p - PI2 : (p < -PI2) ? p + PI2 : p; }

static inline float clamp01(float x) { return fminf(fmaxf(x, 0.f), 1.f); }

/* tanh's shape by a rational function, exactly +-1 from +-3 */
static inline float sat(float x)
{
	x = fminf(fmaxf(x, -3.f), 3.f);
	const float q = x * x;
	return x * (27.f + q) / (27.f + 9.f * q);
}

static inline float onePole(float hz, float fs)
{
	const float c = PI2 * hz / fs;
	return c / (1.f + c);
}

/* one low cut with b = 1 - c: the state moves by c, what is left is b of the way to it */
static inline float lowCut(float *lp, float b, float x)
{
	const float h = b * (x - *lp);
	*lp = x - h;
	return h;
}

/* two samples at once; halfwords left and right */
static inline uint32_t two(const int16_t *p)
{
	uint32_t w;
	memcpy(&w, p, sizeof w);
	return w;
}
static inline void put2(int16_t *p, int32_t l, int32_t r)
{
	const uint32_t w = __PKHBT(l, r, 16);
	memcpy(p, &w, sizeof w);
}
#define LO(w) ((int32_t)(int16_t)(w))
#define HI(w) ((int32_t)(w) >> 16)

static inline float chain(float *v, float a0, float a1, float a2, float a3, float x)
{
	const float p0 = a0 * v[1] - v[0], p1 = a1 * v[2] - v[1], p2 = a2 * v[3] - v[2], p3 = a3 * v[4] - v[3];
	const float y0 = p0 + a0 * x, y1 = p1 + a1 * y0, y2 = p2 + a2 * y1, y3 = p3 + a3 * y2;
	v[0] = x; v[1] = y0; v[2] = y1; v[3] = y2; v[4] = y3;
	return y3;
}

/* two chains of allpasses, im (B) 90 degrees ahead of re (A, a sample late) from about 20 Hz to nearly
 * fs/2 (O. Niemitalo) */
#define CHAIN_A(h, odd, x) chain((h)->a.v[odd], 0.47940087f, 0.87621849f, 0.97659759f, 0.99749926f, x)
#define CHAIN_B(h, odd, x) chain((h)->b.v[odd], 0.16175850f, 0.73302893f, 0.94534970f, 0.99059916f, x)

/* a knob's way to its place: about 15 ms, and all the way */
static float glide(float now, float to)
{
	const float d = to - now;
	return (fabsf(d) < 0.002f) ? to : now + 0.1f * d;
}

/* ---- the guard ----------------------------------------------------------------------------------- */

/* When blocks come late, or are about to, the effects go one after another, the dearest first, until the
 * rest fits; each comes back when there is room for it. The meter counts a block at its end, so what a
 * block sees here is the one before it */
#define G_FADE 10u				/* 14.5 ms */
#define G_WINDOW 16u
#define G_FULL 96u				/* a mean load of so many percent is too much */
#define G_ROOM 88.f				/* and with less than this there is room */
#define G_OURS 70u				/* a block that is late at less is not late because of us */
#define G_PAIR BLOCKS(100.f)			/* two late blocks within this */
#define G_CALM BLOCKS(2000.f)
#define G_AGAIN BLOCKS(10000.f)			/* taken again so soon: the next wait is twice as long */

static const uint8_t g_order[PERFFX_KNOBS] = { PERFFX_VOID, PERFFX_WARP, PERFFX_DIRT, PERFFX_DUB };
static const uint8_t g_least[PERFFX_KNOBS] = { 4, 3, 4, 4 };	/* no measurement makes an effect cheaper than this */
#define G_MOST 25u				/* nor dearer: a spike while it faded is not its cost, and would keep it away for good */
#define G_KIND 2u				/* LICHOMAT v0.13: what the void's dearest kind costs more than the room, rounded up */
static struct
{
	uint32_t late;				/* the meter's count at the last look */
	uint16_t sinceLate, calm, back;		/* blocks: since a late one, with room, since one came back */
	uint8_t load[G_WINDOW], at, hold;	/* the last loads; the blocks until they show what was done */
	uint16_t sum;
	uint8_t taken, went;			/* a bit each; the one that went last, whose cost is measured */
	uint8_t came;				/* the one that came back last, + 1 */
	uint8_t plain;				/* the void went as the room, so another kind may cost more than was measured */
	uint8_t twice[PERFFX_KNOBS];		/* how often its wait was doubled */
	uint16_t before;			/* the loads of the blocks it faded in */
	uint8_t cost[PERFFX_KNOBS];
	float gate[PERFFX_KNOBS];		/* 1, going to 0 while it fades, then -1: away */
} g = { .sinceLate = UINT16_MAX, .back = UINT16_MAX, .gate = { 1.f, 1.f, 1.f, 1.f } };

static inline uint8_t g_away(uint8_t e) { return g.gate[e] < 0.f; }
static inline float g_gain(uint8_t e) { return fmaxf(g.gate[e], 0.f); }
static inline uint8_t pfx_knobOff(uint8_t e) { return pfx_knob[e] == ((e == PERFFX_WARP) ? PERFFX_WARP_OFF : 0); }

static uint8_t pfx_inUse(uint8_t e)
{
	switch(e)
	{
	case PERFFX_VOID: return perfFx_voidActive();
	case PERFFX_WARP: return !pfx_knobOff(e) || (s.warp != 0.f);
	case PERFFX_DIRT: return !pfx_knobOff(e) || (s.dirt > 0.f);
	default: return !pfx_knobOff(e) || pfx_throwOn || s.echoOn;
	}
}

static inline void g_count(uint16_t *n) { if(*n < UINT16_MAX) (*n)++; }

static void pfx_guard(void)
{
	const uint32_t late = cpuMeter_lateBlocks(), more = late - g.late;
	uint16_t load = cpuMeter_blockPct();
	if(load > UINT8_MAX) load = UINT8_MAX;
	g.late = late;
	g.sum += load - g.load[g.at];
	g.load[g.at] = (uint8_t)load;
	g.at = (g.at + 1u) % G_WINDOW;
	const uint32_t mean = g.sum / G_WINDOW;
	const uint8_t pair = (more > 1u) || (more && (g.sinceLate < G_PAIR));
	if(more) g.sinceLate = 0; else g_count(&g.sinceLate);
	g_count(&g.back);

	for(uint8_t e = 0; e < PERFFX_KNOBS; e++)
		if(g.taken & (1u << e))
		{
			if(g_away(e) && pfx_knobOff(e) && !((e == PERFFX_DUB) && pfx_throwOn))
			{	/* out, and the hand has turned it off: the next turn is a new one. Not before it is out: a throw
				 * and a tail are there with the knob at 0 too */
				g.taken &= (uint8_t)~(1u << e);
				g.gate[e] = 1.f;
				g.twice[e] = 0;
				g.calm = 0;
			}
			else	/* a block that ends at 0, then away */
				g.gate[e] = (g.gate[e] <= 0.f) ? -1.f : (g.gate[e] < 1.5f / G_FADE) ? 0.f : g.gate[e] - 1.f / G_FADE;
		}
	if(g.hold)
	{
		g.hold--;
		if(g.hold >= G_WINDOW + 1u)
			g.before += load;		/* its last blocks, faded but whole */
		else if(g.hold == 0)
		{	/* what it cost: those less the ones without it, rounded up */
			const uint32_t was = (g.before + G_FADE - 1u) / G_FADE;
			g.cost[g.went] = (was > mean + g_least[g.went]) ? (uint8_t)(was - mean) : g_least[g.went];
			if(g.cost[g.went] > G_MOST)
				g.cost[g.went] = G_MOST;
			g.sinceLate = UINT16_MAX;	/* the ones on the way do not count again */
		}
		return;
	}
	if((mean >= G_FULL) || (pair && (mean >= G_OURS)))
	{
		for(uint8_t i = 0; i < PERFFX_KNOBS; i++)
		{
			const uint8_t e = g_order[i];
			if((g.taken & (1u << e)) || !pfx_inUse(e))
				continue;
			if((g.came == e + 1u) && (g.back < G_AGAIN))
				g.twice[e] += (g.twice[e] < 4u);
			g.taken |= (uint8_t)(1u << e);
			g.gate[e] = 1.f - 1.f / G_FADE;
			g.before = 0;
			g.went = e;
			if(e == PERFFX_VOID)
				g.plain = vk.kind == PERFFX_VOID_ROOM;
			g.hold = G_FADE + 1u + G_WINDOW;
			break;
		}
		g.calm = 0;
		return;
	}
	if(!g.taken)
		return;
	/* the last one that went is the first to come back */
	uint8_t e = PERFFX_DUB;
	for(uint8_t i = 0; i < PERFFX_KNOBS; i++)
		if(g.taken & (1u << g_order[i]))
			e = g_order[i];
	const uint8_t other = (e == PERFFX_VOID) && g.plain && (perfFx_voidKind() != PERFFX_VOID_ROOM);
	if((float)(mean + g.cost[e] + (other ? G_KIND : 0u)) >= G_ROOM)
		g.calm = 0;
	else if(++g.calm >= (G_CALM << g.twice[e]))
	{	/* from nothing, as when its knob is turned up */
		g.taken &= (uint8_t)~(1u << e);
		g.gate[e] = 1.f;
		g.came = e + 1u;
		g.back = 0;
		g.calm = 0;
	}
}

uint8_t perfFx_guarded(void) { return g.taken; }

/* ---- the knobs ------------------------------------------------------------------------------------ */

void perfFx_set(perfFx_knob_t knob, uint8_t value)
{
	if(knob < PERFFX_KNOBS)
		pfx_knob[knob] = (value > 127) ? 127 : value;
}

static volatile uint8_t pfx_kind;		/* perfFx_void_t */
void perfFx_setVoidKind(uint8_t kind) { pfx_kind = (kind < PERFFX_VOID_KINDS) ? kind : PERFFX_VOID_ROOM; }
uint8_t perfFx_voidKind(void) { return pfx_kind; }

void perfFx_throw(uint8_t on) { pfx_throwOn = on ? 1 : 0; }

void perfFx_drop(void)
{
	pfx_knob[PERFFX_DUB] = pfx_knob[PERFFX_VOID] = pfx_knob[PERFFX_DIRT] = 0;
	pfx_knob[PERFFX_WARP] = PERFFX_WARP_OFF;
	pfx_dropNow = 1;
}

/* ---- the void ------------------------------------------------------------------------------------- */

/* The mix above the bass goes into the reverb beside the kit's own bus, and the reverb's output comes
 * back once more, dark and slowly moving, under the mix. No block's loudness sets the level: it is the
 * knob's, so the space is as loud as what is in it, a first hit makes no burst and a tail only fades.
 * Only means over seconds hold it back, where a groove would give more space than the others */
#define VOID_LOW_HZ 240.f
#define VOID_SLOW 0.0007f			/* 2 s: what the level follows */
#define VOID_MOST 0.18f				/* the space against the mix, in power, before it is held back */
#define VOID_REST 0.45f				/* without a kick the space settles at about its mean */

uint8_t perfFx_voidActive(void)
{
	return !g_away(PERFFX_VOID) && ((pfx_knob[PERFFX_VOID] != 0) || (v.k > 0.f));
}

void perfFx_voidRoom(float feedback, uint8_t frozen)
{
	/* a long room gathers more than a short one: about 1 / (1 - fb^8) of the energy */
	const float f2 = feedback * feedback, f4 = f2 * f2;
	if(!frozen)
		v.norm = sqrtf(fmaxf(1.f - f4 * f4, 0.05f));
}

static void pfx_voidOff(void)
{
	const float norm = v.norm, drift = v.drift;
	memset(&v, 0, sizeof v);
	v.norm = norm;
	v.drift = drift;
	v.levelK = -1.f;
	v.open = 0.5f;
	v.held = 1.f;
	vk.kind = PERFFX_VOID_ROOM;
	vk.mix = vk.sendMs = vk.topMs = 0.f;
}

#define KIND_TURN 4u				/* the slow things are worked out once in so many blocks, 5.8 ms */

/* what a kind plays with, a part in each block of a turn: the hits in the send, from a bit over its mean on, and
 * what the mix has between 1.5 and 5 kHz, where the ear hurts first */
static __attribute__((noinline)) IN_ITCM_RAM void pfx_kindHear(const float *send, uint32_t frames)
{
	const float *const end = send + frames / 2;
	const float slow = fmaxf(KIND_TURN * VOID_SLOW, 1.f / (15.f + (float)vk.ran));	/* quicker at first */
	float ms = 0.f;
	if(vk.turn & 1u)
	{
		do
			ms += 0.2f * (*send * *send - ms);
		while((send += 4) < end);
		ms *= 1.f / 1073741824.f;
		vk.sendMs += slow * (ms - vk.sendMs);
		const float call = clamp01(0.4f * ms / (vk.sendMs + 1e-8f) - 0.3f);
		if((call > vk.call + 0.25f) && (vk.last > BLOCKS(90.f)))
			vk.struck = 2;
		vk.call = fmaxf(vk.call * 0.972f, call);
	}
	else if(vk.turn)
	{	/* four poles from nothing: the mean forgets how they settle */
		const float b = 1.f - onePole(3500.f, FS_HALF), c = onePole(4500.f, FS_HALF);
		float h0 = send[0], h1 = 0.f, h2 = 0.f, h3 = 0.f, l = 0.f;
		do
		{
			l += c * (lowCut(&h3, b, lowCut(&h2, b, lowCut(&h1, b, lowCut(&h0, b, *send)))) - l);
			ms += 0.2f * (l * l - ms);
		}
		while(++send < end);
		vk.topMs += slow * (ms * (1.f / 1073741824.f) - vk.topMs);
	}
}

void perfFx_voidIn(int16_t *in, const int16_t *bus, const int16_t *out1, const int16_t *out2, uint32_t frames, float kit)
{
	/* up in about 15 ms, down from the top in a third of a second */
	const float to = pfx_knob[PERFFX_VOID] / 127.f;
	v.k = (to < v.k) ? fmaxf(to, v.k - 1.f / BLOCKS(330.f)) : glide(v.k, to);
	if(v.k != v.levelK)
	{	/* 0.25 dB a step to the middle of the knob, then 0.13 */
		v.levelK = v.k;
		v.level = expf(-2.47f + 3.98f * fminf(v.k, 0.5f) + 1.98f * fmaxf(v.k - 0.5f, 0.f)) * clamp01(127.f * v.k);
	}
	/* the kit's own reverb stays as it is: its bus goes in as it does without the void, and the bus takes its
	 * gain of what comes out. The send, the voices and the bus, goes in beside it with the void's level, in the
	 * measure of the louder of the two gains, which the output is taken with. Past the kit's gain that one
	 * brings back more of the bus than the kit does, and the send has less of it: it is all there once */
	const float mine = v.level * v.norm * v.held * g_gain(PERFFX_VOID);
	const uint8_t own = kit > 0.f;
	const float toMix = own ? mine / fmaxf(mine, kit) : 1.f;
	const int32_t toKit = own ? 65536 : 0, share = (own && (mine > kit)) ? (int32_t)(65536.f * kit / mine) : 65536;
	if(!v.on)
	{	/* its first block: the reverb had the kit's bus, or nothing */
		v.on = 1;
		v.toKit = toKit;
		v.share = share;
		v.toMix = own ? 0.f : 1.f;
	}
	if(own)
		v.kitIn = 1;
	const uint8_t kitIn = v.kitIn;
	const int32_t dKit = (toKit - v.toKit) * 2 / (int32_t)frames, dShare = (share - v.share) * 2 / (int32_t)frames;
	const float dMix = (toMix - v.toMix) * (2.f / (float)frames);
	const float c = onePole(VOID_LOW_HZ, FS_HALF), b = 1.f - c;
	float gm = v.toMix, hp1 = v.hp1, hp2 = v.hp2, busLow = v.busLow, low = 0.f, ms = 0.f;
	float send[N_MAX / 2];
	int32_t fir = v.fir, ga = v.toKit, gb = v.share;
	for(uint32_t i = 0; i + 1 < frames; i += 2)
	{
		const uint32_t a0 = two(out1 + 2 * i), b0 = two(out2 + 2 * i), c0 = two(bus + 2 * i);
		const uint32_t a1 = two(out1 + 2 * i + 2), b1 = two(out2 + 2 * i + 2), c1 = two(bus + 2 * i + 2);
		int32_t m0 = LO(a0) + HI(a0) + LO(b0) + HI(b0), k0 = LO(c0) + HI(c0);
		int32_t m1 = LO(a1) + HI(a1) + LO(b1) + HI(b1), k1 = LO(c1) + HI(c1);
		float u = 0.f;
		if(kitIn)
		{
			ga += dKit;
			gb += dShare;
			const int32_t s0 = (k0 * (gb >> 8)) >> 8, s1 = (k1 * (gb >> 8)) >> 8;
			u = (float)(k0 - s0 + k1 - s1) * 0.25f;	/* the kick and the loudness are those of the whole mix */
			busLow += c * (u - busLow);
			m0 += s0;
			m1 += s1;
			k0 = (k0 * (ga >> 8)) >> 8;
			k1 = (k1 * (ga >> 8)) >> 8;
		}
		else
		{
			m0 += k0;
			m1 += k1;
		}
		/* two frames to one with a cosine cubed, so the hats do not fold over; mono, 1/16 in all */
		const float x = (float)(fir + 3 * m0 + m1) * (1.f / 16.f);
		fir = m0 + 3 * m1;
		const float h = lowCut(&hp1, b, x);
		const float body = hp1 + busLow;
		const float loud = x + u - 0.4f * body;	/* the ear hears a kick's body about 4 dB softer */
		ms += loud * loud;
		low = fmaxf(low, fabsf(body));
		gm += dMix;
		const float s2 = lowCut(&hp2, b, h);
		send[i >> 1] = s2;
		const int32_t y = (int32_t)(s2 * gm);
		if(kitIn)
		{
			put2(in + 2 * i, __SSAT(y + (k0 >> 1), 16), __SSAT(y + k0 - (k0 >> 1), 16));
			put2(in + 2 * i + 2, __SSAT(y + (k1 >> 1), 16), __SSAT(y + k1 - (k1 >> 1), 16));
		}
		else
		{
			const int32_t m = __SSAT(y, 16);
			put2(in + 2 * i, m, m);
			put2(in + 2 * i + 2, m, m);
		}
	}
	v.toKit = toKit;
	v.share = share;
	v.toMix = toMix;
	v.hp1 = hp1;
	v.hp2 = hp2;
	v.busLow = busLow;
	v.fir = fir;
	v.mixMs += VOID_SLOW * (ms * (2.f / 1073741824.f) / (float)frames - v.mixMs);

	/* a kick stands out of the bottom's mean, or, over a bed of bass that holds the mean up, most of the way from
	 * it to the loudest; a bass that hums on does not: there the two are one */
	v.lowMean += 0.002f * (low - v.lowMean);
	v.kickMax = fmaxf(fmaxf(low, v.kickMax * 0.9998f), 650.f);
	const float over = low - v.lowMean, reach = v.kickMax - v.lowMean;
	const float bed = clamp01(5.f * reach / v.kickMax - 0.5f) * (1.6f * over / fmaxf(reach, 1.f) - 0.64f);
	const float hit = clamp01(fmaxf(1.6f * (over - 0.5f * v.lowMean) / v.kickMax, bed));
	if(vk.kind)
		pfx_kindHear(send, frames);
	if((hit > 0.5f) && (v.since > BLOCKS(60.f)))
		vk.struck = 1;
	if(hit > 0.5f) v.since = 0; else g_count(&v.since);
	const float rest = (v.since > BLOCKS(560.f)) ? VOID_REST : 0.f;
	if(hit > v.duck)
		v.duck = hit;
	else	/* it swells up into the next kick, slower the further the knob */
		v.duck += (rest - v.duck) / (45.f + 45.f * v.k);
}

/* the space is straight to 0.3 of full scale and bent to half of it, so that it always fits beside the mix */
static int32_t __attribute__((noinline)) pfx_bend(float x)
{
	const float y = 0.3f + 0.2f * sat((fabsf(x) - 0.3f) * 5.f);
	return (int32_t)((x < 0.f) ? y * -32768.f : y * 32768.f);
}
static inline int32_t pfx_half(float x)
{
	const int32_t q = (int32_t)(x * 32768.f);
	return ((uint32_t)(q + 9830) <= 19660u) ? q : pfx_bend(x);
}

/* LICHOMAT v0.13: the kinds of the void. The room's return goes in, both ears together and at one level, and
 * two ears come out: a resonance that howls and slides, one that is bent and turned into metal, or a growl.
 * Whatever a kind makes of it is as loud as the room over some seconds, fades as the room does and has no
 * more at the top than the mix has there, so none of them covers the mix or hurts. Each takes its pitch and
 * its breath from the hits: nothing in it stands still while the groove plays */
#define KIND_MIX (1.f / BLOCKS(23.f))		/* over to the room, and from there to another kind */
#define KIND_REST 0.12f				/* what stays of the room beside it */
#define KIND_OPENS 60.f				/* the turns in which a new kind's top opens, a third of a second */
#define HZ(f) (PI2 / FS_HALF * (f))

static float pfx_rnd(void)
{
	vk.rnd = vk.rnd * 1664525u + 1013904223u;
	return (float)(vk.rnd >> 8) * (1.f / 16777216.f);
}

static void __attribute__((noinline)) pfx_bendTwo(int16_t *o, float l, float r)
{
	put2(o, pfx_half(l * (1.f / 32768.f)), pfx_half(r * (1.f / 32768.f)));
}

/* the kind of this block. The way from one to another is through the room: 23 ms to it, 23 ms on */
static uint8_t pfx_kindNow(void)
{
	const uint8_t want = pfx_kind;
	if(vk.kind == want)
		vk.mix = fminf(vk.mix + KIND_MIX, 1.f);
	else
	{
		vk.mix -= KIND_MIX;
		if(vk.mix <= 0.f)
		{	/* the room alone: the next one starts from nothing, and with its top shut: what it has there is known
			 * from means only, and until they are it counts as all the room has (0 after the knob's 0). Open,
			 * the screech began with a shriek, up to 14 dB over all that a dark mix has at the top */
			memset(&vk, 0, offsetof(__typeof__(vk), call));
			vk.kind = want;
			vk.make = vk.c = 1.f;
			vk.ownTop = v.wetMs / (v.norm * v.norm);
			vk.room = v.gain * 32768.f;
		}
	}
	return vk.kind;
}

/* once a turn: where the kind goes in the next one; n1 is one over its steps, of two samples each */
static void __attribute__((noinline)) pfx_kindTurn(uint32_t n)
{
	const float k = v.k, n1 = 2.f / (float)(KIND_TURN * n), first = vk.ran == 0;
	const float room = vk.sum[0] * n1;
	/* as loud as the room, the ear's top 4 dB heavier; and at the top what the mix has there */
	const float e2 = vk.size * vk.size * n1, slow = fmaxf(KIND_TURN * VOID_SLOW, 1.f / (15.f + (float)vk.ran));
	vk.roomMs += slow * (room - vk.roomMs);
	vk.ownMs += slow * (2.f * vk.sum[1] * e2 - vk.ownMs);
	vk.ownTop += slow * (2.f * vk.sum[2] * e2 - vk.ownTop);
	memset(vk.sum, 0, sizeof vk.sum);
	g_count(&vk.ran);
	static const float loud[PERFFX_VOID_KINDS] = { 1.f, 1.45f, 1.6f, 1.2f };	/* measured, in power */
	const float g = v.level * v.norm * v.held;
	const float make2 = fminf((vk.roomMs + 1e-5f) / (vk.ownMs + 1e-5f), 16.f) * loud[vk.kind] * (1.f + 0.2f * k);
	vk.make = sqrtf(make2);
	vk.cap = sqrtf(fminf((800.f * vk.topMs + 1e-9f) / (g * g * make2 * vk.ownTop + 1e-9f), 1.f))
		* fminf((float)vk.ran * (1.f / KIND_OPENS), 1.f);
	vk.high += 0.04f * (vk.cap - vk.high);
	vk.split = onePole(600.f + 900.f * fminf(2.f * vk.high, 1.f), FS_HALF);

	/* its level: at once with a hit, and slower than the room when that falls */
	const float now = sqrtf(room * 0.5f);
	vk.env += ((now > vk.env) ? 0.7f : 0.12f) * (now - vk.env);
	const float inv = 0.7f / (vk.env + 1e-5f);
	vk.dInv = (inv - vk.inv) * n1;

	/* a kick throws the pitch, a hit less far: the voice's more often up, the metal's always the other way */
	if(vk.struck)
	{
		const float r = pfx_rnd(), far = 0.4f + 0.6f * pfx_rnd();
		const uint8_t down = (vk.kind == PERFFX_VOID_METAL) ? (vk.slide > 0.f) : (r < 0.35f);
		vk.up = (down ? -far : far) * ((vk.struck == 2) ? 0.6f : 1.f);
		vk.struck = 0;
		vk.last = 0;
	}
	else if(vk.last < UINT16_MAX - KIND_TURN)
		vk.last += KIND_TURN;
	vk.bloom += ((vk.call > vk.bloom) ? 0.22f : 0.6f) * (vk.call - vk.bloom);
	float f1, f2 = 0.f, shape = 1.f;
	switch(vk.kind)
	{
	case PERFFX_VOID_SCREECH:
	{	/* after a hit it opens until it howls by itself, hoarse, and slides back; a dark mix has it lower, for
		 * there it may not have much at the top */
		vk.slide += 0.68f * (vk.up - vk.slide);
		vk.up *= 0.96f;
		vk.shake += 0.6f * (pfx_rnd() - 0.5f - vk.shake);
		const float some = fminf(8.f * vk.high, 1.f);
		const float want = 6.1f + 0.2f * some + 0.5f * vk.high + 0.25f * sinf(3.f * v.drift) + (0.7f + 0.6f * k) * vk.slide
			+ 0.3f * vk.bloom + (0.08f + 0.25f * k) * vk.shake;
		const float under = 6.4f + 0.5f * some + 0.9f * vk.high - want;	/* bent to stay under its ceiling */
		f1 = HZ(1.f) * expf(want + 0.5f * (under - sqrtf(under * under + 0.06f)));
		vk.deep = 0.1f - (0.28f + 0.25f * k) * vk.bloom;
		shape = 0.3f + 0.7f * vk.bloom;
		break;
	}
	case PERFFX_VOID_METAL:
	{	/* each hit bends the sheet another way, and it stays there */
		vk.slide += 0.22f * (vk.up - vk.slide);
		vk.up *= 0.992f;
		f1 = HZ(1.f) * expf(5.9f + 0.45f * vk.high + 0.15f * sinf(2.f * v.drift) + (0.25f + 0.2f * k) * vk.slide);
		f2 = f1 * (1.71f + 0.3f * vk.slide);
		const float w = HZ(1.f) * expf(5.3f + 0.4f * sinf(v.drift) + (0.3f + 0.2f * k) * vk.slide);
		const float fit = 1.5f - 0.5f * (vk.c * vk.c + vk.s * vk.s);
		vk.c *= fit;
		vk.s *= fit;
		vk.rc = cosf(w);
		vk.rs = sinf(w);
		shape = 0.4f + 0.6f * vk.call;
		break;
	}
	default:
	{	/* from the kick on it growls faster, deeper and higher, up into the next */
		const float bpm = seqc_currentBpm(), rise = fminf((float)v.since * ((bpm > 20.f) ? bpm : 120.f) / BLOCKS(60000.f), 1.f);
		f1 = HZ(280.f + 480.f * rise);
		vk.deep = (0.75f + 0.2f * k) * (0.75f + 0.25f * rise);
		vk.q = (27.f + 36.f * rise * rise) / FS_HALF;
		if(first)
			vk.d = vk.q;
		break;
	}
	}
	if(first)
	{
		vk.f = f1;
		vk.f2 = f2;
	}
	vk.df = (f1 - vk.f) * n1;
	vk.df2 = (f2 - vk.f2) * n1;
	vk.dSize = (shape * vk.env - vk.size) * (1.f / KIND_TURN);
}

/* a block of the kind from the room's return, both ears in turn, to y at the kind's own level; ms is the return's squares */
static void pfx_bent(const float *room, float *y, uint32_t n, float ms)
{
	const float k = v.k;
	if(vk.turn == 0)
		pfx_kindTurn(n);
	vk.turn = (vk.turn + 1u) % KIND_TURN;
	if(ms > 16.f * (float)n * (vk.env * vk.env + 1e-10f))
	{	/* out of silence it does not wait for its turn, or it would be hit with all of it */
		vk.env = sqrtf(ms / (float)n);
		vk.inv = 0.7f / vk.env;
		vk.dInv = 0.f;
	}
	float inv = vk.inv, lo = vk.lo, bp = vk.bp, f = vk.f;
	const float dInv = vk.dInv, df = vk.df;
	switch(vk.kind)
	{
	case PERFFX_VOID_SCREECH:
	{
		const float rest = vk.deep, bend = 0.15f + 0.2f * k;
		float q = vk.q, lean = vk.lo2;	/* bent like that, its swing leans to one side: that is no sound */
		for(uint32_t i = 0; i + 1 < n; i += 2)
		{
			inv += dInv;
			f += df;
			const float u = (room[i] + room[i + 1]) * inv, w = f + f * bend * bp;	/* its own swing bends it: a squawk */
			bp = fminf(fmaxf(bp + w * (0.08f * u - lo - q * bp), -1.8f), 1.8f);
			lo += w * bp;
			q = fminf(rest + 0.4f * bp * bp, 1.2f);
			lean += 0.01f * (bp - lean);
			y[i] = bp - lean;	/* as loud as each other, a quarter of a turn apart */
			y[i + 1] = lo;
		}
		vk.q = q;
		vk.lo2 = lean;
		break;
	}
	case PERFFX_VOID_METAL:
	{
		const float df2 = vk.df2, rc = vk.rc, rs = vk.rs, q = 0.09f - 0.04f * k, cross = 0.2f + 0.6f * k;
		float c = vk.c, s1 = vk.s, lo2 = vk.lo2, bp2 = vk.bp2, f2 = vk.f2;
		for(uint32_t i = 0; i + 1 < n; i += 2)
		{
			inv += dInv;
			f += df;
			f2 += df2;
			const float u = (room[i] + room[i + 1]) * inv * 0.25f, w = f2 + f2 * fminf(cross * bp * bp, 0.7f);
			bp += f * (u - lo - q * bp);
			bp2 += w * (u - lo2 - q * bp2);
			lo += f * bp;
			lo2 += w * bp2;
			const float z = bp + bp2, t = c * rc - s1 * rs;
			y[i] = z * c;
			y[i + 1] = z * s1;
			s1 = c * rs + s1 * rc;
			c = t;
		}
		vk.c = c; vk.s = s1; vk.lo2 = lo2; vk.bp2 = bp2; vk.f2 = f2;
		break;
	}
	default:
	{
		const float deep = vk.deep, flat = 1.f - deep, low = 0.9f - 0.45f * k, high = 1.6f - 0.6f * k;	/* lopsided */
		float p = vk.p, d = vk.d, x = vk.lo2;
		for(uint32_t i = 0; i + 1 < n;)
		{	/* a round of the growl, each one a bit longer or shorter, louder or softer */
			const uint32_t left = 2u + 2u * (uint32_t)((1.f - p) / d), end = (left < n - i) ? i + left : n;
			const float a = vk.a * deep, turn = -8.f * d * d;
			float h = 4.f * p * (1.f - p), dh = 4.f * d * (1.f - 2.f * p - d);
			p += d * (float)((end - i) / 2);
			for(; i + 1 < end; i += 2)
			{
				inv += dInv;
				f += df;
				h += dh;
				dh += turn;
				bp += f * (x - lo - 0.6f * bp);
				lo += f * bp;
				x = fminf(fmaxf((room[i] + room[i + 1]) * inv, -low), high) * (flat + a * h * h);
				y[i] = bp + 0.5f * lo;
				y[i + 1] = bp - 0.5f * lo;
			}
			if(p >= 1.f)
			{
				p -= 1.f;
				d = vk.q * (0.82f + 0.4f * pfx_rnd());
				vk.a = 0.8f + 0.4f * pfx_rnd();
			}
		}
		vk.lo2 = x;
		vk.p = p; vk.d = d;
		break;
	}
	}
	vk.inv = inv; vk.lo = lo; vk.bp = bp; vk.f = f;
}

/* the two ears beside what is left of the room; the top, over 1.5 kHz, apart. For one pole the product of the
 * whole and its top is the top's square, so the ear's 4 dB there are 1.5 of it */
static __attribute__((noinline)) IN_ITCM_RAM void pfx_kindOut(const float *room, const float *y, uint32_t n, float g1, float air, float ms)
{
	vk.size += vk.dSize;
	const float n1 = 2.f / (float)n, c = vk.split;
	const float g = v.level * v.norm * v.held * air * g_gain(PERFFX_VOID) * vk.mix * vk.make * vk.size * 32768.f;
	const float room1 = g1 * (1.f - (1.f - KIND_REST) * vk.mix) * 32768.f, all1 = g * vk.cap, low1 = g - all1;
	const float dRoom = (room1 - vk.room) * n1, dAll = (all1 - vk.all) * n1, dLow = (low1 - vk.low) * n1;
	float gr = vk.room, ga = vk.all, gl = vk.low, tl = vk.tl, tr = vk.tr, own = 0.f, top = 0.f;
	for(uint32_t i = 0; i + 1 < n; i += 2)
	{
		const float yl = y[i], yr = y[i + 1], hl = yl - tl, hr = yr - tr;
		gr += dRoom;
		ga += dAll;
		gl += dLow;
		tl += c * hl;
		tr += c * hr;
		own += yl * yl;		/* the other ear is as loud */
		top += hl * hl;
		const float zl = gr * room[i] + ga * yl + gl * tl, zr = gr * room[i + 1] + ga * yr + gl * tr;
		const int32_t l = (int32_t)zl, r = (int32_t)zr;
		if(((uint32_t)(l + 9830) <= 19660u) && ((uint32_t)(r + 9830) <= 19660u))
			put2(&v.out[i], l, r);
		else
			pfx_bendTwo(&v.out[i], zl, zr);
	}
	vk.room = room1; vk.all = all1; vk.low = low1; vk.tl = tl; vk.tr = tr;
	const float a2 = air * air;
	vk.sum[0] += ms * a2;
	vk.sum[1] += (own + 1.51f * top) * a2;
	vk.sum[2] += top * a2;
}

void perfFx_voidReturn(const float *wetL, const float *wetR, uint32_t frames, float kit)
{
	/* the space drifts: a slow low-pass, one round in 8 bars, the ears a quarter of it apart */
	if((v.turn++ & 7u) == 0)
	{
		const float beat = seqc_currentBpm();
		v.drift = wrap(v.drift + 8.f * PI2 * (float)frames / REAL_FS * ((beat > 20.f) ? beat : 120.f) / (60.f * 32.f));
		const float mid = 8.7f - 0.7f * v.k, swing = 0.25f + 0.3f * v.k;	/* ln Hz: 6 k down to 3 k */
		v.cl = onePole(expf(mid + swing * sinf(v.drift)), FS_HALF);
		v.cr = onePole(expf(mid + swing * cosf(v.drift)), FS_HALF);
	}
	/* under the kick, and round the knob's level: a groove full of kicks gets as much space as one without */
	const float air = 1.f - (0.55f + 0.25f * v.k) * v.duck;
	v.open += VOID_SLOW * (air * air - v.open);
	/* one that is nearly all middle, with little under and over it, gives no more than the others; and what
	 * the kit's own return has in the mix already is not added again */
	v.held = sqrtf(fminf(1.f, VOID_MOST * v.mixMs / (v.wetMs + 1e-9f)) / fmaxf(v.open, 0.3f));
	const float aim = fmaxf(v.level * v.norm * air * v.held - kit, 0.f) * g_gain(PERFFX_VOID);
	const float to = ((v.k > 0.f) && (g.gate[PERFFX_VOID] >= 1.f)) ? v.gain + 0.35f * (aim - v.gain) : aim;
	const float dg = (to - v.gain) * (2.f / (float)frames);
	const float cl = v.cl, cr = v.cr, b = 1.f - onePole(VOID_LOW_HZ, FS_HALF);
	const uint8_t cut = v.kitIn;		/* the kit's bass stays in the bus, before the DJ filter and beside the kick */
	float ms = 0.f, gain = v.gain, l0 = v.lp[0], l1 = v.lp[1], r0 = v.lp[2], r1 = v.lp[3];
	float h0 = v.hp[0], h1 = v.hp[1], h2 = v.hp[2], h3 = v.hp[3];
	const uint8_t kind = pfx_kindNow();
	float room[N_MAX];
	for(uint32_t i = 0; i + 1 < frames; i += 2)
	{
		/* the reverb runs at half the rate: its odd samples are the real ones */
		gain += dg;
		l0 += cl * (wetL[i + 1] - l0);
		r0 += cr * (wetR[i + 1] - r0);
		l1 += cl * (l0 - l1);
		r1 += cr * (r0 - r1);
		float xl = l1, xr = r1;
		if(cut)
		{
			xl = lowCut(&h1, b, lowCut(&h0, b, xl));
			xr = lowCut(&h3, b, lowCut(&h2, b, xr));
		}
		ms += xl * xl;
		ms += xr * xr;
		if(kind)
		{
			room[i] = xl;
			room[i + 1] = xr;
			continue;
		}
		const int32_t l = pfx_half(gain * xl), r = pfx_half(gain * xr);
		put2(&v.out[i], l, r);
	}
	v.wetMs += VOID_SLOW * (ms * (v.norm * v.norm) * air * air / (fmaxf(v.open, 0.3f) * (float)frames) - v.wetMs);
	if(kind)
	{
		float y[N_MAX];
		pfx_bent(room, y, frames, ms);
		pfx_kindOut(room, y, frames, to, air, ms);
	}
	v.gain = to;
	v.lp[0] = l0; v.lp[1] = l1; v.lp[2] = r0; v.lp[3] = r1;
	v.hp[0] = h0; v.hp[1] = h1; v.hp[2] = h2; v.hp[3] = h3;
	v.got = 1;
}

/* y = d + w (1 - d d): the mix itself is never bent, and with w within a half the sum never clips */
static void pfx_voidAdd(int16_t *o, uint32_t frames)
{
	int32_t pl = v.last[0], pr = v.last[1];
	for(uint32_t i = 0; i + 1 < frames; i += 2)
	{
		const uint32_t w = two(&v.out[i]), d0 = two(o + 2 * i), d1 = two(o + 2 * i + 2);
		const int32_t l = LO(w), r = HI(w);
		const int32_t l0 = LO(d0), r0 = HI(d0), l1 = LO(d1), r1 = HI(d1);
		const int32_t hl = (pl + l) >> 1, hr = (pr + r) >> 1;
		put2(o + 2 * i, __SSAT(l0 + ((hl * (32768 - ((l0 * l0) >> 15)) + 16384) >> 15), 16),
			__SSAT(r0 + ((hr * (32768 - ((r0 * r0) >> 15)) + 16384) >> 15), 16));
		put2(o + 2 * i + 2, __SSAT(l1 + ((l * (32768 - ((l1 * l1) >> 15)) + 16384) >> 15), 16),
			__SSAT(r1 + ((r * (32768 - ((r1 * r1) >> 15)) + 16384) >> 15), 16));
		pl = l;
		pr = r;
	}
	v.last[0] = (int16_t)pl;
	v.last[1] = (int16_t)pr;
}

/* ---- the dirt ------------------------------------------------------------------------------------- */

/* the drive: 4 to 28 dB over the knob, the same part of a dB with every step (at the knob's start none of
 * it is in the mix), and the level it goes back with */
static inline float pfx_drive(float k) { return expf(0.4605f + 2.763f * k); }
static inline float pfx_norm(float k) { return expf(-0.35f * (0.4605f + 2.763f * k)); }

/* the driven stage of one output, from its 16 bits to x: the bottom is only rounded, above it the mix is
 * pushed into a lopsided curve (even harmonics) at twice the rate, beside the clean mix up to the end of
 * the knob, and its fizz is rolled off. 1 / drive^0.35 keeps the peaks near where they were, so what is
 * quiet comes up and what is loud gets round. Six curves, one division */
static void pfx_dirt(Chan *c, const int16_t *o, float *x, uint32_t n, float k0, float k1, const float *d0, const float *d1,
	float *before, float *after)
{
	/* the kick's body comes into it only near the end */
	const float cLo = onePole(130.f - 125.f * fmaxf(k1 - 0.6f, 0.f), REAL_FS), cTop = onePole(12500.f - 6500.f * k1, REAL_FS);
	const float n1 = 1.f / (float)n;
	const float dk = (k1 - k0) * n1, dd = (d1[0] - d0[0]) * n1, dn = (d1[1] - d0[1]) * n1;
	const float o0 = sat(0.35f * k0), doff = (sat(0.35f * k1) - o0) * n1;
	float k = k0, drive = d0[0], norm = d0[1], off = o0, in = 0.f, out = 0.f;
	float loL = c[0].lo, loR = c[1].lo, hL = c[0].prevHi, hR = c[1].prevHi, sL = c[0].sat, sR = c[1].sat;
	for(uint32_t i = 0; i < n; i++)
	{
		k += dk;
		drive += dd;
		norm += dn;
		off += doff;
		const float mix = k * (1.5f - 0.5f * k), bias = 0.35f * k, low = 1.f + 1.4f * k * k, half = 0.5f * drive;
		const uint32_t w = two(o + 2 * i);
		const float xl = (float)LO(w) * (1.f / 32768.f), xr = (float)HI(w) * (1.f / 32768.f);
		in += xl * xl;
		in += xr * xr;
		loL += cLo * (xl - loL);
		loR += cLo * (xr - loR);
		const float hiL = xl - loL, hiR = xr - loR;
		const float aL = fminf(fmaxf((hiL + hL) * half + bias, -3.f), 3.f), bL = fminf(fmaxf(hiL * drive + bias, -3.f), 3.f);
		const float aR = fminf(fmaxf((hiR + hR) * half + bias, -3.f), 3.f), bR = fminf(fmaxf(hiR * drive + bias, -3.f), 3.f);
		hL = hiL;
		hR = hiR;
		const float lL = loL * low, lR = loR * low;
		const float qaL = aL * aL, qbL = bL * bL, qaR = aR * aR, qbR = bR * bR, qlL = lL * lL, qlR = lR * lR;
		const float daL = 27.f + 9.f * qaL, dbL = 27.f + 9.f * qbL, daR = 27.f + 9.f * qaR, dbR = 27.f + 9.f * qbR;
		const float dlL = 27.f + 9.f * qlL, dlR = 27.f + 9.f * qlR;
		const float d2L = daL * dbL, d2R = daR * dbR, d3L = d2L * dlL, d3R = d2R * dlR;
		const float one = 1.f / (d3L * d3R), rL = one * d3R, rR = one * d3L;
		const float yL = 0.5f * (aL * (27.f + qaL) * dbL + bL * (27.f + qbL) * daL) * dlL * rL - off;
		const float yR = 0.5f * (aR * (27.f + qaR) * dbR + bR * (27.f + qbR) * daR) * dlR * rR - off;
		sL += cTop * (yL - sL);
		sR += cTop * (yR - sR);
		const float outL = loL + k * (lL * (27.f + qlL) * d2L * rL - loL) + hiL + mix * (sL * norm - hiL);
		const float outR = loR + k * (lR * (27.f + qlR) * d2R * rR - loR) + hiR + mix * (sR * norm - hiR);
		out += outL * outL;
		out += outR * outR;
		x[2 * i] = outL;
		x[2 * i + 1] = outR;
	}
	c[0].lo = loL; c[1].lo = loR; c[0].prevHi = hL; c[1].prevHi = hR; c[0].sat = sL; c[1].sat = sR;
	*before += in;
	*after += out;
}

/* ---- the echo and the warp ------------------------------------------------------------------------ */

/* what they hear: the mix in the middle, already in mid, without the kick's body; the echo's send starts
 * higher, so a kick does not fill the tape. Returns the kick's hit, 0..1 */
static float pfx_hear(float *mid, float *src, uint32_t n, uint8_t echo)
{
	const float bM = 1.f - onePole(150.f, REAL_FS), bS = 1.f - onePole(240.f, REAL_FS);
	float hp1 = s.hp1, hp2 = s.hp2;
	if(!echo)
	{
		for(uint32_t i = 0; i < n; i++)
			mid[i] = lowCut(&hp2, bM, lowCut(&hp1, bM, mid[i]));
		s.hp1 = hp1;
		s.hp2 = hp2;
		return 0.f;
	}
	float hp3 = s.hp3, hp4 = s.hp4, peak = 0.f, srcPeak = 0.f, ms = 0.f, low = 0.f;
	for(uint32_t i = 0; i < n; i++)
	{
		const float m = mid[i];
		peak = fmaxf(peak, fabsf(m));
		ms += m * m;
		const float h = lowCut(&hp1, bM, m);
		low = fmaxf(low, fabsf(hp1));
		const float c = lowCut(&hp2, bM, h);
		mid[i] = c;
		const float u = lowCut(&hp4, bS, lowCut(&hp3, bS, c));
		srcPeak = fmaxf(srcPeak, fabsf(u));
		src[i] = u;
	}
	s.hp1 = hp1; s.hp2 = hp2; s.hp3 = hp3; s.hp4 = hp4;
	/* levelled: a quiet hat reaches the echo as loud as a stab, whatever the kit; silence is not raised */
	s.sendEnv = fmaxf(srcPeak, s.sendEnv * 0.994f);
	s.env = fmaxf(peak, s.env * 0.985f);
	/* the kick, from the bottom alone and against its own loudest: hats do not hold the loop down */
	s.kick = fmaxf(low, s.kick * 0.96f);
	s.kickMax = fmaxf(fmaxf(low, s.kickMax * 0.9998f), 0.02f);
	ms *= 1.f / (float)n;
	/* follows a softer mix in seconds, but holds when the mix is taken away: the echo plays on alone */
	s.ref += ((ms > s.ref) ? 0.01f : (ms > 0.01f * s.ref) ? 0.0006f : 0.00003f) * (ms - s.ref);
	return clamp01(1.25f * s.kick / s.kickMax);
}

/* the line, back samples behind position w, between two samples */
static inline float tap(uint32_t w, float back)
{
	const uint32_t n = (uint32_t)back;
	const float f = back - (float)n;
	uint32_t i = w + LINE - n;
	if(i >= LINE) i -= LINE;
	const int32_t a = pfx_line[i], b = pfx_line[i ? i - 1u : LINE - 1u];
	return ((float)a + f * (float)(b - a)) * (1.f / 32768.f);
}

static void pfx_echoOff(void)
{
	memset(&s.hLoop, 0, sizeof s.hLoop);
	s.loopHp = s.loopLp = s.decLp = s.upL = s.upR = s.send = s.wet = s.echoMs = s.fling = 0.f;
	s.oscLoop = s.lfo1 = s.lfo2 = 0.f;
	s.quiet = 0;
	s.echoOn = 0;
}

/* the echo: n / 2 steps of the half-rate loop, two at a time. in is the send's source; its return goes to
 * wet, L and R in turn, beside what the warp has there */
static void pfx_echo(const float *in, float *wet, uint32_t n, float shiftHz, float hit, uint8_t beside)
{
	const float k = s.dub, w = fabsf(s.warp);
	const uint8_t thrown = pfx_throwOn;
	const float bpm = seqc_currentBpm();
	const float target = fxsync_samples(FXSYNC_8D, (bpm > 20.f) ? bpm : 120.f, FS_HALF, LINE_MAX);
	if(!s.echoOn)
	{
		s.echoOn = 1;
		s.time = target;
	}
	/* the repeats: a long tail from the start, past 3/4 of the knob the loop grows by itself */
	s.fling = thrown ? 1.f : s.fling * 0.999f;
	const float knobFb = (k < 0.75f) ? 0.68f + 0.2533f * k : 0.87f + 0.92f * (k - 0.75f);
	/* past 3/4 the kick rides the loop: it gives way on the hit and grows between the hits */
	const float fb = (knobFb < 0.86f) ? knobFb + (0.86f - knobFb) * s.fling : knobFb * (1.f - 0.16f * hit * clamp01(4.f * k - 2.8f));
	/* a throw walks away: thinner and darker with every repeat, unless the knob holds the echo */
	const float walk = thrown ? 0.f : (1.f - s.fling) * clamp01(1.f - 8.f * k);
	const float sendTo = thrown ? 1.f : clamp01(2.5f * k) * ((k > 0.8f) ? 1.f - 2.f * (k - 0.8f) : 1.f);
	const float n1 = 1.f / (float)n, dSend = (sendTo - s.send) * 2.f * n1;
	const float cHp = onePole(170.f + 530.f * walk, FS_HALF), cLp = onePole(6500.f - 4000.f * k - 5000.f * walk, FS_HALF);
	const float wow = 3.f + 9.f * k + 42.f * w;
	/* the slow LFO and the flutter, stepped per block and drawn as lines */
	const float l0 = sinf(s.lfo1), f0 = sinf(s.lfo2);
	s.lfo1 += PI2 * 0.31f * (float)n / REAL_FS;
	s.lfo2 += PI2 * 4.7f * (float)n / REAL_FS;
	if(s.lfo1 > PI2) s.lfo1 -= PI2;
	if(s.lfo2 > PI2) s.lfo2 -= PI2;
	/* the positions of the two heads against the tape's speed */
	const float dl = (sinf(s.lfo1) - l0) * 2.f * n1, df = (sinf(s.lfo2) - f0) * 2.f * n1;
	const float da = wow * (dl + 0.12f * df), db = -wow * dl;
	float pa = wow * (l0 + 0.12f * f0) + wow + 1.f, pb = wow + 2.f - wow * l0;
	const float dLift = (fminf(0.55f / (s.sendEnv + 0.03f), 9.f) - s.sendGain) * n1;
	float lift = s.sendGain, send = s.send, time = s.time, hp = s.loopHp, lp = s.loopLp, dec = s.decLp;
	/* off, the shifter goes back to where it does nothing, and is not computed there */
	const float step = PI2 * shiftHz / FS_HALF;
	if(step == 0.f)
		s.oscLoop = (fabsf(s.oscLoop) < 0.02f) ? 0.f : s.oscLoop * 0.985f;
	const uint8_t shift = (step != 0.f) || (s.oscLoop != 0.f);
	const float rc = shift ? cosf(step) : 1.f, rs = shift ? sinf(step) : 0.f;
	float oc = shift ? cosf(s.oscLoop) : 1.f, os = shift ? sinf(s.oscLoop) : 0.f;
	s.oscLoop = wrap(s.oscLoop + step * (float)(n / 2));
	float peak = 0.f, d = s.hLoop.d, upL = s.upL, upR = s.upR, e2 = 0.f, ear[N_MAX];
	uint32_t at = s.w;
	int32_t any = 0;
	for(uint32_t i = 0; i + 3 < n; i += 4)
	{
		float a[2], b[2], x[2], y[2];
		uint32_t to = at;
		for(uint32_t j = 0; j < 2; j++)
		{
			pa += da;
			pb += db;
			/* a new tempo bends the pitch, as a tape machine's motor does */
			time += (target - time) * 0.0004f;
			a[j] = tap(to, fminf(time + pa, (float)(LINE - 2)));
			b[j] = tap(to, time * (2.f / 3.f) + pb);
			if(++to == LINE) to = 0;
			/* the loop: low cut, high cut, shift, dirt */
			hp += cHp * (a[j] - hp);
			lp += cLp * ((a[j] - hp) - lp);
			x[j] = lp;
		}
		y[0] = d;
		y[1] = CHAIN_A(&s.hLoop, 0, x[0]);
		d = CHAIN_A(&s.hLoop, 1, x[1]);
		if(shift)
		{
			const float im0 = CHAIN_B(&s.hLoop, 0, x[0]), im1 = CHAIN_B(&s.hLoop, 1, x[1]);
			y[0] = y[0] * oc + im0 * os;
			float t = oc * rc - os * rs;
			os = oc * rs + os * rc;
			oc = t;
			y[1] = y[1] * oc + im1 * os;
			t = oc * rc - os * rs;
			os = oc * rs + os * rc;
			oc = t;
		}
		for(uint32_t j = 0; j < 2; j++)
		{
			send += dSend;
			const float in0 = in[i + 2 * j] * (lift + dLift);
			lift += 2.f * dLift;
			dec += 0.6f * (0.5f * (in0 + in[i + 2 * j + 1] * lift) - dec);
			const float t = 0.95f * sat(1.25f * (dec * send * 1.1f + y[j] * fb));
			const int32_t q = (int32_t)(t * 32767.f);
			pfx_line[at] = (int16_t)q;
			any |= q;
			if(++at == LINE) at = 0;
			peak = fmaxf(peak, fabsf(t));
			/* left the dotted repeat, right the straight one, each a little in the other ear */
			const float outL = a[j] + 0.25f * b[j], outR = 0.85f * b[j] + 0.3f * a[j];
			const float mL = 0.5f * (upL + outL), mR = 0.5f * (upR + outR);
			e2 += mL * mL + mR * mR;
			e2 += outL * outL + outR * outR;
			ear[i + 2 * j] = upL = outL;
			ear[i + 2 * j + 1] = upR = outR;
		}
	}
	s.w = at;
	s.time = time;
	s.loopHp = hp; s.loopLp = lp; s.decLp = dec;
	s.hLoop.d = d;
	s.sendGain = lift;
	s.send = sendTo;

	/* the repeats step back while the mix hits and swell up between the hits; the loop may grow by itself, but
	 * it stays under the mix's loud moments (s.ref); a throw may come out */
	const float step1 = 1.5f * (1.f - 0.5f * clamp01(1.2f * s.env)) * (1.f + 0.7f * s.fling);
	e2 *= 0.5f * n1 * step1 * step1;
	s.echoMs += ((e2 > s.echoMs) ? 0.02f : 0.004f) * (e2 - s.echoMs);
	const float most = (0.4f + 0.6f * s.fling) * s.ref + 1e-6f;
	const float to = step1 * ((s.echoMs > most) ? sqrtf(most / s.echoMs) : 1.f) * g_gain(PERFFX_DUB);
	const float dw = (to - s.wet) * n1;
	float gain = s.wet, pL = s.upL, pR = s.upR;
	for(uint32_t i = 0; i + 1 < n; i += 2)
	{
		const float l = ear[i], r = ear[i + 1];
		gain += dw;
		const float g0 = 0.5f * gain;
		gain += dw;
		const float w0 = (pL + l) * g0, w1 = (pR + r) * g0, w2 = l * gain, w3 = r * gain;
		float *const p = &wet[2 * i];
		if(beside)
		{
			p[0] += w0; p[1] += w1; p[2] += w2; p[3] += w3;
		}
		else
		{
			p[0] = w0; p[1] = w1; p[2] = w2; p[3] = w3;
		}
		pL = l;
		pR = r;
	}
	s.upL = upL;
	s.upR = upR;
	s.wet = to;

	/* it is over when the whole line is silence: the next echo finds it clean */
	s.quiet = any ? 0 : s.quiet + n / 2;
	if((k <= 0.f) && !thrown && (s.quiet >= LINE))
		pfx_echoOff();
}

static void pfx_warpOff(void)
{
	memset(&s.hMix, 0, sizeof s.hMix);
	s.warpFb = s.warpG = s.warpC = s.warp = s.warpAt = 0.f;
	s.oc = 1.f;
	s.os = 0.f;
}

/* the endless phaser: the shifted mix against the mix, with a little of its own output back in; the
 * further from the centre, the more it takes the mix's place */
static void pfx_warp(const float *in, float *wet, uint32_t n)
{
	const float w = fabsf(s.warp), gate = g_gain(PERFFX_WARP);
	if(s.warpAt != s.warp)
	{
		const float step = PI2 * ((s.warp < 0.f) ? -0.12f : 0.12f) * expf(7.4f * w) / REAL_FS;
		s.warpAt = s.warp;
		s.rc = cosf(step);
		s.rs = sinf(step);
	}
	/* the turning pair, back to length 1 once per block */
	const float rc = s.rc, rs = s.rs, fit = 1.5f - 0.5f * (s.oc * s.oc + s.os * s.os);
	float oc = s.oc * fit, os = s.os * fit, g0 = s.warpG, c = s.warpC, fb = s.warpFb, d = s.hMix.d;
	const float g1 = clamp01(5.f * w), c1 = 0.75f * clamp01(2.f * w - 0.6f) * gate, n1 = 1.f / (float)n;
	const float dg = (g1 - g0) * n1, dc = (c1 - c) * n1, dDown = (gate < 1.f) ? -0.8f / G_FADE * n1 : 0.f;
	float down = 0.8f * gate - dDown * (float)n;
	for(uint32_t i = 0; i + 1 < n; i += 2)
		for(uint32_t j = 0; j < 2; j++)
		{
			g0 += dg;
			c += dc;
			down += dDown;
			const float x = in[i + j] + 0.5f * g0 * fb;
			const float re = d, im = CHAIN_B(&s.hMix, j, x);
			d = CHAIN_A(&s.hMix, j, x);
			const float l = re * oc + im * os, r = im * oc - re * os;
			const float t = oc * rc - os * rs;
			os = oc * rs + os * rc;
			oc = t;
			fb = l;
			const float v0 = down * g0, m = c * in[i + j];
			wet[2 * (i + j)] = l * v0 - m;
			wet[2 * (i + j) + 1] = r * v0 - m;
		}
	s.warpG = g1;
	s.warpC = c1;
	s.warpFb = fb;
	s.oc = oc;
	s.os = os;
	s.hMix.d = d;
}

/* ---- the block ------------------------------------------------------------------------------------ */

/* whether an output carries anything */
static uint8_t pfx_any(const int16_t *o, uint32_t n)
{
	for(uint32_t i = 0; i < n; i += 4)
		if(two(o + 2 * i) | two(o + 2 * i + 2) | two(o + 2 * i + 4) | two(o + 2 * i + 6))
			return 1;
	return 0;
}

/* straight to 0.75, then bent to 1: nothing the effects add clips hard */
static int32_t __attribute__((noinline)) pfx_knee(float y)
{
	const float a = 24576.f + 8192.f * sat((fabsf(y) - 24576.f) * (1.f / 8192.f));
	return __SSAT((int32_t)((y < 0.f) ? -a : a), 16);
}
static inline int32_t pfx_round(float y)
{
	const int32_t q = (int32_t)y;
	return ((uint32_t)(q + 24576) <= 49152u) ? q : pfx_knee(y);
}

/* an output to the mix in the middle: from its 16 bits, or from the dirt's x with its make-up */
static void pfx_mono(float *mid, const int16_t *o, const float *x, uint32_t n, float g0, float g1, uint8_t beside)
{
	const float dg = 0.5f * (g1 - g0) / (float)n;
	float gain = 0.5f * g0;
	if(!beside && !x)
		for(uint32_t i = 0; i < n; i++)
		{
			const uint32_t w = two(o + 2 * i);
			mid[i] = (float)(LO(w) + HI(w)) * (0.5f / 32768.f);
		}
	else if(!beside)
		for(uint32_t i = 0; i < n; i++)
		{
			gain += dg;
			mid[i] = (x[2 * i] + x[2 * i + 1]) * gain;
		}
	else
		for(uint32_t i = 0; i < n; i++)
		{
			gain += dg;
			mid[i] += x ? (x[2 * i] + x[2 * i + 1]) * gain : (float)(o[2 * i] + o[2 * i + 1]) * (0.5f / 32768.f);
		}
}

/* the last stage of an output: from its own 16 bits or from the dirt's x, with the returns or without */
static inline __attribute__((always_inline)) void pfx_out(int16_t *o, const float *x, const float *wet, uint32_t n, float g0, float g1)
{
	const float dg = (g1 - g0) * 32768.f / (float)n;
	float gain = g0 * 32768.f;
	for(uint32_t i = 0; i < n; i++)
	{
		float l, r;
		if(x)
		{
			gain += dg;
			l = x[2 * i] * gain;
			r = x[2 * i + 1] * gain;
		}
		else
		{
			const uint32_t w = two(o + 2 * i);
			l = (float)LO(w);
			r = (float)HI(w);
		}
		if(wet)
		{
			l += wet[2 * i] * 32768.f;
			r += wet[2 * i + 1] * 32768.f;
		}
		const int32_t a = pfx_round(l), b = pfx_round(r);
		put2(o + 2 * i, a, b);
	}
}

static void pfx_cut(void)
{
	if(s.echoOn)
		s.clear = LINE_PARTS;
	pfx_echoOff();
	pfx_warpOff();
	pfx_voidOff();
	memset(s.ch, 0, sizeof s.ch);
	s.dirtIn = s.dirtOut = 0.f;
	s.dirtG = 1.f;
	s.dub = s.dirt = 0.f;
	s.hearOn = 0;
}

void perfFx_process(int16_t *out1, int16_t *out2, uint32_t frames)
{
	int16_t *const o[2] = { out1, out2 };
	if(frames > N_MAX)
		frames = N_MAX;
	const uint32_t bytes = 2u * frames * sizeof(int16_t);
	/* a cut: this block still has the effects and goes over to the mix itself in its first half */
	const uint8_t cutNow = pfx_dropNow;
	pfx_dropNow = 0;
	pfx_guard();

	const uint8_t noDub = g_away(PERFFX_DUB), noWarp = g_away(PERFFX_WARP);
	if(noDub && s.echoOn)
	{
		s.clear = LINE_PARTS;
		pfx_echoOff();
	}
	if(noWarp && (s.warp != 0.f))
		pfx_warpOff();
	if(s.clear)
	{	/* a cut line, a part in each block; an echo waits for the last */
		s.clear--;
		memset(&pfx_line[s.clear * (LINE / LINE_PARTS)], 0, sizeof pfx_line / LINE_PARTS);
	}
	const float dirt0 = s.dirt;
	s.dub = noDub ? 0.f : glide(s.dub, pfx_knob[PERFFX_DUB] / 127.f);
	s.warp = noWarp ? 0.f : glide(s.warp, clamp01(((float)pfx_knob[PERFFX_WARP] - 1.f) / 126.f) * 2.f - 1.f);
	const float dirtG = g_gain(PERFFX_DIRT);
	s.dirt = (dirtG < 1.f) ? s.dirt * dirtG / (dirtG + 1.f / G_FADE) : glide(s.dirt, pfx_knob[PERFFX_DIRT] / 127.f);
	const uint8_t warp = (s.warp != 0.f) || (s.warpG != 0.f);
	const uint8_t echo = !noDub && !s.clear && ((s.dub > 0.f) || pfx_throwOn || s.echoOn);
	const uint8_t dirt = (dirt0 > 0.f) || (s.dirt > 0.f);

	/* the returns go where the mix is, and stay there until that output has been silent for 2 s */
	uint8_t live[2];
	live[s.pair] = pfx_any(o[s.pair], frames);
	live[s.pair ^ 1u] = (warp || echo || dirt || !live[s.pair]) && pfx_any(o[s.pair ^ 1u], frames);
	if(!(warp || echo || dirt || v.got))
		s.pairLeft = 0;
	if(live[s.pair])
		s.pairLeft = (uint16_t)BLOCKS(2000.f);
	else if(s.pairLeft > 0)
		s.pairLeft--;
	else if(live[s.pair ^ 1u])
		s.pair ^= 1u;
	const uint8_t pair = s.pair;

	int16_t plain[2][2 * N_MAX];
	if(cutNow)
	{
		memcpy(plain[0], out1, bytes);
		memcpy(plain[1], out2, bytes);
	}
	if(warp || echo || dirt)
	{
		float x[2][2 * N_MAX], g0 = s.dirtG;
		uint8_t from[2] = { 0, 0 };		/* the outputs the dirt has made into x */
		if(dirt)
		{
			const float d0[2] = { s.driveK == dirt0 ? s.drive : pfx_drive(dirt0), s.driveK == dirt0 ? s.norm : pfx_norm(dirt0) };
			if(s.driveK != s.dirt)
			{
				s.driveK = s.dirt;
				s.drive = pfx_drive(s.dirt);
				s.norm = pfx_norm(s.dirt);
			}
			const float d1[2] = { s.drive, s.norm };
			float before = 0.f, after = 0.f;
			for(uint32_t p = 0; p < 2; p++)
			{
				if(!live[p] && (fabsf(s.ch[p][0].lo) <= SILENT) && (fabsf(s.ch[p][1].lo) <= SILENT))
					continue;
				from[p] = 1;
				pfx_dirt(s.ch[p], o[p], x[p], frames, dirt0, s.dirt, d0, d1, &before, &after);
			}
			/* as loud as it came in: the knob changes the sound, hardly the level */
			s.dirtIn += 0.008f * (before - s.dirtIn);
			s.dirtOut += 0.008f * (after - s.dirtOut);
			float to = sqrtf((s.dirtIn + 1e-4f) / (s.dirtOut + 1e-4f));
			to = fminf(fmaxf(to, 0.2f), 1.2f) * (1.f + 0.15f * s.dirt * s.dirt);	/* a wall is 1.2 dB taller */
			s.dirtG = 1.f + (to - 1.f) * clamp01(8.f * s.dirt);	/* and at 0 it is the mix itself, however fast the knob */
		}
		const float g1 = s.dirtG;
		if(dirt && (s.dirt <= 0.f))
		{
			memset(s.ch, 0, sizeof s.ch);
			s.dirtIn = s.dirtOut = 0.f;
			s.dirtG = 1.f;
		}

		float wet[2 * N_MAX];
		if(warp || echo)
		{
			float mid[N_MAX], src[N_MAX];
			uint8_t beside = 0;
			for(uint32_t p = 0; p < 2; p++)
				if(from[p] || live[p] || ((p == 1) && !beside))
				{
					pfx_mono(mid, o[p], from[p] ? x[p] : NULL, frames, g0, g1, beside);
					beside = 1;
				}
			if(!s.hearOn)
			{
				s.hearOn = 1;
				s.hp1 = s.hp2 = s.hp3 = s.hp4 = s.env = s.sendEnv = s.kick = s.kickMax = s.ref = 0.f;
				s.sendGain = 1.f;
			}
			const float hit = pfx_hear(mid, src, frames, echo);
			if(warp)
				pfx_warp(mid, wet, frames);
			if(echo)
				pfx_echo(src, wet, frames, 45.f * s.warp * fabsf(s.warp), hit, warp);
			if(warp && (s.warp == 0.f) && (s.warpG == 0.f))
				pfx_warpOff();
		}
		for(uint32_t p = 0; p < 2; p++)
		{
			const float *const w = ((warp || echo) && (p == pair)) ? wet : NULL;
			if(from[p] && w) pfx_out(o[p], x[p], w, frames, g0, g1);
			else if(from[p]) pfx_out(o[p], x[p], NULL, frames, g0, g1);
			else if(w) pfx_out(o[p], NULL, w, frames, 1.f, 1.f);
		}
	}
	if(!(warp || echo))
		s.hearOn = 0;

	if(v.got)
	{
		pfx_voidAdd(o[pair], frames);
		v.got = 0;
	}
	if(v.on && !perfFx_voidActive())
		pfx_voidOff();

	if(cutNow)
	{	/* 0.7 ms from the effects to the mix itself */
		for(uint32_t p = 0; p < 2; p++)
			for(uint32_t i = 0; i < 2u * frames; i++)
			{
				const int32_t f = 32 - (int32_t)(i >> 1) - 1;
				o[p][i] = (f > 0) ? (int16_t)(plain[p][i] + (((int32_t)o[p][i] - plain[p][i]) * f) / 32) : plain[p][i];
			}
		pfx_cut();
	}
}
