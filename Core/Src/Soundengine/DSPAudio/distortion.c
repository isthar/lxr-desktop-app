/*
 * distortion.c
 *
 *  Created on: 14.04.2012
 *
 * Copyright (C) 2012-2026 Erica Synths
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * This file is part of the LXR firmware. It is licensed under the GNU General
 * Public License version 3, with the additional permission and terms in
 * NOTICE.md. See LICENSE and NOTICE.md in the root of the repository.
 */

#include "Soundengine/DSPAudio/distortion.h"
#include "Soundengine/DSPAudio/ordered.h"	//LICHOMAT v0.12
#include "Soundengine/config.h"
#include "math.h"
//--------------------------------------------------
/*IN_ITCM_RAM*/ __inline void setDistortionShape(Distortion *dist, float shape)
{
	shape -= 0.0078125; //to prevent division by 0
	dist->shape = 2*(shape)/(1-(shape));
}
//--------------------------------------------------
//LICHOMAT v0.12: the voices' output stages. fw 1.7 ran each of their steps as a loop of its own over the block,
//with the smoothed drive, volume and fader worked out anew for every sample in double precision, by a call from
//flash into ITCM: a quarter of the CPU. Here a sample goes through the whole stage in one loop, and a smoother
//that has arrived is a constant. Every step still ends in an int16_t, as it did (dsp_wrap()), so the sound is
//the same to the last bit.
//The loops work on four samples at once, one per step of the pipeline (the names end in the step's number), as a
//division blocks the FPU: a sample read in one turn is written three turns later, so there are three turns more,
//in which the reads stay on the last sample and the first writes are left out.
//--------------------------------------------------
#define DIST_AHEAD 3
//y * 1/32767 as the device computes the division, and x/63 of the gain ramp
#if defined(__arm__)
#define DIST_NORM(x)	((x)*(1.f/32767.f))
#define DIST_FRAC(n)	((n)*(1.f/(OUTPUT_DMA_SIZE - 1.f)))
#else
#define DIST_NORM(x)	((x)/32767.f)
#define DIST_FRAC(n)	((n)/(OUTPUT_DMA_SIZE - 1.f))
#endif
//--------------------------------------------------
//a smoother's next sample, calcOnePole()'s arithmetic. Its b is a float after the first one, so all but the first
//can run in float
DSP_INLINE float dist_smooth(const float r, const float b, const float input)
{
	return fmaf(r, input - b, b);
}
DSP_INLINE float dist_smoothFirst(const OnePoleFilter* filter, const float input)
{
	const double diff = (double)input - filter->b;
	return fmaf((float)filter->r, (float)diff, (float)filter->b);
}
//--------------------------------------------------
//what a drum's output stage needs beside the samples; with the smoothers on the move, shape and volume come from
//arrays that start as many samples early as the loop uses them late
typedef struct
{
	double lastGain, gainDiff;
	float first, velo, shape, volume;
	const float* shapes;
	const float* volumes;
} dist_drum_t;
DSP_INLINE void dist_drumLoop(int16_t* buf, const uint8_t size, const dist_drum_t* p, const uint8_t moving)
{
	const int16_t* src = buf;
	const int16_t* const last = buf + size - 1;
	const float* shapes = p->shapes;
	const float* volumes = p->volumes;
	const float velo = p->velo;
	const double lastGain = p->lastGain, gainDiff = p->gainDiff;
	float shape = p->shape, shape1 = 1 + shape, volume = p->volume;
	float n = p->first + 1.f;	//the ramp runs one sample ahead
	double gain = DSP_MLAD((double)DIST_FRAC(p->first), gainDiff, lastGain);
	int32_t a0 = 0, b1 = 0;
	float d2 = 0.f;
	int32_t left = size + DIST_AHEAD;
	do
	{
		const int32_t raw = *src;
		const dsp_word_t w2 = dsp_load(b1);
		const dsp_word_t w1 = dsp_load(a0);
		const dsp_word_t w0 = dsp_load(raw);
		if(moving) shape = *shapes++;
		const float f2 = dsp_float(w2);
		const float z3 = d2*32767.f;
		const float f1 = dsp_float(w1);
		const double x0 = dsp_floatD(w0);
		const dsp_word_t t3 = dsp_trunc(z3);
		src += (src != last);
		const float frac = DIST_FRAC(n);
		const float y2 = DIST_NORM(f2);
		int32_t c3 = dsp_store(t3);
		const float g1 = f1*velo;
		const double p0 = x0*gain;
		c3 = dsp_wrap(c3);
		const dsp_word_t w3 = dsp_load(c3);
		const dsp_word_t t1 = dsp_trunc(g1);
		const double fracD = frac;
		const float abs2 = fabsf(y2);
		const float f3 = dsp_float(w3);
		n += 1.f;
		if(moving) { shape1 = 1 + shape; volume = *volumes++; }
		const float den2 = DSP_MLA(abs2, shape, 1.f);
		const dsp_word_t t0 = dsp_truncD(p0);
		const float v3 = f3*volume;
		b1 = dsp_store(t1);
		const float num2 = y2*shape1;
		gain = DSP_MLAD(fracD, gainDiff, lastGain);
		a0 = dsp_store(t0);
		b1 = dsp_wrap(b1);
		const dsp_word_t o3 = dsp_trunc(v3);
		d2 = num2/den2;
		const int32_t out = dsp_store(o3);
		a0 = dsp_wrap(a0);
		if(left <= size) *buf++ = out;
	} while(--left);
}
//--------------------------------------------------
//the smoothers of a drum over the block, for the loop above
#define DIST_ARRAY (OUTPUT_DMA_SIZE + DIST_AHEAD)
__attribute__((noinline)) DSP_ORDERED static void dist_drumMoving(int16_t* buf, const uint8_t size, const dist_drum_t* constant,
		const float shapeR, const float shapeIn, const float volR, float vol, const float volIn, const float faderR, float fader, const float faderIn, float* ends)
{
	float shapes[DIST_ARRAY], volumes[DIST_ARRAY];
	dist_drum_t p = *constant;
	float shape = p.shape;
	shapes[0] = shapes[1] = 0.f;
	volumes[0] = volumes[1] = volumes[2] = 0.f;
	for(uint8_t i=0;;)
	{
		shapes[i + 2] = shape;
		volumes[i + 3] = vol*fader;
		if(++i >= size) break;
		shape = dist_smooth(shapeR, shape, shapeIn);
		vol = dist_smooth(volR, vol, volIn);
		fader = dist_smooth(faderR, fader, faderIn);
	}
	shapes[size + 2] = 0.f;
	ends[0] = shape;
	ends[1] = vol;
	ends[2] = fader;
	p.shapes = shapes;
	p.volumes = volumes;
	dist_drumLoop(buf, size, &p, 1);
}
//--------------------------------------------------
IN_ITCM_RAM DSP_ORDERED float calcDistBlockDrum(Distortion *dist, int16_t* buf, const uint8_t size, const uint8_t first,
		const float lastGain, const float gain, const float velo, OnePoleFilter* volFilter, const float volIn, OnePoleFilter* faderFilter, const float faderIn)
{
	if((first < OUTPUT_DMA_SIZE) && (first + size > OUTPUT_DMA_SIZE))
	{
		//past the ramp's last sample the gain holds
		const uint8_t ramp = OUTPUT_DMA_SIZE - first;
		calcDistBlockDrum(dist, buf, ramp, first, lastGain, gain, velo, volFilter, volIn, faderFilter, faderIn);
		return calcDistBlockDrum(dist, buf + ramp, size - ramp, OUTPUT_DMA_SIZE, lastGain, gain, velo, volFilter, volIn, faderFilter, faderIn);
	}
	dist_drum_t p;
	p.lastGain = lastGain;
	p.gainDiff = gain - lastGain;
	if(first >= OUTPUT_DMA_SIZE)
	{
		p.lastGain += p.gainDiff;
		p.gainDiff = 0.;
	}
	p.first = first;
	p.velo = velo;
	const float shapeIn = dist->shape;
	const float shapeR = dist->DriveParamFilter.r, volR = volFilter->r, faderR = faderFilter->r;
	float shape = dist_smoothFirst(&dist->DriveParamFilter, shapeIn);
	float vol = dist_smoothFirst(volFilter, volIn);
	float fader = dist_smoothFirst(faderFilter, faderIn);
	p.shape = shape;
	if((dist_smooth(shapeR, shape, shapeIn) == shape) && (dist_smooth(volR, vol, volIn) == vol) && (dist_smooth(faderR, fader, faderIn) == fader))
	{
		p.volume = vol*fader;
		dist_drumLoop(buf, size, &p, 0);
	}
	else
	{
		float ends[3];
		dist_drumMoving(buf, size, &p, shapeR, shapeIn, volR, vol, volIn, faderR, fader, faderIn, ends);
		shape = ends[0];
		vol = ends[1];
		fader = ends[2];
	}
	dist->DriveParamFilter.b = shape;
	volFilter->b = vol;
	faderFilter->b = fader;
	return vol*fader;
}
//--------------------------------------------------
//the snare, the cymbal and the hi-hat: a volume that is constant over the block, their fader's smoother and the
//distortion, without smoothing. The snare mixes its noise with the oscillator and the transient on the way
typedef struct
{
	const int16_t* osc;		//0: no mix, add is added to the samples and saturated
	const int16_t* add;
	float mix, volume, fader, shape;
	const float* faders;
} dist_voice_t;
DSP_INLINE void dist_hatLoop(int16_t* buf, const uint8_t size, const dist_voice_t* p, const uint8_t moving)
{
	const int16_t* src = buf;
	const int16_t* const last = buf + size - 1;
	const int16_t* add = p->add;
	const float* faders = p->faders;
	const float shape = p->shape, shape1 = 1 + shape, volume = p->volume;
	float fader = p->fader;
	dsp_word_t t0 = dsp_load(0);
	float num2 = 0.f, den2 = 1.f, y1 = 0.f, d2 = 0.f;
	int32_t left = size + DIST_AHEAD;
	do
	{
		int32_t b1 = dsp_store(t0);
		int32_t a0 = *add;
		const int32_t raw = *src;
		add += (src != last);
		if(moving) fader = *faders++;
		a0 = __QADD16(raw, a0);
		b1 = dsp_wrap(b1);
		a0 = dsp_wrap(a0);
		const dsp_word_t w1 = dsp_load(b1);
		const dsp_word_t w0 = dsp_load(a0);
		src += (src != last);
		const float f0 = dsp_float(w0);
		const float abs2 = fabsf(y1);
		const float z3 = d2*32767.f;
#if defined(__arm__)
		const float g0 = f0*fader;
#else
		const float g0 = volume*fader;
#endif
		num2 = y1*shape1;
		den2 = DSP_MLA(abs2, shape, 1.f);
		const float f1 = dsp_float(w1);
#if defined(__arm__)
		const float v0 = g0*volume;
#else
		const float v0 = f0*g0;
#endif
		const dsp_word_t t3 = dsp_trunc(z3);
		y1 = DIST_NORM(f1);
		t0 = dsp_trunc(v0);
		const int32_t out = dsp_store(t3);
		d2 = num2/den2;
		if(left <= size) *buf++ = out;
	} while(--left);
}
DSP_INLINE void dist_snareLoop(int16_t* buf, const uint8_t size, const dist_voice_t* p, const uint8_t moving)
{
	const int16_t* src = buf;
	const int16_t* const last = buf + size - 1;
	const int16_t* osc = p->osc;
	const int16_t* add = p->add;
	const float* faders = p->faders;
	const float shape = p->shape, shape1 = 1 + shape, volume = p->volume, mix = p->mix;
	float fader = p->fader;
	dsp_word_t t1 = dsp_load(0);
	float mix0 = 0.f, add0 = 0.f, d2 = 0.f;
	int32_t left = size + DIST_AHEAD;
	do
	{
		const int32_t raw = *src;
		const int32_t rawAdd = *add;
		int32_t b1 = dsp_store(t1);
		b1 = dsp_wrap(b1);
		const int32_t rawOsc = *osc;
		add += (src != last);
		osc += (src != last);
		src += (src != last);
		const dsp_word_t w0 = dsp_load(raw);
		const dsp_word_t wAdd = dsp_load(rawAdd);
		const dsp_word_t w2 = dsp_load(b1);
		const dsp_word_t wOsc = dsp_load(rawOsc);
		if(moving) fader = *faders++;
		const float f2 = dsp_float(w2);
		const float z3 = d2*32767.f;
		const float sum1 = mix0 + add0;
		const float y2 = DIST_NORM(f2);
		const float f0 = dsp_float(w0);
#if defined(__arm__)
		const float g1 = sum1*fader;
#else
		const float g1 = volume*sum1;
#endif
		const float abs2 = fabsf(y2);
		const dsp_word_t t3 = dsp_trunc(z3);
#if defined(__arm__)
		const float v1 = g1*volume;
#else
		const float v1 = g1*fader;
#endif
		const float den2 = DSP_MLA(abs2, shape, 1.f);
		const int32_t out = dsp_store(t3);
		const float num2 = y2*shape1;
		t1 = dsp_trunc(v1);
		if(left <= size) *buf++ = out;
		const float fOsc = dsp_float(wOsc);
		mix0 = fmaf(f0, mix, fOsc);
		add0 = dsp_float(wAdd);
		d2 = num2/den2;
	} while(--left);
}
//--------------------------------------------------
__attribute__((noinline)) DSP_ORDERED static float dist_voiceMoving(int16_t* buf, const uint8_t size, const dist_voice_t* constant, const float r, const float input)
{
	//the snare's loop uses the fader one sample late
	float faders[DIST_ARRAY];
	dist_voice_t p = *constant;
	const uint8_t late = p.osc ? 1 : 0;
	float fader = p.fader;
	for(uint8_t i=0;i<DIST_ARRAY;i++) faders[i] = 0.f;
	for(uint8_t i=0;;)
	{
		faders[i + late] = fader;
		if(++i >= size) break;
		fader = dist_smooth(r, fader, input);
	}
	p.faders = faders;
	if(p.osc)
		dist_snareLoop(buf, size, &p, 1);
	else
		dist_hatLoop(buf, size, &p, 1);
	return fader;
}
//--------------------------------------------------
DSP_ORDERED float calcDistBlockVoice(const Distortion *dist, int16_t* buf, const uint8_t size, const int16_t* osc, const int16_t* add,
		const float mix, const float vol, const float envelope, const float velo, OnePoleFilter* faderFilter, const float faderIn)
{
#if defined(__arm__)
	const float volume = vol*envelope*velo;
#else
	const float volume = vol*velo*envelope;
#endif
	const float r = faderFilter->r;
	const float fader = dist_smoothFirst(faderFilter, faderIn);
	dist_voice_t p;
	p.osc = osc;
	p.add = add;
	p.mix = mix;
	p.volume = volume;
	p.fader = fader;
	p.shape = dist->shape;
	faderFilter->b = fader;
	if(dist_smooth(r, fader, faderIn) != fader)
		faderFilter->b = dist_voiceMoving(buf, size, &p, r, faderIn);
	else if(osc)
		dist_snareLoop(buf, size, &p, 0);
	else
		dist_hatLoop(buf, size, &p, 0);
	return volume;
}
//--------------------------------------------------

float distortion_calcSampleFloat(const Distortion *dist, float x)
{
	return (1+dist->shape)*x/(1+dist->shape*fabsf(x));
}
