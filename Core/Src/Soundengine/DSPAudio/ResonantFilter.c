/*
 * ResonantFilter.c
 *
 *  Created on: 05.04.2012
 *
 * Copyright (C) 2012-2026 Erica Synths
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * This file is part of the LXR firmware. It is licensed under the GNU General
 * Public License version 3, with the additional permission and terms in
 * NOTICE.md. See LICENSE and NOTICE.md in the root of the repository.
 */

#include "Soundengine/DSPAudio/f2u32.h"	//LICHOMAT: f2i32_sat(), the outputs as the device converts them (F15)
#include "Soundengine/DSPAudio/ResonantFilter.h"
#include "Soundengine/DSPAudio/ordered.h"	//LICHOMAT v0.12
#include "Soundengine/FxBus.h"	//LICHOMAT v0.12: USE_REVERB
#include <string.h>


// to make the linker happy. __errno seems not defined
// so libm.a won't link without this int.
//int __errno;
//------------------------------------------------------------------------------------

//------------------------------------------------------------------------------------
/*IN_ITCM_RAM*/ void SVF_setReso(ResonantFilter* filter, float feedback)
{
	filter->q = 1-feedback;
	if(filter->q<0.1f)filter->q = 0.02f;
}
//------------------------------------------------------------------------------------
void SVF_init(ResonantFilter* filter)
{
		filter->s1 = 0;
		filter->s2 = 0;

		filter->a =filter->b = 0;

		filter->f = 0.20f;
		filter->q = 0.9f;

		filter->drive = 0.315f;

		SVF_directSetFilterValue(filter,0.25f);

#if USE_SHAPER_NONLINEARITY
		setDistortionShape(&filter->shaper, 0);
#endif
}
//------------------------------------------------------------------------------------
void SVF_reset(ResonantFilter* filter)
{
	filter->s1 = 0;
	filter->s2 = 0;

#if ENABLE_NONLINEAR_INTEGRATORS
	filter->zi = 0;	//input z^(-1)
#endif

	filter->a = filter->b = 0;
}
//------------------------------------------------------------------------------------
#if USE_REVERB	//LICHOMAT v0.12: only SVF_calcBlockCheapZDF() calls it, the ZDF filter has it in its loop
IN_ITCM_RAM static float fastTanh(float var)
{
   if(var < -1.95f)     return -1.0f;
   else if(var > 1.95f) return  1.0f;
   else					return  4.15f*var/(4.29f+var*var);
}
#endif
//------------------------------------------------------------------------------------
static inline float fastTan(float x)	//LICHOMAT v0.12: inline, as GCC had it anyway
{
#if 1
	const float x2 = x*x;
	const float A = -15*x+x*x2;
	const float B = 3*(-5+2*x2);
	return A/B;
#else
	const float A = 5*(-21*x+2*x*x*x);
	const float B = 105-45*x*x+x*x*x*x;
	return A/B;
#endif
}
//------------------------------------------------------------------------------------
IN_ITCM_RAM void SVF_recalcFreq(ResonantFilter* filter)
{
	filter->g  = fastTan(M_PI * filter->f );
#if USE_SHAPER_NONLINEARITY
	setDistortionShape(&filter->shaper, filter->drive);
#endif
}
//------------------------------------------------------------------------------------
/*IN_ITCM_RAM*/ void SVF_setDrive(ResonantFilter* filter,float drive)
{
#if USE_SHAPER_NONLINEARITY
	filter->drive = drive;
	setDistortionShape(&filter->shaper, filter->drive);
#else
	filter->drive =  0.4f + (drive)*(drive)*6;
#endif

}
//------------------------------------------------------------------------------------
/*IN_ITCM_RAM*/ void SVF_directSetFilterValue(ResonantFilter* filter, float val)
{
	filter->f = val*(0.5f*0.90f);
	filter->g  = fastTan(M_PI * filter->f );

}
//------------------------------------------------------------------------------------
//#if ENABLE_NONLINEAR_INTEGRATORS
static inline float tanhXdX(float x)	//LICHOMAT v0.12: inline
{
	const float a = x*x;
    // IIRC I got this as Pade-approx for tanh(sqrt(x))/sqrt(x)
	return ((a + 105)*a + 945) / ((15*a + 420)*a + 945);
}
//#endif
//------------------------------------------------------------------------------------
static inline float softClipTwo(float in)	//LICHOMAT v0.12: inline
{

	return in * tanhXdX(0.5*in);

//	if(in > 0.76159415595576488811945828260479f) return fastTanh(in-0.76159415595576488811945828260479f)+0.76159415595576488811945828260479f;
//	if(in < -0.76159415595576488811945828260479f) return fastTanh(in+0.76159415595576488811945828260479f)-0.76159415595576488811945828260479f;

//	return in;
}
// A NaN or Inf in the filter state never clears by itself (the state feeds back), and
// a high cutoff with a high resonance can make the state diverge. The firmware is
// built with -ffast-math, under which the compiler may assume that no float is NaN or
// Inf and remove a test for them: fw 1.7's test x != x was removed on the device, so
// the voice stayed silent until power-off (E4.9). This test reads the stored bits
// (exponent all ones: NaN or Inf) through a volatile read, which the compiler cannot
// tie to that assumption (clang removes a test of the bits of the float itself).
static void removeMaliciousSample(float* state)
{
	const float stored = *(const volatile float*)state;
	uint32_t bits;
	memcpy(&bits, &stored, sizeof bits);
	if((bits & 0x7F800000u) == 0x7F800000u)
	{
		*state = 0.f;
	}
}
//------------------------------------------------------------------------------------
//LICHOMAT v0.12: the loops of the ZDF filter, fw 1.7's arithmetic to the last bit in 60 % of its time: the six
//filters took a sixth of the CPU. The state and all that a block does not change stay in registers, each type
//has its own loop, and the soft clip of the inputs to come runs in the gaps of this sample's feedback path,
//where each operation waits for the one before (ordered.h). A host build computes the lines as fw 1.7 wrote them
//softClipTwo(in) is in * tanhXdX(in/2) and tanhXdX() is a quotient N/D in the square of in/2. The loop works
//with halves (h: half the value), so the square needs no multiplication by 0.5 first. Halving and doubling a
//float is exact, so nothing is rounded otherwise; only a state below 1e-38, which no sample can hear, may differ in
//its last bit
#if USE_SHAPER_NONLINEARITY || ENABLE_NONLINEAR_INTEGRATORS
#error "the loops have neither option of fw 1.7's source"
#endif
#define SVF_N1(sq)		((sq) + 105.f)
#define SVF_N(n1,sq)	DSP_MLA(n1, sq, 945.f)
#define SVF_D1(sq)		DSP_MLA(15.f, sq, 420.f)
#define SVF_D(d1,sq)	DSP_MLA(d1, sq, 945.f)
//what a block does not change, and the loop's first inputs
typedef struct
{
	float f, f2, R;		//the cutoff's gain, twice that; the damping
	float g0x2;			//2/the denominator of a stage
	float fg2, ffg2;	//that times f, times f*f
	float d1h;			//0.5/(ffg+1); a host build: 2*(ffg+1)
	float drive;		//of the input before the clip; __arm__: with the scale 0.5/32767
	float xh, inh, t0, in2;
	dsp_word_t in3;
	const int16_t* next;
	const int16_t* last;
} svf_block_t;
//half the next input, scaled and driven
DSP_INLINE float svf_input(const svf_block_t* p, const float in)
{
#if defined(__arm__)
	return in*p->drive;
#else
	return (in/((float)0x7fff))*p->drive*0.5f;
#endif
}
DSP_INLINE void svf_loop(ResonantFilter* filter, const svf_block_t* p, const uint8_t type, int16_t* buf)
{
	float s1h = 0.5f*filter->s1;
	float s2 = filter->s2;
	float xh = p->xh, inh = p->inh, t0 = p->t0, in2 = p->in2, n0, d0, sq;
	dsp_word_t in3 = p->in3;
	const int16_t* next = p->next;
	const int16_t* const last = p->last;
	const int16_t* const end = last + 1;
	do
	{
		//xh is the clipped input i, inh and t0 the input i+1 and its N/D, in2 and in3 the inputs i+2 and i+3;
		//t1 is N/D of the state s1
		const float s1Sq = s1h*s1h;
		const float s1hOld = dsp_copy(s1h);
#if defined(__arm__)
		float yh = DSP_MLA(p->fg2, s1hOld, s2);
#endif
		float d1 = SVF_D1(s1Sq);
		float n1 = SVF_N1(s1Sq);
		// solve feedback
#if defined(__arm__)
		yh = DSP_MLA(p->ffg2, xh, yh);
#else
		float yh = p->ffg2*xh + s2 + p->fg2*s1hOld;
#endif
		n1 = SVF_N(n1, s1Sq);
		const float inNext = svf_input(p, in2);
		d1 = SVF_D(d1, s1Sq);
#if defined(__arm__)
		yh = p->d1h*yh;
#else
		yh = yh/p->d1h;
#endif
		next += (next != last);
		sq = inNext*inNext;
		const float xhNow = dsp_copy(xh);
		xh = inh*t0;
		// solve the remaining stages with nonlinear gain
		const float xxh = xhNow - yh;
		if(type == FILTER_LP)
		{
			//the output is fastTanh(2*yh), both parts of its quotient divided by 4; its division is in the
			//feedback path's way, so this type has its own order
			n0 = SVF_N1(sq);
			in2 = dsp_float(in3);
			d0 = SVF_D1(sq);
			const float tanhN = (0.5f*4.15f)*yh;
			const float tanhD = DSP_MLA(yh, yh, 0.25f*4.29f);
			const float t1 = n1/d1;
			inh = inNext;
			const float fxxh = p->f*xxh;
			float y0 = DSP_MLA(t1, s1hOld, fxxh);
			float out = tanhN/tanhD;
			const int32_t raw = *next;
			y0 = p->g0x2*y0;
			const float mag = fabsf(yh);
			out = out*0x7fff;
#if defined(__arm__)
			const float vh = fmaf(-p->R, y0, xxh);
#else
			const float vh = xxh - p->R*y0;
#endif
			d0 = SVF_D(d0, sq);
			n0 = SVF_N(n0, sq);
			const dsp_word_t outWord = dsp_trunc(out);
			const uint32_t limit = dsp_above(mag, 0.5f*1.95f);
			s2 = DSP_MLA(p->f2, y0, s2);
			const float gh = p->f2*vh;
			s1h = DSP_MLA(t1, s1hOld, gh);
			in3 = dsp_load(raw);
			int32_t tmp = dsp_store(outWord);
			t0 = n0/d0;
			if(__builtin_expect(limit, 0))
				tmp = (yh > 0) ? 0x7fff : -0x7fff;
			*buf++ = __SSAT(tmp,16);
		}
		else
		{
			const float t1 = n1/d1;
			inh = inNext;
			const float fxxh = p->f*xxh;
			float y0 = DSP_MLA(t1, s1hOld, fxxh);
#if defined(__arm__)
			const float peak = (type == FILTER_PEAK) ? DSP_MLA(2.f, yh, -xhNow) : 0;
#endif
			n0 = SVF_N1(sq);
			in2 = dsp_float(in3);
			d0 = SVF_D1(sq);
			const int32_t raw = *next;
			y0 = p->g0x2*y0;
			n0 = SVF_N(n0, sq);
			const float ugbh = p->R*y0;
			s2 = DSP_MLA(p->f2, y0, s2);
			d0 = SVF_D(d0, sq);
			const float vh = xxh - ugbh;
			float out;
			switch(type)
			{
			default:
			case FILTER_BP:			out = y0*FILTER_GAIN; break;
			case FILTER_UNITY_BP:	out = ugbh*(2*FILTER_GAIN); break;
			case FILTER_NOTCH:		out = (xhNow - ugbh)*(2*FILTER_GAIN); break;
#if defined(__arm__)
			case FILTER_HP:			out = vh*(2*FILTER_GAIN); break;
			case FILTER_PEAK:		out = (peak + ugbh)*(2*FILTER_GAIN); break;
#else
			case FILTER_HP:			out = (xhNow - ugbh - yh)*(2*FILTER_GAIN); break;
			case FILTER_PEAK:		out = (yh - (xhNow - ugbh - yh))*(2*FILTER_GAIN); break;
#endif
			}
			const float gh = p->f2*vh;
			s1h = DSP_MLA(t1, s1hOld, gh);
			const dsp_word_t outWord = dsp_trunc(out);
			in3 = dsp_load(raw);
			t0 = n0/d0;
			*buf++ = __SSAT(dsp_store(outWord),16);
		}
	} while(buf != end);
	filter->s1 = 2*s1h;
	filter->s2 = s2;
}
IN_ITCM_RAM __attribute__((noinline)) DSP_ORDERED static void SVF_blockZDF(ResonantFilter* filter, uint8_t type, int16_t* buf, uint8_t size)
{
	if(size == 0) return;
	int16_t first = *buf;
	if((type < FILTER_LP) || (type > FILTER_PEAK))
	{
		//an unknown type (a kit, a MIDI CC) leaves the buffer as it is and moves the state on by a sample
		type = FILTER_HP;
		buf = &first;
		size = 1;
	}
	const float f = filter->g;
	//fix unstable filter for high f and r settings
	const float R = filter->f >= 0.4499f ? 1 : filter->q;
	svf_block_t p;
	p.f = f;
	p.f2 = 2*f;
	p.R = R;
	// g# the denominators for solutions of individual stages
	const float g0 = 1.f / DSP_MLA(p.f2, R, 1.f);
	const float ffg = f*f*g0;
	p.g0x2 = 2*g0;
	p.fg2 = f*g0*2;
	p.ffg2 = 2*ffg;
#if defined(__arm__)
	p.d1h = 1.f/(ffg + 1)*0.5f;
	p.drive = filter->drive*(1.f/0x7fff)*0.5f;
#else
	p.d1h = 2*(ffg + 1);
	p.drive = filter->drive;
#endif
	//the loop reads three samples ahead, and the last one again when the block has no more: here sample 0 clipped,
	//the quotient of sample 1, samples 2 and 3 read
	const int16_t* next = buf;
	p.last = buf + size - 1;
	const float inh = svf_input(&p, *next);
	next += (next != p.last);
	float sq = inh*inh;
	p.xh = inh * (SVF_N(SVF_N1(sq), sq) / SVF_D(SVF_D1(sq), sq));
	p.inh = svf_input(&p, *next);
	next += (next != p.last);
	sq = p.inh*p.inh;
	p.t0 = SVF_N(SVF_N1(sq), sq) / SVF_D(SVF_D1(sq), sq);
	p.in2 = *next;
	next += (next != p.last);
	p.in3 = dsp_load(*next);
	p.next = next;
	switch(type)
	{
	case FILTER_LP:			svf_loop(filter, &p, FILTER_LP, buf); break;
	case FILTER_HP:			svf_loop(filter, &p, FILTER_HP, buf); break;
	case FILTER_BP:			svf_loop(filter, &p, FILTER_BP, buf); break;
	case FILTER_UNITY_BP:	svf_loop(filter, &p, FILTER_UNITY_BP, buf); break;
	case FILTER_NOTCH:		svf_loop(filter, &p, FILTER_NOTCH, buf); break;
	default:				svf_loop(filter, &p, FILTER_PEAK, buf); break;
	}
}
#define USE_FMAF 0
//------------------------------------------------------------------------------------
IN_ITCM_RAM void SVF_calcBlockZDF(ResonantFilter* filter, const uint8_t type, int16_t* buf, const uint8_t size)
{
	uint8_t i;

	if(type== FILTER_OFF) return;
	if(type == FILTER_NAIVE_2_POLE)
	{

		float f_lp2 = filter->f * 2.21f;
		for(i=0;i<size;i++)
		{
			/* alternative 2Pole LP filter to fix the kick transient problems with the nonlinear ZDF LP */

			float x = softClipTwo((buf[i]/((float)0x7fff))*filter->drive);

#if !USE_FMAF
			float q = (1-filter->q) *1.4 + (1-filter->q) / (1.0 - f_lp2);
#else
			//result = a × b + c
			float q = fmaf((1-filter->q), 1.4f, (1-filter->q) / (1.0 - f_lp2));

#endif


#if !USE_FMAF
			filter->a += f_lp2 * (   (x - filter->a)  + q * (filter->a - filter->b )   );
#else
			//result = a × b + c
			const float tmpC = fmaf(q, filter->a - filter->b, (x - filter->a));
			filter->a = fmaf(f_lp2, tmpC, filter->a);
#endif

			if(filter->a > 1) filter->a = 1;
			else if(filter->a < -1) filter->a = -1;

			//result = a × b + c
#if !USE_FMAF
			filter->b  += f_lp2 * (filter->a - filter->b );
#else
			filter->b = fmaf(f_lp2, filter->a - filter->b, filter->b);
#endif


			if(filter->b > 1) filter->b = 1;
			else if(filter->b < -1) filter->b = -1;

			int32_t tmp;
			tmp = f2i32_sat((filter->b  * FILTER_GAIN));
			buf[i] = __SSAT(tmp,16);
		}

	} else {

		removeMaliciousSample(&filter->s1);
		removeMaliciousSample(&filter->s2);
		SVF_blockZDF(filter, type, buf, size);
	}
}


//----------------------------------------------------------------------
#if USE_REVERB	//LICHOMAT v0.12: only beside the reverb as the slot effect (FxBus.h), 1.1 KB of ITCM
IN_ITCM_RAM void SVF_calcBlockCheapZDF(ResonantFilter* filter, const uint8_t type, int16_t* buf, const uint8_t size)
{
	uint8_t i;
	const float f 	= filter->g;
	//fix unstable filter for high f and r settings
	const float R 	= filter->f >= 0.4499f ? 1 : filter->q;
	const float ff 	= f*f;

	if(type== FILTER_OFF) return;
	if(type == FILTER_NAIVE_2_POLE)
	{

		float f_lp2 = filter->f * 2.21f;
		for(i=0;i<size;i++)
		{
			/* alternative 2Pole LP filter to fix the kick transient problems with the nonlinear ZDF LP */

			float x = softClipTwo((buf[i]/((float)0x7fff))*filter->drive);

#if !USE_FMAF
			float q = (1-filter->q) *1.4 + (1-filter->q) / (1.0 - f_lp2);
#else
			//result = a × b + c

			float q = fmaf((1-filter->q), 1.4f, (1-filter->q) / (1.0 - f_lp2));
#endif


#if !USE_FMAF
			filter->a += f_lp2 * (   (x - filter->a)  + q * (filter->a - filter->b )   );
#else
			//result = a × b + c
			const float tmpC = fmaf(q, filter->a - filter->b, (x - filter->a));
			filter->a = fmaf(f_lp2, tmpC, filter->a);
#endif

			if(filter->a > 1) filter->a = 1;
			else if(filter->a < -1) filter->a = -1;

			//result = a × b + c
#if !USE_FMAF
			filter->b  += f_lp2 * (filter->a - filter->b );
#else
			filter->b = fmaf(f_lp2, filter->a - filter->b, filter->b);
#endif


			if(filter->b > 1) filter->b = 1;
			else if(filter->b < -1) filter->b = -1;

			int32_t tmp;
			tmp = f2i32_sat((filter->b  * FILTER_GAIN));
			buf[i] = __SSAT(tmp,16);
		}

	} else {

		for(i=0;i<size;i++)
		{
	#if USE_SHAPER_NONLINEARITY
			const float x = (buf[i]/((float)0x7fff));
	#else
			const float x = softClipTwo((buf[i]/((float)0x7fff))*filter->drive);
	#endif

	#if 0
			// input with half sample delay, for non-linearities
			float ih = 0.5f * (x + filter->zi);
			filter->zi = x;
	#endif

			// evaluate the non-linear gains
			/*
			You can travially remove any saturator by setting the corresponding gain t0,...,t1 to 1. Also, you can simply scale any saturator (i.e. change clipping threshold) to 1/a*tanh(a*x) by writing
			double t1 = tanhXdX(a*s[0]);
			*/
	#if 0
			const float scale = 0.5f;
			const float t0 = tanhXdX(scale* (ih - 2*R*filter->s1 - filter->s2 ) );
			const float t1 = tanhXdX(scale* (filter->s1 ) );
	#else
			const float t0 = 1;
			const float t1 = 1;
	#endif

			// g# the denominators for solutions of individual stages
#if !USE_FMAF
			const float g0 = 1.f / (1.f + f*t0*2*R);
#else

			//result = a × b + c
			const float g0 = 1.f / fmaf(f*t0 , 2.f*R, 1.f);
#endif
			const float s1 = filter->s1;
			const float s2 = filter->s2;

			// solve feedback
			const float f1 = ff*g0*t0*t1;
			//float y1=(f1*x+s2+f*g0*t1*s1)/(f1+1);
			const float tmpA = fmaf(f1, x, s2);
			const float tmpB = fmaf(f*g0, t1*s1, tmpA);
			const float y1 =  tmpB / (f1+1);


			// solve the remaining stages with nonlinear gain
			 const float xx = t0*(x - y1);
			 const float y0 = (softClipTwo(s1) + f*xx)*g0;

#if !USE_FMAF
			filter->s1   = softClipTwo(filter->s1) + 2*f*(xx - t0*2*R*y0);
#else
			 filter->s1 = fmaf(2*f , (xx - t0*2*R*y0), softClipTwo(filter->s1));
#endif

#if !USE_FMAF
			filter->s2   = (filter->s2)    + 2*f* t1*y0;
#else
			//result = a × b + c
			filter->s2 = fmaf(2*f , t1*y0, filter->s2);
#endif

			int32_t tmp;
			switch(type)
			{
			default:
				return;
				break;
			case FILTER_LP:
	#if USE_SHAPER_NONLINEARITY

				buf[i] = FILTER_GAIN * fastTanh( distortion_calcSampleFloat(&filter->shaper, y1));
	#else
				tmp = f2i32_sat(fastTanh(y1) * 0x7fff);//FILTER_GAIN;
				buf[i] = __SSAT(tmp,16);
	#endif
				break;

			case FILTER_HP:
			{
				const float ugb = 2*R*y0;
				const float h = x - ugb - y1;
	#if USE_SHAPER_NONLINEARITY

				buf[i] = FILTER_GAIN * distortion_calcSampleFloat(&filter->shaper, h);
	#else
				tmp = f2i32_sat(h * FILTER_GAIN);
				buf[i] = __SSAT(tmp,16);
	#endif
			}
				break;

			case FILTER_BP:
	#if USE_SHAPER_NONLINEARITY

				buf[i] = FILTER_GAIN * distortion_calcSampleFloat(&filter->shaper, y0);
	#else
				tmp = f2i32_sat(y0 * FILTER_GAIN);
				buf[i] = __SSAT(tmp,16);
	#endif
				break;

			case FILTER_UNITY_BP:
			{
				const float ugb = 2*R*y0;
	#if USE_SHAPER_NONLINEARITY

				buf[i] = FILTER_GAIN * distortion_calcSampleFloat(&filter->shaper, ugb);
	#else
				tmp = f2i32_sat(ugb * FILTER_GAIN);
				buf[i] = __SSAT(tmp,16);
	#endif
			}
				break;

			case FILTER_NOTCH:
			{
				const float ugb = 2*R*y0;
	#if USE_SHAPER_NONLINEARITY

				buf[i] = FILTER_GAIN * distortion_calcSampleFloat(&filter->shaper, (x-ugb));
	#else
				tmp = f2i32_sat((x-ugb) * FILTER_GAIN);
				buf[i] = __SSAT(tmp,16);
	#endif
			}
				break;

			case FILTER_PEAK:
			{
				const float ugb = 2*R*y0;
				const float h = x - ugb - y1;
	#if USE_SHAPER_NONLINEARITY

				buf[i] = FILTER_GAIN * distortion_calcSampleFloat(&filter->shaper, (y1-h));
	#else
				tmp = f2i32_sat((y1-h) * FILTER_GAIN);
				buf[i] = __SSAT(tmp,16);
	#endif
			}
				break;

				}
			buf[i] = __SSAT(buf[i],16);
		}
	}
}
#endif
