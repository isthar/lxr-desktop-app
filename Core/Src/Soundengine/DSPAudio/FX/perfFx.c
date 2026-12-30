/*
 * perfFx.c
 *
 * LICHOMAT v0.10: the macro effects of the PLAY screen; see perfFx.h.
 *
 * Copyright (C) 2026 Tomasz Krzywicki
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * Licensed under the GNU General Public License version 3, with the additional
 * permission and terms in NOTICE.md. See LICENSE and NOTICE.md in the root of
 * the repository.
 */
#include "Soundengine/DSPAudio/FX/djfilter.h"
#include "Soundengine/DSPAudio/FX/perfFx.h"
#include "Soundengine/DSPAudio/FX/fxsync.h"
#include "Soundengine/Sequencer/seq_core.h"	/* seqc_currentBpm() */
#include "Soundengine/config.h"	/* REAL_FS, OUTPUT_DMA_SIZE */
#include "stm32f7xx_hal.h"	/* __SSAT */
#include <math.h>
#include <string.h>

#define PI2 6.28318531f
#define FS_LOOP (REAL_FS * 0.5f)		/* the echo runs at half the rate */
#define LINE 12288u				/* 0.557 s: a dotted 1/8 from 81 BPM */
#define LINE_MAX (LINE - 128.f)			/* room for the wow */
#define SILENT 3e-5f				/* under one step of 16 bits */

static int16_t pfx_line[LINE];

typedef struct { float x1, x2, y1, y2; } Ap2;
typedef struct { Ap2 a[4], b[4]; float d; } Hilbert;
typedef struct { float lo, prevHi, sat, h1, h2; } Chan;

static volatile uint8_t pfx_knob[PERFFX_KNOBS] = { 0, PERFFX_WARP_OFF, 0, 0 };
static volatile uint8_t pfx_throwOn, pfx_dropNow;

static struct
{
	float dub, warp, voidK, dirt;		/* the knobs, smoothed per block */
	float send, wet;			/* the echo's send and return gains at the end of the last block */
	float dryG, voidWet, voidSendG, thin;
	float voidKit;				/* the kit's own reverb beside the void, as far as the void is under it */
	float ref, wetMs, echoMs;		/* the mix's, the reverb's and the echo's loudness, slow mean squares */
	uint8_t pair;				/* the output the returns go to, 0 or 2, and the blocks it may be silent */
	uint16_t pairLeft;
	float kick, kickMax, duck;		/* the bottom's peak, its loudest of the last seconds; the space's ducking */
	float driftL[2], driftR[2], drift;	/* the space's slow low-pass */
	float dirtIn, dirtOut, dirtG;		/* the dirt's before and after, and its make-up */
	float env;				/* the mix's peak, for the echo's ducking */
	float hp1, hp2, hp3, hp4;		/* the warp's low cut, then the sends' */
	float sendEnv, sendGain;		/* the sends' leveller */
	float upL, upR, warpFb;
	float time, lfo1, lfo2;
	float loopHp, loopLp, decLp;
	float osc, oscLoop;			/* the shifters' phases */
	float fling;				/* a throw's own long tail, 1 while thrown, then about 1.5 s */
	float tail;				/* the echo line's recent peak */
	uint32_t w;
	uint8_t echoOn, on;
	Chan ch[4];
	Hilbert hMix, hLoop;
} s;
static float pfx_voidIn[OUTPUT_DMA_SIZE], pfx_voidL[OUTPUT_DMA_SIZE], pfx_voidR[OUTPUT_DMA_SIZE];
static float pfx_kitGain;
static uint8_t pfx_voidGot;

/* a phase moved by less than a turn */
static inline float wrap(float p) { return (p > PI2) ? p - PI2 : (p < -PI2) ? p + PI2 : p; }

static inline float clamp01(float v) { return (v < 0.f) ? 0.f : (v > 1.f) ? 1.f : v; }

/* tanh's shape by a rational function, exactly +-1 from +-3 */
static inline float sat(float x)
{
	if(x > 3.f) return 1.f;
	if(x < -3.f) return -1.f;
	const float q = x * x;
	return x * (27.f + q) / (27.f + 9.f * q);
}

/* straight to 0.75, then bent to 1: nothing the effects add clips hard */
static inline float knee(float x)
{
	const float a = fabsf(x);
	if(a <= 0.75f) return x;
	const float y = 0.75f + 0.25f * sat((a - 0.75f) * 4.f);
	return (x < 0.f) ? -y : y;
}

static inline float onePole(float hz, float fs)
{
	const float c = PI2 * hz / fs;
	return c / (1.f + c);
}

static inline float ap2(Ap2 *p, float a, float x)
{
	const float y = a * (x + p->y2) - p->x2;
	p->x2 = p->x1; p->x1 = x;
	p->y2 = p->y1; p->y1 = y;
	return y;
}

/* two chains of allpasses, im 90 degrees ahead of re from about 20 Hz to nearly fs/2 (O. Niemitalo) */
static inline void hilbert(Hilbert *h, float x, float *re, float *im)
{
	float a = ap2(&h->a[0], 0.47940087f, x);
	a = ap2(&h->a[1], 0.87621849f, a);
	a = ap2(&h->a[2], 0.97659759f, a);
	a = ap2(&h->a[3], 0.99749926f, a);
	float b = ap2(&h->b[0], 0.16175850f, x);
	b = ap2(&h->b[1], 0.73302893f, b);
	b = ap2(&h->b[2], 0.94534970f, b);
	b = ap2(&h->b[3], 0.99059916f, b);
	*re = h->d;
	h->d = a;
	*im = b;
}

/* the line, back samples behind the write position, between two samples */
static inline float tap(float back)
{
	const uint32_t n = (uint32_t)back;
	const float f = back - (float)n;
	uint32_t i = s.w + LINE - n;
	if(i >= LINE) i -= LINE;
	const uint32_t j = i ? i - 1u : LINE - 1u;
	return ((float)pfx_line[i] * (1.f - f) + (float)pfx_line[j] * f) * (1.f / 32768.f);
}

void perfFx_set(perfFx_knob_t knob, uint8_t value)
{
	if(knob < PERFFX_KNOBS)
		pfx_knob[knob] = (value > 127) ? 127 : value;
}

void perfFx_throw(uint8_t on) { pfx_throwOn = on ? 1 : 0; }

void perfFx_drop(void)
{
	pfx_knob[PERFFX_DUB] = pfx_knob[PERFFX_VOID] = pfx_knob[PERFFX_DIRT] = 0;
	pfx_knob[PERFFX_WARP] = PERFFX_WARP_OFF;
	pfx_dropNow = 1;
}

uint8_t perfFx_voidActive(void) { return (pfx_knob[PERFFX_VOID] != 0) || (s.voidK > 0.f) || (s.voidWet > 0.f); }
uint8_t perfFx_voidStarts(void) { return (s.voidK == 0.f) && (s.voidWet == 0.f); }
const float *perfFx_voidSend(void) { return pfx_voidIn; }
float perfFx_voidBusGain(void) { return 1.f - s.voidSendG; }

void perfFx_voidReturn(const float *wetL, const float *wetR, uint32_t frames, float kitGain)
{
	pfx_kitGain = kitGain;
	memcpy(pfx_voidL, wetL, frames * sizeof(float));
	memcpy(pfx_voidR, wetR, frames * sizeof(float));
	pfx_voidGot = 1;
}

/* the dirt's drive: 4 to 28 dB over the knob, the same part of a dB with every step (at the knob's
 * start none of it is in the mix), and the level it goes back with */
static inline float pfx_drive(float k) { return expf(0.4605f + 2.763f * k); }
static inline float pfx_norm(float k) { return expf(-0.35f * (0.4605f + 2.763f * k)); }

/* the driven stage: the bottom is only rounded, above it the mix is pushed into a lopsided curve
 * (even harmonics) at twice the rate, beside the clean mix up to the end of the knob, and its
 * fizz is rolled off. 1 / drive^0.35 keeps the peaks near where they were, so what is quiet comes
 * up and what is loud gets round */
static void pfx_dirt(Chan *c, float *x, uint32_t n, float k0, float k1)
{
	/* the kick's body comes into it only near the end */
	const float cLo = onePole(130.f - 125.f * fmaxf(k1 - 0.6f, 0.f), REAL_FS), cTop = onePole(12500.f - 6500.f * k1, REAL_FS);
	const float dk = (k1 - k0) / (float)n;
	const float d0 = pfx_drive(k0), n0 = pfx_norm(k0);
	const float dd = (pfx_drive(k1) - d0) / (float)n, dn = (pfx_norm(k1) - n0) / (float)n;
	const float o0 = sat(0.35f * k0), doff = (sat(0.35f * k1) - o0) / (float)n;
	float k = k0, drive = d0, norm = n0, off = o0;
	for(uint32_t i = 0; i < n; i++)
	{
		k += dk;
		drive += dd;
		norm += dn;
		off += doff;
		const float mix = k * (1.5f - 0.5f * k);
		c->lo += cLo * (x[i] - c->lo);
		const float hi = x[i] - c->lo;
		const float mid = 0.5f * (hi + c->prevHi);
		c->prevHi = hi;
		const float bias = 0.35f * k;
		const float y = 0.5f * (sat(mid * drive + bias) + sat(hi * drive + bias)) - off;
		c->sat += cTop * (y - c->sat);
		x[i] = c->lo + k * (sat(c->lo * (1.f + 1.4f * k * k)) - c->lo) + hi + mix * (c->sat * norm - hi);
	}
}

/* the echo: n / 2 steps of the half-rate loop. in is the send's source; wetL, wetR its return */
static void pfx_echo(const float *in, float *wetL, float *wetR, uint32_t n, float shiftHz, float hit)
{
	const float k = s.dub, w = fabsf(s.warp);
	const uint8_t thrown = pfx_throwOn;
	const float bpm = seqc_currentBpm();
	const float target = fxsync_samples(FXSYNC_8D, (bpm > 20.f) ? bpm : 120.f, FS_LOOP, LINE_MAX);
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
	const float dSend = (sendTo - s.send) / (float)(n / 2);
	const float cHp = onePole(170.f + 530.f * walk, FS_LOOP), cLp = onePole(6500.f - 4000.f * k - 5000.f * walk, FS_LOOP);
	const float wow = 3.f + 9.f * k + 42.f * w;
	/* the slow LFO and the flutter, stepped per block and drawn as lines */
	const float l0 = sinf(s.lfo1), f0 = sinf(s.lfo2);
	s.lfo1 += PI2 * 0.31f * (float)n / REAL_FS;
	s.lfo2 += PI2 * 4.7f * (float)n / REAL_FS;
	if(s.lfo1 > PI2) s.lfo1 -= PI2;
	if(s.lfo2 > PI2) s.lfo2 -= PI2;
	const float dl = (sinf(s.lfo1) - l0) * 2.f / (float)n, df = (sinf(s.lfo2) - f0) * 2.f / (float)n;
	float l = l0, f = f0;
	const float step = PI2 * shiftHz / FS_LOOP;
	const float rc = cosf(step), rs = sinf(step);
	float oc = cosf(s.oscLoop), os = sinf(s.oscLoop);
	s.oscLoop = wrap(s.oscLoop + step * (float)(n / 2));
	float peak = 0.f;
	for(uint32_t i = 0; i + 1 < n; i += 2)
	{
		l += dl;
		f += df;
		s.send += dSend;
		/* a new tempo bends the pitch, as a tape machine's motor does */
		s.time += (target - s.time) * 0.0004f;
		const float bend = wow * (l + 0.12f * f) + wow + 2.f;
		const float a = tap(fminf(s.time - 1.f + bend, (float)(LINE - 2)));
		const float b = tap(s.time * (2.f / 3.f) + wow + 2.f - wow * l);
		/* the loop: low cut, high cut, shift, dirt */
		s.loopHp += cHp * (a - s.loopHp);
		s.loopLp += cLp * ((a - s.loopHp) - s.loopLp);
		float re, im, loop;
		hilbert(&s.hLoop, s.loopLp, &re, &im);
		loop = re * oc + im * os;
		const float t = oc * rc - os * rs;
		os = oc * rs + os * rc;
		oc = t;
		s.decLp += 0.6f * (0.5f * (in[i] + in[i + 1]) - s.decLp);
		const float y = 0.95f * sat(1.25f * (s.decLp * s.send * 1.1f + loop * fb));
		pfx_line[s.w] = (int16_t)(y * 32767.f);
		if(++s.w == LINE) s.w = 0;
		const float m = fabsf(y);
		if(m > peak) peak = m;
		/* left the dotted repeat, right the straight one, each a little in the other ear */
		const float outL = a + 0.25f * b, outR = 0.85f * b + 0.3f * a;
		wetL[i] = 0.5f * (s.upL + outL);
		wetR[i] = 0.5f * (s.upR + outR);
		wetL[i + 1] = s.upL = outL;
		wetR[i + 1] = s.upR = outR;
	}
	s.send = sendTo;
	/* the line holds more than half a second: it is over when nothing went in for longer */
	s.tail = (peak > s.tail) ? peak : s.tail * 0.985f;
	if((k <= 0.f) && !thrown && (s.tail < SILENT))
	{
		memset(pfx_line, 0, sizeof pfx_line);
		memset(&s.hLoop, 0, sizeof s.hLoop);
		s.loopHp = s.loopLp = s.decLp = s.upL = s.upR = 0.f;
		s.echoOn = 0;
		s.fling = 0.f;
	}
}

/* the endless phaser: the shifted mix against the mix, with a little of its own output back in */
static void pfx_warp(const float *in, float *wetL, float *wetR, uint32_t n, float w0, float w1)
{
	const float w = fabsf(w1);
	const float hz = ((w1 < 0.f) ? -0.12f : 0.12f) * expf(7.4f * w);
	const float step = PI2 * hz / REAL_FS;
	const float rc = cosf(step), rs = sinf(step);
	float oc = cosf(s.osc), os = sinf(s.osc);
	s.osc = wrap(s.osc + step * (float)n);
	const float g0 = clamp01(5.f * fabsf(w0)), g1 = clamp01(5.f * w);
	const float dg = (g1 - g0) / (float)n;
	float g = g0;
	for(uint32_t i = 0; i < n; i++)
	{
		float re, im;
		g += dg;
		hilbert(&s.hMix, in[i] + 0.5f * g * s.warpFb, &re, &im);
		const float l = re * oc + im * os, r = im * oc - re * os;
		const float t = oc * rc - os * rs;
		os = oc * rs + os * rc;
		oc = t;
		s.warpFb = l;
		wetL[i] = l * g;
		wetR[i] = r * g;
	}
}

/* a knob's way to its place: about 15 ms, and all the way */
static float glide(float now, float to)
{
	const float d = to - now;
	return (fabsf(d) < 0.002f) ? to : now + 0.1f * d;
}

static void pfx_cut(void)
{
	const float time = s.time;
	const uint8_t pair = s.pair;
	const uint16_t pairLeft = s.pairLeft;
	memset(&s, 0, sizeof s);
	s.time = time;
	s.pair = pair;
	s.pairLeft = pairLeft;
	s.dryG = s.sendGain = s.dirtG = 1.f;
	memset(pfx_line, 0, sizeof pfx_line);
	memset(pfx_voidIn, 0, sizeof pfx_voidIn);
}

void perfFx_process(int16_t *out1, int16_t *out2, uint32_t frames)
{
	/* a cut: this block still has the effects and goes over to the mix itself in its first half */
	const uint8_t cutNow = pfx_dropNow && s.on;
	if(pfx_dropNow && !s.on)
		pfx_cut();
	pfx_dropNow = 0;
	const float dub = pfx_knob[PERFFX_DUB] / 127.f, dirt = pfx_knob[PERFFX_DIRT] / 127.f;
	const float voidTo = pfx_knob[PERFFX_VOID] / 127.f;
	const float warpTo = clamp01(((float)pfx_knob[PERFFX_WARP] - 1.f) / 126.f) * 2.f - 1.f;
	const uint8_t used = (dub > 0.f) || (dirt > 0.f) || (voidTo > 0.f) || (warpTo != 0.f) || pfx_throwOn;
	if(!used && !s.on)
	{	/* bit for bit; only which output the mix is on, for the returns to come */
		int32_t any[2] = { 0, 0 };
		for(uint32_t i = 0; i < 2u * frames; i++)
		{
			any[0] |= out1[i];
			any[1] |= out2[i];
		}
		if(!any[s.pair >> 1] && any[(s.pair >> 1) ^ 1u])
			s.pair ^= 2u;
		pfx_voidGot = 0;
		return;
	}
	if(!s.on)
	{
		pfx_cut();
		s.on = 1;
	}
	if(frames > OUTPUT_DMA_SIZE)
		frames = OUTPUT_DMA_SIZE;
	const float dirt0 = s.dirt, warp0 = s.warp, void0 = s.voidK;
	s.dub = glide(s.dub, dub);
	s.dirt = glide(s.dirt, dirt);
	s.warp = glide(s.warp, warpTo);
	s.voidK = glide(s.voidK, voidTo);
	const float n1 = 1.f / (float)frames;

	float x[4][OUTPUT_DMA_SIZE], mid[OUTPUT_DMA_SIZE], src[OUTPUT_DMA_SIZE], wetL[OUTPUT_DMA_SIZE], wetR[OUTPUT_DMA_SIZE];
	float kitL[OUTPUT_DMA_SIZE], kitR[OUTPUT_DMA_SIZE];	/* the kit's own reverb beside the void */
	int16_t *const o[4] = { out1, out1 + 1, out2, out2 + 1 };
	const uint8_t dirty = (dirt0 > 0.f) || (s.dirt > 0.f);
	float before = 0.f, after = 0.f;
	uint8_t live = 0;	/* the channels that carry something */
	for(uint32_t c = 0; c < 4; c++)
	{
		int32_t any = 0;
		for(uint32_t i = 0; i < frames; i++)
		{
			any |= o[c][2 * i];
			x[c][i] = (float)o[c][2 * i] * (1.f / 32768.f);
		}
		if(any || (fabsf(s.ch[c].lo) > SILENT))
			live |= (uint8_t)(1u << c);
		if((live & (1u << c)) && dirty)
		{
			for(uint32_t i = 0; i < frames; i++)
				before += x[c][i] * x[c][i];
			pfx_dirt(&s.ch[c], x[c], frames, dirt0, s.dirt);
			for(uint32_t i = 0; i < frames; i++)
				after += x[c][i] * x[c][i];
		}
	}
	if(dirty)
	{	/* as loud as it came in: the knob changes the sound, hardly the level */
		s.dirtIn += 0.008f * (before - s.dirtIn);
		s.dirtOut += 0.008f * (after - s.dirtOut);
		float to = sqrtf((s.dirtIn + 1e-4f) / (s.dirtOut + 1e-4f));
		to = ((to > 1.2f) ? 1.2f : (to < 0.2f) ? 0.2f : to) * (1.f + 0.15f * s.dirt * s.dirt);	/* a wall is 1.2 dB taller */
		to = 1.f + (to - 1.f) * clamp01(8.f * s.dirt);	/* and at 0 it is the mix itself, however fast the knob */
		const float d = (to - s.dirtG) * n1;
		for(uint32_t c = 0; c < 4; c++)
			for(uint32_t i = 0; (live & (1u << c)) && (i < frames); i++)
				x[c][i] *= s.dirtG + d * (float)(i + 1);
		s.dirtG = to;
	}
	else
	{
		s.dirtIn = s.dirtOut = 0.f;
		s.dirtG = 1.f;
	}

	/* what the echo, the warp and the void hear: the mix in the middle without the kick's body */
	const float cHp = onePole(150.f, REAL_FS), cSend = onePole(240.f, REAL_FS);
	float peak = 0.f, srcPeak = 0.f, ms = 0.f, low = 0.f;
	for(uint32_t i = 0; i < frames; i++)
	{
		const float m = 0.5f * (x[0][i] + x[1][i] + x[2][i] + x[3][i]);
		if(fabsf(m) > peak) peak = fabsf(m);
		ms += m * m;
		s.hp1 += cHp * (m - s.hp1);
		if(fabsf(s.hp1) > low) low = fabsf(s.hp1);
		const float h = m - s.hp1;
		s.hp2 += cHp * (h - s.hp2);
		mid[i] = h - s.hp2;
		/* the sends start higher, so a kick does not fill the tape */
		s.hp3 += cSend * (mid[i] - s.hp3);
		const float u = mid[i] - s.hp3;
		s.hp4 += cSend * (u - s.hp4);
		src[i] = u - s.hp4;
		if(fabsf(src[i]) > srcPeak) srcPeak = fabsf(src[i]);
	}
	/* levelled: a quiet hat reaches the echo as loud as a stab, whatever the kit; silence is not raised */
	s.sendEnv = (srcPeak > s.sendEnv) ? srcPeak : s.sendEnv * 0.994f;
	const float lift = fminf(0.55f / (s.sendEnv + 0.03f), 9.f), dLift = (lift - s.sendGain) * n1;
	for(uint32_t i = 0; i < frames; i++)
	{
		s.sendGain += dLift;
		src[i] *= s.sendGain;
	}
	s.env = (peak > s.env) ? peak : s.env * 0.985f;
	/* the kick, from the bottom alone and against its own loudest: hats do not duck the space */
	s.kick = (low > s.kick) ? low : s.kick * 0.96f;
	s.kickMax = fmaxf(fmaxf(low, s.kickMax * 0.9998f), 0.02f);
	const float hit = clamp01(1.25f * s.kick / s.kickMax);
	ms *= n1;
	/* follows a softer mix in seconds, but holds when the mix is taken away: the echo and the space play on alone */
	s.ref += ((ms > s.ref) ? 0.01f : (ms > 0.01f * s.ref) ? 0.0006f : 0.00003f) * (ms - s.ref);

	/* the returns go where the mix is, and stay there until that output has been silent for 2 s */
	if(live & (3u << s.pair))
		s.pairLeft = 1400;
	else if(s.pairLeft > 0)
		s.pairLeft--;
	else if(live)
		s.pair ^= 2u;
	const uint32_t pair = s.pair;
	memset(wetL, 0, sizeof wetL);
	memset(wetR, 0, sizeof wetR);
	if((warp0 != 0.f) || (s.warp != 0.f))
	{
		pfx_warp(mid, wetL, wetR, frames, warp0, s.warp);
		/* the further from the centre, the more the shifted mix takes the mix's place */
		const float c0 = 0.75f * clamp01(2.f * fabsf(warp0) - 0.6f), c1 = 0.75f * clamp01(2.f * fabsf(s.warp) - 0.6f);
		for(uint32_t i = 0; i < frames; i++)
		{
			const float g = (c0 + (c1 - c0) * (float)(i + 1) * n1) * mid[i];
			wetL[i] = 0.8f * wetL[i] - g;
			wetR[i] = 0.8f * wetR[i] - g;
		}
	}
	else
	{
		memset(&s.hMix, 0, sizeof s.hMix);
		s.warpFb = 0.f;
	}

	if((s.dub > 0.f) || pfx_throwOn || s.echoOn)
	{
		float eL[OUTPUT_DMA_SIZE], eR[OUTPUT_DMA_SIZE];
		pfx_echo(src, eL, eR, frames, 45.f * s.warp * fabsf(s.warp), hit);
		/* the repeats step back while the mix hits and swell up between the hits */
		const float to = 1.5f * (1.f - 0.5f * clamp01(1.2f * s.env)) * (1.f + 0.7f * s.fling);
		/* the loop may grow by itself, but it stays under the mix's loud moments (s.ref); a throw may come out */
		float e2 = 0.f;
		for(uint32_t i = 0; i < frames; i++)
			e2 += eL[i] * eL[i] + eR[i] * eR[i];
		e2 *= 0.5f * n1 * to * to;
		s.echoMs += ((e2 > s.echoMs) ? 0.02f : 0.004f) * (e2 - s.echoMs);
		const float most = (0.4f + 0.6f * s.fling) * s.ref + 1e-6f;
		const float hold = (s.echoMs > most) ? sqrtf(most / s.echoMs) : 1.f;
		const float d = (to * hold - s.wet) * n1;
		for(uint32_t i = 0; i < frames; i++)
		{
			s.wet += d;
			wetL[i] += eL[i] * s.wet;
			wetR[i] += eR[i] * s.wet;
		}
		s.wet = to * hold;
	}

	/* void: first a room behind the mix that stays whole, from 3/4 of the knob the ground goes. How loud the space is
	 * hangs on the knob and the mix's own loudness, not on the kit or on how long the tail has grown */
	const float sendTo = clamp01(2.2f * s.voidK);
	const float gone = clamp01(12.5f * s.voidK - 11.5f);	/* the fader closes in the last 8 % */
	const float dryTo = 1.f - gone * gone * (3.f - 2.f * gone);
	float space = 0.f;
	if(pfx_voidGot)
	{	/* the space drifts: a slow low-pass, one round in 8 bars, the ears a quarter of it apart */
		memcpy(kitL, pfx_voidL, frames * sizeof(float));
		memcpy(kitR, pfx_voidR, frames * sizeof(float));
		const float beat = seqc_currentBpm();
		s.drift = wrap(s.drift + PI2 * (float)frames / REAL_FS * ((beat > 20.f) ? beat : 120.f) / (60.f * 32.f));
		const float wide = clamp01(2.f * s.voidK - 0.2f), mid0 = 9.4f - 1.3f * wide;	/* ln Hz: 12 k down to 3.3 k */
		const float fl = onePole(expf(mid0 + 0.69f * wide * sinf(s.drift)), REAL_FS);
		const float fr = onePole(expf(mid0 + 0.69f * wide * cosf(s.drift)), REAL_FS);
		for(uint32_t i = 0; i < frames; i++)
		{
			s.driftL[0] += fl * (pfx_voidL[i] - s.driftL[0]);
			s.driftL[1] += fl * (s.driftL[0] - s.driftL[1]);
			s.driftR[0] += fr * (pfx_voidR[i] - s.driftR[0]);
			s.driftR[1] += fr * (s.driftR[0] - s.driftR[1]);
			pfx_voidL[i] = s.driftL[1];
			pfx_voidR[i] = s.driftR[1];
			space += s.driftL[1] * s.driftL[1] + s.driftR[1] * s.driftR[1];
		}
		space *= 0.5f * n1;
	}
	/* before the ducking -23 dB under the mix at the first step, 0.27 dB more with each up to 3/4, then
	 * less */
	const float level = expf(-2.65f + 3.99f * fminf(s.voidK, 0.75f) + 0.92f * fmaxf(s.voidK - 0.75f, 0.f)) * sqrtf(s.ref);
	const float loud = level / sqrtf(s.wetMs + 1e-7f);
	/* and the first hit into an empty space, where that gain has grown, is no louder than that from its first block */
	const float top = level / sqrtf(space + 1e-7f);
	if((s.voidK > 0.f) && (s.voidWet > top))
		s.voidWet = top;
	/* it breathes in: the kick pushes the space down and it swells up into the next one, slower and
	 * deeper the further the knob; that goes on when the kick itself has gone under */
	const float back = 1.f - expf(-1.f / (6.f + 24.f * s.voidK * s.voidK));
	s.duck = (hit > s.duck) ? hit : s.duck + back * (hit - s.duck);
	const float depth = (s.voidK < 0.6f) ? 0.4f + 0.65f * s.voidK : 0.79f - 0.4f * (s.voidK - 0.6f);
	const float aim = fminf(loud, 8.f) * (1.f - depth * s.duck);
	const float down = s.voidWet * 0.985f;	/* back at 0 the space closes in half a second */
	const float wetTo = (s.voidK > 0.f) ? fminf(s.voidWet + 0.3f * (aim - s.voidWet), top) : ((down > 0.002f) ? down : 0.f);
	/* the kit's own reverb goes on as far as the void does not cover it: through the DJ filter, as in the mix */
	const float kitTo = pfx_voidGot ? fmaxf(pfx_kitGain - wetTo, 0.f) : 0.f;
	if(pfx_voidGot && ((s.voidKit > 0.f) || (kitTo > 0.f)))
		djFilter_kit(kitL, kitR, frames, s.voidKit == 0.f);
	if((void0 > 0.f) || (s.voidK > 0.f) || pfx_voidGot)
	{
		const float cut = onePole(30.f * expf(3.77f * clamp01(4.5f * s.voidK - 3.375f)), REAL_FS);
		const float dd = (dryTo - s.dryG) * n1, ds = (sendTo - s.voidSendG) * n1, dw = (wetTo - s.voidWet) * n1;
		const float dk = (kitTo - s.voidKit) * n1;
		const float thinTo = clamp01(8.f * s.voidK - 5.6f), dt = (thinTo - s.thin) * n1;	/* from 70 to 82 % */
		for(uint32_t i = 0; i < frames; i++)
		{
			s.voidSendG += ds;
			pfx_voidIn[i] = 26000.f * sat(s.voidSendG * (0.8f * src[i] + 0.5f * (wetL[i] + wetR[i])));
		}
		for(uint32_t c = 0; c < 4; c++)
		{
			if(!(live & (1u << c)))
				continue;
			Chan *h = &s.ch[c];
			float g = s.dryG, thin = s.thin;
			for(uint32_t i = 0; i < frames; i++)
			{
				g += dd;
				h->h1 += cut * (x[c][i] - h->h1);
				const float v = x[c][i] - h->h1;
				h->h2 += cut * (v - h->h2);
				thin += dt;
				x[c][i] = g * (x[c][i] + thin * (v - h->h2 - x[c][i]));
			}
		}
		float dry = s.dryG;
		for(uint32_t i = 0; i < frames; i++)
		{
			dry += dd;
			s.voidWet += dw;
			s.voidKit += dk;
			wetL[i] *= 0.3f + 0.7f * dry;
			wetR[i] *= 0.3f + 0.7f * dry;
			if(pfx_voidGot)
			{
				wetL[i] += s.voidWet * pfx_voidL[i] + s.voidKit * kitL[i];
				wetR[i] += s.voidWet * pfx_voidR[i] + s.voidKit * kitR[i];
			}
		}
		s.wetMs += ((space > s.wetMs) ? 0.4f : 0.0025f) * (space - s.wetMs);
		s.dryG = dryTo;
		s.thin = thinTo;
		s.voidSendG = sendTo;
		s.voidWet = wetTo;
		s.voidKit = kitTo;
	}
	const uint8_t kitNow = pfx_voidGot;
	/* the void is over: from the next block on atmo_process() has the kit's reverb in the bus again */
	const uint8_t kitBack = kitNow && (cutNow || ((s.voidK <= 0.f) && (s.voidWet <= 0.f) && (voidTo <= 0.f)));
	if(kitBack)
	{
		djFilter_kitEnd(pair, pfx_kitGain);
		s.voidKit = 0.f;
	}
	pfx_voidGot = 0;

	for(uint32_t c = 0; c < 4; c++)
	{
		const uint8_t back = (c & 2u) == pair;
		if(!back && !(live & (1u << c)))
			continue;
		const float *w = (c & 1u) ? wetR : wetL;
		if(cutNow)
		{	/* 0.7 ms from the effects to the mix itself and the kit's reverb */
			const float *k = (c & 1u) ? kitR : kitL;
			for(uint32_t i = 0; i < frames; i++)
			{
				const float g = fmaxf(1.f - (float)(i + 1u) * (1.f / 32.f), 0.f);
				const float fx = knee(back ? x[c][i] + w[i] : x[c][i]);
				const float mix = (float)o[c][2 * i] * (1.f / 32768.f) + ((back && kitNow) ? pfx_kitGain * k[i] : 0.f);
				o[c][2 * i] = (int16_t)__SSAT((int32_t)((mix + g * (fx - mix)) * 32768.f), 16);
			}
			continue;
		}
		for(uint32_t i = 0; i < frames; i++)
			o[c][2 * i] = (int16_t)__SSAT((int32_t)(knee(back ? x[c][i] + w[i] : x[c][i]) * 32767.f), 16);
	}

	if(cutNow)
		pfx_cut();
	else if(!used && !s.echoOn && (s.dub == 0.f) && (s.dirt == 0.f) && (s.warp == 0.f) && (s.voidK == 0.f) && (s.voidWet == 0.f))
		s.on = 0;
}
