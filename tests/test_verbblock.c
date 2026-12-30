/* test_verbblock.c: LICHOMAT v0.12: the reverb's block kernels (VerbKernels.c, Reverb.c) against the
 * per-sample code they took the place of, of which this file keeps a copy
 *
 * Two reverbs get the same input and the same settings: one runs Reverb_processWet(), the other the
 * copy, in a buffer of its own. What the 14 units and the loops hold has to be the same bit for bit
 * after every block, so the loops cannot drift apart; the outputs may differ by rounding.
 *
 * Copyright (C) 2026 Tomasz Krzywicki
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * Licensed under the GNU General Public License version 3, with the additional
 * permission and terms in NOTICE.md. See LICENSE and NOTICE.md in the root of
 * the repository.
 */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "seqc_test.h"
#include "Soundengine/DSPAudio/FX/Reverb.h"
#include "Soundengine/DSPAudio/FX/atmo.h"

#define VB_RAM (REVERB_UNITS * MAX_ALLPASS_SIZE)
__fp16 REVERB_RAM[VB_RAM];		/* atmo.c's, which is not linked here */
static __fp16 vb_oldRam[VB_RAM];
static Reverb vb_new, vb_old;

/* ---- the per-sample code of v0.11, as it stood in VerbDelay.c, VerbModDelay.c, AllpassDelay.c,
 * TiltEq.c, 1PoleLp.c and Reverb.c. Do not tidy it up: it is the reference */
static float old_read(VerbDelay *d)
{
	__fp16 result = d->ramBuffer[d->readPtr];
	d->readPtr = (d->readPtr + 1) & (MAX_ALLPASS_SIZE - 1);
	return (float)result;
}

static void old_write(VerbDelay *d, float in)
{
	d->ramBuffer[d->writePtr] = (__fp16)in;
	d->writePtr = (d->writePtr + 1) & (MAX_ALLPASS_SIZE - 1);
}

static float old_process(VerbDelay *d, const float input)
{
	old_write(d, input);
	return old_read(d);
}

static float old_tap(VerbDelay *d, uint16_t idx)
{
	uint16_t r1 = d->readPtr;
	r1 = (r1 - idx) & (MAX_ALLPASS_SIZE - 1);
	__fp16 out = d->ramBuffer[r1];
	return (float)out;
}

#if !ATMO_REVERB_LEAN
static float old_tapPercent(VerbDelay *d, float percent)
{
	const uint16_t offset = percent / 100.f * d->length;
	return old_tap(d, offset);
}
#endif

static float old_allpass(AllpassDelay *d, float input)
{
	d->out = old_read(&d->delay);
	d->in = input + d->g * d->out;
	old_write(&d->delay, d->in);
	return d->out + (-d->g * d->in);
}

static float old_onePole(OnePoleFilter *filter, double input)
{
	filter->b = fmaf(filter->r, input - filter->b, filter->b);
	return filter->b;
}

static void old_calcLength(VerbModDelay *d)
{
	float scaledSize = d->length * d->roomSz;
	float filteredPos = old_onePole(&d->lp, scaledSize + d->depth * (d->modVal));
	float pos = d->writePtr - filteredPos;
	if(pos < 0) pos += MAX_DELAY_SIZE;
	uint32_t itg = pos;
	d->frac = pos - itg;
	d->readPtr = itg & (MAX_DELAY_SIZE - 1);
}

static float old_allpassMod(AllpassModDelay *d, float input)
{
	old_calcLength(&d->delay);
	uint32_t r = d->delay.readPtr;
	__fp16 result = d->delay.ramBuffer[r];
	d->delay.readPtr = (r + 1) & (MAX_DELAY_SIZE - 1);
	d->out = (float)result;
	d->in = input + d->g * d->out;
	uint32_t w = d->delay.writePtr;
	d->delay.ramBuffer[w] = (__fp16)d->in;
	d->delay.writePtr = (w + 1) & (MAX_DELAY_SIZE - 1);
	return d->out + (-d->g * d->in);
}

static float old_tilt(TiltEq *eq, float in)
{
	eq->lp_out = eq->a0 * in + eq->b1 * eq->lp_out;
	return eq->lgain * eq->lp_out + eq->hgain * (in - eq->lp_out);
}

static void old_tick(Reverb *r, float monoInput, float *wetL, float *wetR)
{
	float tmp, in, in2, out2, early = 0;
	monoInput = old_process(&r->preDelay, monoInput);
#if !ATMO_REVERB_LEAN
	old_process(&r->earlyReflectionDelay, monoInput);
	early += old_tapPercent(&r->earlyReflectionDelay, 12);
	early += old_tapPercent(&r->earlyReflectionDelay, 24) * 0.5f;
	early += old_tapPercent(&r->earlyReflectionDelay, 38) * 0.125f;
	early += old_tapPercent(&r->earlyReflectionDelay, 50) * 0.25f;
#endif
	monoInput = 0.5 * old_tilt(&r->eq, monoInput);
	in  = old_allpass(&r->inputAllpass[0], old_allpass(&r->inputAllpass[1], (monoInput)));
	in2 = old_allpass(&r->inputAllpass[2], old_allpass(&r->inputAllpass[3], (monoInput)));

	tmp = old_allpassMod(&r->apModDelay[0], (in + r->lastOut2));
	tmp = old_process(&r->delay[0], tmp);
	tmp *= r->feedback;
	tmp = old_allpass(&r->apDelay[0], (tmp));
	tmp = old_process(&r->delay[1], tmp);
	r->lastOut = old_onePole(&r->lpFeedback, tmp * r->feedback);

	tmp = old_allpassMod(&r->apModDelay[1], (in2 + r->lastOut));
	tmp = old_process(&r->delay[2], tmp);
	tmp *= r->feedback;
	tmp = old_allpass(&r->apDelay[1], (tmp));
	tmp = old_process(&r->delay[3], tmp);
	r->lastOut2 = tmp * r->feedback;

	out2  = old_tap(&r->delay[2], 266) * 0.6;
	out2 -= old_tap(&r->apDelay[1].delay, 1913) * 0.6;
	out2 += old_tap(&r->delay[3], 996) * 0.6;
	out2 -= old_tap(&r->apDelay[0].delay, 187) * 0.6;
	out2 -= old_tap(&r->delay[1], 1066) * 0.6;
	*wetL = old_tilt(&r->eqFb, fmaf(early, r->earlyVolume, out2));
#if ATMO_REVERB_LEAN
	*wetR = *wetL;
#else
	float outR;
	outR  = old_tap(&r->delay[0], 266) * 0.6f;
	outR -= old_tap(&r->apDelay[0].delay, 1913) * 0.6f;
	outR += old_tap(&r->delay[1], 996) * 0.6f;
	outR -= old_tap(&r->apDelay[1].delay, 187) * 0.6f;
	outR -= old_tap(&r->delay[3], 1066) * 0.6f;
	*wetR = old_tilt(&r->eqFbR, fmaf(early, r->earlyVolume, outR));
#endif
}

static void old_processWet(Reverb *r, const int16_t *in, float *wetL, float *wetR, uint16_t frames)
{
	SineCosine_calc(&r->lfo);
	r->apModDelay[1].delay.modVal = SineCosine_getSine(&r->lfo) * r->modDepth;
	old_calcLength(&r->apModDelay[1].delay);
	r->apModDelay[0].delay.modVal = SineCosine_getCosine(&r->lfo) * r->modDepth;
	old_calcLength(&r->apModDelay[0].delay);
	const float g = r->inGain * (0.5f / 32768.f);
	if(r->decim == 2)
	{
		float prevL = r->lastWetL;
		float prevR = r->lastWetR;
		for(uint16_t i = 0; i + 1 < frames; i += 2)
		{
			const float x = ((float)in[2*i] + (float)in[2*i+1] + (float)in[2*i+2] + (float)in[2*i+3]) * (0.5f * g);
			float l, rr;
			old_tick(r, x, &l, &rr);
			wetL[i] = 0.5f * (prevL + l);
			wetR[i] = 0.5f * (prevR + rr);
			wetL[i+1] = l;
			wetR[i+1] = rr;
			prevL = l;
			prevR = rr;
		}
		r->lastWetL = prevL;
		r->lastWetR = prevR;
	}
	else
	{
		for(uint16_t i = 0; i < frames; i++)
			old_tick(r, ((float)in[2*i] + (float)in[2*i+1]) * g, &wetL[i], &wetR[i]);
	}
}
/* ---- the end of the reference */

static volatile __fp16 *vb_oldBuffer(volatile __fp16 *b)
{
	return vb_oldRam + (b - REVERB_RAM);
}

static void vb_init(uint8_t decim)
{
	memset(REVERB_RAM, 0, sizeof REVERB_RAM);
	memset(vb_oldRam, 0, sizeof vb_oldRam);
	memset(&vb_new, 0, sizeof vb_new);
	Reverb_init(&vb_new);
	Reverb_setDecim(&vb_new, decim);
	Reverb_setDelayTime(&vb_new, 0.f);	/* as atmo.c wakes it */
	Reverb_setTone(&vb_new, 0.5f);
	vb_old = vb_new;
	Reverb *const o = &vb_old;
	for(int i = 0; i < 2; i++)
	{
		o->apDelay[i].delay.ramBuffer = vb_oldBuffer(o->apDelay[i].delay.ramBuffer);
		o->apModDelay[i].delay.ramBuffer = vb_oldBuffer(o->apModDelay[i].delay.ramBuffer);
	}
	for(int i = 0; i < 4; i++)
	{
		o->inputAllpass[i].delay.ramBuffer = vb_oldBuffer(o->inputAllpass[i].delay.ramBuffer);
		o->delay[i].ramBuffer = vb_oldBuffer(o->delay[i].ramBuffer);
	}
	o->earlyReflectionDelay.ramBuffer = vb_oldBuffer(o->earlyReflectionDelay.ramBuffer);
	o->preDelay.ramBuffer = vb_oldBuffer(o->preDelay.ramBuffer);
}

/* one setting for both */
#define VB_SET(call, ...) do { call(&vb_new, __VA_ARGS__); call(&vb_old, __VA_ARGS__); } while(0)

static uint32_t vb_seed;
static uint32_t vb_rand(void)
{
	vb_seed = vb_seed * 1664525u + 1013904223u;
	return vb_seed >> 8;
}

/* what the reverb gets: 0 loud noise, 1 hits (a decaying burst every 0.3 s, the last one at 3/4 of
 * the run), 2 one short burst at the start */
static void vb_signal(int kind, uint32_t at, uint32_t last, int16_t *in, uint32_t frames)
{
	for(uint32_t i = 0; i < frames; i++, at++)
		for(int c = 0; c < 2; c++)
		{
			const float n = (float)(int32_t)(vb_rand() & 0xffff) / 32768.f - 1.f;
			float v = 0.f;
			if(kind == 0)
				v = 0.9f * n;
			else if((kind == 1) && (at < last))
			{
				const float t = (float)(at % 13230u) / 44100.f;
				v = 0.9f * expf(-25.f * t) * (0.7f * sinf(6.2831853f * 60.f * t) + 0.3f * n);
			}
			else if((kind == 2) && (at < 4410))
				v = 0.9f * n;
			in[2 * i + c] = (int16_t)(32767.f * v);
		}
}

typedef struct
{
	uint32_t blocks;	/* run so far */
	int32_t badBlock;	/* the first block after which the units, the positions or the loops' states differ, or -1 */
	double sig, err;	/* the old output's energy and the difference's */
	double worst;		/* the largest difference of a sample */
	double worstDb;		/* the worst second's difference under its own signal, of the seconds above -90 dBFS */
	double secSig, secErr;
	uint32_t secN;
	int nonFinite;
} VbResult;

static int vb_sameDelay(const VerbDelay *a, const VerbDelay *b)
{
	return (a->readPtr == b->readPtr) && (a->writePtr == b->writePtr);
}

static int vb_same(void)
{
	const Reverb *const n = &vb_new, *const o = &vb_old;
	int same = !memcmp(REVERB_RAM, vb_oldRam, sizeof vb_oldRam);
	for(int i = 0; i < 2; i++)
		same &= vb_sameDelay(&n->apDelay[i].delay, &o->apDelay[i].delay)
			&& (n->apModDelay[i].delay.writePtr == o->apModDelay[i].delay.writePtr)
			&& (n->apModDelay[i].delay.lp.b == o->apModDelay[i].delay.lp.b);
	for(int i = 0; i < 4; i++)
		same &= vb_sameDelay(&n->inputAllpass[i].delay, &o->inputAllpass[i].delay) && vb_sameDelay(&n->delay[i], &o->delay[i]);
	same &= vb_sameDelay(&n->preDelay, &o->preDelay) && vb_sameDelay(&n->earlyReflectionDelay, &o->earlyReflectionDelay);
	return same && (n->lastOut == o->lastOut) && (n->lastOut2 == o->lastOut2)
		&& (n->lpFeedback.b == o->lpFeedback.b) && (n->eq.lp_out == o->eq.lp_out);
}

static double vb_db(double err, double sig)
{
	return 10. * log10((err + 1e-30) / (sig + 1e-30));
}

static void vb_start(VbResult *v)
{
	memset(v, 0, sizeof *v);
	v->badBlock = -1;
	v->worstDb = -300.;
}

static void vb_block(VbResult *v, const int16_t *in, uint16_t frames)
{
	float nl[OUTPUT_DMA_SIZE], nr[OUTPUT_DMA_SIZE], ol[OUTPUT_DMA_SIZE], or[OUTPUT_DMA_SIZE];
	memset(nl, 0, sizeof nl);
	memset(nr, 0, sizeof nr);
	memset(ol, 0, sizeof ol);
	memset(or, 0, sizeof or);
	Reverb_processWet(&vb_new, in, nl, nr, frames);
	old_processWet(&vb_old, in, ol, or, frames);
	if((v->badBlock < 0) && !vb_same())
		v->badBlock = (int32_t)v->blocks;
	v->blocks++;
	for(uint32_t i = 0; i < OUTPUT_DMA_SIZE; i++)	/* past the frames too: neither may write there */
	{
		const double dl = (double)nl[i] - ol[i], dr = (double)nr[i] - or[i];
		v->nonFinite += !(isfinite(nl[i]) && isfinite(nr[i]));
		v->secSig += (double)ol[i] * ol[i] + (double)or[i] * or[i];
		v->secErr += dl * dl + dr * dr;
		v->worst = fmax(v->worst, fmax(fabs(dl), fabs(dr)));
	}
	v->secN += frames;
	if(v->secN >= 44100)
	{
		if(v->secSig / (2. * v->secN) > 1e-9)
			v->worstDb = fmax(v->worstDb, vb_db(v->secErr, v->secSig));
		v->sig += v->secSig;
		v->err += v->secErr;
		v->secSig = v->secErr = 0.;
		v->secN = 0;
	}
}

static void vb_report(const char *id, const char *what, int decim, const VbResult *v)
{
	printf("%s: decim %d, %-28s %6u blocks, units %s, output difference %.1f dB under it (worst second %.1f), largest %.2g\n", id, decim, what,
			v->blocks, (v->badBlock < 0) ? "the same" : "DIFFER", vb_db(v->err, v->sig), v->worstDb, v->worst);
}

#define VB_CHECK(v) do { ASSERT_EQ((v).badBlock, -1); ASSERT_EQ((v).nonFinite, 0); \
	ASSERT_TRUE((v).sig > 1e-3); ASSERT_TRUE((v).worstDb < -120.); } while(0)

TEST(VB1_fixed_settings)
{
	/* noise and hits at both rates, at the least and the longest units, without and with modulation */
	static const float sizes[] = { 0.f, 0.37f, 1.f };
	for(int decim = 1; decim <= 2; decim++)
		for(int k = 0; k < 6; k++)
		{
			int16_t in[2 * OUTPUT_DMA_SIZE];
			char what[40];
			VbResult v;
			vb_start(&v);
			vb_init((uint8_t)decim);
			vb_seed = 1u + (uint32_t)k;
			VB_SET(Reverb_setSize, sizes[k % 3]);
			VB_SET(Reverb_setDecay, 0.8f);
			VB_SET(Reverb_setMod, (k & 1) ? 1.f : 0.f);
			VB_SET(Reverb_setTone, (float)(k * 25) / 127.f);
			VB_SET(Reverb_setDelayTime, (float)k / 5.f);
			for(uint32_t b = 0; b < 2100; b++)	/* 3 s */
			{
				vb_signal(k < 3 ? 0 : 1, b * OUTPUT_DMA_SIZE, 1575 * OUTPUT_DMA_SIZE, in, OUTPUT_DMA_SIZE);
				vb_block(&v, in, OUTPUT_DMA_SIZE);
			}
			snprintf(what, sizeof what, "%s, size %.2f", k < 3 ? "noise" : "hits", (double)sizes[k % 3]);
			vb_report("VB1", what, decim, &v);
			VB_CHECK(v);
		}
}

/* the knobs as a hand and the pages move them: any of them, at any block, a step or a jump */
static void vb_turn(void)
{
	static float at[6] = { 0.5f, 0.5f, 0.5f, 0.5f, 0.f, 0.5f };
	const uint32_t k = vb_rand() % 6u;
	const float to = (vb_rand() % 4u) ? at[k] + ((float)(vb_rand() % 9u) - 4.f) / 127.f : (float)(vb_rand() % 128u) / 127.f;
	const float x = at[k] = (to < 0.f) ? 0.f : ((to > 1.f) ? 1.f : to);
	switch(k)
	{
	case 0: VB_SET(Reverb_setSize, x); break;
	case 1: VB_SET(Reverb_setDecay, x); break;
	case 2: VB_SET(Reverb_setMod, x); break;
	case 3: VB_SET(Reverb_setTone, x); break;
	case 4: VB_SET(Reverb_setDelayTime, x); break;
	default: VB_SET(Reverb_setVariation, x); break;
	}
}

TEST(VB2_knobs_moved_while_running)
{
	for(int decim = 1; decim <= 2; decim++)
		for(int kind = 0; kind < 2; kind++)
		{
			int16_t in[2 * OUTPUT_DMA_SIZE];
			VbResult v;
			vb_start(&v);
			vb_init((uint8_t)decim);
			vb_seed = 77u + (uint32_t)kind;
			for(uint32_t b = 0; b < 7000; b++)	/* 10 s */
			{
				if(vb_rand() % 3u == 0)
					vb_turn();
				vb_signal(kind, b * OUTPUT_DMA_SIZE, ~0u, in, OUTPUT_DMA_SIZE);
				vb_block(&v, in, OUTPUT_DMA_SIZE);
			}
			vb_report("VB2", kind ? "hits, knobs moved" : "noise, knobs moved", decim, &v);
			VB_CHECK(v);
		}
}

TEST(VB3_freeze)
{
	/* frozen and unfrozen every second or so, the size and the decay moved meanwhile */
	for(int decim = 1; decim <= 2; decim++)
	{
		int16_t in[2 * OUTPUT_DMA_SIZE];
		VbResult v;
		uint8_t on = 0;
		vb_start(&v);
		vb_init((uint8_t)decim);
		vb_seed = 5;
		for(uint32_t b = 0; b < 10000; b++)
		{
			if(b % 700u == 650u)
			{
				on = !on;
				VB_SET(Reverb_setFreeze, on);
			}
			if(vb_rand() % 20u == 0)
				vb_turn();
			vb_signal(1, b * OUTPUT_DMA_SIZE, ~0u, in, OUTPUT_DMA_SIZE);
			vb_block(&v, in, OUTPUT_DMA_SIZE);
		}
		vb_report("VB3", "hits, freeze on and off", decim, &v);
		VB_CHECK(v);
	}
}

TEST(VB4_minutes_frozen)
{
	/* 2.5 minutes in the frozen loop, whose loss is 0.3 dB a minute: a difference that went round
	 * would stay and add up here. The rate and the tone change nothing of that */
	for(int decim = 1; decim <= 2; decim++)
	{
		int16_t in[2 * OUTPUT_DMA_SIZE];
		VbResult v;
		vb_start(&v);
		vb_init((uint8_t)decim);
		vb_seed = 9;
		VB_SET(Reverb_setDecay, 0.9f);
		VB_SET(Reverb_setMod, 0.6f);
		for(uint32_t b = 0; b < 103400; b++)
		{
			if(b == 200)
				VB_SET(Reverb_setFreeze, 1);
			vb_signal(2, b * OUTPUT_DMA_SIZE, 0, in, OUTPUT_DMA_SIZE);
			vb_block(&v, in, OUTPUT_DMA_SIZE);
		}
		vb_report("VB4", "a burst, frozen", decim, &v);
		VB_CHECK(v);
	}
}

TEST(VB5_block_lengths)
{
	/* any number of frames: the chunks' and the kernels' ends, and an odd frame at half rate, which
	 * both leave out */
	for(int decim = 1; decim <= 2; decim++)
	{
		int16_t in[2 * OUTPUT_DMA_SIZE];
		VbResult v;
		uint32_t at = 0;
		vb_start(&v);
		vb_init((uint8_t)decim);
		vb_seed = 21;
		VB_SET(Reverb_setMod, 1.f);
		for(uint32_t b = 0; b < 12000; b++)
		{
			const uint16_t frames = (uint16_t)(vb_rand() % (OUTPUT_DMA_SIZE + 1u));
			if(b % 50u == 0)
				vb_turn();
			vb_signal(1, at, ~0u, in, frames);
			vb_block(&v, in, frames);
			at += frames;
		}
		vb_report("VB5", "0 to 64 frames a block", decim, &v);
		VB_CHECK(v);
	}
}

TEST_MAIN()
