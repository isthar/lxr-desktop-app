/*
 * test_voiceloops.c
 *
 * LICHOMAT v0.12: the loops that v0.12 wrote anew for speed (the voices' output stages, the
 * filter, the table oscillators, the kit's delay) against fw 1.7's own lines, which are kept
 * here as the reference: random states and signals, every segment length from 2 to 64, and
 * each sample and the state after the segment must be equal bit for bit.
 *
 * Both sides are strict IEEE arithmetic here, as in the emulator. The device build has another
 * order of operations (ordered.h); the cycle simulator compares that one, not this test.
 *
 * Copyright (C) 2026 Tomasz Krzywicki
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * Licensed under the GNU General Public License version 3, with the additional
 * permission and terms in NOTICE.md. See LICENSE and NOTICE.md in the root of
 * the repository.
 */
#include "seqc_test.h"

#include <math.h>
#include <string.h>
#include "Soundengine/DSPAudio/distortion.h"
#include "Soundengine/DSPAudio/f2u32.h"
#include "Soundengine/DSPAudio/FX/Delay.h"
#include "Soundengine/DSPAudio/Oscillator.h"
#include "Soundengine/DSPAudio/ordered.h"
#include "Soundengine/DSPAudio/ResonantFilter.h"
#include "Soundengine/DSPAudio/wavetable.h"

#define BLOCK OUTPUT_DMA_SIZE

//------------------------------------------------------------------------------
// Stand-ins
//------------------------------------------------------------------------------
__fp16 FX_BUFFER[FX_BUFFER_SIZE + 1];
uint32_t GetRngValue(void) { return 0; }
float midiParser_calcDetune(uint8_t value) { (void)value; return 1.0f; }

//------------------------------------------------------------------------------
// Random states and signals
//------------------------------------------------------------------------------
static uint32_t rnd;
static uint32_t rn(void) { rnd ^= rnd << 13; rnd ^= rnd >> 17; rnd ^= rnd << 5; return rnd; }
static float rf(float a, float b) { return a + (b - a) * (float)(rn() >> 8) / 16777216.f; }
/** 2, 4 ... 64 samples, half of the time a whole block */
static uint8_t randomSize(void) { return (rn() & 64u) ? BLOCK : (uint8_t)(2u + 2u * (rn() % 32u)); }
/** noise at a random level, now and then full-scale steps or silence */
static void randomSignal(int16_t *x, unsigned n)
{
	const uint32_t kind = rn() % 8u, shift = rn() % 12u;
	for (unsigned i = 0; i < n; i++)
		x[i] = kind == 0 ? 0 : kind == 1 ? ((rn() & 8u) ? 32767 : -32768) : (int16_t)((int16_t)(rn() >> 16) >> shift);
}

/** a double stored into an int16_t as the device does it (f2u32.h) */
static int16_t wrapD(double x)
{
	return (int16_t)(uint16_t)(uint32_t)(x >= 2147483647. ? INT32_MAX : x <= -2147483648. ? INT32_MIN : (int32_t)x);
}
static int sameBits(const void *a, const void *b, size_t n) { return memcmp(a, b, n) == 0; }

//------------------------------------------------------------------------------
// 1: the voices' output stages
//------------------------------------------------------------------------------
static float refDistortion(float shape, int16_t s)
{
	float x = s / 32767.f;
	x = (1 + shape) * x / (1 + shape * fabsf(x));
	return x * 32767;
}

/** fw 1.7: the gain ramp (LICHOMAT v0.5: from the step's sample first), addGain(), calcDistBlockFiltered(), the volume */
static float refDrum(Distortion *dist, int16_t *buf, uint8_t size, uint8_t first, float lastGain, float gain, float velo,
		OnePoleFilter *vol, float volIn, OnePoleFilter *fader, float faderIn)
{
	float combined = 0.f;
	for (uint8_t i = 0; i < size; i++)
	{
		const int n = first + i < BLOCK ? first + i : BLOCK - 1;
		const double frac = n / (BLOCK - 1.f);
		buf[i] = wrapD(buf[i] * (lastGain + frac * (gain - lastGain)));
	}
	for (uint8_t i = 0; i < size; i++)
		buf[i] = f2i16_wrap(buf[i] * velo);
	for (uint8_t i = 0; i < size; i++)
		buf[i] = f2i16_wrap(refDistortion(calcOnePole(&dist->DriveParamFilter, dist->shape), buf[i]));
	for (uint8_t i = 0; i < size; i++)
	{
		const float mixVol = calcOnePole(vol, volIn);
		combined = mixVol * calcOnePole(fader, faderIn);
		buf[i] = f2i16_wrap(buf[i] * combined);
	}
	return combined;
}

/** fw 1.7's Snare_calcSyncBlock() (osc), Cymbal_calcSyncBlock() and HiHat_calcSyncBlock() after the transient */
static float refVoice(const Distortion *dist, int16_t *buf, uint8_t size, const int16_t *osc, const int16_t *add,
		float mix, float vol, float envelope, float velo, OnePoleFilter *fader, float faderIn)
{
	const float combined = vol * velo * envelope;
	for (uint8_t i = 0; i < size; i++)
	{
		const float level = calcOnePole(fader, faderIn);
		if (osc)
		{
			float tmp = fmaf(buf[i], mix, osc[i]);
			tmp += add[i];
			buf[i] = f2i16_wrap(combined * tmp * level);
		}
		else
		{
			const int32_t sum = buf[i] + add[i];
			buf[i] = (int16_t)(sum > 32767 ? 32767 : sum < -32768 ? -32768 : sum);
			buf[i] = f2i16_wrap(buf[i] * (combined * level));
		}
	}
	for (uint8_t i = 0; i < size; i++)
		buf[i] = f2i16_wrap(refDistortion(dist->shape, buf[i]));
	return combined;
}

/** a smoother that has arrived, one near its target, or one far from it */
static OnePoleFilter randomSmoother(float in, float r)
{
	const uint32_t kind = rn() % 4u;
	return (OnePoleFilter){ .r = r, .b = kind < 2u ? in : kind == 2u ? in * 1.000001f : rf(0.f, 1.2f) };
}
/** the drive knob's shapes, its lowest and highest one too */
static float randomShape(void)
{
	Distortion d = { 0 };
	const uint32_t kind = rn() % 8u;
	setDistortionShape(&d, kind == 0 ? 0.f : kind == 1 ? 1.f : rf(0.f, 1.f));
	return d.shape;
}

TEST(voice_loops_output)
{
	int16_t a[BLOCK + DSP_AHEAD], b[BLOCK + DSP_AHEAD], osc[BLOCK + DSP_AHEAD], add[BLOCK + DSP_AHEAD];
	rnd = 11;
	for (int n = 0; n < 20000; n++)
	{
		const uint8_t size = randomSize();
		const float volIn = rf(0.f, 1.f), faderIn = (rn() % 8u) ? rf(0.f, 1.f) : 0.f;
		/* now and then gains past 1, which wrap the sample round (F15) */
		const float gain = (rn() % 16u) ? rf(0.f, 1.f) : rf(-1.f, 3.f), velo = (rn() % 4u) ? rf(0.f, 1.f) : 1.f;
		const float lastGain = (rn() % 4u) ? rf(0.f, 1.f) : gain;
		Distortion distA = { .shape = randomShape() };
		distA.DriveParamFilter = randomSmoother(distA.shape, 0.01f);
		OnePoleFilter volA = randomSmoother(volIn, 0.01f), faderA = randomSmoother(faderIn, 0.1f);
		Distortion distB = distA;
		OnePoleFilter volB = volA, faderB = faderA;
		randomSignal(a, BLOCK + DSP_AHEAD);
		randomSignal(osc, BLOCK + DSP_AHEAD);
		randomSignal(add, BLOCK + DSP_AHEAD);
		memcpy(b, a, sizeof b);
		float combinedA, combinedB;
		if (n & 1)
		{
			/* a step's part ends at its sample 64 at the latest; past it the gain holds (v0.5) */
			const uint8_t first = (rn() % 16u) ? (uint8_t)(2u * (rn() % ((BLOCK - size) / 2u + 1u))) : (uint8_t)(rn() % 100u);
			combinedA = refDrum(&distA, a, size, first, lastGain, gain, velo, &volA, volIn, &faderA, faderIn);
			combinedB = calcDistBlockDrum(&distB, b, size, first, lastGain, gain, velo, &volB, volIn, &faderB, faderIn);
		}
		else
		{
			const int16_t *noiseMix = (n & 2) ? osc : NULL;
			const float mix = rf(0.f, 1.f);
			combinedA = refVoice(&distA, a, size, noiseMix, add, mix, volIn, gain, velo, &faderA, faderIn);
			combinedB = calcDistBlockVoice(&distB, b, size, noiseMix, add, mix, volIn, gain, velo, &faderB, faderIn);
		}
		ASSERT_TRUE(sameBits(a, b, sizeof a));		/* and nothing past the segment */
		ASSERT_TRUE(sameBits(&combinedA, &combinedB, sizeof combinedA));
		ASSERT_TRUE(distA.DriveParamFilter.b == distB.DriveParamFilter.b && volA.b == volB.b && faderA.b == faderB.b);
	}
}

TEST(voice_loops_ramp_end)
{
	/* a drum's gain ramp past its last sample holds its value there (a step is never longer than
	 * 64 samples now; the clamp stays) */
	int16_t r[30 + DSP_AHEAD];
	for (int i = 0; i < 30; i++)
		r[i] = 10000;
	Distortion clean = { .shape = 0.f };
	OnePoleFilter one = { .r = 0.01, .b = 1. }, fader = one;
	calcDistBlockDrum(&clean, r, 30, 50, 0.1f, 0.5f, 1.f, &one, 1.f, &fader, 1.f);
	ASSERT_TRUE(r[0] < r[13]);
	for (int i = 13; i < 30; i++)				/* samples 63 to 79 of the step */
		ASSERT_EQ(r[i], r[13]);
}

//------------------------------------------------------------------------------
// 2: the ZDF filter
//------------------------------------------------------------------------------
static float refTanhXdX(float x)
{
	const float a = x * x;
	return ((a + 105) * a + 945) / ((15 * a + 420) * a + 945);
}
static float refSoftClip(float in) { return in * refTanhXdX(0.5 * in); }
static float refFastTanh(float var)
{
	if (var < -1.95f)
		return -1.0f;
	return var > 1.95f ? 1.0f : 4.15f * var / (4.29f + var * var);
}

/** fw 1.7's SVF_calcBlockZDF() for the types 1-6; an unknown type leaves the buffer after the first sample's step */
static void refFilter(ResonantFilter *filter, uint8_t type, int16_t *buf, uint8_t size)
{
	const float f = filter->g, R = filter->f >= 0.4499f ? 1 : filter->q, ff = f * f;
	for (uint8_t i = 0; i < size; i++)
	{
		const float x = refSoftClip((buf[i] / ((float)0x7fff)) * filter->drive);
		const float g0 = 1.f / (1.f + f * 2 * R);
		const float s1 = filter->s1, s2 = filter->s2;
		const float f1 = ff * g0;
		const float y1 = (f1 * x + s2 + f * g0 * s1) / (f1 + 1);
		const float xx = x - y1;
		const float y0 = (refSoftClip(s1) + f * xx) * g0;
		filter->s1 = refSoftClip(s1) + 2 * f * (xx - 2 * R * y0);
		filter->s2 = s2 + 2 * f * y0;
		const float ugb = 2 * R * y0, h = x - ugb - y1;
		float out;
		switch (type)
		{
		default:		return;
		case FILTER_LP:		out = refFastTanh(y1); break;
		case FILTER_HP:		out = h; break;
		case FILTER_BP:		out = y0; break;
		case FILTER_UNITY_BP:	out = ugb; break;
		case FILTER_NOTCH:	out = x - ugb; break;
		case FILTER_PEAK:	out = y1 - h; break;
		}
		const int32_t tmp = f2i32_sat(out * 0x7fff);
		buf[i] = (int16_t)(tmp > 32767 ? 32767 : tmp < -32768 ? -32768 : tmp);
	}
}
/** equal, or both below 1e-37, which no sample can hear (ResonantFilter.c) */
static int sameState(float a, float b) { return a == b || (fabsf(a) < 1e-37f && fabsf(b) < 1e-37f); }

TEST(voice_loops_filter)
{
	int16_t a[BLOCK + DSP_AHEAD], b[BLOCK + DSP_AHEAD];
	rnd = 12;
	for (int n = 0; n < 12000; n++)
	{
		const uint8_t type = (n % 50 == 0) ? (uint8_t)(rn() % 2u ? 0u : 9u + rn() % 100u) : (uint8_t)(FILTER_LP + n % 6);
		ResonantFilter fa = { 0 };
		SVF_directSetFilterValue(&fa, (rn() % 8u) ? rf(0.f, 1.f) * rf(0.f, 1.f) : 1.f);
		SVF_setReso(&fa, (rn() % 8u) ? rf(0.f, 1.f) : 1.f);
		SVF_setDrive(&fa, (rn() % 8u) ? rf(0.f, 1.f) : 1.f);
		if (rn() & 32u)
		{
			fa.s1 = rf(-1.f, 1.f);
			fa.s2 = rf(-1.f, 1.f);
		}
		ResonantFilter fb = fa;
		/* four segments in a row, so that the state goes on from one to the next */
		for (int seg = 0; seg < 4; seg++)
		{
			const uint8_t size = randomSize();
			randomSignal(a, BLOCK + DSP_AHEAD);
			memcpy(b, a, sizeof b);
			refFilter(&fa, type, a, size);
			SVF_calcBlockZDF(&fb, type, b, size);
			if (!isfinite(fa.s1) || !isfinite(fa.s2))	/* diverged (E4.9): cleared at the next segment */
				break;
			ASSERT_TRUE(sameBits(a, b, sizeof a));
			ASSERT_TRUE(sameState(fa.s1, fb.s1) && sameState(fa.s2, fb.s2));
		}
	}
}

//------------------------------------------------------------------------------
// 3: the table oscillators
//------------------------------------------------------------------------------
/** fw 1.7's four loops: a table of 2^bits samples, mod 0 without FM; LICHOMAT F9: the last sample goes to the first one */
static int16_t refOsc(OscInfo *osc, const int16_t *table, uint32_t bits, const int16_t *mod, uint32_t modShift, int16_t *buf,
		uint8_t size, float gain)
{
	int16_t oscOut = 0;
	for (uint8_t i = 0; i < size; i++)
	{
		const uint32_t index = osc->phase + (mod ? f2u32_sat(mod[i] * osc->fmMod) << modShift : 0u);
		const uint32_t itg = index >> (32 - bits), frac = index & ((1u << (32 - bits)) - 1u);
		oscOut = table[itg];
		oscOut = (int16_t)(oscOut + (int16_t)(((int64_t)(table[(itg + 1) & ((1u << bits) - 1u)] - oscOut) * frac) >> (32 - bits)));
		osc->phase += osc->phaseInc;
		buf[i] = f2i16_wrap(oscOut * gain);
	}
	return oscOut;
}

TEST(voice_loops_oscillators)
{
	int16_t a[BLOCK + DSP_AHEAD], b[BLOCK + DSP_AHEAD], mod[BLOCK + DSP_AHEAD];
	int16_t tables[2][1024];
	ASSERT_EQ(sine_table[4096], sine_table[0]);		/* the guard sample, which the loop does not read */
	rnd = 13;
	for (int n = 0; n < 20000; n++)
	{
		const uint8_t size = randomSize();
		const float gain = (rn() % 4u) ? rf(0.f, 1.f) : (float)(rn() & 1u);
		OscInfo oa = { .phase = rn(), .phaseInc = rn() >> (rn() % 24u), .fmMod = (rn() % 8u) ? rf(0.f, 1.f) : 0.f,
			.tableOffset = (uint8_t)(rn() & 1u) };
		OscInfo ob = oa;
		if (n % 64 == 0)
			for (int t = 0; t < 2; t++)
				randomSignal(tables[t], 1024);	/* full-scale steps too: a difference of 65535 */
		randomSignal(a, BLOCK + DSP_AHEAD);
		memcpy(b, a, sizeof b);
		randomSignal(mod, BLOCK + DSP_AHEAD);
		switch (n & 3)
		{
		case 0:
			refOsc(&oa, sine_table, 12, NULL, 0, a, size, gain);
			calcSineBlock(&ob, b, size, gain);
			break;
		case 1:
			refOsc(&oa, tables[oa.tableOffset], 10, NULL, 0, a, size, gain);
			calcWavetableOscBlock(&ob, (const int16_t (*)[1024])tables, b, size, gain);
			break;
		case 2:
			refOsc(&oa, sine_table, 12, mod, 17, a, size, gain);
			calcFmSineBlock(&ob, mod, b, size, gain);
			break;
		default:
			oa.output = refOsc(&oa, tables[oa.tableOffset], 10, mod, 19, a, size, gain);
			calcFmBlock(&ob, (const int16_t (*)[1024])tables, mod, b, size, gain);
			break;
		}
		ASSERT_TRUE(sameBits(a, b, sizeof a));
		ASSERT_TRUE(oa.phase == ob.phase && oa.output == ob.output);
	}
}

//------------------------------------------------------------------------------
// 4: the kit's delay
//------------------------------------------------------------------------------
static __fp16 lineA[FX_BUFFER_SIZE + 1], lineB[FX_BUFFER_SIZE + 1];

static int16_t refSat(int32_t x) { return (int16_t)(x > 32767 ? 32767 : x < -32768 ? -32768 : x); }
static int16_t refTap(uint32_t base, uint32_t pos, uint32_t mask, float frac)
{
	const float x = FX_BUFFER[base + pos], y = FX_BUFFER[base + ((pos + 1) & mask)];
	return (int16_t)((x * (1 - frac) + y * frac) * 32767.f);
}
static void refStore(uint32_t at, int16_t itg)
{
	const float val = itg / 32767.f;
	FX_BUFFER[at] = (__fp16)(val > 1.f ? 1.f : val < -1.f ? -1.f : val);
}
static int16_t refMix(int16_t dry, int16_t wet, float dryWet) { return refSat(dry + refSat(f2i32_sat((wet - dry) * dryWet))); }

/** fw 1.7's Delay_process() and Delay_processPingPong(), and type LR (E7.8, v0.14), sample by sample, the crossfade too */
static void refDelay(Delay *d, const int16_t *in, int16_t *out, int channels, float dryWet)
{
	const int ping = d->delayType != DELAY_NORMAL, across = d->delayType == DELAY_LEFT_RIGHT && channels == 2;
	const uint32_t mask = ping ? FX_BUFFER_SIZE >> 1 : FX_BUFFER_SIZE;
	if (ping)
	{
		d->write &= mask;
		d->oldRead &= mask;
		d->newRead &= mask;
	}
	for (int i = 0; i < BLOCK; i++, in += 2, out += 2)
	{
		int16_t wet[2] = { 0, 0 };
		const float fade = d->interpValue;
		for (int c = 0; c <= ping; c++)			/* c 1: the right line's tap, from the upper half first */
		{
			const uint32_t base = (ping && c == 1) ? mask : 0;
			wet[c] = refTap(base, d->oldRead, mask, d->fracReadOld);
			if (fade > 0.f)
				wet[c] = (int16_t)(wet[c] * fade + refTap(base, d->newRead, mask, d->fracReadNew) * (1.0 - fade));
		}
		d->oldRead = (d->oldRead + 1) & mask;
		if (fade > 0.f)
		{
			d->newRead = (d->newRead + 1) & mask;
			d->interpValue -= d->interpStep;
			if (d->interpValue <= 0.0)
			{
				d->oldRead = d->newRead;
				d->fracReadOld = d->fracReadNew;
			}
		}
		else if (d->timePending)
		{
			d->timePending = 0;
			Delay_setDelayTime(d, d->pendingDelayTime);
		}
		wet[0] = (int16_t)calcOnePole(&d->tone, wet[0]);
		if (ping)
		{
			wet[1] = (int16_t)calcOnePole(&d->tone2, wet[1]);
			const int16_t left = across ? refSat(((in[0] + in[1]) * 23170) >> 15) : in[0];
			refStore(mask + d->write, refSat(left + (int16_t)(wet[0] * d->feedback)));
			const int16_t back = (int16_t)(wet[1] * d->feedback);
			refStore(d->write, across ? back : refSat(in[1] + back));
		}
		else
		{
			wet[1] = wet[0];
			refStore(d->write, refSat(refSat(in[0] + in[1]) + (int16_t)(wet[0] * d->feedback)));
		}
		d->write = (d->write + 1) & mask;
		out[0] = refSat(out[0] + refMix(in[0], wet[0], dryWet));
		if (channels == 2)
			out[1] = refSat(out[1] + refMix(in[1], wet[1], dryWet));
	}
}

TEST(voice_loops_delay)
{
	/* the three types, stereo and mono, with the time, the feedback and the tone turned while it runs: settled
	 * blocks, whole crossfades, and blocks where one ends and a waiting time starts the next */
	__attribute__((aligned(4))) int16_t in[2 * BLOCK], a[2 * BLOCK + 2], b[2 * BLOCK + 2];
	rnd = 14;
	for (int type = DELAY_NORMAL; type <= DELAY_LEFT_RIGHT; type++)
		for (int channels = 1; channels <= 2; channels++)
		{
			Delay da;
			memset(&da, 0, sizeof da);
			Delay_init(&da);
			da.delayType = (uint8_t)type;
			da.range = 0.4f;
			Delay_setFilter(&da, 0.8f);
			Delay db = da;
			memset(lineA, 0, sizeof lineA);
			memset(lineB, 0, sizeof lineB);
			int settled = 0, fading = 0;
			for (int n = 0; n < 3000; n++)
			{
				const float t = rf(0.f, 0.5f), fb = rf(0.f, 1.f), tone = rf(0.05f, 1.f), dryWet = rf(0.f, 1.f);
				const uint32_t turn = rn() % 24u;
				randomSignal(in, 2 * BLOCK);
				randomSignal(a, 2 * BLOCK + 2);
				memcpy(b, a, sizeof b);
				for (int side = 0; side < 2; side++)
				{
					Delay *d = side ? &db : &da;
					if (turn == 0)
						Delay_setDelayTime(d, t);
					else if (turn == 1)
						Delay_setFeedback(d, fb);
					else if (turn == 2)
						Delay_setFilter(d, tone);
				}
				if (da.interpValue > 0.f)
					fading++;
				else
					settled++;
				memcpy(FX_BUFFER, lineA, sizeof lineA);
				refDelay(&da, in, a, channels, dryWet);
				memcpy(lineA, FX_BUFFER, sizeof lineA);
				memcpy(FX_BUFFER, lineB, sizeof lineB);
				if (type != DELAY_NORMAL)
					Delay_processPingPong(&db, in, b, b + 1, BLOCK, (uint8_t)channels, dryWet);
				else
					Delay_process(&db, in, b, b + 1, BLOCK, (uint8_t)channels, dryWet);
				memcpy(lineB, FX_BUFFER, sizeof lineB);
				ASSERT_TRUE(sameBits(a, b, sizeof a));
				ASSERT_TRUE(da.oldRead == db.oldRead && da.write == db.write && da.interpValue == db.interpValue);
				ASSERT_TRUE(da.tone.b == db.tone.b && da.tone2.b == db.tone2.b);
			}
			ASSERT_TRUE(sameBits(lineA, lineB, sizeof lineA));
			ASSERT_TRUE(settled > 500 && fading > 500);
		}
}

TEST_MAIN()
