/*
 * Oscillator.c
 *
 *  Created on: 02.04.2012
 *
 * Copyright (C) 2012-2026 Erica Synths
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * This file is part of the LXR firmware. It is licensed under the GNU General
 * Public License version 3, with the additional permission and terms in
 * NOTICE.md. See LICENSE and NOTICE.md in the root of the repository.
 */


#include "Soundengine/DSPAudio/Oscillator.h"
#include "Soundengine/DSPAudio/f2u32.h"
#include "Soundengine/DSPAudio/ordered.h"	//LICHOMAT v0.12
#include "Soundengine/DSPAudio/random.h"
#include "Soundengine/DSPAudio/Samples.h"
#include "Soundengine/MIDI/MidiParser.h"
#include "Soundengine/MIDI/MidiNoteNumbers.h"
#include "Soundengine/Sequencer/sequencer.h"
#include <string.h>

static __inline uint32_t freq2PhaseIncr(const float f) //4096
{
	return f2u32_sat((((TABLESIZE*f)/REAL_FS))*1048576) ; // 1048576 <-> (<<20)
}
//TODO die phaseInc berechnung kann man doch sicher per LUT machen!
//-----------------------------------------------------------
static __inline uint8_t fast_log2 (const uint32_t val)
{
	return 31-__CLZ(val);
}
//-----------------------------------------------------------
static __inline int freqToMidiNote(const float f)
{
	//LICHOMAT: a negative frequency (pitch modulation below 0) gives 0 as on the device (F17)
	return (12*fast_log2(f2u32_sat(f/440.f)))+70;
}
//-----------------------------------------------------------
static __inline uint8_t freqToTableIndex(const float f)
{
	return freqToMidiNote(f)/12;
}
//-----------------------------------------------------------

//-----------------------------------------------------------
static __inline uint32_t freq2PhaseIncr1024(const float f)
{
	return f2u32_sat((((1024*f)/REAL_FS))*4194304) ; //(<<22)
}
//-----------------------------------------------------------
static __inline uint32_t freq2PhaseIncr32767(const float f)
{
	return f2u32_sat((((1024*f)/REAL_FS))*131072) ; //(<<17)
}
//-----------------------------------------------------------
//LICHOMAT v0.12: the table oscillators, fw 1.7's arithmetic (integers, and one multiplication by the gain) at a
//third of its time. The phase and the tables' sizes stay in registers, the interpolation is the upper half of one
//32 x 32 bit multiplication, and the samples to come are read in the gaps of this one's conversions (ordered.h;
//the names end in the step of the pipeline a value belongs to). A gain of 1 (the FM oscillators) needs no float.
//A table's last sample interpolates towards its first one: the sine's own guard sample is the same value.
//A table has 2^bits samples, from the phase's upper bits; the rest of the phase is the fraction.
//(d << bits) * frac / 2^32, rounded down, is d * frac / 2^(32 - bits)
DSP_INLINE int32_t osc_mulHigh(const int32_t a, const uint32_t frac) { return (int32_t)(((int64_t)a*(int32_t)frac)>>32); }
//-----------------------------------------------------------
DSP_INLINE void osc_plainBlock(OscInfo* osc, const int16_t* const table, const uint32_t bits, int16_t* buf, const uint8_t size, const float gain)
{
	const uint32_t shift = 32 - bits, mask = (1u<<bits) - 1u, fracMask = (1u<<(32 - bits)) - 1u;
	const uint32_t inc = osc->phaseInc;
	const int16_t* const end = buf + size;
	uint32_t phase = osc->phase;
	osc->phase = phase + size*inc;
	if(gain == 0.f)
	{
		memset(buf, 0, size*sizeof(int16_t));
		return;
	}
	uint32_t i0 = phase>>shift;
	uint32_t frac = phase & fracMask;
	int32_t a = table[i0];
	int32_t b = table[(i0 + 1) & mask];
	phase += inc;
	if(gain == 1.f)
	{
		do
		{
			int32_t d1 = b - a;
			i0 = phase>>shift;
			d1 *= 1<<bits;
			uint32_t next = i0 + 1;
			const int32_t h1 = osc_mulHigh(d1, frac);
			next &= mask;
			*buf++ = a + h1;
			b = table[next];
			a = table[i0];
			frac = phase & fracMask;
			phase += inc;
		} while(buf != end);
		return;
	}
	float f1 = dsp_float(dsp_load(a + osc_mulHigh((b - a)*(1<<bits), frac)));
	i0 = phase>>shift;
	frac = phase & fracMask;
	a = table[i0];
	b = table[(i0 + 1) & mask];
	do
	{
		int32_t d1 = b - a;
		phase += inc;
		d1 *= 1<<bits;
		const float g2 = f1*gain;
		i0 = phase>>shift;
		const int32_t h1 = osc_mulHigh(d1, frac);
		frac = phase & fracMask;
		const dsp_word_t t2 = dsp_trunc(g2);
		const int32_t o1 = a + h1;
		const dsp_word_t w1 = dsp_load(o1);
		uint32_t next = i0 + 1;
		next &= mask;
		f1 = dsp_float(w1);
		a = table[i0];
		const int32_t out = dsp_store(t2);
		b = table[next];
		*buf++ = out;
	} while(buf != end);
}
//-----------------------------------------------------------
//the phase of a sample is the phase plus the FM signal times its amount, from bit modShift on. Returns the last
//sample without the gain
DSP_INLINE int32_t osc_fmBlock(OscInfo* osc, const int16_t* const table, const uint32_t bits, const int16_t* mod, const uint32_t modShift, int16_t* buf, const uint8_t size, const float gain)
{
	const uint32_t shift = 32 - bits, mask = (1u<<bits) - 1u, fracMask = (1u<<(32 - bits)) - 1u;
	const uint32_t inc = osc->phaseInc;
	const float fmMod = osc->fmMod;
	const int16_t* const end = buf + size;
	uint32_t phase = osc->phase;
	osc->phase = phase + size*inc;
	uint32_t index = phase + (f2u32_sat(*mod++*fmMod)<<modShift);
	uint32_t i1 = index>>shift;
	int32_t a = table[i1];
	int32_t h = osc_mulHigh((table[(i1 + 1) & mask] - a)*(1<<bits), index & fracMask);
	phase += inc;
	uint32_t mod0 = f2u32_sat(*mod++*fmMod);
	if(gain == 1.f)
	{
		do
		{
			const int32_t m0 = *mod++;
			*buf++ = a + h;
			const dsp_word_t w0 = dsp_load(m0);
			index = phase + (mod0<<modShift);
			i1 = index>>shift;
			const float f0 = dsp_float(w0);
			uint32_t next = i1 + 1;
			a = table[i1];
			next &= mask;
			phase += inc;
			const float p0 = f0*fmMod;
			int32_t d1 = table[next];
			const uint32_t frac = index & fracMask;
			d1 -= a;
			const dsp_word_t t0 = dsp_truncU(p0);
			d1 *= 1<<bits;
			h = osc_mulHigh(d1, frac);
			mod0 = dsp_store(t0);
		} while(buf != end);
		return end[-1];
	}
	int32_t o2;
	do
	{
		const int32_t m0 = *mod++;
		o2 = a + h;
		const dsp_word_t w2 = dsp_load(o2);
		index = phase + (mod0<<modShift);
		const dsp_word_t w0 = dsp_load(m0);
		i1 = index>>shift;
		const float f2 = dsp_float(w2);
		const float f0 = dsp_float(w0);
		uint32_t next = i1 + 1;
		a = table[i1];
		next &= mask;
		const float g2 = f2*gain;
		phase += inc;
		const float p0 = f0*fmMod;
		int32_t d1 = table[next];
		const uint32_t frac = index & fracMask;
		const dsp_word_t t2 = dsp_trunc(g2);
		d1 -= a;
		const dsp_word_t t0 = dsp_truncU(p0);
		d1 *= 1<<bits;
		h = osc_mulHigh(d1, frac);
		const int32_t out = dsp_store(t2);
		*buf++ = out;
		mod0 = dsp_store(t0);
	} while(buf != end);
	return o2;
}
//-----------------------------------------------------------
IN_ITCM_RAM DSP_ORDERED void calcSineBlock(OscInfo* osc, int16_t* buf, const uint8_t size ,const float gain)
{
	osc_plainBlock(osc, sine_table, 12, buf, size, gain);
}
//-----------------------------------------------------------
int16_t calcSine(OscInfo* osc)
{
	const uint32_t oscPhase = osc->phase;
	int16_t oscOut;

	const uint32_t index =  oscPhase;
	uint32_t  itg	= index>>20;

#if INTERPOLATE_OSC
	oscOut = sine_table[itg++];
	//float frac	= (index&0x7ffff)*0.0000019073486328125f;
	//oscOut += frac*(sine_table[itg] - oscOut);
	uint32_t frac = index&0xFFFFF;
	oscOut = oscOut + (int16_t)(((int64_t)(sine_table[itg] - oscOut) * frac)   >>20);
#else
	oscOut = sine_table[itg];
#endif

	osc->phase = oscPhase + osc->phaseInc;
	osc->output = oscOut;
	return oscOut;
}

//-----------------------------------------------------------
IN_ITCM_RAM DSP_ORDERED void calcFmSineBlock(OscInfo* osc, int16_t* modBuffer, int16_t* buf, uint8_t size,const float gain)
{
	osc_fmBlock(osc, sine_table, 12, modBuffer, 17, buf, size, gain);
}
//-----------------------------------------------------------
int16_t calcFmSine(OscInfo* osc, OscInfo* modOsc)
{
	const uint32_t oscPhase 	= osc->phase;
	int16_t oscOut ;

	const uint32_t index =  oscPhase + ((f2u32_sat(modOsc->output*osc->fmMod))<<17);
	uint32_t  itg	= index>>20;

#if INTERPOLATE_FM_OSC
	oscOut = sine_table[itg++];
	//const float frac	= (index&0x7ffff)*0.0000019073486328125f;
	//oscOut += frac*(sine_table[itg] - oscOut);
	uint32_t frac = index&0xFFFFF;
	oscOut = oscOut + (int16_t)(((int64_t)(sine_table[itg] - oscOut) * frac)   >>20);
#else
	oscOut = sine_table[itg];
#endif

	osc->phase = oscPhase + osc->phaseInc;
	osc->output = oscOut;
	return oscOut;
};
//---------------------------------------------------------------
IN_ITCM_RAM DSP_ORDERED void calcFmBlock(OscInfo* osc, const int16_t table[][1024], int16_t* modBuffer, int16_t* buf, uint8_t size ,const float gain)
{
	//LICHOMAT: sample 1023 interpolates towards the row's own sample 0, not table[row][1024] (F9)
	osc->output = osc_fmBlock(osc, table[osc->tableOffset], 10, modBuffer, 19, buf, size, gain);
}
//-----------------------------------------------------------
void calcPwmFmBlock(OscInfo* osc, int16_t* modBuffer, int16_t* buf, uint8_t size ,const float gain, const float pwm)
{
	uint8_t i;
	for(i=0;i<size;i++)
	{
		const uint32_t oscPhase = osc->phase;
		int16_t oscOut ;
		const uint32_t index =  oscPhase + ((f2u32_sat(modBuffer[i]*osc->fmMod))<<19);
		//LICHOMAT: saturates at UINT32_MAX as on the device (F15)
		const uint32_t index2 = f2u32_sat(index + pwm * (UINT32_MAX/2));

		 uint32_t  itg	 = index>>22;
		 uint32_t  itg2 = index2>>22;

	#if INTERPOLATE_FM_OSC
		oscOut = sawTable[osc->tableOffset][itg++];
		//const float frac	= (index&0x003FFFFF)*2.38418579101562e-07f;
		//oscOut += frac*(sawTable[osc->tableOffset][itg] - oscOut);
		uint32_t frac = index & 0x3FFFFF;
		//LICHOMAT v0.6: each saw's sample 1023 interpolates towards the row's own sample 0, not sawTable[row][1024] (E4.11, B14)
		oscOut = oscOut + (int16_t)(((int64_t)(sawTable[osc->tableOffset][itg & 1023] - oscOut) * frac)   >>22);

		int16_t osc2Out = sawTable[osc->tableOffset][itg2++];// * -1;
		//const float frac	= (index&0x003FFFFF)*2.38418579101562e-07f;
		frac = index2 & 0x3FFFFF;
		//osc2Out += frac*(sawTable[osc->tableOffset][itg2] * -1 - osc2Out);
		osc2Out = osc2Out + (int16_t)(((int64_t)(sawTable[osc->tableOffset][itg2 & 1023] - osc2Out) * frac)   >>22);

		oscOut =  __QSUB16(oscOut,osc2Out);


	#else
		oscOut = sawTable[overtoneIndex][itg];
	#endif

		osc->phase = oscPhase + osc->phaseInc;
		osc->output = oscOut;
		buf[i] = oscOut * gain;
	}
}
//-----------------------------------------------------------
int16_t calcFm(OscInfo* osc, OscInfo* modOsc, const int16_t table[][1024])
{

	const uint32_t oscPhase = osc->phase;
	int16_t oscOut ;

	const uint32_t index =  oscPhase + ((f2u32_sat(modOsc->output*osc->fmMod))<<19);

	uint32_t  itg	= index>>22;

#if INTERPOLATE_FM_OSC
	oscOut = table[osc->tableOffset][itg++];
	//const float frac	= (index&0x003FFFFF)*2.38418579101562e-07f;
	//oscOut += frac*(table[osc->tableOffset][itg] - oscOut);
	uint32_t frac = index & 0x3FFFFF;
	oscOut = oscOut + (int16_t)(((int64_t)(table[osc->tableOffset][itg] - oscOut) * frac)   >>22);
#else
	oscOut = table[overtoneIndex][itg];
#endif

	osc->phase = oscPhase + osc->phaseInc;
	osc->output = oscOut;
	return oscOut;
}
//-----------------------------------------------------------
IN_ITCM_RAM void calcNextOscSampleFmBlock(OscInfo* osc, int16_t* modBuffer, int16_t* buf, uint8_t size ,const float gain, const float pwm)
{
	switch(osc->waveform)
		{
		case SINE:
			calcFmSineBlock(osc,modBuffer,buf,size,gain);
			break;

		case SAW:
			calcFmBlock(osc,sawTable,modBuffer,buf,size,gain);
			break;

		case TRI:
			calcFmBlock(osc, triTable, modBuffer,buf,size,gain);
			break;

		case REC:
			calcFmBlock(osc, recTable, modBuffer,buf,size,gain);
			break;

		case NOISE:
			//TODO FM noise - needed since its tuned digi noise!
			calcNoiseBlock(osc,buf,size,gain);
			break;

		case PWM:
			calcPwmFmBlock(osc,modBuffer,buf,size,gain, pwm);//calcSampleOscFmBlock(osc,modBuffer,buf,size,gain);
			break;

		default:
			// an unknown waveform (6-255 from a MIDI CC or a kit) is silent: the
			// user sample oscillator below writes nothing (E4.9)
			memset(buf, 0, size*sizeof(int16_t));
			calcUserSampleOscFmBlock(osc,modBuffer,buf,size,gain);
			break;

		}
}
//-----------------------------------------------------------
/*
int16_t calcNextOscSampleFm(OscInfo* osc,OscInfo* modOsc)
{
	switch(osc->waveform)
	{
	case SINE:
		return calcFmSine(osc,modOsc);
		break;

	case SAW:
		return calcFm(osc,modOsc,sawTable);
		break;

	case TRI:
		return calcFm(osc,modOsc, triTable);
		break;

	case REC:
		return calcFm(osc,modOsc,recTable);
		break;

	case NOISE:
		return calcNoise(osc);
		break;

	case PWM:
		return calcSampleOscFm(osc,modOsc);
		break;

	default:

		return 0;
		break;

	}
	return 0;
}
*/
//-----------------------------------------------------------
IN_ITCM_RAM void calcNoiseBlock(OscInfo* osc, int16_t* buf, const uint8_t size ,const float gain)
{
	int i;
	for(i=0;i<size;i++)
	{
		const uint32_t lastPhase = osc->phase;
		osc->phase += osc->phaseInc;

		if(lastPhase > osc->phase)
		{
			//overflow happened -> phaseWrapped
			osc->output = GetRngValue(); //normal pitched white noise
		}

		buf[i] = osc->output * gain;
	}
}
//-----------------------------------------------------------
int16_t calcNoise(OscInfo* osc)
{
	osc->phase += osc->phaseInc;

	//check overflow flag, ( if osc->phase == osc->phaseInc a reset occured ==> retrigger, too
	APSR_Type apsr;
	apsr.w = __get_APSR();
	if(apsr.b.V ||  (osc->phase == osc->phaseInc))
	{
		//overflow happened -> phaseWrapped

		uint16_t rnd = GetRngValue();
		if( rnd > 0x00ff)
		{
			if( rnd > 0x000f)
			{
				osc->output = 32767;
			}
			else
			{
				osc->output = -32768;
			}

		}
	}
	else
	{
			osc->output = 0;
	}
	return osc->output;
}
//-----------------------------------------------------------
IN_ITCM_RAM void calcNextOscSampleBlock(OscInfo* osc, int16_t* buf, const uint8_t size, const float gain, const float pwm)
{
	switch(osc->waveform)
		{
		case SINE:
			calcSineBlock(osc,buf,size, gain);
			break;

		case SAW:
			calcWavetableOscBlock(osc,sawTable,buf,size, gain);
			break;

		case TRI:
			calcWavetableOscBlock(osc,triTable,buf,size, gain);
			break;

		case REC:
			calcWavetableOscBlock(osc,recTable,buf,size, gain);
			break;

		case NOISE:
			calcNoiseBlock(osc,buf,size, gain);
			break;

		case PWM:
			calcPwmBlock(osc,buf,size, gain, pwm);
			break;

		default://sample playback
			// an unknown waveform (6-255 from a MIDI CC or a kit) is silent: the
			// buffer is the mixer's or a voice's, with an earlier block in it (E4.9)
			memset(buf, 0, size*sizeof(int16_t));
		//	if( osc->waveform - OSC_SAMPLE_START > sampleMemory_getNumSamples() ) return; // return if out of range

		//	calcUserSampleOscBlock(osc,buf,size, gain);
			break;
		}
}
//-----------------------------------------------------------
/*
int16_t calcNextOscSample(OscInfo* osc)
{
	switch(osc->waveform)
	{
	case SINE:
		return calcSine(osc);
		break;

	case SAW:
		return calcWavetableOsc(osc,sawTable);
		break;

	case TRI:
		return calcWavetableOsc(osc,triTable);
		break;

	case REC:
		return calcWavetableOsc(osc,recTable);
		break;

	case NOISE:
		return calcNoise(osc);
		break;

	case CRASH:
		return calcSampleOsc(osc);
		break;

	default:

		return 0;
		break;

	}
	return 0;
};
*/
//---------------------------------------------------------------
IN_ITCM_RAM DSP_ORDERED void calcWavetableOscBlock(OscInfo* osc, const int16_t table[][1024], int16_t* buf, const uint8_t size ,const float gain)
{
	//LICHOMAT: sample 1023 interpolates towards the row's own sample 0, not table[row][1024] (F9)
	osc_plainBlock(osc, table[osc->tableOffset], 10, buf, size, gain);
}

//---------------------------------------------------------------
int16_t calcWavetableOsc(OscInfo* osc,  const int16_t table[][1024])
{
	const uint32_t oscPhase = osc->phase;
	int16_t oscOut ;

	uint32_t  itg	= oscPhase>>22;

#if INTERPOLATE_OSC
	//todo use ldm instead of ldr to laod multiple values from memory
	oscOut = table[osc->tableOffset][itg++];
	//const float frac = (itg&0x003FFFFF)*2.38418579101562e-07f; //2.38... => 1.f/0x3fffff
	//oscOut += frac*(table[osc->tableOffset][itg] - oscOut);
	uint32_t frac = oscPhase & 0x3FFFFF;
	oscOut = oscOut + (int16_t)(((int64_t)(table[osc->tableOffset][itg] - oscOut) * frac)   >>22);
#else
	oscOut = table[osc->tableOffset][itg];
#endif

	osc->phase = oscPhase + osc->phaseInc;
	osc->output = oscOut;
	return oscOut;

};

//------------------------------------------------------------------
/*
void calcSampleOscFmBlock(OscInfo* osc,int16_t* modBuffer, int16_t* buf, uint8_t size ,const float gain)
{
	uint8_t i;
	for(i=0;i<size;i++)
	{
		const uint32_t oscPhase 	= osc->phase;
		int16_t oscOut ;

		const uint32_t index =  oscPhase + ((f2u32_sat(modBuffer[i]*osc->fmMod))<<14);
		uint32_t  itg	= index>>17;

	#if INTERPOLATE_FM_OSC
		oscOut = crashSample[itg++];
		const float frac	= (index&20000)*0.00000762939453125f;//=> * 1/0x20000
		oscOut += frac*(crashSample[itg] - oscOut);
	#else
		oscOut = crashSample[itg];
	#endif

		oscOut = (oscOut - 127)*256;

		osc->phase = oscPhase + osc->phaseInc;
		osc->output = oscOut;
		buf[i] = oscOut * gain;
	}
}
*/
//------------------------------------------------------------------
/*
int16_t calcSampleOscFm(OscInfo* osc, OscInfo* modOsc)
{

	const uint32_t oscPhase 	= osc->phase;
	int16_t oscOut ;

	const uint32_t index =  oscPhase + ((f2u32_sat(modOsc->output*osc->fmMod))<<14);
	uint32_t  itg	= index>>17;

#if INTERPOLATE_FM_OSC
	oscOut = crashSample[itg++];
	const float frac	= (index&20000)*0.00000762939453125f;//=> * 1/0x20000
	oscOut += frac*(crashSample[itg] - oscOut);
#else
	oscOut = crashSample[itg];
#endif

	oscOut = (oscOut - 127)*256;

	osc->phase = oscPhase + osc->phaseInc;
	osc->output = oscOut;
	return oscOut;
};
*/
//------------------------------------------------------------------
void calcUserSampleOscFmBlock(OscInfo* osc,int16_t* modBuffer, int16_t* buf, uint8_t size ,const float gain)
{
#if 0
	//TODO optimize performance by moving sampleInfo to oscillator struct
	SampleInfo info = sampleMemory_getSampleInfo(osc->waveform - OSC_SAMPLE_START);

	//cast sample data to signed int16_t array
	int16_t* sampleData = (int16_t*)((int8_t*)(info.offset));

	uint8_t i;
	for(i=0;i<size;i++)
	{
		const uint32_t oscPhase 	= osc->phase;
		int16_t oscOut ;

		const uint32_t index =  oscPhase + ((f2u32_sat(modBuffer[i]*osc->fmMod))<<14);
		uint32_t  itg	= index>>17;

	#if INTERPOLATE_FM_OSC
		oscOut = sampleData[itg++];
		const float frac	= (index&20000)*0.00000762939453125f;//=> * 1/0x20000
		oscOut += frac*(sampleData[itg] - oscOut);
	#else
		oscOut = sampleData[itg];
	#endif

		//one shot
		if(itg < info.size)
		{
			osc->phase = oscPhase + osc->phaseInc;
		}
		osc->output = oscOut;
		buf[i] = oscOut * gain;
	}
#endif
}
//---------------------------------------------------------------
void calcUserSampleOscBlock(OscInfo* osc, int16_t* buf, const uint8_t size ,const float gain)
{
#if 0
	//TODO optimize performance by moving sampleInfo to oscillator struct
	SampleInfo info = sampleMemory_getSampleInfo(osc->waveform - OSC_SAMPLE_START);

	//cast sample data to signed int16_t array
	int16_t* sampleData = (int16_t*)((int8_t*)(info.offset));

	uint8_t i;
	for(i=0;i<size;i++)
	{
		const uint32_t oscPhase = osc->phase;
		int16_t oscOut ;
		uint32_t  itg	= oscPhase>>17;


	#if INTERPOLATE_OSC

		oscOut = sampleData[itg++];
		const float frac = (oscPhase&20000)*0.00000762939453125f;//=> * 1/0x20000
		oscOut += frac*(sampleData[itg] - oscOut);
	#else
		oscOut = sampleData[itg];
	#endif
	//	oscOut = (oscOut - 127)*256;

		//one shot
		if(itg < info.size)
		{
			osc->phase = oscPhase + osc->phaseInc;
		}
		buf[i] = oscOut * gain;
	}
#endif
}
//---------------------------------------------------------------
/*
void calcSampleOscBlock(OscInfo* osc, int16_t* buf, const uint8_t size ,const float gain)
{
	uint8_t i;
	for(i=0;i<size;i++)
	{
		const uint32_t oscPhase = osc->phase;
		int16_t oscOut ;
		uint32_t  itg	= oscPhase>>17;


	#if INTERPOLATE_OSC
		//todo use ldm instead of ldr to laod multiple values from memory
		oscOut = crashSample[itg++];
		const float frac = (oscPhase&20000)*0.00000762939453125f;//=> * 1/0x20000
		oscOut += frac*(crashSample[itg] - oscOut);
	#else
		oscOut = crashSample[itg];
	#endif
		oscOut = (oscOut - 127)*256;

		osc->phase = oscPhase + osc->phaseInc;
		buf[i] = oscOut * gain;
	}
}
*/
//-----------------------------------------------------------
IN_ITCM_RAM void calcPwmBlock(OscInfo* osc, int16_t* buf, uint8_t size ,const float gain, const float pwm)
{



	uint8_t i;
	for(i=0;i<size;i++)
	{
		const uint32_t oscPhase = osc->phase;
		const uint32_t oscPhase2 = f2u32_sat(osc->phase + pwm * (UINT32_MAX/2));	//LICHOMAT: F15
		int16_t oscOut ;
		uint32_t  itg	= oscPhase>>22;
		uint32_t  itg2	= oscPhase2>>22;


		#if INTERPOLATE_FM_OSC
			oscOut = sawTable[osc->tableOffset][itg++];
			//const float frac	= (oscPhase&0x003FFFFF)*2.38418579101562e-07f;
			//const float frac = (itg&0x003FFFFF)*2.38418579101562e-07f;
			//oscOut += frac*(sawTable[osc->tableOffset][itg] - oscOut);
			uint32_t frac = oscPhase & 0x3FFFFF;
			//LICHOMAT v0.6: each saw's sample 1023 interpolates towards the row's own sample 0, not sawTable[row][1024] (E4.11, B14)
			oscOut = oscOut + (int16_t)(((int64_t)(sawTable[osc->tableOffset][itg & 1023] - oscOut) * frac)   >>22);

			int16_t osc2Out = sawTable[osc->tableOffset][itg2++] ;//* -1;
			//const float frac	= (index&0x003FFFFF)*2.38418579101562e-07f;
			//osc2Out += frac*(sawTable[osc->tableOffset][itg2] * -1 - osc2Out);
			frac = oscPhase2 & 0x3FFFFF;
			osc2Out = osc2Out + (int16_t)(((int64_t)(sawTable[osc->tableOffset][itg2 & 1023] - osc2Out) * frac)   >>22);

			oscOut =  __QSUB16(oscOut,osc2Out);

		#else
			oscOut = sawTable[overtoneIndex][itg];
		#endif

			osc->phase = oscPhase + osc->phaseInc;
			osc->output = oscOut;
			buf[i] = oscOut * gain;
	}
}
//---------------------------------------------------------------
/*
int16_t calcSampleOsc(OscInfo* osc)
{
	const uint32_t oscPhase = osc->phase;
	int16_t oscOut ;

	uint32_t  itg	= oscPhase>>17;

#if INTERPOLATE_OSC
	//todo use ldm instead of ldr to laod multiple values from memory
	oscOut = crashSample[itg++];
	const float frac = (oscPhase&20000)*0.00000762939453125f;//=> * 1/0x20000
	oscOut += frac*(crashSample[itg] - oscOut);
#else
	oscOut = crashSample[itg];
#endif
	oscOut = (oscOut - 127)*256;

	osc->phase = oscPhase + osc->phaseInc;
	osc->output = oscOut;
	return oscOut;

};
*/
 //-----------------------------------------------------------
void osc_calcSineFreq(OscInfo* osc)
{
	osc->phaseInc = freq2PhaseIncr(osc->freq* osc->pitchMod*osc->modNodeValue);
}
//-----------------------------------------------------------
void osc_calcNoiseFreq(OscInfo* osc)
{
	osc_calcSineFreq(osc);
}
//-----------------------------------------------------------
void osc_calcWavetableFreq(OscInfo* osc)
{
	const float currentFreq = osc->freq*osc->pitchMod*osc->modNodeValue;
	osc->phaseInc = freq2PhaseIncr1024(currentFreq);

	const uint8_t overtoneIndex = freqToTableIndex(currentFreq);
	osc->tableOffset = overtoneIndex>10?10:overtoneIndex;
}
//-----------------------------------------------------------
void osc_calcSampleFreq(OscInfo* osc)
{
	const float currentFreq = osc->freq*osc->pitchMod*osc->modNodeValue;
	osc->phaseInc = freq2PhaseIncr32767(currentFreq);
}
//-----------------------------------------------------------
void osc_calcUserSampleFreq(OscInfo* osc)
{
	const float currentFreq = osc->freq*osc->pitchMod*osc->modNodeValue;
	osc->phaseInc = freq2PhaseIncr32767(currentFreq);
}
//-----------------------------------------------------------
 void osc_setFreq(OscInfo* osc)
 {
		switch(osc->waveform)
		{
		case SINE:
			osc_calcSineFreq(osc);
			break;

		case SAW:
			osc_calcWavetableFreq(osc);
			break;

		case TRI:
			osc_calcWavetableFreq(osc);
			break;

		case REC:
			osc_calcWavetableFreq(osc);
			break;

		case NOISE:
			osc_calcNoiseFreq(osc);
			break;


		case PWM:
			osc_calcWavetableFreq(osc);
			break;

		//samples
		default:
			osc_calcUserSampleFreq(osc);
			break;

		}
 }
 //-----------------------------------------------------------
 void osc_setBaseNote(OscInfo* osc, uint8_t baseNote)
 {

	 //get fine tune
	 const float cent = midiParser_calcDetune(osc->midiFreq&0xff);
	 //calc coarse tune
	 int16_t note =  (osc->midiFreq>>8) + (baseNote-SEQ_DEFAULT_NOTE);
	 if(note>127)note=127;
	 if(note<0)note=0;

	 osc->freq = MidiNoteFrequencies[note]*cent;
	 osc->baseNote = baseNote;
 };

 //-----------------------------------------------------------
 /*IN_ITCM_RAM*/ void osc_recalcFreq(OscInfo* osc)
 {
	 osc->freq = osc_noteFreq(osc, osc->baseNote);
 }
 //-----------------------------------------------------------
 float osc_noteFreq(const OscInfo* osc, uint8_t playedNote)
 {
	 //get fine tune
	 const float cent = midiParser_calcDetune(osc->midiFreq&0xff);
	 //calc coarse tune
	 int16_t note =  (osc->midiFreq>>8) + (playedNote-SEQ_DEFAULT_NOTE);

	 if(note>127)note=127;
 	 if(note<0)note=0;

	 return MidiNoteFrequencies[note]*cent;
 }
 //-----------------------------------------------------------
