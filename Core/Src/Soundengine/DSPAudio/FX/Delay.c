/*
 * Delay.c
 *
 *  Created on: 30.08.2020
 *      Author: julian
 *
 * Copyright (C) 2012-2026 Erica Synths
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * This file is part of the LXR firmware. It is licensed under the GNU General
 * Public License version 3, with the additional permission and terms in
 * NOTICE.md. See LICENSE and NOTICE.md in the root of the repository.
 */


#include "Soundengine/DSPAudio/FX/Delay.h"
#include "Soundengine/DSPAudio/FX/fxsync.h"	//LICHOMAT v0.4: fxsync_moved() (plan D38)
#include "stm32f7xx_hal.h"	//LICHOMAT v0.4: the interrupt mask of Delay_setRangeAndTime()
#include <math.h>

//LICHOMAT: the word at p, which mono output puts 2 bytes off a 4-byte boundary
//(&output[pos + 1]). The M7's LDR loads it unaligned, so the device keeps the plain
//load; in C it is undefined, so a host build (the emulator) puts it together from its
//two half-words, which are aligned, low half first as on the little-endian M7 (F18)
static inline __attribute__((always_inline)) int32_t delay_load32(const void *p)
{
#if defined(__arm__)
	return *(const int32_t *)p;
#else
	const uint16_t *h = (const uint16_t *)p;
	return (int32_t)((uint32_t)h[0] | ((uint32_t)h[1] << 16));
#endif
}

//LICHOMAT v0.12: the tone filter in float. calcOnePole() works in double, but its state is a float and its input
//an int16_t, so the difference rounds to the same float
static inline __attribute__((always_inline)) int16_t delay_tone(const float r, float* b, const int16_t in)
{
	*b = fmaf(r, (float)in - *b, *b);
	return *b;
}
static inline __attribute__((always_inline)) int16_t delay_toneStep(OnePoleFilter* filter, const int16_t in)
{
	float b = filter->b;
	const int16_t out = delay_tone(filter->r, &b, in);
	filter->b = b;
	return out;
}
//LICHOMAT v0.12: true while neither a crossfade runs nor a new time waits. Nothing changes that in the block, so
//its rest needs only the old read pointer
static inline __attribute__((always_inline)) uint8_t delay_settled(const Delay* d)
{
	return (d->interpValue <= 0.f) && !d->timePending;
}

void Delay_init(Delay* d)
{


	d->pendingDelayTime = 0.f;
	d->timePending = 0;
	d->syncSamples = 0;	//LICHOMAT v0.4: free time (plan D38)
	d->oldRead = d->newRead = 0;
	d->fracReadNew = d->fracReadOld = 0;
	d->write = FX_BUFFER_SIZE/20-10;

	d->feedback = 0.7f;
	//lp.setFreq(1);
	//d->rateFilter.setFreq(CALC_FILTER_FREQ(5000));

	//lpShaper.setShape(0.9f);
	//hpShaper.setShape(-0.9f);
	d->interpStep = d->interpValue = 0;

	initOnePole(&d->tone);
	initOnePole(&d->tone2);
}

float interpolate_s16(float a, float b, float x)
{
	return a*(1-x) + b*x;
}

void Delay_calcBufferPingPong(Delay* d, uint8_t bufferIdx)
{
	const uint32_t halfsize = FX_BUFFER_SIZE>>1;

	if(bufferIdx==0)
	{
		//calc with read pointer 0
		uint32_t pos2 = d->oldRead+1;
		pos2 = pos2 & (halfsize);
		d->tmpBuffer[0] = interpolate_s16((float)FX_BUFFER[d->oldRead], (float)FX_BUFFER[pos2],d->fracReadOld)*32767.f ;
		d->tmpBuffer2[0] = interpolate_s16((float)FX_BUFFER[halfsize + d->oldRead], (float)FX_BUFFER[halfsize + pos2],d->fracReadOld)*32767.f ;
		d->oldRead++;
		d->oldRead = d->oldRead & (halfsize);
	} else
	{
		//calc with read pointetr 2
		uint32_t pos2 = d->newRead+1;
		pos2 = pos2 & (halfsize);
		d->tmpBuffer[1] = interpolate_s16((float)FX_BUFFER[d->newRead], (float)FX_BUFFER[pos2],d->fracReadNew)*32767.f;
		d->tmpBuffer2[1] = interpolate_s16((float)FX_BUFFER[halfsize + d->newRead], (float)FX_BUFFER[halfsize + pos2],d->fracReadNew)*32767.f;
		d->newRead++;
		d->newRead = d->newRead & (halfsize);
	}

}

void Delay_calcBuffer(Delay* d, uint8_t bufferIdx)
{
	if(bufferIdx==0)
	{
		//calc with read pointer 0
		uint32_t pos2 = d->oldRead+1;
		pos2 = pos2 & (FX_BUFFER_SIZE);
		d->tmpBuffer[0] = interpolate_s16((float)FX_BUFFER[d->oldRead], (float)FX_BUFFER[pos2],d->fracReadOld)*32767.f ;
		d->oldRead++;
		d->oldRead = d->oldRead & (FX_BUFFER_SIZE);
	} else
	{
		//calc with read pointetr 2
		uint32_t pos2 = d->newRead+1;
		pos2 = pos2 & (FX_BUFFER_SIZE);
		d->tmpBuffer[1] = interpolate_s16((float)FX_BUFFER[d->newRead], (float)FX_BUFFER[pos2],d->fracReadNew)*32767.f ;;
		d->newRead++;
		d->newRead = d->newRead & (FX_BUFFER_SIZE);
	}
}


//LICHOMAT v0.12: Delay_processPingPong() for n samples of a settled delay (n > 0): the same steps, with the
//pointers and the filters in registers
static void delay_pingPongSettled(Delay *d, const int16_t *in, int16_t *output, uint16_t n, const uint8_t channels, const float dryWet)
{
	const uint32_t halfsize = FX_BUFFER_SIZE>>1;
	const float frac = d->fracReadOld, feedback = d->feedback;
	const float r = d->tone.r, r2 = d->tone2.r;
	float b = d->tone.b, b2 = d->tone2.b;
	uint32_t read = d->oldRead, write = d->write;
	do
	{
		const uint32_t next = (read + 1) & halfsize;
		int16_t wet = interpolate_s16((float)FX_BUFFER[read], (float)FX_BUFFER[next], frac)*32767.f;
		int16_t wet2 = interpolate_s16((float)FX_BUFFER[halfsize + read], (float)FX_BUFFER[halfsize + next], frac)*32767.f;
		read = next;
		wet = delay_tone(r, &b, wet);
		wet2 = delay_tone(r2, &b2, wet2);
		const int32_t dry = in[0], dry2 = in[1];
		in += 2;

		const int16_t inL = (channels == 2) ? (int16_t)__SSAT(((dry + dry2) * 23170) >> 15, 16) : dry;	//E7.8
		int16_t itg = __QADD16(inL, (int16_t)(wet*feedback));
		float val = itg/32767.f;
		if(val < -1.f) val = -1.f;
		FX_BUFFER[halfsize + write] = (__fp16)val;
		itg = (channels == 2) ? (int16_t)(wet2*feedback) : (int16_t)(__QADD16(dry2, (int16_t)(wet2*feedback)));
		val = itg/32767.f;
		if(val < -1.f) val = -1.f;
		FX_BUFFER[write] = (__fp16)val;
		write = (write + 1) & halfsize;

		const int32_t x = __PKHBT(__SSAT(dry + __SSAT((wet - dry) * dryWet,16),16), __SSAT(dry2 + __SSAT((wet2 - dry2) * dryWet,16),16), 16);
		if(channels == 2) *(int32_t*)output = __QADD16(*(int32_t*)output, x);
		else *(uint16_t*)output = __QADD16(delay_load32(output), x);
		output += 2;
	} while(--n);
	d->oldRead = read;
	d->write = write;
	d->tone.b = b;
	d->tone2.b = b2;
}

void Delay_processPingPong(Delay *d, int16_t *fxBuffer,int16_t* outL, int16_t* outR, uint16_t size,  uint8_t channels, float dryWet)
{

	int32_t x;
	int32_t* stereoOut = (int32_t*)outL;

	// LICHOMAT (E4.8): the ping-pong pointers index one half of FX_BUFFER. A switch from
	// the normal delay (CC2_FX_DELAY_TYPE: the FX page, a kit load) leaves them in
	// 0..FX_BUFFER_SIZE, and fw 1.7 then wrote and read the left line past the buffer.
	// Pointers in range stay as they are.
	d->write &= FX_BUFFER_SIZE>>1;
	d->oldRead &= FX_BUFFER_SIZE>>1;
	d->newRead &= FX_BUFFER_SIZE>>1;

	for(uint8_t i=0;i<size;i++)
	{
		if(delay_settled(d))	//LICHOMAT v0.12
		{
			delay_pingPongSettled(d, fxBuffer + i*2, (int16_t*)stereoOut, size - i, channels, dryWet);
			return;
		}

		const uint8_t idx1 = i*2;
		const uint8_t idx2 = i*2+1;


			int16_t outL, outR;


			if(d->interpValue <= 0.f) //no parameter change in progress -> no crossfade
			{
				Delay_calcBufferPingPong(d, 0);
				outL = d->tmpBuffer[0];
				outR = d->tmpBuffer2[0];
				//if(d->interpValue <= 0.f) //no parameter change in progress -> no crossfade
				{
					//lfo modulation can cause pending delay times
					if(	d->timePending )
					{
						d->timePending = 0;
						Delay_setDelayTime(d, d->pendingDelayTime);
					}
				}
				//out = fourPole.process(out,sizeParameter,variationParameter*5);
			} else
			{
				Delay_calcBufferPingPong(d, 0);
				Delay_calcBufferPingPong(d, 1);

				outL = d->tmpBuffer[0] * d->interpValue + d->tmpBuffer[1] * (1.0 - d->interpValue);
				outR = d->tmpBuffer2[0] * d->interpValue + d->tmpBuffer2[1] * (1.0 - d->interpValue);
				//out = fourPole.process(out,sizeParameter,variationParameter*200);
				d->interpValue -= d->interpStep; //decrement InterpFactor toward zero


				if (d->interpValue <= 0.0)
				{
					d->oldRead = d->newRead; //update the OldParms after crossfade finished
					d->fracReadOld = d->fracReadNew;
				}
			}

			//calc tone filter
			outL = delay_toneStep(&d->tone, outL);
			outR = delay_toneStep(&d->tone2, outR);

			//-------------
			//LICHOMAT E7.8: on a stereo destination the send's L+R sum, scaled by 1/sqrt(2), goes into
			//the left line only, and the right line takes only the feedback. fw 1.7 fed L into the left
			//line and R into the right one: a centred send (L = R) filled both lines alike, every echo
			//came out equal on both sides and there was no ping-pong. Now the echoes alternate R, L, R, ...
			//(the left line is read out on the right) whatever the pan. The 1/sqrt(2) (23170 in Q15) keeps
			//a centred send's echoes at fw 1.7's energy, now on one side at a time, and a full-scale
			//centred send saturates less; a hard-panned send's echoes are 3 dB quieter than in fw 1.7.
			//The dry/wet mix below keeps the send's own image. A mono destination plays only outL, so it
			//keeps fw 1.7's lines (every echo of a centred send); channels is the same for the whole block.
			//left delay line
			const int16_t inL = (channels == 2) ? (int16_t)__SSAT((((int32_t)fxBuffer[idx1] + fxBuffer[idx2]) * 23170) >> 15, 16) : fxBuffer[idx1];
			int16_t itg = (__QADD16(inL , (int16_t)(outL*d->feedback)));
			float val = itg/32767.f;
			if(val > 1.f) val = 1.f;
			else if(val < -1.f) val = -1.f;
			FX_BUFFER[(FX_BUFFER_SIZE>>1) + d->write] = (__fp16)val;//(itg/32767.f);

			//right delay line: on a stereo destination the feedback only (E7.8)
			itg = (channels == 2) ? (int16_t)(outR*d->feedback) : (int16_t)(__QADD16(fxBuffer[idx2] , (int16_t)(outR*d->feedback)));
			val = itg/32767.f;
			if(val > 1.f) val = 1.f;
			else if(val < -1.f) val = -1.f;
			FX_BUFFER[d->write++] = (__fp16)val;//(itg/32767.f);
			//*signalFeedback = out;

			d->write &= FX_BUFFER_SIZE>>1;


			//*fxBuffer = out;//dryWetMixer(out,*signalAudio,d->dryWet);
			int16_t wet =  outL;
			int16_t wet2 =  outR;

			x = __PKHBT(__SSAT(fxBuffer[idx1] + __SSAT((wet - fxBuffer[idx1]) * dryWet,16),16),   __SSAT(fxBuffer[idx2] + __SSAT((wet2 - fxBuffer[idx2]) * dryWet,16),16), 16);
			//LERP dryWet
			if (channels == 2)
      {
        *stereoOut = __QADD16(*stereoOut, x);
        stereoOut++;
      }
      else
      {
        *(uint16_t*)stereoOut = __QADD16(delay_load32(stereoOut), x);	//LICHOMAT: F18
        stereoOut++;
      }

			//*input1 = dryWet*out + (1-dryWet)* (*input1);

	}
}

//LICHOMAT v0.12: Delay_process() for n samples of a settled delay (n > 0), like delay_pingPongSettled()
static void delay_settledBlock(Delay *d, const int16_t *in, int16_t *output, uint16_t n, const uint8_t channels, const float dryWet)
{
	const float frac = d->fracReadOld, feedback = d->feedback, r = d->tone.r;
	float b = d->tone.b;
	uint32_t read = d->oldRead, write = d->write;
	do
	{
		const uint32_t next = (read + 1) & FX_BUFFER_SIZE;
		int16_t wet = interpolate_s16((float)FX_BUFFER[read], (float)FX_BUFFER[next], frac)*32767.f;
		read = next;
		wet = delay_tone(r, &b, wet);
		const int32_t dry = in[0], dry2 = in[1];
		in += 2;

		const int16_t itg = __QADD16(__QADD16(dry, dry2), (int16_t)(wet*feedback));
		float val = itg/32767.f;
		if(val < -1.f) val = -1.f;
		FX_BUFFER[write] = (__fp16)val;
		write = (write + 1) & FX_BUFFER_SIZE;

		const int32_t x = __PKHBT(__SSAT(dry + __SSAT((wet - dry) * dryWet,16),16), __SSAT(dry2 + __SSAT((wet - dry2) * dryWet,16),16), 16);
		if(channels == 2) *(int32_t*)output = __QADD16(*(int32_t*)output, x);
		else *(uint16_t*)output = __QADD16(delay_load32(output), x);
		output += 2;
	} while(--n);
	d->oldRead = read;
	d->write = write;
	d->tone.b = b;
}

void Delay_process(Delay *d, int16_t *fxBuffer,int16_t* outL, int16_t* outR, uint16_t size,  uint8_t channels, float dryWet)
{
	//FX_BUFFER[0] = 0;

	int32_t x;
	int32_t* stereoOut = (int32_t*)outL;

	for(uint8_t i=0;i<size;i++)
	{

		if(delay_settled(d))	//LICHOMAT v0.12
		{
			delay_settledBlock(d, fxBuffer + i*2, (int16_t*)stereoOut, size - i, channels, dryWet);
			return;
		}
		const uint8_t idx1 = i*2;
		const uint8_t idx2 = i*2+1;

    int16_t out;


    if(d->interpValue <= 0.f) //no parameter change in progress -> no crossfade
    {
      Delay_calcBuffer(d, 0);
      out = d->tmpBuffer[0];
      //if(d->interpValue <= 0.f) //no parameter change in progress -> no crossfade
      {
        //lfo modulation can cause pending delay times
        if(	d->timePending )
        {
          d->timePending = 0;
          Delay_setDelayTime(d, d->pendingDelayTime);
        }
      }
      //out = fourPole.process(out,sizeParameter,variationParameter*5);
    } else
    {
      Delay_calcBuffer(d, 0);
      Delay_calcBuffer(d, 1);

      out = d->tmpBuffer[0] * d->interpValue + d->tmpBuffer[1] * (1.0 - d->interpValue);
      //out = fourPole.process(out,sizeParameter,variationParameter*200);
      d->interpValue -= d->interpStep; //decrement InterpFactor toward zero


      if (d->interpValue <= 0.0)
      {
        d->oldRead = d->newRead; //update the OldParms after crossfade finished
        d->fracReadOld = d->fracReadNew;
      }
    }

    //calc tone filter
    out = delay_toneStep(&d->tone, out);

    //-------------


    //we add both stereo channels together for a mono delay
    int16_t itg = (__QADD16(__QADD16(fxBuffer[idx1], fxBuffer[idx2]) , (int16_t)(out*d->feedback)));
    float val = itg/32767.f;
    if(val > 1.f) val = 1.f;
    else if(val < -1.f) val = -1.f;
    FX_BUFFER[d->write++] = (__fp16)val;//(itg/32767.f);
    //*signalFeedback = out;

    d->write &= FX_BUFFER_SIZE;


    //*fxBuffer = out;//dryWetMixer(out,*signalAudio,d->dryWet);
    int16_t wet =  out;
    int16_t wet2 =  out;

    x = __PKHBT(__SSAT(fxBuffer[idx1] + __SSAT((wet - fxBuffer[idx1]) * dryWet,16),16),   __SSAT(fxBuffer[idx2] + __SSAT((wet2 - fxBuffer[idx2]) * dryWet,16),16), 16);
    //LERP dryWet
    if (channels == 2)
    {
      *stereoOut = __QADD16(*stereoOut, x);
      stereoOut++;
    }
    else
    {
      *(uint16_t*)stereoOut = __QADD16(delay_load32(stereoOut), x);	//LICHOMAT: F18
      stereoOut++;
    }

    //*input1 = dryWet*out + (1-dryWet)* (*input1);
	}
}

float interpolate(float a, float b, float x)
{
	return a*(1-x) + b*x;
}
float calcDelayTime(Delay* d, float timeCv)
{
	if(d->syncSamples > 0.f) return d->syncSamples;	//LICHOMAT v0.4: synced time (plan D38)
	if(d->delayType == DELAY_NORMAL)
	{
		const float min = interpolate(LOW_MIN,HI_MIN,d->range);
		const float max = interpolate(LOW_MAX,HI_MAX,d->range);
		return interpolate(min,max,timeCv);
	}
	else
	{
		const float min = interpolate(LOW_MIN,HI_MIN,d->range);
		const float max = interpolate(LOW_MAX,HI_MAX*0.48f,d->range);
		return interpolate(min,max,timeCv);
	}

}

void Delay_setDelayTime(Delay* d, float t)
{




#if 1
	if(d->interpValue <=0)
	{
		d->delayTime = t;//rateFilter.process(t);


		//uint32_t offset = medianFilter(delayTime*SRAM_SIZE*range);
		float offset =  /*medianFilter*/(calcDelayTime(d, d->delayTime * d->range));
		//timeBuffer.write(offset);
		//offset = timeBuffer.getAverage();

		uint32_t offItg = (uint32_t)offset;
		d->fracReadNew = offset-offItg;


		//MainApplication::setLedTempo(offset/(float)(SAMPLE_RATE)*500.f);

		//newRead = medianFilter((uint32_t)(write-1-delayTime*SRAM_SIZE*range));
		d->newRead = (d->write-1-  offItg);

		//read = (uint32_t)(write-t*44100);
		if(d->delayType == DELAY_NORMAL)
		{
			d->newRead = d->newRead & (FX_BUFFER_SIZE);
		}
		else
		{
			d->newRead = d->newRead & (FX_BUFFER_SIZE>>1);
		}

		d->interpValue = 1.f;
		const float fadeSeconds = 0.01f;//100 ms
		const float fadeInSamps = REAL_FS * fadeSeconds;
		d->interpStep = 1.0f / fadeInSamps;
	}
	else
	{
		d->pendingDelayTime = t;
		d->timePending = 1;
	}
#else
	d->delayTime = t;

	d->oldRead = (uint32_t)(d->write - 1 -  (d->delayTime*d->bufferSize));
	d->oldRead = d->oldRead & (d->bufferSize);

#endif

}

void Delay_setFeedback(Delay* d, float fb)
{
	d->feedback = fb;
}
void Delay_setRange(Delay* d, float r)
{
	d->range = r;
	Delay_setDelayTime(d, d->delayTime);

}
void Delay_setFilter(Delay* d, float f)
{
	setOnePoleCoef(&d->tone, f*f);
	setOnePoleCoef(&d->tone2, f*f);
}

//LICHOMAT v0.4: a synced time in samples, 0 = back to the free time (plan D38)
void Delay_setSync(Delay* d, float samples)
{
	if((samples == 0.f) ? (d->syncSamples == 0.f) : !fxsync_moved(d->syncSamples, samples))
		return;
	d->syncSamples = samples;
	Delay_setDelayTime(d, d->delayTime);
}

//LICHOMAT v0.4: the range and time knobs, from the main loop (FxBus_updateParameter()). The
//audio interrupt calls Delay_setDelayTime() too (Delay_setSync(), a pending time), so the update
//runs with interrupts masked: an interrupt inside the main loop's Delay_setDelayTime() had its
//synced read pointers overwritten with the main loop's, at the old tempo (plan D38). The masked
//part is two calls of Delay_setDelayTime(), a few dozen float operations. Any context: the mask
//is restored as it was.
void Delay_setRangeAndTime(Delay* d, float r, float t)
{
	const uint32_t primask = __get_PRIMASK();
	__disable_irq();
	Delay_setRange(d, r);
	Delay_setDelayTime(d, t);
	__set_PRIMASK(primask);
}

