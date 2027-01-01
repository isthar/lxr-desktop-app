/*
 * mixer.c
 *
 *  Created on: 11.04.2012
 *
 * Copyright (C) 2012-2026 Erica Synths
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * This file is part of the LXR firmware. It is licensed under the GNU General
 * Public License version 3, with the additional permission and terms in
 * NOTICE.md. See LICENSE and NOTICE.md in the root of the repository.
 */

#include "Soundengine/DSPAudio/mixer.h"
#include "Soundengine/config.h"
#include "Soundengine/AudioCodecManager.h"
#include "Soundengine/DSPAudio/CymbalVoice.h"
#include "Soundengine/DSPAudio/DrumVoice.h"
#include "Soundengine/DSPAudio/Snare.h"
#include "Soundengine/DSPAudio/HiHat.h"
#include "Soundengine/DSPAudio/BufferTools.h"
#include "Soundengine/DSPAudio/squareRootLut.h"
#include "main.h"
#include "Soundengine/TriggerOut.h"
#include "menu/menu.h"
#include "Soundengine/FxBus.h"
#include "Soundengine/DSPAudio/FX/perfFx.h"	//LICHOMAT v0.10
#include "Soundengine/DSPAudio/FX/djfilter.h"	//LICHOMAT v0.4: the DJ filter (plan D39)
#include "Soundengine/DSPAudio/FX/atmo.h"	//LICHOMAT v0.4: rumble's follower (plan D40)
#include "Soundengine/Sequencer/seq_core.h"	//LICHOMAT v0.14: seqc_state()
#include "Soundengine/Sequencer/sequencer.h"	//LICHOMAT v0.14: seq_isTrackMuted()
#include "Soundengine/vsched.h"	//LICHOMAT v0.5: sample-accurate triggering (plan v0.5)
#include "Soundengine/DSPAudio/voices.h"
#include "Soundengine/DSPAudio/mixerOut.h"
#include "Soundengine/DSPAudio/ordered.h"	//LICHOMAT v0.12
#include "IO/adcPots.h"	//LICHOMAT v0.14: adc_getFaderVolume()
#include "Preset/PresetManager.h"	//LICHOMAT v0.15: preset_projectLoads

	uint8_t r2_Available;
	uint8_t l1_Available;
	uint8_t l2_Available;
	uint8_t r1_Available;


//-----------------------------------------------------------------------
INDTCMZ uint8_t mixer_audioRouting[6];
//-----------------------------------------------------------------------
#if USE_DECIMATOR
INDTCMZ float mixer_decimation_rate[7];		/**<sets the sample rate decimation. 0..1 = full rate*/
INDTCMZ float mixer_decimation_cnt[6];		/**<s'n'h counter for decimator*/
INDTCMZ int16_t mixer_voice_samples[6];		/**< stores the last outputted sample of the 6 voices*/
#endif
//-----------------------------------------------------------------------
void mixer_init()
{
#if USE_DECIMATOR
	int i;
	for(i=0;i<6;i++)
	{
		mixer_decimation_rate[i] 	= 1;
		mixer_decimation_cnt[i] 	= 0;
		mixer_voice_samples[i] 		= 0;
		mixer_audioRouting[i]		= 0;
	}
	mixer_decimation_rate[6] 		= 1;
#endif

	FxBus_init();
}
//-----------------------------------------------------------------------
//LICHOMAT v0.12: the counter and the held sample stay in registers. A rate of 1 (no decimation) takes every
//sample and leaves the buffer as it is, from the sample on after which the counter stays the same (its first
//steps can round it)
IN_ITCM_RAM __attribute__((noinline)) DSP_ORDERED static void mixer_decimate(const uint8_t voiceNr, int16_t* buffer)
{
	const float phaseInc = mixer_decimation_rate[voiceNr]*mixer_decimation_rate[6];
	int16_t* const end = buffer + OUTPUT_DMA_SIZE;
	float cnt = mixer_decimation_cnt[voiceNr];
	int32_t held = mixer_voice_samples[voiceNr];
	if(phaseInc == 1.f)
	{
		int32_t taken = held;
		const float first = dsp_phaseWrap(cnt + phaseInc, (cnt + phaseInc) - 1.f, &taken, buffer[0]);
		const float second = dsp_phaseWrap(first + phaseInc, (first + phaseInc) - 1.f, &taken, buffer[1]);
		if((first == second) && (cnt >= 0.f))
		{
			mixer_decimation_cnt[voiceNr] = first;
			mixer_voice_samples[voiceNr] = end[-1];
			return;
		}
	}
	do
	{
		const float up = cnt + phaseInc;
		const int32_t raw = *buffer;
		const float down = up - 1.f;
		cnt = dsp_phaseWrap(up, down, &held, raw);
		*buffer++ = held;
	} while(buffer != end);
	mixer_decimation_cnt[voiceNr] = cnt;
	mixer_voice_samples[voiceNr] = held;
}
IN_ITCM_RAM void mixer_decimateBlock(const uint8_t voiceNr, int16_t* buffer)
{
	mixer_decimate(voiceNr, buffer);
	atmo_duckSense(voiceNr, buffer);	//LICHOMAT v0.4: rumble's follower (plan D40)
}
//#pragma GCC push_options
//#pragma GCC optimize ("O0")
//-----------------------------------------------------------------------
/*IN_ITCM_RAM*/ uint8_t mixer_checkOutJackAvailable(uint8_t dest)
{
	//read input pins
	//TODO move pin reading in low priority idle loop
	/*
	 #define switch_l1_Pin GPIO_PIN_6
#define switch_l1_GPIO_Port GPIOD
#define switch_r1_Pin GPIO_PIN_7
#define switch_r1_GPIO_Port GPIOD
#define switch_l2_Pin GPIO_PIN_3
#define switch_l2_GPIO_Port GPIOB
#define switch_r2_Pin GPIO_PIN_4
#define switch_r2_GPIO_Port GPIOB
	 */


	//return MIXER_ROUTING_DAC2_STEREO;

	switch(dest)
	{
		case MIXER_ROUTING_FX_BUS:
			return MIXER_ROUTING_FX_BUS;
			break;

		case MIXER_ROUTING_DAC1_STEREO:
			if(r1_Available && l1_Available) {
				return MIXER_ROUTING_DAC1_STEREO;
			} else
			if (r2_Available && l2_Available) {
				return MIXER_ROUTING_DAC2_STEREO;
			}
			else if(r1_Available) {
				return MIXER_ROUTING_DAC1_R;
			}else if(l1_Available) {
				return MIXER_ROUTING_DAC1_L;
			} else
			if (r2_Available) {
				return MIXER_ROUTING_DAC2_R;
			}else
			if (l2_Available) {
				return MIXER_ROUTING_DAC2_L;
			}
			break;

		case MIXER_ROUTING_DAC2_STEREO:

			if (r2_Available && l2_Available) {
				return MIXER_ROUTING_DAC2_STEREO;
			} else
			if(r1_Available && l1_Available) {
				return MIXER_ROUTING_DAC1_STEREO;
			}
			else
			if (r2_Available) {
				return MIXER_ROUTING_DAC2_R;
			}else
			if (l2_Available) {
				return MIXER_ROUTING_DAC2_L;
			}else if(r1_Available) {
				return MIXER_ROUTING_DAC1_R;
			}else if(l1_Available) {
				return MIXER_ROUTING_DAC1_L;
			}
			break;

		case MIXER_ROUTING_DAC1_L:
			if(l1_Available) {
				return dest;
			} else if (r1_Available) {
				return MIXER_ROUTING_DAC1_R;
			} else if (l2_Available) {
				return MIXER_ROUTING_DAC2_L;
			} else if (r2_Available) {
				return MIXER_ROUTING_DAC2_R;
			}
			break;

		case MIXER_ROUTING_DAC1_R:
			if(r1_Available) {
				return dest;
			} else if (l1_Available) {
				return MIXER_ROUTING_DAC1_L;
			} else if (l2_Available) {
				return MIXER_ROUTING_DAC2_L;
			} else if (r2_Available) {
				return MIXER_ROUTING_DAC2_R;
			}
			break;

		case MIXER_ROUTING_DAC2_L:
			if(l2_Available) {
				return dest;
			} else if (r2_Available) {
				return MIXER_ROUTING_DAC2_R;
			} else if (l1_Available) {
				return MIXER_ROUTING_DAC1_L;
			} else if (r1_Available) {
				return MIXER_ROUTING_DAC1_R;
			}
			break;

		case MIXER_ROUTING_DAC2_R:
			if(r2_Available) {
				return dest;
			} else if (l2_Available) {
				return MIXER_ROUTING_DAC2_L;
			} else if (r1_Available) {
				return MIXER_ROUTING_DAC1_R;
			} else if (l1_Available) {
				return MIXER_ROUTING_DAC1_L;
			}
			break;
	}
	return dest;
}

//-----------------------------------------------------------------------
#if 0
static inline void mixer_moveDataToOutput(uint8_t dest, const float panL, const float panR, int16_t* data,int16_t* outL,int16_t* outR,int16_t* outL2, int16_t* outR2)
{
	//check if a cable is in the selected out
	dest = mixer_checkOutJackAvailable(dest);

	uint8_t i;
	switch(dest)
	{

	case MIXER_ROUTING_DAC1_STEREO:
		for(i=0;i<OUTPUT_DMA_SIZE;i++)
		{
			*outL2 = data[i] * panL;
			outL2 += 2;

			*outR2 = data[i] * panR;
			outR2 += 2;
		}
		break;
	case MIXER_ROUTING_DAC2_STEREO:
		for(i=0;i<OUTPUT_DMA_SIZE;i++)
		{
			*outL = data[i] * panL;
			outL += 2;

			*outR = data[i] * panR;
			outR += 2;
		}
		break;
	case MIXER_ROUTING_DAC1_L:
		for(i=0;i<OUTPUT_DMA_SIZE;i++)
		{
			*outL2 = data[i];
			outL2 += 2;
		}
		break;
	case MIXER_ROUTING_DAC1_R:
		for(i=0;i<OUTPUT_DMA_SIZE;i++)
		{
			*outR2 = data[i];
			outR2 += 2;
		}
		break;
	case MIXER_ROUTING_DAC2_L:
		for(i=0;i<OUTPUT_DMA_SIZE;i++)
		{
			*outL = data[i];
			outL += 2;
		}
		break;
	case MIXER_ROUTING_DAC2_R:
		for(i=0;i<OUTPUT_DMA_SIZE;i++)
		{
			*outR = data[i];
			outR += 2;
		}
		break;
	}
}
#endif
//-----------------------------------------------------------------------
#if 0
static float fastTanh(float var)
{
   if(var < -1.95f)     return -1.0f;
   else if(var > 1.95f) return  1.0f;
   else					return  4.15f*var/(4.29f+var*var);
}




double ecc83(float x, float v)
{
	/*
	double input = x -0.05*v*x +0.01*v;//(h100f(x -0.05*v*x +0.01*v))*(1.0+0.55*v) +0.55*v;
	input += 1.0; // [0:2]
	input *= 64.0;
	uint8_t itg = input;
	float frac = input-itg;
	double val;
	if(itg<127)
		val = (1.0-frac) * ecc83Table[itg] + frac * ecc83Table[itg+1];
	else val = ecc83Table[127];
	val = val *(1.0+0.55*v) +0.55*v;
	//if(val>0.999999)val =0.999999;
	return val;
	*/
}

void mixer_saturateOutputs(float gain,  int16_t* outL,int16_t* outR,int16_t* outL2, int16_t* outR2)
{
    gain = 1+gain*2;
    //float v = gain
	for(uint32_t i=0;i<OUTPUT_DMA_SIZE;i++)
	{
		/*
		*outR = __SSAT((int32_t)(ecc83(*outR/32768.0f, gain) * 32768.0f), 16); ;
		outR += 2;

		*outL =  __SSAT((int32_t)(ecc83(*outL/32768.0f, gain) * 32768.0f), 16); ;
		outL += 2;
		*/

		*outR2 =  __SSAT((int32_t)(ecc83(*outR2/32768.0f*gain, 1.) * 32768.0f), 16); ;
		outR2 += 2;

		*outL2 =  __SSAT((int32_t)(ecc83(*outL2/32768.0f*gain, 1.) * 32768.0f), 16); ;
		outL2 += 2;
	}
}
#endif
//-----------------------------------------------------------------------
IN_ITCM_RAM static inline void mixer_addDataToOutputFilteredPan(uint8_t dest, const float pan,  int16_t* data,int16_t* outL,int16_t* outR,int16_t* outL2, int16_t* outR2, int16_t *fxBuffer, OnePoleFilter* filter)
{


	//check if a cable is in the selected out
	dest = mixer_checkOutJackAvailable(dest);
	//assert_param(dest <= MIXER_ROUTING_DAC2_R);

	//TODO may be possible to optimize here using both halfwords of add for stereo mixing
	uint8_t i;
	switch(dest)
	{

	case MIXER_ROUTING_FX_BUS:
#if 0
		for(i=0;i<OUTPUT_DMA_SIZE;i++)
		{
			fxBuffer[i] = __QADD16(fxBuffer[i],data[i]) & 0xFFFF;
		}
#else
		for(i=0;i<OUTPUT_DMA_SIZE;i++)
		{

			//----
			float mixPan 	= calcOnePole(filter, pan);
			float panL = sqrtf((127-mixPan)/127.f);
			float panR = sqrtf(mixPan/127.f);
			//----
			int32_t y;
			int32_t x;
			y = *((int32_t*)fxBuffer);
			x = __PKHBT( (int16_t)(data[i] * panL), (int16_t)(data[i] * panR), 16);

			*((int32_t*)fxBuffer) = __QADD16(x, y);
			fxBuffer += 2;
		}
#endif
		break;

	case MIXER_ROUTING_DAC1_STEREO:
		for(i=0;i<OUTPUT_DMA_SIZE;i++)
		{
			//----
			float mixPan 	= calcOnePole(filter, pan);
			float panL = sqrtf((127-mixPan)/127.f);
			float panR = sqrtf(mixPan/127.f);
			//----
#if 1
			int32_t y;
			int32_t x;
			y = *((int32_t*)outL2);
			//x = ((int16_t)(data[i] * panL)& 0xFFFF) | (((int16_t)(data[i] * panR)& 0xFFFF)<<16);
			x = __PKHBT( (int16_t)(data[i] * panL), (int16_t)(data[i] * panR), 16);
			*((int32_t*)outL2) = __QADD16(x, y);
			outL2 += 2;
#else


			*outL2 = __QADD16(*outL2,(int16_t)(data[i] * panL)) & 0xFFFF;
			outL2 += 2;

			*outR2 = __QADD16(*outR2,(int16_t)(data[i] * panR)) & 0xFFFF;
			outR2 += 2;
#endif
		}
		break;
	case MIXER_ROUTING_DAC2_STEREO:
		for(i=0;i<OUTPUT_DMA_SIZE;i++)
		{
			//----
			float mixPan 	= calcOnePole(filter, pan);
			float panL = sqrtf((127-mixPan)/127.f);
			float panR = sqrtf(mixPan/127.f);
			//----
#if 1
			int32_t x,y;
			y = *((int32_t*)outL);
			//simdBuffer x;
			//x = ((int16_t)(data[i] * panL)& 0xFFFF) | (((int16_t)(data[i] * panR)& 0xFFFF)<<16);
			//*((int32_t*)outL) = __SADD16(x, y);
			//x.word[0] = data[i] * panL;
			//x.word[1] = data[i] * panR;
			x = __PKHBT( (int16_t)(data[i] * panL), (int16_t)(data[i] * panR), 16);
			//x = __PKHBT(data[i] * panL, data[i] * panR, 16);
			*((int32_t*)outL) = __QADD16(x, y);
			outL += 2;
#else
			*outL = __QADD16(*outL,(int16_t)(data[i] * panL)) & 0xFFFF;
			outL += 2;

			*outR = __QADD16(*outR,(int16_t)(data[i] * panR)) & 0xFFFF;
			outR += 2;
#endif
		}
		break;
	case MIXER_ROUTING_DAC1_L:
		for(i=0;i<OUTPUT_DMA_SIZE;i++)
		{

			*outL2 = __QADD16(*outL2,data[i]);
			outL2 += 2;
		}
		break;
	case MIXER_ROUTING_DAC1_R:
		for(i=0;i<OUTPUT_DMA_SIZE;i++)
		{
			*outR2 = __QADD16(*outR2,data[i]) ;
			outR2 += 2;
		}
		break;
	case MIXER_ROUTING_DAC2_L:
		for(i=0;i<OUTPUT_DMA_SIZE;i++)
		{
			*outL = __QADD16(*outL,data[i]);
			outL += 2;
		}
		break;
	case MIXER_ROUTING_DAC2_R:
		for(i=0;i<OUTPUT_DMA_SIZE;i++)
		{
			*outR = __QADD16(*outR,data[i]);
			outR += 2;
		}
		break;

	}
}
//#pragma GCC pop_options
//-----------------------------------------------------------------------
//LICHOMAT v0.5: bit v set: voice v is silent until its next trigger (voices_silent()), and the voice
//scheduler drops its phase. In flash, called once per block: inlined, GCC's jump threading makes
//the six checks 916 B of ITCM
__attribute__((noinline)) static uint8_t mixer_silentVoices(void)
{
	uint8_t silent = 0;
	for(uint8_t v = 0; v < VOICES_COUNT; v++)
		if(voices_silent(v))
			silent |= (uint8_t)(1u << v);
	return silent;
}
//-----------------------------------------------------------------------
//LICHOMAT v0.5: voice v's block with the voice scheduler's splits (plan v0.5 Task 7, spec 4.2),
//with the persistent note phase phi (S13 amended): a note started at k has its control steps at
//k of every block, 64 samples each, until the voice's next record.
//- a phase split at phi: [0, phi) ends the step that began at phi in the block before, then the
//  note's next step; skipped when a record at k <= phi cuts that step (the old note's tail);
//  the LFOs that the voice restarts step there too (v0.14): in block steps they are up to 63 samples
//  from the note, and one on its own filter made each hit another;
//- a record split at k: up to k with the values the voice has, then its records and the LFOs it
//  retriggers (S15), a control step, [k, 64), and the phase k;
//- both when phi < k: [0, phi), a step, [phi, k), the split, [k, 64);
//- otherwise one call of 64, as fw 1.7's six sections made it.
//The decimator runs over the whole block; [0, k) is mixed with the pan latch from before the
//split, [k, 64) with the new one (S14).
IN_ITCM_RAM static void mixer_voice(const uint8_t v, int16_t* sampleData, int16_t* output, int16_t* output2, int16_t* fxBusData)
{
	float panL0 = 0.f, panR0 = 0.f, panL, panR;
	const uint8_t k = vsched_split(v);
	const uint8_t phi = vsched_phaseStep(v);
	uint8_t pos = 0;
	if(phi)
	{
		voices_render(v, sampleData, phi);
		voices_redispatchLfos(v);
		voices_control(v);
		pos = phi;
	}
	if(k)
	{
		voices_render(v, sampleData + pos, (uint8_t)(k - pos));
		voices_pan(v, &panL0, &panR0);
		vsched_applySplit(v);
		voices_redispatchLfos(v);
		voices_control(v);
		pos = k;
	}
	voices_render(v, sampleData + pos, (uint8_t)(OUTPUT_DMA_SIZE - pos));
	//decimate voice
	mixer_decimateBlock(v, sampleData);
	//copy to selected dma buffer
	voices_pan(v, &panL, &panR);
	const uint8_t dest = mixer_checkOutJackAvailable(mixer_audioRouting[v]);
	if(k)
	{
		mixer_addSegment(dest, panL0, panR0, sampleData, 0, k, &output[0], &output[1], &output2[0], &output2[1], fxBusData);
		mixer_addSegment(dest, panL, panR, sampleData, k, (uint8_t)(OUTPUT_DMA_SIZE - k), &output[0], &output[1], &output2[0], &output2[1], fxBusData);
	}
	else
	{
		mixer_addSegment(dest, panL, panR, sampleData, 0, OUTPUT_DMA_SIZE, &output[0], &output[1], &output2[0], &output2[1], fxBusData);
	}
}
//-----------------------------------------------------------------------
//LICHOMAT v0.14: an LFO steps with the block, or with the notes of the voice that restarts it (mixer_voice())
static void mixer_lfo(Lfo *l)
{
	if((l->retrigger == 0) || (l->retrigger > VOICES_COUNT) || !vsched_phase((uint8_t)(l->retrigger - 1u)))
		lfo_dispatchNextValue(l);
	else	//until its voice's phase its last value holds, and not what the velocity has just written there: a buzz of one a block
		modNode_updateValue(&l->modTarget, l->modTarget.lastVal);
}
//-----------------------------------------------------------------------
//LICHOMAT v0.14: the effects on the mix read their values once a block, after the voices: what a hit in the block wrote
//over an LFO's, its velocity or its step's own, they would have for this block alone, a click
static void mixer_lfoOnMix(Lfo *l)
{
	if(playTarget_onMix(l->modTarget.destination) && (l->modTarget.amount != 0.f))
		modNode_updateValue(&l->modTarget, l->modTarget.lastVal);
}
//-----------------------------------------------------------------------
//LICHOMAT v0.14: the kick's pitch, which the bed under the groove is tuned to: what voice 1 has played since START, with
//this kit; before that, as in an intro where it is muted, what the pattern has for it
static float mixer_kickPitch(uint8_t struck, uint8_t running, uint8_t kit)
{
	static INDTCMZ uint8_t played, was;
	played = running && (struck || (played && (kit == was)));
	was = kit;
	return played ? voiceArray[0].osc.freq : osc_noteFreq(&voiceArray[0].osc, seq_firstNote(0));
}
//-----------------------------------------------------------------------
//LICHOMAT v0.14: the loudest fader of the voices that have played since START, for the echo; less than 0 if none ever has. One
//that is muted for a break is still one of them, however long, or the echo would change in the middle of it; and until something
//plays after START it is those of before
static float mixer_loudestFader(uint8_t struck)
{
	static INDTCMZ uint8_t played, was, anew;
	const uint8_t runs = seqc_isRunning();
	float most = -1.f;
	anew |= runs && !was;
	was = runs;
	if(struck)
	{
		played = (uint8_t)((anew ? 0 : played) | struck);
		anew = 0;
	}
	for(uint8_t v = 0; v < VOICES_COUNT; v++)
		if(played & (1u << v))
			most = fmaxf(most, adc_getFaderVolume(v));
	return most;
}
//-----------------------------------------------------------------------
//LICHOMAT v0.4, v0.10, v0.14: the effects on the whole mix. Out of the ITCM, which has no room for them
static void __attribute__((noinline)) mixer_effects(int16_t *output, int16_t *output2, int16_t *fxBusData)
{
	//LICHOMAT v0.14: what the bed under the groove is tuned to, and whether voice 1, the kick, was struck to be heard
	const uint8_t struck = vsched_struck(), off = seq_isTrackMuted(0) || (adc_getFaderVolume(0) <= 0.01f);
	const uint8_t running = (seqc_state() == SEQC_RUNNING) && !seqc_clockLost(), kit = menu_loadedPresetNr[CURRENT_KIT];
	perfFx_groove(mixer_kickPitch(struck & 1u, running, kit), off ? PERFFX_KICK_OFF : (struck & 1u) ? PERFFX_STRUCK : 0,
			running, seqc_position(), kit, (uint16_t)(seq_activePattern | (preset_projectLoads << 8)));
	FxBus_process(fxBusData, &output[0], &output[1], &output2[0], &output2[1], OUTPUT_DMA_SIZE);
	djFilter_process(output, output2, OUTPUT_DMA_SIZE);	//LICHOMAT v0.4: the DJ filter on both stereo outputs (plan D39)
	//LICHOMAT v0.11: after the filter, so the echo and the space ring on while the mix goes under, and the
	//filter's resonance feeds them; the last stage rounds the peaks
	perfFx_mix(mixer_loudestFader(struck), struck != 0, djFilter_on());
	perfFx_process(output, output2, OUTPUT_DMA_SIZE);	//LICHOMAT v0.10: dub, void, dirt on the whole mix
}
//-----------------------------------------------------------------------
IN_ITCM_RAM void mixer_calcNextSampleBlock(int16_t* output,int16_t* output2)
{

	r2_Available = (switch_r2_GPIO_Port->IDR & switch_r2_Pin)>0;
	l1_Available = (switch_l1_GPIO_Port->IDR & switch_l1_Pin)>0;
	l2_Available = (switch_l2_GPIO_Port->IDR & switch_l2_Pin)>0;
	r1_Available = (switch_r1_GPIO_Port->IDR & switch_r1_Pin)>0;

	//LICHOMAT v0.5: the voice scheduler's plan of this block (a silent voice back on the block
	//grid first), and its records at offset 0 before the control path, where fw 1.7's triggers
	//came (plan v0.5 Task 7, S12)
	vsched_beginBlock(mixer_silentVoices());
	vsched_applyPhase0();

	modNode_beginBlock();
	//re assign velocity modulation
	modNode_reassignVeloMod();

	//calc and dispatch LFO
	mixer_lfo(&voiceArray[0].lfo);
	mixer_lfo(&voiceArray[1].lfo);
	mixer_lfo(&voiceArray[2].lfo);
	mixer_lfo(&snareVoice.lfo);
	mixer_lfo(&cymbalVoice.lfo);
	mixer_lfo(&hatVoice.lfo);

	//update filter frequencies, then calc async, in fw 1.7's order; LICHOMAT v0.5: a voice with a
	//phase (S13) keeps its note's step until its phase
	for(uint8_t v = 0; v < VOICES_COUNT; v++)
		if(!vsched_phase(v))
			voices_filter(v);
	for(uint8_t v = 0; v < VOICES_COUNT; v++)
		if(!vsched_phase(v))
			voices_async(v);

	//an array to store intermediate voice samples befor output distribution; LICHOMAT v0.5:
	//4-byte aligned, as the voices' pair loops read it at an even offset
	//LICHOMAT v0.13: longer than the block: the loops read ahead (ordered.h), the compressor two stereo samples
	__attribute__((aligned(4))) int16_t sampleData[OUTPUT_DMA_SIZE + DSP_AHEAD];
	__attribute__((aligned(4))) int16_t fxBusData[OUTPUT_DMA_SIZE*2 + DSP_AHEAD];

	const uint8_t pos = 0;

	//Clear is necessary, otherwise we keep trash data on non routed outputs
	bufferTool_clearBuffer(output,OUTPUT_DMA_SIZE*2);
	bufferTool_clearBuffer(output2,OUTPUT_DMA_SIZE*2);

	bufferTool_clearBuffer(fxBusData,OUTPUT_DMA_SIZE*2);

	//LICHOMAT v0.5: the six voices in fw 1.7's order: Drum 1-3, snare, cymbal, hi-hat
	for(uint8_t v = 0; v < VOICES_COUNT; v++)
		mixer_voice(v, sampleData, &output[pos], &output2[pos], fxBusData);
	mixer_lfoOnMix(&voiceArray[0].lfo);
	mixer_lfoOnMix(&voiceArray[1].lfo);
	mixer_lfoOnMix(&voiceArray[2].lfo);
	mixer_lfoOnMix(&snareVoice.lfo);
	mixer_lfoOnMix(&cymbalVoice.lfo);
	mixer_lfoOnMix(&hatVoice.lfo);

	mixer_effects(&output[pos], &output2[pos], fxBusData);
}
