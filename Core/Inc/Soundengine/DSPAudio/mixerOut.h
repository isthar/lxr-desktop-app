/*
 * mixerOut.h
 *
 * LICHOMAT v0.5 (plan v0.5 Task 7): fw 1.7's mixer_addDataToOutput() for samples [from, from + n)
 * of a voice's block, so that a split voice is mixed in two parts, each with its pan latch
 * (spec 4.2, S14). dest is the routing after mixer_checkOutJackAvailable(). From 0 for 64 it
 * adds what fw 1.7 added.
 *
 * Copyright (C) 2026 Tomasz Krzywicki
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * Licensed under the GNU General Public License version 3, with the additional
 * permission and terms in NOTICE.md. See LICENSE and NOTICE.md in the root of
 * the repository.
 */
#ifndef MIXEROUT_H_
#define MIXEROUT_H_
#include <stdint.h>
#include "stm32f7xx_hal.h"
#include "Soundengine/DSPAudio/mixer.h"
#include "Soundengine/DSPAudio/ordered.h"
#include "Soundengine/config.h"

/** LICHOMAT v0.12: n samples of data with the two gains onto the interleaved stereo pairs of out,
 *  saturated. Three samples are in the pipeline at once (ordered.h): the reads run two ahead, and stay on the last one */
IN_ITCM_RAM __attribute__((noinline)) DSP_ORDERED static void mixer_addStereo(int16_t *out, const float panL, const float panR, const int16_t *data, const uint8_t n)
{
	if(n == 0) return;
	const int16_t* const last = data + n - 1;
	int32_t* pair = (int32_t*)out;
	int32_t* const end = pair + n;
	float f0 = *data;
	data += (data != last);
	dsp_word_t l1 = dsp_trunc(f0*panL);
	int32_t r2 = dsp_store(dsp_trunc(f0*panR));
	f0 = *data;
	data += (data != last);
	float right0 = f0*panR;
	float left0 = f0*panL;
	do
	{
		const int32_t l2 = dsp_store(l1);
		const int32_t d0 = *data;
		const dsp_word_t r1 = dsp_trunc(right0);
		data += (data != last);
		const dsp_word_t w0 = dsp_load(d0);
		const int32_t y = *pair;
		l1 = dsp_trunc(left0);
		f0 = dsp_float(w0);
		const int32_t x = __PKHBT(l2, r2, 16);
		const int32_t z = __QADD16(x, y);
		r2 = dsp_store(r1);
		*pair++ = z;
		right0 = f0*panR;
		left0 = f0*panL;
	} while(pair != end);
}

/** outL/outR out 2 (dma_buffer), outL2/outR2 out 1 (dma_buffer2), fxBuffer the FX bus; interleaved stereo */
static inline void mixer_addSegment(const uint8_t dest, const float panL, const float panR, const int16_t *data,
		const uint8_t from, const uint8_t n, int16_t *outL, int16_t *outR, int16_t *outL2, int16_t *outR2,
		int16_t *fxBuffer)
{
	uint8_t i;
	data += from;
	outL += 2 * from;
	outR += 2 * from;
	outL2 += 2 * from;
	outR2 += 2 * from;
	fxBuffer += 2 * from;
	switch(dest)
	{
	case MIXER_ROUTING_FX_BUS:
		mixer_addStereo(fxBuffer, panL, panR, data, n);
		break;
	case MIXER_ROUTING_DAC1_STEREO:
		mixer_addStereo(outL2, panL, panR, data, n);
		break;
	case MIXER_ROUTING_DAC2_STEREO:
		mixer_addStereo(outL, panL, panR, data, n);
		break;
	case MIXER_ROUTING_DAC1_L:
		for(i=0;i<n;i++) { *outL2 = __QADD16(*outL2,data[i]); outL2 += 2; }
		break;
	case MIXER_ROUTING_DAC1_R:
		for(i=0;i<n;i++) { *outR2 = __QADD16(*outR2,data[i]); outR2 += 2; }
		break;
	case MIXER_ROUTING_DAC2_L:
		for(i=0;i<n;i++) { *outL = __QADD16(*outL,data[i]); outL += 2; }
		break;
	case MIXER_ROUTING_DAC2_R:
		for(i=0;i<n;i++) { *outR = __QADD16(*outR,data[i]); outR += 2; }
		break;
	}
}

#endif /* MIXEROUT_H_ */
