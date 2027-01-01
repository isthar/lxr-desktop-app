/*
 * perfFx.c
 *
 * LICHOMAT v0.10: the macro effects of the PLAY screen; see perfFx.h.
 *
 * LICHOMAT v0.12: each effect is computed only while it is used, on the output the mix is on, and what
 * none of them touches never leaves its 16 bits. The void is a room of its own behind the mix.
 * LICHOMAT v0.14: the room has a colour, a movement and sounds of its own (bed.c). v0.13's other kinds of it
 * and the warp are gone.
 *
 * Copyright (C) 2026 Tomasz Krzywicki
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * Licensed under the GNU General Public License version 3, with the additional
 * permission and terms in NOTICE.md. See LICENSE and NOTICE.md in the root of
 * the repository.
 */
#include "Soundengine/DSPAudio/FX/perfFx.h"
#include "Soundengine/DSPAudio/FX/bed.h"
#include "Soundengine/DSPAudio/FX/fxsync.h"
#include "Soundengine/DSPAudio/FX/Reverb.h"	/* REVERB_HELD */
#include "Soundengine/Sequencer/seq_core.h"	/* seqc_currentBpm() */
#include "Soundengine/config.h"	/* REAL_FS, OUTPUT_DMA_SIZE */
#include "Soundengine/cpuMeter.h"	/* the guard */
#include "stm32f7xx_hal.h"	/* __SSAT */
#include <math.h>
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
typedef struct { float lo, prevHi, sat; } Chan;

static volatile uint8_t pfx_knob[PERFFX_KNOBS];
static volatile uint8_t pfx_dropNow;

static struct
{
	uint8_t pair;				/* the output the returns go to, 0 or 1, and the blocks it may be silent */
	uint16_t pairLeft;
	float dub, dirt;			/* the knobs, smoothed per block, the guard's fade in them */

	/* what the echo hears */
	uint8_t hearOn;
	float hp1, hp2, hp3, hp4;
	float env, sendEnv, sendTo, sendGain;	/* the mix's peak; the echo's send, and its leveller, where it goes and is */
	float dc;				/* what a kit's drive leaves standing in the mix: nobody hears it, it is no hit and no kick */
	float fade, kit, level;			/* the faders; how loud the kit is without them, 0 not known yet, and what
						 * that makes of the echo */
	float kick, kickMax, ref;		/* the bottom's peak, its loudest of the last seconds; the mix's mean square */

	uint8_t echoOn, clear;			/* the parts of a cut line that still hold it */
	uint32_t w, quiet;			/* the write position; the samples of silence written last */
	float send, wet, echoMs;
	float upL, upR;
	float time, lfo1, lfo2;
	float loopHp, loopLp, decLp, decLp2;
	Chain loopAp;				/* the loop's allpasses, and what waits for the next sample */
	float loopD;

	float dirtIn, dirtOut, dirtG;		/* the dirt's before and after, and its make-up */
	float drive, norm, driveK;		/* the drive at driveK */
	Chan ch[2][2];
} s = { .dirtG = 1.f, .driveK = -1.f };

/* the void, in FxBus_process()'s place; its return waits here for perfFx_process() */
static struct
{
	float k, level, norm, fb;		/* the knob, slewed; its level; the room's own loudness, and its loop's gain */
	float tail;				/* what a closed knob leaves of that: the room rings out */
	float gain, toMix;			/* the return's gain and the send's, as the last block left them */
	float hp1, hp2, busLow;			/* the send's low cut; the bottom of what it does not have of the bus */
	int32_t fir, toKit, share;		/* the bus on the kit's own way and in the send, 65536 is whole */
	float lowMean, kickMax, duck;		/* the bottom's mean and loudest; how far the space is down */
	float open, mixMs, loud, wetMs, held;	/* the mean squares of what the ducking leaves, of the mix, of the mix
						 * as it was before a break, and of the space; what they make of the level */
	float room, sounds;			/* the return's level: the knob's, or enough for the bed's sounds; those, slewed */
	float groove;				/* how much of the room is the knob's, 0..1 */
	float part;				/* how much of what comes out of the reverb is the void's, 0..1 */
	uint16_t since;				/* the blocks since a kick */
	uint8_t on, turn, got, kitIn;		/* kitIn: the kit's bass is in the room */
	float floor, top, air, topTo, airTo;	/* the return's three layers (bed.h): the gain of the first, and what the
						 * others have of it, on their way there */
	float layer[3];				/* and with the kick and the gate in them, as the last block left them */
	bed_gate_t gate;
	float live[2];				/* the sounds' gain, in the room and past it, as the last block left them */
	uint8_t past;				/* some of them are past it in this block */
	uint8_t gone;				/* there has been no kick for more than a beat */
	float free;				/* how far the bed has come up since: most of the way in a bar, all of it in four */
	float mean, now, hold;			/* the room's mean square in the groove, and what it is now; how far it is held */
	float cl, cr, bh, lp[8], hp[6];		/* the top's corner, left and right; the low cuts */
	float soft, rise;			/* the floor's second pole; what the leveller lets the tide and the bright end add */
	int16_t last[2], out[N_MAX];		/* the return at half the rate, L and R in turn; before it, the sounds beside it */
} v = { .norm = 1.f, .open = 0.5f, .held = 1.f, .rise = 1.f };

static inline float clamp01(float x) { return fminf(fmaxf(x, 0.f), 1.f); }
static inline float pfx_dB(float x) { return expf(0.11512925f * x); }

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

/* the allpasses of the echo's loop: each repeat is smeared a bit more */
#define SMEAR(c, odd, x) chain((c)->v[odd], 0.47940087f, 0.87621849f, 0.97659759f, 0.99749926f, x)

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
#define G_PAIR BLOCKS(250.f)			/* two late blocks within this: hits a sixteenth apart, down to 60 BPM */
#define G_CALM BLOCKS(2000.f)
#define G_AGAIN BLOCKS(10000.f)			/* taken again so soon: the next wait is twice as long */

static const uint8_t g_order[PERFFX_KNOBS] = { PERFFX_VOID, PERFFX_DIRT, PERFFX_DUB };
static const uint8_t g_least[PERFFX_KNOBS] = { 4, 4, 4 };	/* no measurement makes an effect cheaper than this */
#define G_MOST 25u				/* nor dearer: a spike while it faded is not its cost, and would keep it away for good */
static struct
{
	uint32_t late;				/* the meter's count at the last look */
	uint16_t sinceLate, calm, back;		/* blocks: since a late one, with room, since one came back */
	uint8_t load[G_WINDOW], at, hold;	/* the last loads; the blocks until they show what was done */
	uint16_t sum;
	uint8_t taken, went;			/* a bit each; the one that went last, whose cost is measured */
	uint8_t came;				/* the one that came back last, + 1 */
	uint8_t twice[PERFFX_KNOBS];		/* how often its wait was doubled */
	uint16_t before;			/* the loads of the blocks it faded in */
	uint8_t cost[PERFFX_KNOBS];
	float gate[PERFFX_KNOBS];		/* 1, going to 0 while it fades, then -1: away */
} g = { .sinceLate = UINT16_MAX, .back = UINT16_MAX, .gate = { 1.f, 1.f, 1.f } };

static inline uint8_t g_away(uint8_t e) { return g.gate[e] < 0.f; }
static inline float g_gain(uint8_t e) { return fmaxf(g.gate[e], 0.f); }
static inline uint8_t pfx_knobOff(uint8_t e) { return (pfx_knob[e] == 0) && ((e != PERFFX_VOID) || !bed_sounding()); }

static uint8_t pfx_inUse(uint8_t e)
{
	switch(e)
	{
	case PERFFX_VOID: return perfFx_voidActive();
	case PERFFX_DIRT: return !pfx_knobOff(e) || (s.dirt > 0.f);
	default: return !pfx_knobOff(e) || s.echoOn;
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
			if(g_away(e) && pfx_knobOff(e))
			{	/* out, and the hand has turned it off: the next turn is a new one. Not before it is out: a tail
				 * is there with the knob at 0 too */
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
	if((float)(mean + g.cost[e]) >= G_ROOM)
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

/* an echo goes on that no knob holds any more, 60 dB under full scale or louder */
uint8_t perfFx_rings(void) { return s.echoOn && (pfx_knob[PERFFX_DUB] == 0) && (s.echoMs > 1e-6f); }

void perfFx_drop(void)
{
	pfx_knob[PERFFX_DUB] = pfx_knob[PERFFX_VOID] = pfx_knob[PERFFX_DIRT] = 0;
	bed_set(BED_SOUND, 0);
	pfx_dropNow = 1;
}

/* ---- the void ------------------------------------------------------------------------------------- */

/* The mix above the bass goes into the reverb beside the kit's own bus, and the reverb's output comes
 * back once more, dark and slowly moving, under the mix. No block's loudness sets the level: it is the
 * knob's, so the space is as loud as what is in it, a first hit makes no burst and a tail only fades.
 * Only means over seconds hold it back, where a groove would give more space than the others */
#define VOID_LOW_HZ 240.f			/* under it the kit's own reverb stays in the bus (atmo.c) */
#define VOID_ROOM 0.3f				/* LICHOMAT v0.14: the return's level the bed's sounds need at least, */
#define VOID_THIN 0.2f				/* and what they let in of the groove by themselves: the chord stands behind them */
#define VOID_SLOW 0.0007f			/* 2 s: what the level follows */
#define VOID_SEND_HZ 90.f			/* the low cut of what goes into the room */
#define VOID_CUT_HZ 60.f			/* and of what comes out: the bottom is the kick's */
#define VOID_MOST 0.35f				/* the space against the mix, in power, before it is held back */
#define VOID_PAST 0.5f				/* what is past the room as loud as what is in it */
#define VOID_WIDE 1.65f				/* how wide it is, whatever its colour, and from where on: records have the */
#define VOID_WIDE_HZ 350.f			/* background in the middle at the bottom, and wider than it is loud from 1 kHz on */
#define VOID_STOOD 2.f				/* bars: a bed that has been up so long is one that stays over a change of kit or pattern */
#define VOID_HEARD 1e-6f			/* -60 dB: a room that nothing has played into is none to hold */
#define VOID_GREW 10.f				/* and one made by so much less than what plays now, in power, is not heard: it is let go */

uint8_t perfFx_voidActive(void)
{
	return !g_away(PERFFX_VOID) && ((pfx_knob[PERFFX_VOID] != 0) || (v.k > 0.f) || (v.tail > 0.f) || bed_sounding() || (v.sounds > 0.f));
}

void perfFx_voidRoom(float feedback, uint8_t frozen)
{
	/* a long room gathers more than a short one: about 1 / (1 - fb^8) of the energy */
	const float f2 = feedback * feedback, f4 = f2 * f2;
	if(!frozen)
	{
		v.norm = sqrtf(fmaxf(1.f - f4 * f4, 0.05f));
		v.fb = feedback;
	}
}

static float pfx_note;				/* the kick's pitch, Hz */
static uint8_t pfx_running;
static double pfx_at;
static uint16_t pfx_struck = UINT16_MAX;	/* blocks since voice 1 was struck; at the end of its way it is no kick */
static uint8_t pfx_kickOff;			/* it is muted, or its fader is down */
static uint8_t pfx_kit;				/* the kit that is loaded, */

/* LICHOMAT v0.15: the bed stays. Another kit, pattern or project does not take it away: from that block on the room's loop lets
 * nothing go and next to nothing in, and its key, its score and its level stay, until voi is closed or opened, or the
 * sequencer stops: what comes up then is a new one. With the sounds alone, voi at 0, there is no room to hold: key, score and
 * level stay. A kit with a reverb of its own needs the room for that: it has it at once, and what it leaves there is too loud to
 * stay, so the room is held again over a change that comes two bars after such a kit; key and score stay meanwhile */
static INDTCMZ struct
{
	float been, own;			/* the bars the bed has been up, and those the room has been its alone, to VOID_STOOD */
	float side;				/* how far the room is held for it, slewed: the sounds go past it then, and the knob turns its return */
	float let, in;				/* how much of the groove was let into that room; and its mean square, which goes as v.mean does */
	float from;				/* how loud the groove was that the bed was made from */
	float lift;				/* what makes up for the moment it was caught at, as a gain less 1 */
	uint8_t stays, room;			/* the bed is one from before a change; and so is what is in the room */
	uint8_t voi;				/* voi is up */
	uint8_t kit;				/* what played in the block before */
	uint16_t pattern;
} keep;

static void pfx_keepNot(void) { keep.been = keep.own = 0.f; keep.stays = keep.room = 0; }

float perfFx_voidPart(void) { return v.on ? v.part : 0.f; }
float perfFx_voidHold(void) { return v.on ? v.hold : 0.f; }

void perfFx_groove(float kick, uint8_t struck, uint8_t running, double at, uint8_t kit, uint16_t pattern)
{
	if(!running)
		pfx_keepNot();		/* a room that rings out is not to stay, nor to keep the next groove out */
	else if(((kit != keep.kit) || (pattern != keep.pattern)) && (keep.been >= VOID_STOOD))
	{
		keep.stays = 1;
		keep.from = fminf(v.loud, 0.5f * v.mean / fmaxf(keep.in, 1e-4f));	/* hats are loud and give a room little */
		if(keep.voi && !keep.room && (keep.own >= VOID_STOOD) && (v.loud > VOID_HEARD))
		{
			keep.room = 1;
			keep.let = sqrtf(fmaxf(keep.in, 0.0001f));
		}
	}
	keep.kit = kit;
	keep.pattern = pattern;
	if(at < pfx_at)
		bed_started();
	pfx_at = at;
	if(!keep.stays)
	{
		pfx_note = kick;
		pfx_kit = kit;
	}
	pfx_running = running;
	pfx_kickOff = (struck & PERFFX_KICK_OFF) != 0;
	/* one that a hand has taken away is the kick still, however long, and from power-on: its count stops short of the end */
	const uint16_t end = pfx_kickOff ? UINT16_MAX - 1u : UINT16_MAX;
	if(struck & PERFFX_STRUCK)
		pfx_struck = 0;
	else if(running)
		pfx_struck = (pfx_struck < end) ? (uint16_t)(pfx_struck + 1u) : end;
}

/* how many blocks there has been no kick. The sound alone does not tell: with the kick muted, a bass or its rumble on
 * another voice goes on. So it is what is longer, since voice 1 was struck or since one was heard; a voice 1 that is
 * not struck for a minute and a half is not the kick */
static uint32_t pfx_without(void)
{
	if(!pfx_running)
		return 0;
	return ((pfx_struck == UINT16_MAX) || (v.since > pfx_struck)) ? v.since : pfx_struck;
}

static void pfx_voidOff(void)
{
	const float norm = v.norm, fb = v.fb;
	memset(&v, 0, sizeof v);
	v.norm = norm;
	v.fb = fb;
	v.open = 0.5f;
	v.held = v.rise = 1.f;
	bed_cut();	/* its sounds are in this room: when the guard has taken it they begin anew */
	bed_chordClear();
	bed_forget();
	pfx_keepNot();
	keep.lift = keep.side = keep.in = 0.f;
}

/* a room that stays gathers more of the new groove than one that rings out: so it gets less of it until the old one has
 * gone, or both together would be louder than either. It is held as far as it is the void's */
static float pfx_stay(void)
{
	if(!keep.room)
		return 1.f;
	const float loop = v.fb + v.part * (REVERB_HELD - v.fb);
	const float a2 = v.fb * v.fb, a4 = a2 * a2, b2 = loop * loop, b4 = b2 * b2;
	return fminf(sqrtf((1.f - b4 * b4) / fmaxf(1.f - a4 * a4, 0.01f)), 1.f);
}

void perfFx_voidIn(int16_t *in, const int16_t *bus, const int16_t *out1, const int16_t *out2, uint32_t frames, float kit)
{
	/* up in about 15 ms, down from the top in 100: an LFO on the knob can gate the room */
	const float to = pfx_knob[PERFFX_VOID] / 127.f;
	v.k = (to < v.k) ? fmaxf(to, v.k - 1.f / BLOCKS(100.f)) : glide(v.k, to);
	/* LICHOMAT v0.15: in from nothing over its first steps, then 0.2 dB a step all the way: in the middle it is where it was
	 * played on the LXR, at 0.14's 20 to 30, and the last quarter is for a break or a finale. Closed at once, by a key or a step,
	 * the knob leaves the level where it was: nothing new goes in, and what is in there goes in its own time, but no
	 * slower than 30 dB a second */
	if(to > 0.f)
		v.level = clamp01(8.f * v.k) * expf(3.f * (v.k - 1.f));
	const float in01 = clamp01(127.f * v.k);
	v.tail = (v.k > 0.f) ? 1.f : (v.tail > 0.0005f) ? 0.995f * v.tail : 0.f;
	/* the kit's own reverb is as loud as it was: its bus goes in as it does without the void. The send, the
	 * voices and the bus, goes in beside it with the void's level, in the measure of the louder of the two
	 * gains, which is what comes out in all: the void takes its part of the kit's gain over (atmo.c), so that
	 * its colour, its movement and the kick have the whole of the room. Past the kit's gain that brings back
	 * more of the bus than the kit does, and the send has less of it: it is all there once */
	if((v.turn % BED_LOOK) == 0)
	{	/* the colour and the movement */
		const float bpm = seqc_currentBpm(), bars = (float)frames / REAL_FS * ((bpm > 20.f) ? bpm : 120.f) * (1.f / 240.f);
		const float without = (float)pfx_without() * bars;
		const bed_way_t *const way = bed_look((float)BED_LOOK * bars, without, pfx_kickOff, (float)(pfx_at * (1. / 1536.)), v.groove);
		v.gone = without > 0.3f;
		v.cl = onePole(way->lowL, FS_HALF);
		v.cr = onePole(way->lowR, FS_HALF);
		v.bh = 1.f - onePole(v.kitIn ? VOID_LOW_HZ : VOID_CUT_HZ, FS_HALF);
		v.floor = way->floor;
		v.topTo = way->top / way->floor;
		v.airTo = way->air / way->floor;
		v.soft = (way->soft > 0.f) ? onePole(way->soft, FS_HALF) : 1.f;
		v.rise = way->rise;
		v.free = way->open;
		const float went = (float)BED_LOOK * bars;
		if((to > 0.f) != keep.voi)
		{	/* closed or opened: what comes up now is a new one */
			keep.voi = to > 0.f;
			pfx_keepNot();
		}
		else if(pfx_running)
			keep.been = fminf(keep.been + went, VOID_STOOD);
		keep.own = ((kit > 0.f) || (keep.been <= 0.f)) ? 0.f : fminf(keep.own + went, VOID_STOOD);
		const uint8_t grew = v.mixMs > VOID_GREW * keep.from;	/* the hats of an intro, and now all of it: key and score stay */
		if((kit > 0.f) || grew)
			keep.room = 0;		/* its own reverb needs it */
		keep.side += 0.02f * ((float)keep.room - keep.side);
		bed_keep(keep.stays && !grew);
	}
	v.turn++;
	bed_gate(pfx_at, pfx_running, &v.gate);
	const float knob = v.level * v.held * v.tail;
	v.sounds = glide(v.sounds, bed_sounding() ? 1.f : 0.f);
	v.room = fmaxf(knob, VOID_ROOM * v.sounds);
	/* LICHOMAT v0.15: in a room that is caught the send turns nothing any more: there the knob turns the return, from where it was */
	if(keep.side > 0.001f)
		v.room += keep.side * (fmaxf(knob * in01, VOID_THIN * bed_soundKnob() * v.sounds) / keep.let - v.room);
	const float mine = v.room * v.norm * g_gain(PERFFX_VOID);
	v.groove = knob * in01 / fmaxf(v.room, 1e-6f);
	const float part = fmaxf(v.groove, VOID_THIN / VOID_ROOM * bed_soundKnob() * v.sounds);
	const uint8_t own = kit > 0.f;
	const float toRoom = own ? mine / fmaxf(mine, kit) : 1.f, stay = pfx_stay(), toMix = toRoom * part * stay;
	/* what is in the room came in over seconds: a hand that has voi down just while the change comes is not to be taken for it. Down
	 * a little slower than up, as a room whose loop is held 5 dB under its mean takes that down */
	if(!keep.room)
		keep.in += (((v.free > 0.f) && (v.now < v.mean)) ? 0.00002f : (part * part < keep.in) ? 0.7f * VOID_SLOW : VOID_SLOW) * (part * part - keep.in);
	const int32_t toKit = own ? (int32_t)(65536.f * stay) : 0, share = (own && (mine > kit)) ? (int32_t)(65536.f * kit / mine) : 65536;
	if(!v.on)
	{	/* its first block: the reverb had the kit's bus, or nothing */
		v.on = 1;
		bed_smearClear();
		v.toKit = toKit;
		v.share = share;
		v.toMix = own ? 0.f : part;
	}
	if(own)
		v.kitIn = 1;
	const uint8_t kitIn = v.kitIn, sounds = bed_sounding();
	const int32_t dKit = (toKit - v.toKit) * 2 / (int32_t)frames, dShare = (share - v.share) * 2 / (int32_t)frames;
	const float dMix = (toMix - v.toMix) * (2.f / (float)frames);
	const float c = onePole(VOID_SEND_HZ, FS_HALF), b = 1.f - c;
	float gm = v.toMix, hp1 = v.hp1, hp2 = v.hp2, busLow = v.busLow, low = 0.f, ms = 0.f;
	float send[N_MAX / 2], live[N_MAX / 2];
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
		send[i >> 1] = lowCut(&hp2, b, h);
		if(kitIn)
		{
			put2(in + 2 * i, k0 >> 1, k0 - (k0 >> 1));
			put2(in + 2 * i + 2, k1 >> 1, k1 - (k1 >> 1));
		}
	}
	for(uint32_t i = 0; i < frames / 2; i++)
	{
		gm += dMix;
		live[i] = gm * (1.f / 32768.f) * send[i];
	}
	bed_smear(live, frames / 2);
	v.past = 0;
	if(sounds)
	{	/* the bed's own sounds beside the send, at the level they are to have in the mix: into the room, and as far as
		 * the gate cuts them, past it. A room that is held gathers more of them, so it gets less. Past one that stays they
		 * are as loud as they were in it: there they stand out more */
		float own[N_MAX / 2], side[N_MAX / 2];
		const float beat = (v.gate.back[2] > 0.f) ? pfx_dB(v.gate.down[2] + v.gate.back[2]) : 1.f;
		const float loop = v.fb + v.hold * (1.f - v.fb), l2 = loop * loop, l4 = l2 * l2;
		const float each = beat * toRoom / (fmaxf(v.room, fmaxf(VOID_ROOM * (1.f - keep.side), 0.03f)) * v.norm * (1.f + keep.lift));
		const float beside = fmaxf(v.gate.past, keep.side);
		const float g0 = each * (1.f - beside) * sqrtf(fmaxf(1.f - l4 * l4, 0.0004f)), g1 = each * beside * VOID_PAST * (1.f - 0.32f * keep.side);
		const float d0 = (g0 - v.live[0]) * (2.f / (float)frames), d1 = (g1 - v.live[1]) * (2.f / (float)frames);
		float gl = v.live[0], gp = v.live[1];
		v.past = (g1 > 0.f) || (gp > 0.f);
		bed_play(send, pfx_note, pfx_kit, pfx_running, own, v.past ? side : NULL, frames / 2);
		for(uint32_t i = 0; i < frames / 2; i++)
		{
			gl += d0;
			live[i] += (1.f / 32768.f) * gl * own[i];
		}
		if(v.past)
			for(uint32_t i = 0; i < frames / 2; i++)
			{
				gp += d1;
				put2(&v.out[2 * i], __SSAT((int32_t)(gp * (own[i] + side[i])), 16), __SSAT((int32_t)(gp * (own[i] - side[i])), 16));
			}
		v.live[0] = g0;
		v.live[1] = g1;
	}
	else
		v.live[0] = v.live[1] = 0.f;
	for(uint32_t i = 0; i + 1 < frames; i += 2)
	{
		const int32_t y = __SSAT((int32_t)(live[i >> 1] * 32768.f), 16);
		const uint32_t y2 = __PKHBT(y, y, 16);
		const uint32_t w0 = kitIn ? __QADD16(two(in + 2 * i), y2) : y2, w1 = kitIn ? __QADD16(two(in + 2 * i + 2), y2) : y2;
		memcpy(in + 2 * i, &w0, sizeof w0);
		memcpy(in + 2 * i + 2, &w1, sizeof w1);
	}
	v.toKit = toKit;
	v.share = share;
	v.toMix = toMix;
	v.hp1 = hp1;
	v.hp2 = hp2;
	v.busLow = busLow;
	v.fir = fir;
	v.mixMs += VOID_SLOW * (ms * (2.f / 1073741824.f) / (float)frames - v.mixMs);
	if(!keep.room)
		v.loud += ((v.mixMs > v.loud) ? 0.01f : (v.free > 0.f) ? 0.00002f : 0.0001f) * (v.mixMs - v.loud);

	/* a kick stands out of the bottom's mean, or, over a bed of bass that holds the mean up, most of the way from
	 * it to the loudest; a bass that hums on does not: there the two are one */
	v.lowMean += 0.002f * (low - v.lowMean);
	v.kickMax = fmaxf(fmaxf(low, v.kickMax * 0.9998f), 650.f);
	const float over = low - v.lowMean, reach = v.kickMax - v.lowMean;
	const float bed = clamp01(5.f * reach / v.kickMax - 0.5f) * (1.6f * over / fmaxf(reach, 1.f) - 0.64f);
	const float hit = clamp01(fmaxf(1.6f * (over - 0.5f * v.lowMean) / v.kickMax, bed));
	if(hit > 0.5f) v.since = 0; else g_count(&v.since);
	if(hit > v.duck)
		v.duck = hit;
	else	/* it swells up into the next kick, slower the further the knob */
		v.duck -= v.duck / (45.f + 45.f * v.k);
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

float perfFx_voidReturn(float *wetL, float *wetR, uint32_t frames, float kit)
{
	/* Under the kick the floor gives way, and what is over it by a third of that. The knob's level goes round it: a
	 * groove full of kicks gets as much space as one without; but a kick that goes away for a while lets the bed come up */
	const float under = (0.55f + 0.25f * v.k) * v.duck, low = 1.f - under, over = 1.f - 0.4f * under;
	if(!v.gone)
		v.open += VOID_SLOW * (0.5f * (low * low + over * over) - v.open);
	/* one that is nearly all middle, with little under and over it, gives no more than the others. With no kick it may come
	 * up by 3 dB; and in the bright, where an ear takes the same power for more, it has 1.5 dB less. But it is measured
	 * as if the knob were at its end: what the tide and the bright end add may have what the knob leaves */
	const float most = VOID_MOST * (1.f + v.free) * (1.f - 0.3f * clamp01(2.f * bed_colour() - 1.f)) * fminf(v.rise, 1.f / (v.level * v.level));
	v.held = sqrtf(fminf(1.f, most * v.loud / (v.wetMs + 1e-9f)) / fmaxf(v.open, 0.3f));
	/* the louder of the two gains in all: of the kit's own the void takes over what it has itself, all of that
	 * from a quarter of the knob on */
	const float mine = v.room * v.norm * g_gain(PERFFX_VOID);
	const float took = clamp01(4.f * fmaxf(v.k, bed_soundKnob() * v.sounds)) * fminf(mine, kit), part = fmaxf(mine - kit, 0.f) + took;
	/* one that stays is as loud as it was on the mean, not as at the moment it was taken */
	if((v.turn % BED_LOOK) == 0)
		keep.lift += 0.02f * ((float)keep.room * (sqrtf(fminf(fmaxf(v.mean / fmaxf(v.now, 1e-12f), 0.25f), 4.f)) - 1.f) - keep.lift);
	const float aim = part * v.floor * (1.f + keep.lift);
	v.part = part / fmaxf(fmaxf(mine, kit), 1e-6f);
	const float to = ((v.room > 0.f) && (g.gate[PERFFX_VOID] >= 1.f)) ? v.gain + 0.35f * (aim - v.gain) : aim;
	const float each = 2.f / (float)frames, dg = (to - v.gain) * each;
	float now = 0.f;
	for(uint32_t i = 1; i < frames; i += 8)
		now += wetL[i] * wetL[i] + wetR[i] * wetR[i];
	if(v.past)
		for(uint32_t i = 0; i + 1 < frames; i += 2)
		{
			const uint32_t p = two(&v.out[i]);
			wetL[i + 1] += (float)LO(p) * (1.f / 32768.f);
			wetR[i + 1] += (float)HI(p) * (1.f / 32768.f);
		}
	/* the floor, the top and the air: y = floor + top * low(rest) + air * (rest - low(rest)) */
	v.top += 0.1f * (v.topTo - v.top);
	v.air += 0.1f * (v.airTo - v.air);
	const uint8_t cut = v.gate.back[0] > 0.f;
	const float beat = cut ? over * pfx_dB(v.gate.down[1] + v.gate.back[1]) : over;
	const float layer[3] = { cut ? low * pfx_dB(v.gate.down[0] + v.gate.back[0]) : low, beat * v.top, beat * v.air };
	const float df = 0.35f * (layer[0] - v.layer[0]) * each, dt = 0.35f * (layer[1] - v.layer[1]) * each, da = 0.35f * (layer[2] - v.layer[2]) * each;
	const float cf = onePole(BED_SPLIT, FS_HALF), cl = v.cl, cr = v.cr, b = v.bh, bs = 1.f - onePole(VOID_WIDE_HZ, FS_HALF);
	float ms = 0.f, gain = v.gain, floor = v.layer[0], top = v.layer[1], high = v.layer[2];
	float l0 = v.lp[0], l1 = v.lp[1], r0 = v.lp[2], r1 = v.lp[3], fl = v.lp[4], fr = v.lp[5];
	float h0 = v.hp[0], h1 = v.hp[1], h2 = v.hp[2], h3 = v.hp[3], h4 = v.hp[4], h5 = v.hp[5];
	float deep[N_MAX], rest[N_MAX], y[N_MAX];
	/* the reverb runs at half the rate: its odd samples are the real ones. A room that stays keeps its key, and while the
	 * sequencer stands the chord waits for what will play */
	bed_chord(wetL + 1, wetR + 1, keep.stays ? 0.f : pfx_running ? pfx_note : -pfx_note, v.part, frames / 2);
	/* in three runs over the block, left and right side by side: in one the processor would wait for each filter in turn.
	 * The middle, and the sides wider and without a bottom; from there on each ear by itself, its floor first */
	for(uint32_t i = 0; i + 1 < frames; i += 2)
	{
		const float m = 0.5f * (wetL[i + 1] + wetR[i + 1]);
		const float s = 0.5f * VOID_WIDE * lowCut(&h5, bs, lowCut(&h4, bs, wetL[i + 1] - wetR[i + 1]));
		const float l = m + s, r = m - s;
		fl += cf * (l - fl);
		fr += cf * (r - fr);
		deep[i] = fl;
		deep[i + 1] = fr;
		rest[i] = l - fl;
		rest[i + 1] = r - fr;
	}
	if(v.soft < 1.f)	/* in the dark the floor falls by another pole */
		for(uint32_t i = 0; i + 1 < frames; i += 2)
		{
			deep[i] = v.lp[6] += v.soft * (deep[i] - v.lp[6]);
			deep[i + 1] = v.lp[7] += v.soft * (deep[i + 1] - v.lp[7]);
		}
	else
	{
		v.lp[6] = fl;
		v.lp[7] = fr;
	}
	for(uint32_t i = 0; i + 1 < frames; i += 2)
	{
		floor += df;
		top += dt;
		high += da;
		const float al = rest[i], ar = rest[i + 1];
		l0 += cl * (al - l0);
		r0 += cr * (ar - r0);
		l1 += cl * (l0 - l1);
		r1 += cr * (r0 - r1);
		y[i] = floor * deep[i] + top * l1 + high * (al - l0);
		y[i + 1] = floor * deep[i + 1] + top * r1 + high * (ar - r0);
	}
	for(uint32_t i = 0; i + 1 < frames; i += 2)
	{
		gain += dg;
		const float xl = lowCut(&h1, b, lowCut(&h0, b, y[i])), xr = lowCut(&h3, b, lowCut(&h2, b, y[i + 1]));
		ms += xl * xl;
		ms += xr * xr;
		const int32_t l = pfx_half(gain * xl), r = pfx_half(gain * xr);
		put2(&v.out[i], l, r);
	}
	/* it is measured over a floor of 1, and comes out with the floor's gain; and a room that stays as if all of the groove had been
	 * let into it, for there the knob turns the return */
	const float whole = v.norm * v.floor * (1.f + keep.lift) / (keep.room ? keep.let : 1.f);
	v.wetMs += VOID_SLOW * (ms * (whole * whole) / (fmaxf(v.open, 0.3f) * (float)frames) - v.wetMs);
	v.gain = to;
	v.layer[0] = floor;
	v.layer[1] = top;
	v.layer[2] = high;
	v.lp[0] = l0; v.lp[1] = l1; v.lp[2] = r0; v.lp[3] = r1; v.lp[4] = fl; v.lp[5] = fr;
	v.hp[0] = h0; v.hp[1] = h1; v.hp[2] = h2; v.hp[3] = h3; v.hp[4] = h4; v.hp[5] = h5;
	v.got = 1;

	/* The room is not to die. What it has in the groove is its measure; when it falls 5 dB under that, because the kick
	 * went, or everything, or another kit is thinner, its loop is held, and what is there stays. With no kick it is
	 * held higher and higher over four bars, as long as anything feeds it. Over a change of kit or pattern it stays as it
	 * is (keep). A sequencer that stops lets it ring out */
	v.now += 0.05f * (now - v.now);
	if(!keep.room)
		v.mean += ((v.free > 0.f) && (v.now < v.mean) ? 0.00002f : VOID_SLOW) * (v.now - v.mean);
	const float least = v.mean * pfx_dB(-5.f + 5.f * v.free);
	const float low1 = clamp01(3.f * (1.f - v.now / fmaxf(least, 1e-12f)));
	const float hold = (pfx_running && (v.k > 0.f)) ? (keep.room ? 1.f : low1) * v.part : 0.f;
	v.hold += 0.05f * (hold - v.hold);
	return took;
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

/* ---- the echo ------------------------------------------------------------------------------------- */

#define PFX_FADE 0.999f				/* a block of the faders on their way down, for the echo; */
#define PFX_ALL 0.72f				/* from this volume, 85 % of their way up, it has all of what there is */

static float pfx_fader = 1.f;			/* the loudest of what plays */
static uint8_t pfx_played, pfx_filtered;	/* something was struck in this block; the DJ filter has some of the mix */

void perfFx_mix(float fader, uint8_t struck, uint8_t filtered)
{
	pfx_fader = fader;
	pfx_played = struck;
	pfx_filtered = filtered;
}

/* what it hears: the mix in the middle, already in mid, without the kick's body, so a kick does not fill the
 * tape. Returns the kick's hit, 0..1 */
static float pfx_hear(const float *mid, float *src, uint32_t n)
{
	const float bM = 1.f - onePole(150.f, REAL_FS), bS = 1.f - onePole(240.f, REAL_FS);
	float hp1 = s.hp1, hp2 = s.hp2;
	float hp3 = s.hp3, hp4 = s.hp4, peak = 0.f, srcPeak = 0.f, ms = 0.f, low = 0.f, sum = 0.f;
	for(uint32_t i = 0; i < n; i++)
	{
		const float m = mid[i], heard = m - s.dc;
		sum += m;
		peak = fmaxf(peak, fabsf(heard));
		ms += heard * heard;
		const float h = lowCut(&hp1, bM, m);
		low = fmaxf(low, fabsf(hp1 - s.dc));
		const float c = lowCut(&hp2, bM, h);
		const float u = lowCut(&hp4, bS, lowCut(&hp3, bS, c));
		srcPeak = fmaxf(srcPeak, fabsf(u));
		src[i] = u;
	}
	s.hp1 = hp1; s.hp2 = hp2; s.hp3 = hp3; s.hp4 = hp4;
	s.sendEnv = fmaxf(srcPeak, s.sendEnv * 0.994f);
	s.env = fmaxf(peak, s.env * 0.985f);
	s.dc += 0.01f * (sum / (float)n - s.dc);
	/* v0.14: the faders are before the echo, as with a send of the desk's: what goes in goes down with them, or it would stand
	 * over the groove, and what rings in it stays. They count a second late on the way down: a hand that takes the groove away
	 * leaves the echo at its loudest */
	if(pfx_fader >= 0.f)
		s.fade = fmaxf(fmaxf(pfx_fader, 0.01f), s.fade * PFX_FADE);
	const float kit = fminf(s.sendEnv / s.fade, 1.f);
	/* levelled as if they were all the way up: a quiet hat reaches the echo as loud as a stab, whatever the kit, and what the DJ
	 * filter leaves as loud as all of it; silence is not raised */
	s.sendTo = fminf(0.55f / (kit + 0.03f), 9.f) / fmaxf(s.fade, PFX_ALL);
	/* and the echo is as loud as the kit: the same number. Its hits tell that while the filter is open, and under it only what
	 * is louder; until then it is a kit like most */
	if(pfx_filtered ? ((s.kit > 0.f) && (kit > s.kit)) : (pfx_played || (s.kit > 0.f)))
		s.kit = (kit > s.kit) ? kit : s.kit + ((kit > 0.1f * s.kit) ? 0.0006f : 0.00003f) * (kit - s.kit);
	s.level += 0.02f * ((fminf((s.kit > 0.f) ? s.kit : 0.4f, 0.4f) + 0.03f) * (1.f / 0.43f) - s.level);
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
	memset(&s.loopAp, 0, sizeof s.loopAp);
	s.loopD = s.loopHp = s.loopLp = s.decLp = s.decLp2 = s.upL = s.upR = s.send = s.wet = s.echoMs = 0.f;
	s.lfo1 = s.lfo2 = 0.f;
	s.quiet = 0;
	s.echoOn = 0;
}

/* the echo: n / 2 steps of the half-rate loop, two at a time. in is the send's source; its return goes to
 * wet, L and R in turn */
static void __attribute__((noinline)) IN_ITCM_RAM pfx_echo(const float *in, float *wet, uint32_t n, float hit)
{
	const float k = s.dub;
	const float bpm = seqc_currentBpm();
	const float target = fxsync_samples(FXSYNC_8D, (bpm > 20.f) ? bpm : 120.f, FS_HALF, LINE_MAX);
	if(!s.echoOn)
	{
		s.echoOn = 1;
		s.time = target;
	}
	/* the repeats: a long tail from the start, past 3/4 of the knob the loop grows by itself */
	const float knobFb = (k < 0.75f) ? 0.68f + 0.2533f * k : 0.87f + 0.92f * (k - 0.75f);
	/* past 3/4 the kick rides the loop: it gives way on the hit and grows between the hits */
	const float fb = (knobFb < 0.86f) ? knobFb : knobFb * (1.f - 0.16f * hit * clamp01(4.f * k - 2.8f));
	/* the tail that a closed knob leaves walks away: thinner and darker with every repeat */
	const float walk = clamp01(1.f - 8.f * k);
	const float sendTo = clamp01(2.5f * k) * ((k > 0.8f) ? 1.f - 2.f * (k - 0.8f) : 1.f);
	const float n1 = 1.f / (float)n, dSend = (sendTo - s.send) * 2.f * n1;
	const float cHp = onePole(170.f + 530.f * walk, FS_HALF), cLp = onePole(6500.f - 4000.f * k - 5000.f * walk, FS_HALF);
	/* what the echo is fed goes through two low-passes: hats in it fill the gaps between the hits with hiss. It is as dark
	 * or as bright as the bed is, wherever the knob stands. LICHOMAT v0.15: with the knob its two heads go further apart */
	const float k2 = k * k, cIn = onePole(2874.f * expf(1.3863f * (2.f * bed_colour() - 1.f)), FS_HALF);
	const float toL = 0.25f - 0.2f * k2, toR = 0.3f - 0.2f * k2;
	const float wow = 3.f + 9.f * k;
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
	const float dLift = (s.sendTo - s.sendGain) * n1;
	float lift = s.sendGain, send = s.send, time = s.time, hp = s.loopHp, lp = s.loopLp, dec = s.decLp, dec2 = s.decLp2;
	float peak = 0.f, d = s.loopD, upL = s.upL, upR = s.upR, e2 = 0.f, ear[N_MAX];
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
		y[1] = SMEAR(&s.loopAp, 0, x[0]);
		d = SMEAR(&s.loopAp, 1, x[1]);
		for(uint32_t j = 0; j < 2; j++)
		{
			send += dSend;
			const float in0 = in[i + 2 * j] * (lift + dLift);
			lift += 2.f * dLift;
			dec += cIn * (0.5f * (in0 + in[i + 2 * j + 1] * lift) - dec);
			dec2 += cIn * (dec - dec2);
			const float t = 0.95f * sat(1.25f * (dec2 * send * 1.2f + y[j] * fb));
			const int32_t q = (int32_t)(t * 32767.f);
			pfx_line[at] = (int16_t)q;
			any |= q;
			if(++at == LINE) at = 0;
			peak = fmaxf(peak, fabsf(t));
			/* left the dotted repeat, right the straight one, each a little in the other ear */
			const float outL = a[j] + toL * b[j], outR = 0.85f * b[j] + toR * a[j];
			const float mL = 0.5f * (upL + outL), mR = 0.5f * (upR + outR);
			e2 += mL * mL + mR * mR;
			e2 += outL * outL + outR * outR;
			ear[i + 2 * j] = upL = outL;
			ear[i + 2 * j + 1] = upR = outR;
		}
	}
	s.w = at;
	s.time = time;
	s.loopHp = hp; s.loopLp = lp; s.decLp = dec; s.decLp2 = dec2;
	s.loopD = d;
	s.sendGain = lift;
	s.send = sendTo;

	/* the repeats step back while the mix hits and swell up between the hits; the loop may grow by itself, but
	 * it stays under the mix's loud moments (s.ref) */
	const float step1 = (1.5f + 0.7f * k) * s.level * (1.f - 0.5f * clamp01(1.2f * s.env / (s.level * s.fade)));
	e2 *= 0.5f * n1 * step1 * step1;
	s.echoMs += ((e2 > s.echoMs) ? 0.02f : 0.004f) * (e2 - s.echoMs);
	const float most = (0.4f + 0.2f * k) * s.ref + 1e-6f;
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
		p[0] = w0; p[1] = w1; p[2] = w2; p[3] = w3;
		pL = l;
		pR = r;
	}
	s.upL = upL;
	s.upR = upR;
	s.wet = to;

	/* it is over when the whole line is silence: the next echo finds it clean */
	s.quiet = any ? 0 : s.quiet + n / 2;
	if((k <= 0.f) && (s.quiet >= LINE))
		pfx_echoOff();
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

	const uint8_t noDub = g_away(PERFFX_DUB);
	if(noDub && s.echoOn)
	{
		s.clear = LINE_PARTS;
		pfx_echoOff();
	}
	if(s.clear)
	{	/* a cut line, a part in each block; an echo waits for the last */
		s.clear--;
		memset(&pfx_line[s.clear * (LINE / LINE_PARTS)], 0, sizeof pfx_line / LINE_PARTS);
	}
	const float dirt0 = s.dirt;
	s.dub = noDub ? 0.f : glide(s.dub, pfx_knob[PERFFX_DUB] / 127.f);
	const float dirtG = g_gain(PERFFX_DIRT);
	s.dirt = (dirtG < 1.f) ? s.dirt * dirtG / (dirtG + 1.f / G_FADE) : glide(s.dirt, pfx_knob[PERFFX_DIRT] / 127.f);
	const uint8_t echo = !noDub && !s.clear && ((s.dub > 0.f) || s.echoOn);
	const uint8_t dirt = (dirt0 > 0.f) || (s.dirt > 0.f);

	/* the returns go where the mix is, and stay there until that output has been silent for 2 s */
	uint8_t live[2];
	live[s.pair] = pfx_any(o[s.pair], frames);
	live[s.pair ^ 1u] = (echo || dirt || !live[s.pair]) && pfx_any(o[s.pair ^ 1u], frames);
	if(!(echo || dirt || v.got))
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
	if(echo || dirt)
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
		if(echo)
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
				s.hp1 = s.hp2 = s.hp3 = s.hp4 = s.env = s.sendEnv = s.kick = s.kickMax = s.ref = s.dc = 0.f;
				s.kit = 0.f;
				s.fade = 0.01f;
				s.sendGain = s.level = 1.f;
			}
			const float hit = pfx_hear(mid, src, frames);
			pfx_echo(src, wet, frames, hit);
		}
		for(uint32_t p = 0; p < 2; p++)
		{
			const float *const w = (echo && (p == pair)) ? wet : NULL;
			if(from[p] && w) pfx_out(o[p], x[p], w, frames, g0, g1);
			else if(from[p]) pfx_out(o[p], x[p], NULL, frames, g0, g1);
			else if(w) pfx_out(o[p], NULL, w, frames, 1.f, 1.f);
		}
	}
	if(!echo)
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
