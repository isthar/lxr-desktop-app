/*
 * Compressor.c
 *
 *  Created on: Aug 27, 2020
 *      Author: julian
 *
 * Copyright (C) 2012-2026 Erica Synths
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * This file is part of the LXR firmware. It is licensed under the GNU General
 * Public License version 3, with the additional permission and terms in
 * NOTICE.md. See LICENSE and NOTICE.md in the root of the repository.
 */

#include "Soundengine/DSPAudio/FX/Compressor.h"
#include "math.h"
#include "main.h"
#include "Soundengine/DSPAudio/ordered.h"


enum
{
	RATIO_1,
	RATIO_2,
	RATIO_3,
	RATIO_4,
	RATIO_6,
	RATIO_8
};

static const double DC_OFFSET = 1.0E-25;

void Compressor_init(Compressor *c)
{
	c->attack = 0.1;
	c->release = 300;

	//c->filter = 0.0;
	c->env = 0.0;
	c->tresh = 3;
	c->markupGain = 1.0f;

}

// linear -> dB conversion
static double lin2dB( double lin ) {
	static const double LOG_2_DB = 8.6858896380650365530225783783321;	// 20 / ln( 10 )
	return logf( lin ) * LOG_2_DB;
}

// dB -> linear conversion
static double dB2lin( double dB ) {
	static const double DB_2_LOG = 0.11512925464970228420089957273422;	// ln( 10 ) / 20
	return expf( dB * DB_2_LOG );
}

//att/release, time in ms to reach 63% of final value
void Compressor_setAttack(Compressor *c, float a)
{
	c->attack = 0.03f + a *100.f; //[ms]
	c->attack = exp( -1000.0 / ( c->attack * REAL_FS ) );
}
void Compressor_setTreshold(Compressor *c, float t)
{
	c->tresh = -96 + t*96; //[-96:0]dB
}

void Compressor_setGain(Compressor *c, float g)
{
	c->markupGain = 1.f + g*2;
}
void Compressor_setRelease(Compressor *c, float r)
{
	c->release = 25+r*175.f; //[ms]
	c->release = exp( -1000.0 / ( c->release * REAL_FS ) );
}

void Compressor_setRatio(Compressor *c, uint8_t r)
{
	switch(r)
	{
	default:
	case RATIO_1:
		c->ratio = 1.0f;
		break;

	case RATIO_2:
		c->ratio = 0.5f;
		break;
	case RATIO_3:
		c->ratio = 1.f/3.f;
		break;
	case RATIO_4:
		c->ratio = 0.25f;
		break;
	case RATIO_6:
		c->ratio = 1.f/6.f;
		break;
	case RATIO_8:
		c->ratio = 0.125f;
		break;
	}
}

#if defined(__arm__)
//LICHOMAT v0.13: the stereo loop below in 40 % of its time, to the last bit (ordered.h). It was the dearest
//thing that a kit with the compressor runs, 7.6 % of every block: half of it the two calls of logf() and
//expf(). They are written out here, as the C library's own lines in the same double arithmetic, without
//the cases that cannot come (the level is 0..1, the gain below 0 dB), and the next samples'
//work fills the waits of this one's (the order is a search's over the core's latencies). The simulator compares the two on the device's code.
static const double comp_log[16][2] = {	//1/c, ln(c)
	{0x1.661ec79f8f3bep+0, -0x1.57bf7808caadep-2}, {0x1.571ed4aaf883dp+0, -0x1.2bef0a7c06ddbp-2},
	{0x1.49539f0f010bp+0, -0x1.01eae7f513a67p-2}, {0x1.3c995b0b80385p+0, -0x1.b31d8a68224e9p-3},
	{0x1.30d190c8864a5p+0, -0x1.6574f0ac07758p-3}, {0x1.25e227b0b8eap+0, -0x1.1aa2bc79c81p-3},
	{0x1.1bb4a4a1a343fp+0, -0x1.a4e76ce8c0e5ep-4}, {0x1.12358f08ae5bap+0, -0x1.1973c5a611cccp-4},
	{0x1.0953f419900a7p+0, -0x1.252f438e10c1ep-5}, {0x1p+0, 0x0p+0},
	{0x1.e608cfd9a47acp-1, 0x1.aa5aa5df25984p-5}, {0x1.ca4b31f026aap-1, 0x1.c5e53aa362eb4p-4},
	{0x1.b2036576afce6p-1, 0x1.526e57720db08p-3}, {0x1.9c2d163a1aa2dp-1, 0x1.bc2860d22477p-3},
	{0x1.886e6037841edp-1, 0x1.1058bc8a07ee1p-2}, {0x1.767dcf5534862p-1, 0x1.4043057b6ee09p-2},
};
static const uint32_t comp_exp[32][2] = {	//2^(i/32) as a double, i/32 taken from its exponent
	{0x00000000,0x3ff00000}, {0xd3158574,0x3fefd9b0}, {0x6cf9890f,0x3fefb558}, {0xd0125b51,0x3fef9301},
	{0x3c7d517b,0x3fef72b8}, {0x3168b9aa,0x3fef5487}, {0x6e756238,0x3fef387a}, {0xf51fdee1,0x3fef1e9d},
	{0x0a31b715,0x3fef06fe}, {0x373aa9cb,0x3feef1a7}, {0x4c123422,0x3feedea6}, {0x6061892d,0x3feece08},
	{0xd5362a27,0x3feebfda}, {0x569d4f82,0x3feeb42b}, {0xdd485429,0x3feeab07}, {0xb03a5585,0x3feea47e},
	{0x667f3bcd,0x3feea09e}, {0xe8ec5f74,0x3fee9f75}, {0x73eb0187,0x3feea114}, {0x994cce13,0x3feea589},
	{0x422aa0db,0x3feeace5}, {0xb0cdc5e5,0x3feeb737}, {0x82a3f090,0x3feec491}, {0xb23e255d,0x3feed503},
	{0x995ad3ad,0x3feee89f}, {0xf2fb5e47,0x3feeff76}, {0xdd85529c,0x3fef199b}, {0xdcef9069,0x3fef3720},
	{0xdcfba487,0x3fef5818}, {0x337b9b5f,0x3fef7c97}, {0xa2a490da,0x3fefa4af}, {0x5b6e4540,0x3fefd076},
};
#define COMP_SILENT		0x15f79688	//the bits of 1e-25f, DC_OFFSET: the level of a sample at 0
#define COMP_DB			8.6858896380650365530225783783321	//20 / ln(10)
#define COMP_EXP_K		46.16624130844683	//32 / ln(2)
#define COMP_EXP_SHIFT	6755399441055744.0	//1.5 * 2^52: added, it leaves an integer in the low word
DSP_ASM(comp_bits, int32_t, float, "=r", "t", "vmov %0, %1")
DSP_ASM(comp_level, float, dsp_word_t, "=t", "0", "vcvt.f32.s32 %0, %0, #16")	//an int / 65536
DSP_INLINE int32_t comp_lowWord(const double a) { int32_t lo, hi; __asm__("vmov %0, %1, %P2" : "=r"(lo), "=r"(hi) : "w"(a)); return lo; }
DSP_INLINE double comp_double(const uint32_t lo, const uint32_t hi) { double r; __asm__("vmov %P0, %1, %2" : "=w"(r) : "r"(lo), "r"(hi)); return r; }
DSP_INLINE double comp_max0(const double a, const double zero) { double r; __asm__("vmaxnm.f64 %P0, %P1, %P2" : "=w"(r) : "w"(a), "w"(zero)); return r; }
//a if x > y, else b
DSP_INLINE double comp_pick(const double x, const double y, const double a, const double b)
{
	double r = b;
	__asm__("vcmpe.f64 %P1, %P2\n\tvmrs APSR_nzcv, fpscr\n\tit gt\n\tvmovgt.f64 %P0, %P3" : "+w"(r) : "w"(x), "w"(y), "w"(a) : "cc");
	return r;
}
//dB over the threshold of a stereo sample
DSP_ORDERED static double comp_over(const int16_t* p, const double under)
{
	const int32_t m = p[0] + p[1];
	const float level = m == 0 ? 1.0E-25f : comp_level(dsp_load(m < 0 ? -m : m));
	return comp_max0(DSP_MLAD((double)logf(level), COMP_DB, under), 0.);
}

//A turn has three samples in work: p's output, the gain of the next, the level of the one after that. It reads
//two samples past the end, and what it works out from them goes nowhere
DSP_ORDERED __attribute__((noinline)) static void comp_stereo(Compressor *c, const int16_t *p, int32_t *to, const uint32_t size, const float dryWet)
{
	const double attack = c->attack, release = c->release, markup = c->markupGain, zero = 0.;
	const double toLog = ((double)c->ratio - 1.0)*0.11512925464970228420089957273422;	//ln(10) / 20
	const double under = -(double)c->tresh;
	int32_t* const end = to + size;
	double env = c->env, over = comp_over(p, under), past;
	const double fall0 = env - over;
	env = DSP_MLAD(fall0, comp_pick(over, env, attack, release), over);
	const double gdb0 = env*toLog;
	double gain = (double)expf((float)gdb0);
	over = comp_over(p + 2, under);
	do
	{
		const double fall = env - over;
		const double coeff = comp_pick(over, env, attack, release);
		const int32_t l = p[0];
		past = env;
		const int32_t pair = *(const int32_t*)(p + 4);
		const double env1 = dsp_mlaTo(fall, coeff, over);
		const int32_t rr = p[1];
		const int32_t hr = pair >> 16;
		const int32_t m = (int16_t)pair + hr;
		const int32_t m1 = m < 0 ? -m : m;
		const dsp_word_t lw = dsp_load(l);
		const dsp_word_t mw = dsp_load(m1);
		const double dl0 = dsp_floatD(lw);
		const dsp_word_t rw = dsp_load(rr);
		const float level = comp_level(mw);
		const double dr0 = dsp_floatD(rw);
		const double gdb = env1*toLog;
		const int32_t ix = comp_bits(level);
		p += 2;
		const double dl1 = dl0*markup;
		const int32_t ix1 = m1 == 0 ? COMP_SILENT : ix;
		const int32_t t = ix1 - 0x3f330000;
		const float gf = (float)gdb;
		const double dr1 = dr0*markup;
		const int32_t tm = t & (int32_t)0xff800000;
		const int32_t iz = ix1 - tm;
		const dsp_word_t zw = dsp_load(iz);
		const double x = (double)gf;
		const double dl2 = dl1*gain;
		const double* lt = comp_log[(t >> 19) & 15];
		const double kd = DSP_MLAD(x, COMP_EXP_K, COMP_EXP_SHIFT);
		const double invc = lt[0];
		const int32_t tk = t >> 23;
		const double z = (double)zw;
		const double dr2 = dr1*gain;
		const dsp_word_t kw = dsp_load(tk);
		const double k = dsp_floatD(kw);
		const double r = DSP_MLAD(z, invc, -1.0);
		const double logc = lt[1];
		const dsp_word_t tr = dsp_truncD(dr2);
		const double kd1 = COMP_EXP_SHIFT - kd;
		const dsp_word_t tl = dsp_truncD(dl2);
		const double y0 = DSP_MLAD(k, 0.6931471805599453, logc);
		const int32_t ki = comp_lowWord(kd);
		const int32_t wr = dsp_store(tr);
		const double e = DSP_MLAD(x, COMP_EXP_K, kd1);
		const double y = DSP_MLAD(r, 0.333456765744066, -0.4999997485802103);
		const int32_t wl = dsp_store(tl);
		const uint32_t* et = comp_exp[ki & 31];
		const int32_t wl1 = __SSAT(wl, 16);
		const double r2 = r*r;
		const double q = DSP_MLAD(e, 1.6938359250920212e-06, 0.00023459809789509004);
		const double y1 = DSP_MLAD(r2, -0.25089342214237154, y);
		const int32_t wr1 = __SSAT(wr, 16);
		const double pp = DSP_MLAD(e, 0.021660849396613134, 1.0);
		const int32_t wr2 = wr1 - rr;
		const double y01 = r + y0;
		const double e2 = e*e;
		const double y02 = DSP_MLAD(r2, y1, y01);
		const dsp_word_t xr = dsp_load(wr2);
		const uint32_t hi = et[1];
		const float fr = dsp_float(xr);
		const int32_t wl2 = wl1 - l;
		const double pp1 = DSP_MLAD(q, e2, pp);
		const dsp_word_t xl = dsp_load(wl2);
		const int32_t sum = *to;
		const float fl = dsp_float(xl);
		const uint32_t hi1 = hi + ((uint32_t)ki << 15);
		const uint32_t lo = et[0];
		const float fr1 = fr*dryWet;
		const float lg = (float)y02;
		const float fl1 = fl*dryWet;
		const dsp_word_t yr = dsp_trunc(fr1);
		const double s = comp_double(lo, hi1);
		const dsp_word_t yl = dsp_trunc(fl1);
		const double lgd = (double)lg;
		const double gain0 = pp1*s;
		const int32_t vr = dsp_store(yr);
		const int32_t vl = dsp_store(yl);
		const int32_t vr1 = __SSAT(vr, 16);
		const double ov = DSP_MLAD(lgd, COMP_DB, under);
		const float gainf = (float)gain0;
		const int32_t vl1 = __SSAT(vl, 16);
		const int32_t vr2 = rr + vr1;
		const int32_t vl2 = l + vl1;
		gain = (double)gainf;
		const int32_t mix = __PKHBT(vl2, vr2, 16);
		const int32_t sum1 = __QADD16(sum, mix);
		over = comp_max0(ov, zero);
		env = env1;
		*to++ = sum1;
	} while(to != end);
	c->env = past;
}
#endif

void Compressor_process(Compressor *c, int16_t *fxBuffer,int16_t* outL, int16_t* outR, uint16_t size,  uint8_t channels, float dryWet)
{
#if defined(__arm__)
	if(channels==2)
	{
		if(size != 0)
			comp_stereo(c, fxBuffer, (int32_t*)outL, size, dryWet);
		return;
	}
#endif


	int32_t x;
	int32_t* stereoOut = (int32_t*)outL;

	int16_t left[size];
	int16_t right[size];

	if(channels==2)
	{

		for(uint8_t i=0; i<size;i++)
		{
			//--- Compressor ---
			float in = 0.5 * (fxBuffer[i*2]/32768.f) + 0.5 * (fxBuffer[i*2+1]/32768.f);
			double peak = fabs(in);

			//value over thresh
			peak += DC_OFFSET;
			double peakdB = lin2dB(peak);
			double overdB = peakdB - c->tresh;
			if ( overdB < 0.0 )
				overdB = 0.0;

			// dynamic selection: attack or release?
			double  coeff = overdB > c->env ? c->attack : c->release;
			c->env = overdB + coeff * (c->env - overdB);
			//c->env = c->env + (1-coeff) * (overdB -c->env); //should be the same as above, without 1-

			double gr = c->env * (c->ratio - 1.0);
			gr = dB2lin(gr);
			//debugWatch = gr;

			left[i]  = __SSAT(fxBuffer[i*2] * gr * c->markupGain, 16);//gain;
			right[i] = __SSAT(fxBuffer[i*2+1] * gr * c->markupGain, 16);//gain;


			//--- Output transfer ---
			//TODO can be optimized quite a bit with SIMD
			const uint8_t idx1 = i*2;
			const uint8_t idx2 = i*2+1;
			//int16_t wet = __SSAT((int32_t)(left[i] * 32768.0f), 16);
			//int16_t wet2 = __SSAT((int32_t)(right[i] * 32768.0f), 16);
			x = __PKHBT(fxBuffer[idx1] + __SSAT((left[i] - fxBuffer[idx1]) * dryWet,16), fxBuffer[idx2] + __SSAT((right[i] - fxBuffer[idx2]) * dryWet,16), 16);
			//int16_t dw = fxBuffer[i] + __SSAT((wet - fxBuffer[i]) * dryWet,16);
			*stereoOut = __QADD16(*stereoOut, x);
			stereoOut++;
		}
	}
	else
	{
		for(uint8_t i=0; i<size;i++)
		{
			const uint8_t idx1 = i*2;
			//--- Compressor ---
			float in = fxBuffer[idx1]/32768.f;
			double peak = fabs(in);

			//value over thresh
			peak += DC_OFFSET;
			double peakdB = lin2dB(peak);
			double overdB = peakdB - c->tresh;
			if ( overdB < 0.0 )
				overdB = 0.0;

			// dynamic selection: attack or release?
			double  coeff = overdB > c->env ? c->attack : c->release;
			c->env = overdB + coeff * (c->env - overdB);
			//c->env = c->env + (1-coeff) * (overdB -c->env); //should be the same as above, without 1-

			double gr = c->env * (c->ratio - 1.0);
			gr = dB2lin(gr);
			//debugWatch = gr;

			left[i]  = fxBuffer[idx1] * gr * c->markupGain;//gain;


			//--- Output transfer ---
			//LICHOMAT v0.12: the sum is limited too; with make-up gain it wrapped round, a crack
			const int16_t dw = (int16_t)__SSAT(fxBuffer[idx1] + __SSAT((left[i] - fxBuffer[idx1]) * dryWet,16),16);
			*outL = __QADD16(*outL, dw);
			outL += 2;
		}
	}
}

