/*
 * Reverb.c
 *
 *  Created on: 31.08.2020
 *      Author: julian
 *
 * Copyright (C) 2012-2026 Erica Synths
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * This file is part of the LXR firmware. It is licensed under the GNU General
 * Public License version 3, with the additional permission and terms in
 * NOTICE.md. See LICENSE and NOTICE.md in the root of the repository.
 */


#include "Soundengine/DSPAudio/FX/Reverb.h"
#include "Soundengine/DSPAudio/FX/FxRamBuffer.h"
#include "Soundengine/DSPAudio/FX/atmo.h"	//LICHOMAT v0.4: ATMO_REVERB_LEAN (plan D41)
#include "Soundengine/DSPAudio/FX/VerbTools/VerbKernels.h"	//LICHOMAT v0.12: the block kernels
#include <math.h>
#include <string.h>

//LICHOMAT v0.4: the modulated allpasses' position smoothing and depth in samples (plan D36)
#define REVERB_MOD_SMOOTH_HZ	10.f
#define REVERB_MOD_DEPTH		32.f
//LICHOMAT v0.4: freeze: the loop's loss in dB per minute, the LFO and its least depth (plan D36, A8)
#define REVERB_FREEZE_DB_PER_MIN	0.3f
#define REVERB_FREEZE_LFO_HZ	0.15f
#define REVERB_FREEZE_MOD		0.3f
//LICHOMAT v0.4: the tone knob (tracker Q31): the corners of the output filter at tone 0, 63, 65 and
//127, and the loop damping's coefficient at tone 0, 64 (fw 1.7's 64/127) and 127
#define REVERB_TONE_LP_HZ		1500.f
#define REVERB_TONE_LP_TOP_HZ	18000.f
#define REVERB_TONE_HP_BOT_HZ	20.f
#define REVERB_TONE_HP_HZ		400.f
#define REVERB_TONE_DAMP_DARK	0.25f
#define REVERB_TONE_DAMP_MID	(64.f / 127.f)
#define REVERB_TONE_DAMP_BRIGHT	0.85f
#define REVERB_TONE_NONE		255
//LICHOMAT v0.15: held further than this nothing moves in the loop
#define REVERB_STILL			0.8f
#define REVERB_STEP			0.15f	//of a sample
//LICHOMAT E7.7: the DC blocker of the input, and of the outputs at tone 64: a one-pole high-pass, Hz
#define REVERB_DC_HZ			5.f



void Reverb_init(Reverb *r)
{

	TiltEq_init(&r->eq);
	TiltEq_init(&r->eqFb);
	TiltEq_init(&r->eqFbR);	//LICHOMAT v0.4: the right output (plan D36)
	r->inGain = 1.f;
	r->size = 1.f;
	r->decay = 0.5f;
	r->mod = 0.f;
	r->decim = 1;
	r->lastWetL = r->lastWetR = 0.f;
	r->frozen = 0;	//LICHOMAT v0.4: freeze (plan A8)
	r->damp = 0.5f;
	r->modDepth = 0.f;
	r->tone = REVERB_TONE_NONE;	//LICHOMAT v0.4: tracker Q31

	SineCosine_init(&r->lfo);
	r->reverbBufferSram = REVERB_RAM;	//LICHOMAT v0.4: own buffer (plan D31)

	r->earlyVolume = 1.0f;
	r->fine = 0;
	r->hold = 0.f;


	setOnePoleCoef(&r->lpFeedback, 0.5f);
	setOnePoleCoef(&r->lpImpulse, 0.5f);

		//feedbackShaper.setShape(0.7f);
	r->lastOut = r->lastOut2 = 0;
	SineCosine_setFreq(&r->lfo, 1.31f);
	/*
	AllpassDelay apDelay[2];
		AllpassModDelay apModDelay[2];
		*/
#if SPIN_SEMI
		for(int i=0;i<4;i++)
		{
			AllpassDelay_init(&r->apDelay[i][0]);
			AllpassDelay_init(&r->apDelay[i][1]);
			AllpassDelay_setBuffer(&r->apDelay[i][0], &r->reverbBufferSram[i*2*(MAX_ALLPASS_SIZE)]);
			AllpassDelay_setBuffer(&r->apDelay[i][1], &r->reverbBufferSram[(i*2+1)*(MAX_ALLPASS_SIZE)]);
			//apDelay[i][0].setBuffer(&reverbBufferSram[i*2*(MAX_ALLPASS_SIZE)]);
			//apDelay[i][1].setBuffer(&reverbBufferSram[(i*2+1)*(MAX_ALLPASS_SIZE)]);
		}

		// 8 * MAX_ALLPASS_SIZE occupied

		for(int i=0;i<4;i++)
		{
			AllpassDelay_init(&r->inputAllpass[i]);
			//TODO could have way less memory -> max delay is 379 samples
			//inputAllpass[i].setBuffer(&reverbBufferSram[8*MAX_ALLPASS_SIZE + i*(MAX_ALLPASS_SIZE)]);
			AllpassDelay_setBuffer(&r->inputAllpass[i], &r->reverbBufferSram[8*MAX_ALLPASS_SIZE + i*(MAX_ALLPASS_SIZE)]);

		}
#else
		for(int i=0;i<2;i++)
		{
			AllpassDelay_init(&r->apDelay[i]);
			AllpassModDelay_init(&r->apModDelay[i]);

			AllpassDelay_setBuffer(&r->apDelay[i], &r->reverbBufferSram[i*2*(MAX_ALLPASS_SIZE)]);
			AllpassModDelay_setBuffer(&r->apModDelay[i], &r->reverbBufferSram[(i*2+1)*(MAX_ALLPASS_SIZE)]);
		}

		// 4 * MAX_ALLPASS_SIZE occupied

		for(int i=0;i<4;i++)
		{
			AllpassDelay_init(&r->inputAllpass[i]);
			//TODO could have way less memory -> max delay is 379 samples
			//inputAllpass[i].setBuffer(&reverbBufferSram[8*MAX_ALLPASS_SIZE + i*(MAX_ALLPASS_SIZE)]);
			AllpassDelay_setBuffer(&r->inputAllpass[i], &r->reverbBufferSram[4*MAX_ALLPASS_SIZE + i*(MAX_ALLPASS_SIZE)]);

		}
#endif


#if SPIN_SEMI
		// 12 * MAX_ALLPASS_SIZE occupied
		for(int i=0;i<2;i++)
		{
			VerbDelay_init(&r->delay[i]);
			VerbDelay_setBuffer(&r->delay[i], &r->reverbBufferSram[12 * MAX_ALLPASS_SIZE + i*MAX_DELAY_SIZE]);
			//delay[i].setBuffer(&reverbBufferSram[12 * MAX_ALLPASS_SIZE + i*MAX_DELAY_SIZE]);
		}
		for(int i=0;i<2;i++)
		{
			VerbModDelay_init(&r->modDelay[i]);
			//modDelay[i].setBuffer(&reverbBufferSram[14 * MAX_ALLPASS_SIZE + i*MAX_DELAY_SIZE]);
			VerbModDelay_setBuffer(&r->modDelay[i], &r->reverbBufferSram[14 * MAX_ALLPASS_SIZE + i*MAX_DELAY_SIZE]);
		}

		VerbDelay_setBuffer(&r->earlyReflectionDelay, &r->reverbBufferSram[16 * MAX_ALLPASS_SIZE]);
#else
		// 8 * MAX_ALLPASS_SIZE occupied
		for(int i=0;i<4;i++)
		{
			VerbDelay_init(&r->delay[i]);
			VerbDelay_setBuffer(&r->delay[i], &r->reverbBufferSram[8 * MAX_ALLPASS_SIZE + i*MAX_DELAY_SIZE]);
			//delay[i].setBuffer(&reverbBufferSram[12 * MAX_ALLPASS_SIZE + i*MAX_DELAY_SIZE]);
		}



		VerbDelay_init(&r->earlyReflectionDelay);
		VerbDelay_setBuffer(&r->earlyReflectionDelay, &r->reverbBufferSram[12 * MAX_ALLPASS_SIZE]);

		VerbDelay_init(&r->preDelay);
		VerbDelay_setBuffer(&r->preDelay, &r->reverbBufferSram[13 * MAX_ALLPASS_SIZE]);
#endif



		VerbDelay_setLength(&r->earlyReflectionDelay , 2000);
		//44 samples = 1ms, 2030 = 46ms
		VerbDelay_setLength(&r->preDelay, 2031);


		AllpassDelay_setDelay(&r->inputAllpass[0], 142);
		AllpassDelay_setDelay(&r->inputAllpass[1], 107);
		AllpassDelay_setDelay(&r->inputAllpass[2], REVERB_INPUT_MOST);
		AllpassDelay_setDelay(&r->inputAllpass[3], 277);

		VerbDelay_setLength(&r->delay[0], 2047);
		VerbDelay_setLength(&r->delay[1], 1913); //todo wieso habe ich nur halbe buffer size? größer 4096 geht nicht
	//	delay[1].setLength(3090);

#if SPIN_SEMI
		VerbModDelay_setLength(&r->modDelay[0], 2047);
		VerbModDelay_setLength(&r->modDelay[1], 1999);

		AllpassDelay_setDelay(&r->apDelay[0][0], 672);
		AllpassDelay_setDelay(&r->apDelay[0][1], 757);

		AllpassDelay_setDelay(&r->apDelay[1][0], 1800);
		AllpassDelay_setDelay(&r->apDelay[1][1], 743);

		AllpassDelay_setDelay(&r->apDelay[2][0], 908);
		AllpassDelay_setDelay(&r->apDelay[2][1], 523);

		AllpassDelay_setDelay(&r->apDelay[3][0], 2039);
		AllpassDelay_setDelay(&r->apDelay[3][1], 877);

		VerbModDelay_setModDepth(&r->modDelay[0], 170);
		VerbModDelay_setModDepth(&r->modDelay[1], 170);

/*
		for(int i=0;i<4;i++)
		{
				AllpassDelay_setCoefficient(&r->apDelay[i][0], INITIAL_ALLPASS_COFF);
				AllpassDelay_setCoefficient(&r->apDelay[i][1], INITIAL_ALLPASS_COFF);
		}

		*/

		AllpassDelay_setCoefficient(&r->apDelay[i][0], 0.7);
		AllpassDelay_setCoefficient(&r->apDelay[i][1], 0.7);

		AllpassDelay_setCoefficient(&r->apDelay[i][0], 0.7);
		AllpassDelay_setCoefficient(&r->apDelay[i][1], 0.7);

		AllpassDelay_setCoefficient(&r->apDelay[i][0], 0.5);
		AllpassDelay_setCoefficient(&r->apDelay[i][1], 0.5);

		AllpassDelay_setCoefficient(&r->apDelay[i][0], 0.5);
		AllpassDelay_setCoefficient(&r->apDelay[i][1], 0.5);
	    //AllpassDelay_setCoefficient(&r->apDelay[2][1], -INITIAL_ALLPASS_COFF);
#else
		VerbDelay_setLength(&r->delay[2], 1720);
		VerbDelay_setLength(&r->delay[3], 1163); //todo wieso habe ich nur halbe buffer size? größer 4096 geht nicht

		AllpassDelay_setDelay(&r->apDelay[0], 1800);
		AllpassDelay_setDelay(&r->apDelay[1], 2039);

		AllpassModDelay_setDelay(&r->apModDelay[0], 672);
		AllpassModDelay_setDelay(&r->apModDelay[1], 908);

		for(int i=0;i<2;i++)
		{
			//LICHOMAT v0.4: VerbModDelay_init()'s setOnePoleFreq(0.00013) smooths the read position with
			//a time constant of about 20 minutes, so the unit starts near 0 samples and neither the size
			//nor the LFO reaches it. 10 Hz here (16 ms, 32 ms at half rate), from the unit's length, and a
			//depth: the LFO's amplitude is 0.5, so +-16 samples at modulation 127 (plan D36)
			setOnePoleFreq(&r->apModDelay[i].delay.lp, REVERB_MOD_SMOOTH_HZ);
			setOnePoleValue(&r->apModDelay[i].delay.lp, VerbModDelay_getLength(&r->apModDelay[i].delay));
			AllpassModDelay_setModDepth(&r->apModDelay[i], REVERB_MOD_DEPTH);
		}
#endif
	Reverb_setDecay(r, r->decay);	//LICHOMAT v0.4: a feedback from the start (plan D36)

	    AllpassDelay_setCoefficient(&r->inputAllpass[0], 0.75);
	    AllpassDelay_setCoefficient(&r->inputAllpass[1], 0.75);
	    AllpassDelay_setCoefficient(&r->inputAllpass[2], 0.625);
	    AllpassDelay_setCoefficient(&r->inputAllpass[3], 0.625);

}




//LICHOMAT v0.12: the reverb's core over n ticks, n up to REVERB_CHUNK: fw 1.7's per-sample body, with
//the right output of the mirrored taps (plan D36), unit by unit instead of sample by sample. The two
//loops feed each other through delay[3], which is never shorter than a chunk (1163 x 0.4), so its
//output for the whole chunk is there before the chunk starts; so is the predelay's (44 at least).
//The units and the loops hold bit for bit what the per-sample code gave (tests/test_verbblock.c)
#define REVERB_CHUNK	32

static inline __fp16 *Reverb_ring(const VerbDelay *d)
{
	return (__fp16 *)d->ramBuffer;
}

static inline void Reverb_advance(VerbDelay *d, uint32_t n)
{
	d->readPtr = (d->readPtr + n) & VERB_MASK;
	d->writePtr = (d->writePtr + n) & VERB_MASK;
}

static void Reverb_allpass(AllpassDelay *d, float *x, uint32_t n)
{
	verb_allpass(Reverb_ring(&d->delay), d->delay.readPtr, d->delay.writePtr, d->g, x, n);
	Reverb_advance(&d->delay, n);
}

static void Reverb_delay(VerbDelay *d, float g, float *x, uint32_t n)
{
	verb_delay(Reverb_ring(d), d->readPtr, d->writePtr, g, x, n);
	Reverb_advance(d, n);
}

//a modulated allpass, its smoothed length for each tick in len[]. The length moves by a small part of
//a sample per tick, so nearly always it keeps its whole part over the chunk, and then the unit is an
//allpass of that length. The margins are wider than the rounding of the position below
static void Reverb_allpassMod(AllpassModDelay *d, const float *len, float *x, uint32_t n, uint8_t fine)
{
	__fp16 *const buf = (__fp16 *)d->delay.ramBuffer;
	const uint32_t w = d->delay.writePtr;
	const float g = d->g;
	const uint32_t whole = (uint32_t)len[0];
	const float a = len[0] - (float)whole, b = len[n - 1] - (float)whole;
	d->delay.writePtr = (w + n) & VERB_MASK;
	if(fine)
	{	//LICHOMAT v0.14: between two samples: whole ones leave a grain 29 dB under a tone that stands in the room
		for(uint32_t i = 0; i < n; i++)
		{
			const uint32_t wi = w + i, k = (uint32_t)len[i];
			const float p = (float)buf[(wi - k) & VERB_MASK], q = (float)buf[(wi - k - 1u) & VERB_MASK];
			const float o = p + (len[i] - (float)k) * (q - p), in = x[i] + g * o;
			buf[wi & VERB_MASK] = (__fp16)in;
			x[i] = o - g * in;
		}
	}
	else if((fminf(a, b) > 0.001f) && (fmaxf(a, b) < 0.999f))
		verb_allpass(buf, (w - whole - 1) & VERB_MASK, w, g, x, n);
	else if((a == 0.f) && (b == 0.f))
		verb_allpass(buf, (w - whole) & VERB_MASK, w, g, x, n);
	else for(uint32_t i = 0; i < n; i++)
	{	/* fw 1.7's AllpassModDelay_process() */
		const uint32_t wi = (w + i) & VERB_MASK;
		float pos = (float)wi - len[i];
		if(pos < 0)
			pos += MAX_DELAY_SIZE;
		const float o = (float)buf[(uint32_t)pos & VERB_MASK];
		const float in = x[i] + g * o;
		buf[wi] = (__fp16)in;
		x[i] = o + (-g * in);
	}
}

//the length a modulated allpass goes to, as VerbModDelay_calcLength()
static inline float Reverb_modTarget(const VerbModDelay *d)
{
	const float scaledSize = d->length * d->roomSz;
	return scaledSize + d->depth * (d->modVal);
}

//an output tap: idx samples before the read pointer of its unit, which has passed the tick's sample
//(fw 1.7's VerbDelay_ReadTapSample() after VerbDelay_process()). The taps are read after the chunk. One further
//back than the ring is long less a chunk has come round to the samples that the chunk writes over: it
//is saved first
static VerbTap Reverb_tap(const VerbDelay *d, uint32_t idx, uint32_t n, __fp16 *save)
{
	VerbTap t;
	t.buf = Reverb_ring(d);
	t.r = (d->readPtr + 1u - idx) & VERB_MASK;
	if(((d->writePtr - t.r) & VERB_MASK) > MAX_ALLPASS_SIZE - REVERB_CHUNK)
	{
		verb_copy(t.buf, t.r, save, 0, n);
		t.buf = save;
		t.r = 0;
	}
	return t;
}

//a tilt EQ for the kernels. Its two gains are 0 and 1 in either order (TiltEq_setParameter(),
//Reverb_setOnePoleEq()), so its output is the low-pass, or the input less the low-pass, times out
static inline VerbEq Reverb_eq(const TiltEq *eq, float out)
{
	const VerbEq e = { eq->a0, eq->b1, out * eq->hgain, out * (eq->lgain - eq->hgain), eq->lp_out };
	return e;
}

static void Reverb_chunk(Reverb *r, const int16_t *in, uint32_t half, float *outL, float *outR, uint32_t n)
{
	float a[REVERB_CHUNK], b[REVERB_CHUNK], early[REVERB_CHUNK], len0[REVERB_CHUNK], len1[REVERB_CHUNK];
	__fp16 save[10][REVERB_CHUNK];
	/* LICHOMAT v0.14: held, the loop loses less, and none of its highs */
	const float fb = r->feedback + r->hold * (REVERB_HELD - r->feedback), damp = r->lpFeedback.r + r->hold * (1.f - r->lpFeedback.r);

	const VerbTap tapsL[5] = { Reverb_tap(&r->delay[2], 266, n, save[0]), Reverb_tap(&r->apDelay[1].delay, 1913, n, save[1]),
		Reverb_tap(&r->delay[3], 996, n, save[2]), Reverb_tap(&r->apDelay[0].delay, 187, n, save[3]), Reverb_tap(&r->delay[1], 1066, n, save[4]) };
#if !ATMO_REVERB_LEAN
	const VerbTap tapsR[5] = { Reverb_tap(&r->delay[0], 266, n, save[5]), Reverb_tap(&r->apDelay[0].delay, 1913, n, save[6]),	//LICHOMAT v0.4: the mirrored taps (plan D36)
		Reverb_tap(&r->delay[1], 996, n, save[7]), Reverb_tap(&r->apDelay[1].delay, 187, n, save[8]), Reverb_tap(&r->delay[3], 1066, n, save[9]) };
#endif

#if ATMO_REVERB_LEAN
	__fp16 mono[REVERB_CHUNK];
	verb_copy(Reverb_ring(&r->preDelay), r->preDelay.readPtr, mono, 0, n);
#else
	//the predelay. Its output goes to the early reflections' line as it is, in half floats
	const __fp16 *const mono = Reverb_ring(&r->earlyReflectionDelay) + r->earlyReflectionDelay.writePtr;
	verb_copy(Reverb_ring(&r->preDelay), r->preDelay.readPtr, Reverb_ring(&r->earlyReflectionDelay), r->earlyReflectionDelay.writePtr, n);
#endif
	{
		__fp16 *const to = Reverb_ring(&r->preDelay) + r->preDelay.writePtr;
		const float g = r->inGain * (0.5f / 32768.f);
		if(half)
			verb_input(in, 0.5f * g, to, n);
		else for(uint32_t i = 0; i < n; i++)
			to[i] = (__fp16)((float)(in[2 * i] + in[2 * i + 1]) * g);
	}
	Reverb_advance(&r->preDelay, n);

#if ATMO_REVERB_LEAN
	memset(early, 0, sizeof early);	//LICHOMAT v0.4: lean has no early reflections (plan D41)
#else
	//early reflections: 12, 24, 38 and 50 % of the line's 2000 samples
	{
		const VerbDelay *d = &r->earlyReflectionDelay;
		const uint32_t p = d->readPtr + 1u;
		const float v = r->earlyVolume;
		const VerbTap t[4] = { { Reverb_ring(d), (p - 240) & VERB_MASK }, { Reverb_ring(d), (p - 480) & VERB_MASK },
			{ Reverb_ring(d), (p - 760) & VERB_MASK }, { Reverb_ring(d), (p - 1000) & VERB_MASK } };
		const float g[4] = { v, 0.5f * v, 0.125f * v, 0.25f * v };
		verb_taps4(t, g, early, n);
	}
	Reverb_advance(&r->earlyReflectionDelay, n);
#endif

	//the input's EQ, and the lengths of the two modulated allpasses for each tick
	{
		VerbEq eq = Reverb_eq(&r->eq, 0.5f);
		VerbModDelay *const m0 = &r->apModDelay[0].delay, *const m1 = &r->apModDelay[1].delay;
		float to0 = Reverb_modTarget(m0), to1 = Reverb_modTarget(m1);
		if(r->hold > REVERB_STILL)
		{	/* LICHOMAT v0.15: read between two samples the loop loses some of its highs with every round, all of them in
			 * eight bars. The glide's steps get smaller than a float has, 0.06 before the end under 1024 and twice that over
			 * it, and it would stand there for good: the last one is made here */
			to0 = floorf(m0->lp.b + 0.5f);
			to1 = floorf(m1->lp.b + 0.5f);
			if(fabsf(m0->lp.b - to0) < REVERB_STEP) m0->lp.b = to0;
			if(fabsf(m1->lp.b - to1) < REVERB_STEP) m1->lp.b = to1;
		}
		VerbGlide g0 = { to0, m0->lp.r, m0->lp.b, len0 }, g1 = { to1, m1->lp.r, m1->lp.b, len1 };
		verb_entry(mono, &eq, a, b, &g0, &g1, n);
		r->eq.lp_out = eq.lp;
		m0->lp.b = g0.at;
		m1->lp.b = g1.at;
	}
	Reverb_allpass(&r->inputAllpass[1], a, n);
	Reverb_allpass(&r->inputAllpass[0], a, n);
	Reverb_allpass(&r->inputAllpass[3], b, n);
	Reverb_allpass(&r->inputAllpass[2], b, n);

	//loop 1: in + loop 2 -> apMod[0] -> del[0] * fb -> ap[0] -> del[1] * fb -> damping -> loop 2.
	//Loop 2's output comes a tick late: the first is the last one of the chunk before, with the
	//feedback and the size of then
	{
		VerbDelay *const d = &r->delay[3];
		const __fp16 *const ring = Reverb_ring(d);
		const float first = a[0] + r->lastOut2;
		verb_addRead(ring, (d->readPtr - 1u) & VERB_MASK, fb, a, n);
		a[0] = first;
		r->lastOut2 = (float)ring[(d->readPtr + n - 1u) & VERB_MASK] * fb;
	}
	Reverb_allpassMod(&r->apModDelay[0], len0, a, n, r->fine);
	Reverb_delay(&r->delay[0], fb, a, n);
	Reverb_allpass(&r->apDelay[0], a, n);	//LICHOMAT v0.4: loop 1's own allpass; fw 1.7 used apDelay[1], loop 2's (plan AF1)
	{
		VerbDelay *const d = &r->delay[1];
		r->lastOut = verb_delayDamp(Reverb_ring(d), d->readPtr, d->writePtr, fb, a, damp, r->lpFeedback.b, b, n);
		r->lpFeedback.b = r->lastOut;
		Reverb_advance(d, n);
	}
	//loop 2: in2 + loop 1 -> apMod[1] -> del[2] * fb -> ap[1] -> del[3] * fb -> loop 1
	Reverb_allpassMod(&r->apModDelay[1], len1, b, n, r->fine);
	Reverb_delay(&r->delay[2], fb, b, n);
	Reverb_allpass(&r->apDelay[1], b, n);
	verb_write(Reverb_ring(&r->delay[3]), r->delay[3].writePtr, b, n);
	Reverb_advance(&r->delay[3], n);

	//the outputs: the taps, and the tone
	verb_taps5(tapsL, 0.6f, early, a, n);
#if ATMO_REVERB_LEAN
	memcpy(b, a, sizeof b);	//LICHOMAT v0.4: lean, the wet R is the wet L (plan D41)
#else
	verb_taps5(tapsR, 0.6f, early, b, n);
#endif
	{
		VerbEq eL = Reverb_eq(&r->eqFb, 1.f), eR = Reverb_eq(&r->eqFbR, 1.f);
		if(half)
		{
			float prev[2] = { r->lastWetL, r->lastWetR };
			verb_output(a, b, &eL, &eR, prev, outL, outR, n);
			r->lastWetL = prev[0];
			r->lastWetR = prev[1];
		}
		else for(uint32_t i = 0; i < n; i++)
		{
			eL.lp = eL.a0 * a[i] + eL.b1 * eL.lp;
			eR.lp = eR.a0 * b[i] + eR.b1 * eR.lp;
			outL[i] = eL.gi * a[i] + eL.gl * eL.lp;
			outR[i] = eR.gi * b[i] + eR.gl * eR.lp;
		}
		r->eqFb.lp_out = eL.lp;
		r->eqFbR.lp_out = eR.lp;
	}
}

//LICHOMAT v0.4: the wet signal of a stereo block, L and R (plan D36). At half rate each core tick
//takes the mean of two frames, and the outputs interpolate linearly from the previous tick (plan D42).
void Reverb_processWet(Reverb *r, const int16_t *in, float *wetL, float *wetR, uint16_t frames)
{
	if(!(r->hold > REVERB_STILL))	//LICHOMAT v0.15: it waits, and goes on from there
		SineCosine_calc(&r->lfo);
	VerbModDelay_setModValue(&r->apModDelay[1].delay, SineCosine_getSine(&r->lfo) * r->modDepth);
	VerbModDelay_setModValue(&r->apModDelay[0].delay, SineCosine_getCosine(&r->lfo) * r->modDepth);
	const uint32_t half = (r->decim == 2);
	for(uint32_t ticks = half ? frames / 2u : frames; ticks; )
	{
		//a chunk ends where the two lines at the input do; the kernels wrap by themselves
		uint32_t n = (ticks < REVERB_CHUNK) ? ticks : REVERB_CHUNK;
		const uint32_t w0 = r->preDelay.writePtr, w1 = r->earlyReflectionDelay.writePtr;
		const uint32_t left = MAX_ALLPASS_SIZE - ((w0 > w1) ? w0 : w1);
		if(n > left)
			n = left;
		Reverb_chunk(r, in, half, wetL, wetR, n);
		in += (2 * n) << half;
		wetL += n << half;
		wetR += n << half;
		ticks -= n;
	}
}

//void Reverb_process(Reverb *r, int16_t* input1, int16_t* input2)
void Reverb_process(Reverb *r, int16_t *fxBuffer,int16_t* outL, int16_t* outR, uint16_t size,  uint8_t channels, float dryWet)
{
	//LICHOMAT v0.4: the core is Reverb_processWet()'s; fw 1.7's dry/wet mix of the (mono) wet L stays
	float wetL[OUTPUT_DMA_SIZE], wetR[OUTPUT_DMA_SIZE];
	int32_t x;
	int32_t* stereoOut = (int32_t*)outL;

	if(size > OUTPUT_DMA_SIZE) size = OUTPUT_DMA_SIZE;
	Reverb_processWet(r, fxBuffer, wetL, wetR, size);
	for(uint8_t i=0; i<size;i++)
	{
		const uint8_t idx1 = i*2;
		const uint8_t idx2 = i*2+1;
			int16_t wet =  __SSAT(wetL[i]*32768, 16);
			//int16_t dw = fxBuffer[i] + __SSAT((wet - fxBuffer[i]) * dryWet,16);

			x = __PKHBT(fxBuffer[idx1] + __SSAT((wet - fxBuffer[idx1]) * dryWet,16), fxBuffer[idx2] + __SSAT((wet - fxBuffer[idx2]) * dryWet,16), 16);
			//LERP dryWet
			*stereoOut = __QADD16(*stereoOut, x);
			stereoOut++;
	}
}
IN_ITCM_RAM void Reverb_setDelayTime(Reverb *r, float t)
{
#if SPIN_SEMI
	if(r->delayTime != t)
	{
		r->delayTime = t;

		for(int i=0;i<2;i++)
		{
			VerbDelay_setRoomSize(&r->delay[i], t);
		}
		for(int i=0;i<2;i++)
		{
			VerbModDelay_setRoomSize(&r->modDelay[i], t);
		}

		VerbDelay_setRoomSize(&r->earlyReflectionDelay, t);
	}
#else
	/*
	  	//44 samples = 1ms, 2030 = 46ms
		VerbDelay_setLength(&r->preDelay, 2031);
	 */
	float sz = 0.02166f + t*0.97784342688330871492f;
	VerbDelay_setRoomSize(&r->preDelay, sz);
#endif
}

IN_ITCM_RAM void Reverb_setFeedback(Reverb *r, float fb)
{
	r->feedback = fb;//feedbackShaper.shape(fb);
}

IN_ITCM_RAM void Reverb_setComposition(Reverb *r, float c)
{
	TiltEq_setParameter(&r->eq, -1+2*c);
	TiltEq_setParameter(&r->eqFb, -1+2*c);
	TiltEq_setParameter(&r->eqFbR, -1+2*c);	//LICHOMAT v0.4: the right output (plan D36)
	//compositionParameter = c;
	r->damp = c;	//LICHOMAT v0.4: frozen, the loop keeps no damping until unfrozen (plan A8)
	setOnePoleCoef(&r->lpFeedback, r->frozen ? 1.f : c);
//	setOnePoleCoef(&r->lpImpulse, c);
}

//LICHOMAT v0.4: the knobs of plan D36 and D42
static float Reverb_clamp01(float v)
{
	return (v > 0.f) ? ((v < 1.f) ? v : 1.f) : 0.f;
}

//RT60 = 0.3 s * 2^(6 d); the loop multiplies by fb four times per round trip of its eight units,
//tau = 12,262 s samples of the core, so fb = 10^(-3 tau / (4 RT60)); in expf() only, which the
//emulator vendors (its check M19)
static void Reverb_calcFeedback(Reverb *r)
{
	const float tau = 12262.f * r->size * (float)r->decim / REAL_FS;
	if(r->frozen)
	{	/* LICHOMAT v0.4: plan D36, -0.3 dB per minute at every size and rate, so the loop always
		 * loses a little: a round trip of tau s loses 0.3 tau / 60 dB in its 4 multiplications,
		 * fb = 10^(-0.3 tau / (60 * 4 * 20)). A fixed 0.9999 lost 0.0035 dB per round trip, which
		 * the smaller sizes and the full rate make more often (size 0, full rate: -1.8 dB per minute) */
		r->feedback = expf(-2.30258509f * REVERB_FREEZE_DB_PER_MIN * tau / 4800.f);
		return;
	}
	const float rt60 = 0.3f * expf(6.f * 0.69314718f * r->decay);
	r->feedback = expf(-0.75f * 2.30258509f * tau / rt60);
}

void Reverb_setDecim(Reverb *r, uint8_t decim)
{
	r->decim = (decim == 2) ? 2 : 1;
	r->lastWetL = r->lastWetR = 0.f;
	Reverb_calcFeedback(r);
	if(r->tone != REVERB_TONE_NONE)	/* the tone's corners are in Hz of the core's rate */
		Reverb_setTone(r, r->tone / 127.f);
}

void Reverb_setSize(Reverb *r, float s01)
{
	const float s = 0.4f + 0.6f * Reverb_clamp01(s01);
	r->size = s;
	for(int i=0;i<4;i++)
		VerbDelay_setRoomSize(&r->delay[i], s);
	for(int i=0;i<2;i++)
	{
		AllpassDelay_setRoomSize(&r->apDelay[i], s);
		AllpassModDelay_setRoomSize(&r->apModDelay[i], s);
	}
	Reverb_calcFeedback(r);
}

void Reverb_setDecay(Reverb *r, float d01)
{
	r->decay = Reverb_clamp01(d01);
	Reverb_calcFeedback(r);
}

//the LFO runs at 0.2 + 1.3 m Hz; Reverb_processWet() steps it once per block of OUTPUT_DMA_SIZE frames
void Reverb_setMod(Reverb *r, float m01)
{
	r->mod = Reverb_clamp01(m01);
	if(r->frozen)
	{	/* plan D36: frozen, the LFO at 0.15 Hz with a depth of at least 0.3 */
		r->modDepth = (r->mod > REVERB_FREEZE_MOD) ? r->mod : REVERB_FREEZE_MOD;
		SineCosine_setFreq(&r->lfo, REVERB_FREEZE_LFO_HZ * (float)OUTPUT_DMA_SIZE);
	}
	else
	{
		r->modDepth = r->mod;
		SineCosine_setFreq(&r->lfo, (0.2f + 1.3f * r->mod) * (float)OUTPUT_DMA_SIZE);
	}
}

//plan D36, A8: frozen, the input gain is 0, the feedback -0.3 dB a minute, the loop damping off (the
//coefficient of tone 127) and the LFO slow; unfrozen, the decay, tone and mod settings return.
//The size, decay, tone and mod setters keep the freeze while it lasts.
void Reverb_setFreeze(Reverb *r, uint8_t on)
{
	r->frozen = (on != 0);
	r->inGain = r->frozen ? 0.f : 1.f;
	Reverb_calcFeedback(r);
	setOnePoleCoef(&r->lpFeedback, r->frozen ? 1.f : r->damp);
	Reverb_setMod(r, r->mod);
}

//tracker Q31: a one-pole low-pass (or, as x - low-pass, high-pass) at hz on a tilt EQ, matched to
//the core's rate fs: a = 1 - e^(-2 pi hz / fs), whose -3 dB point is hz within 2 % up to 1.5 kHz
//at both rates (fw 1.7's TiltEq_setFreq() uses 3 REAL_FS at any rate)
static void Reverb_setOnePoleEq(TiltEq *eq, float hz, float fs, uint8_t highpass)
{
	const float a = 1.f - expf(-6.2831853f * hz / fs);
	eq->a0 = a;
	eq->b1 = 1.f - a;
	eq->lgain = highpass ? 0.f : 1.f;
	eq->hgain = highpass ? 1.f : 0.f;
}

//tracker Q31: the tone 0..1 (0..127). fw 1.7's Reverb_setComposition(tone/127) is nearly silent at
//both ends: tone 1 a low-pass at about 930 Hz on the input and the output with a loop damping of
//0.008 (a 55 Hz one-pole in the loop), tone 127 a high-pass at 20 kHz. Here:
//- tone 64 is flat: Reverb_setComposition(64/127)'s loop damping, and DC blockers (E7.7);
//- the input EQ is the DC blocker at every tone, and the tone is one pole on each output (6 dB per octave,
//  heard at once on the tail already in the tank): 0..63 a low-pass from 1.5 kHz to 18 kHz,
//  65..127 a high-pass from 20 Hz to 400 Hz, both geometric in the knob (equal steps are equal
//  intervals, as the DJ filter's, plan D39);
//- the loop damping is geometric too, from 0.25 (tone 0) through 64/127 to 0.85 (tone 127): the
//  dark side's tail darkens as it decays, the bright side's keeps its air;
//- entering tone 64, or crossing from the low-pass side to the high-pass side, clears the output
//  filters' state: the state of a low-pass (the signal) or of the 400 Hz high-pass (its bass) would
//  come back on the output as a step;
//- E7.7: the input EQ is a DC blocker at REVERB_DC_HZ at every tone, and so are the outputs at
//  tone 64. fw 1.7's 64/127 is a 0.01 Hz high-pass (TiltEq_setParameter(1/127): p^3 = 5e-7), whose
//  state is the mean of the last 49 s of input (24 s at full rate): when the input stopped, it came
//  back into the tank as a step, which the tank's DC gain 0.6 (1 - 5 fb) / (1 - fb^2) multiplies,
//  and frozen (fb near 1) it grew without end.
void Reverb_setTone(Reverb *r, float t01)
{
	const float tf = Reverb_clamp01(t01) * 127.f + 0.5f;
	const uint8_t t = (uint8_t)tf;
	const uint8_t old = r->tone;
	if((old != t) && ((t == 64) || ((old < 64) != (t < 64))))
		r->eqFb.lp_out = r->eqFbR.lp_out = 0.f;
	const float fs = REAL_FS / (float)r->decim;
	Reverb_setOnePoleEq(&r->eq, REVERB_DC_HZ, fs, 1);	/* E7.7: the input's DC blocker */
	if(t == 64)
	{	/* flat: the DC blocker on each output, the loop damping 64/127 */
		Reverb_setOnePoleEq(&r->eqFb, REVERB_DC_HZ, fs, 1);
		Reverb_setOnePoleEq(&r->eqFbR, REVERB_DC_HZ, fs, 1);
		r->damp = REVERB_TONE_DAMP_MID;
		setOnePoleCoef(&r->lpFeedback, r->frozen ? 1.f : r->damp);
		r->tone = 64;
		return;
	}
	float hz, damp;
	if(t < 64)
	{	/* x = 1 at tone 0, 1/63 at tone 63; ln(18000/1500) = 2.4849, ln(0.50394/0.25) = 0.70110 */
		const float x = (63.f - (float)t) / 63.f;
		hz = REVERB_TONE_LP_TOP_HZ * expf(-2.4849066f * x);
		damp = REVERB_TONE_DAMP_MID * expf(-0.70110f * (64.f - (float)t) / 64.f);
	}
	else
	{	/* x = 1 at tone 127, 0 at tone 65; ln(400/20) = 2.9957, ln(0.85/0.50394) = 0.52281 */
		const float x = ((float)t - 65.f) / 62.f;
		hz = REVERB_TONE_HP_BOT_HZ * expf(2.9957323f * x);
		damp = REVERB_TONE_DAMP_MID * expf(0.52281f * ((float)t - 64.f) / 63.f);
	}
	Reverb_setOnePoleEq(&r->eqFb, hz, fs, t > 64);
	Reverb_setOnePoleEq(&r->eqFbR, hz, fs, t > 64);
	r->damp = damp;
	setOnePoleCoef(&r->lpFeedback, r->frozen ? 1.f : damp);
	r->tone = t;
}

//the loop's state after REVERB_RAM was cleared (atmo.c, on waking)
void Reverb_clearState(Reverb *r)
{
	r->lastOut = r->lastOut2 = 0.f;
	r->lastWetL = r->lastWetR = 0.f;
	setOnePoleValue(&r->lpFeedback, 0.0);
	//LICHOMAT v0.4: and the filters around the loop, which carry the signal from before the sleep: the
	//input EQ and the two output tone filters (their low-pass state would come back as a low thump,
	//v0.4 review), and the unused lpImpulse. The allpasses' in/out are written before they are read,
	//the modulated delays' smoothing holds a read position and the LFO a phase, not the signal
	r->eq.lp_out = r->eqFb.lp_out = r->eqFbR.lp_out = 0.f;
	setOnePoleValue(&r->lpImpulse, 0.0);
}

IN_ITCM_RAM void Reverb_setVariation(Reverb *r, float v)
{
#if SPIN_SEMI
	//variationParameter = v;
	for(int i=0;i<4;i++)
	{
		const float scale = (i+7)/10.f;
		AllpassDelay_setCoefficient(&r->apDelay[i][0], v*scale);
		AllpassDelay_setCoefficient(&r->apDelay[i][1], v*scale*0.8);
		//AllpassDelay_setCoefficient(&r->inputAllpass[i], v*0.9*scale);
	}
#else
	r->earlyVolume = v;
#endif
}


#if 0

static const float earlyTaps[] =
{
		12,
		24,
		38,
		50
};

AllpassLoopVerb::AllpassLoopVerb()
{
	reverbBufferSram = (revItg*)sramBuffer;



	feedbackShaper.setShape(0.7f);
	lastOut = 0;
	lfo.setFreq(1.31f);  //1.18hz

	for(int i=0;i<4;i++)
	{
		apDelay[i][0].setBuffer(&reverbBufferSram[i*2*(MAX_ALLPASS_SIZE)]);
		apDelay[i][1].setBuffer(&reverbBufferSram[(i*2+1)*(MAX_ALLPASS_SIZE)]);
	}
	// 8 * MAX_ALLPASS_SIZE occupied

	for(int i=0;i<4;i++)
	{
		//TODO could have way less memory -> max delay is 379 samples
		inputAllpass[i].setBuffer(&reverbBufferSram[8*MAX_ALLPASS_SIZE + i*(MAX_ALLPASS_SIZE)]);
	}
	// 12 * MAX_ALLPASS_SIZE occupied
	for(int i=0;i<2;i++)
	{
		delay[i].setBuffer(&reverbBufferSram[12 * MAX_ALLPASS_SIZE + i*MAX_DELAY_SIZE]);
	}
	for(int i=0;i<2;i++)
	{
		modDelay[i].setBuffer(&reverbBufferSram[14 * MAX_ALLPASS_SIZE + i*MAX_DELAY_SIZE]);
	}

	earlyReflectionDelay.setBuffer(&reverbBufferSram[16 * MAX_ALLPASS_SIZE]);
	earlyReflectionDelay.setLength(4000);

	inputAllpass[0].setDelay(142);
	inputAllpass[1].setDelay(107);
	inputAllpass[2].setDelay(379);
	inputAllpass[3].setDelay(277);

	delay[0].setLength(1283);
	delay[1].setLength(1109); //todo wieso habe ich nur halbe buffer size? größer 4096 geht nicht
//	delay[1].setLength(3090);

	modDelay[0].setLength(2393);
	modDelay[1].setLength(5281);

	apDelay[0][0].setDelay(853);
	apDelay[0][1].setDelay(757);

	apDelay[1][0].setDelay(947);
	apDelay[1][1].setDelay(743);

	apDelay[2][0].setDelay(953);
	apDelay[2][1].setDelay(523);

	apDelay[3][0].setDelay(197);
	apDelay[3][1].setDelay(877);

	modDelay[0].setModDepth(170);
    modDelay[1].setModDepth(170);

	for(int i=0;i<4;i++)
	{
			apDelay[i][0].setCoefficient(INITIAL_ALLPASS_COFF);
			apDelay[i][1].setCoefficient(INITIAL_ALLPASS_COFF);
	}
    apDelay[2][1].setCoefficient(-INITIAL_ALLPASS_COFF);

    inputAllpass[2].setCoefficient(-0.5);

}

void AllpassLoopVerb::setDelayTime(float t)
{
	if(delayTime != t)
	{
		delayTime = t;

		for(int i=0;i<2;i++)
		{
			delay[i].setRoomSize(t);
		}
		for(int i=0;i<2;i++)
		{
			modDelay[i].setRoomSize(t);
		}

		earlyReflectionDelay.setRoomSize(t);
	}
}

void AllpassLoopVerb::setComposition(float c)
{
	compositionParameter = c;
	lpFeedback.setFreq(c);
	lpImpulse.setFreq(c);
}

void AllpassLoopVerb::setVariation(float v)
{
	variationParameter = v;
	for(int i=0;i<4;i++)
		{
			apDelay[i][0].setCoefficient(v);
			apDelay[i][1].setCoefficient(v);
			inputAllpass[i].setCoefficient(v);
		}
}

void AllpassLoopVerb::setFeedback(float fb)
{
	feedback = feedbackShaper.shape(fb);
}


void AllpassLoopVerb::process(int16_t* input1, int16_t* input2)
{
	revItg tmp;
	revItg in, out, out2;

	 lfo.calc();
	 modDelay[1].setModValue(lfo.getSine());
	 modDelay[0].setModValue(lfo.getCosine());



	 in = 0.5*lpImpulse.process(inputAllpass[0].process(inputAllpass[1].process(inputAllpass[2].process(inputAllpass[3].process((*input1)<<16)))));


	 	 //############## early reverb ####################

	 float early = 0;
	 float vol = 0.25f;
	 earlyReflectionDelay.process(*input1);
	 for(int j=0;j<EARLY_TAPS;j++)
	 {
	   early += earlyReflectionDelay.ReadTap(earlyTaps[j]) * vol ;
	   vol *= 0.5f;
	 }


	 //############## Late reverb ####################

	    tmp = apDelay[0][0].process(in + lastOut);
	    tmp = apDelay[0][1].process(tmp);

	    tmp = delay[0].process(tmp);

	    out = tmp;

	    out = sub((int16_t)(delay[0].ReadTap(75)*0.83f),out);
	    out = add((int16_t)(delay[0].ReadTap(33)*0.2f),out);

	    out2 = tmp * 0.1;



	    tmp = apDelay[1][0].process(tmp*feedback);
	    tmp = apDelay[1][1].process(tmp);
	    tmp = modDelay[0].process(tmp);

	     out = add((int16_t)(tmp*0.2f),out);


	     out2 = add((int16_t)(tmp*0.67),out2);

	    tmp = apDelay[2][0].process(in + tmp*feedback);
	    tmp = apDelay[2][1].process(tmp);
	    tmp = delay[1].process(tmp);

	    out2 = add((int16_t)(tmp * 0.5),out2);;
	    out2 = sub((int16_t)(delay[2].ReadTap(33)*0.7),out2);;

	    out = add((int16_t)(tmp*0.7f),out);;


	    tmp = apDelay[3][0].process(tmp*feedback);
	    tmp = apDelay[3][1].process(tmp);
	    tmp = modDelay[1].process(tmp);

	    lastOut = lpFeedback.process(tmp*feedback);

	    out = add((int16_t)(tmp*0.1f),out);


	    out2 = add((int16_t)(tmp),out2);;
	    out2 = add((int16_t)(modDelay[1].interpolatedReadTap(17)*0.2),out2);



	   // output[0][i] = interpolate(input[0][i],output[0][i],dryWet) + early * earlyMix;
	   // output[1][i] = interpolate(input[1][i],output[1][i],dryWet) + early * earlyMix;
	  // return  dryWet*(__QADD16(out*0.5f,out2*0.5f) ) + (1-dryWet)*input;;
	    //return  (((revItg)(dryWet*(add(out , out2>>1) )))>>16) + (1-dryWet)*input;;

	    out = (add(out , out2>>1)>>16);

	    *input1 =  dryWetMixer(out,*input1,dryWet);


	   // return  (((revItg)(dryWet*(add(out , out2) )))>>16) + (1-dryWet)*input;;

//	   return  dryWet*out + (1-dryWet)*input;

}

#endif
