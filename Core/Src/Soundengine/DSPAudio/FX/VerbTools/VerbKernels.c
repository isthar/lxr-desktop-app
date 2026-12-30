/*
 * VerbKernels.c
 *
 * LICHOMAT v0.12: the reverb's units over a run of ticks. fw 1.7 ran one unit for one sample per
 * call (tests/test_verbblock.c keeps that code); these run one unit for a whole block, so its
 * positions and coefficient stay in registers. It saves cache misses too: the 14 units are 4 KB each,
 * one way of the data cache, and their write positions move together, so sample by sample all 14
 * writes fell on the same four cache lines and most of them missed.
 *
 * Eight samples a turn, all eight read before any is written: a unit has to be eight samples long,
 * and the shortest, the predelay at 0, is 44. The statements stand in the order in which the
 * Cortex-M7 runs them best: a load, a store or a move beside each operation of the FPU, and between a
 * result and its use as many others as the result takes. Core/CMakeLists.txt switches the compiler's
 * own scheduling off for this file, because it does not know what the conversions cost.
 *
 * What a unit holds, and so what goes round the loops, is bit for bit what the per-sample functions
 * gave: verb_fma() is one rounding on the M7, as the compiler had it there, and two in the emulator.
 *
 * Copyright (C) 2026 Tomasz Krzywicki
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * Licensed under the GNU General Public License version 3, with the additional
 * permission and terms in NOTICE.md. See LICENSE and NOTICE.md in the root of
 * the repository.
 */
#include <math.h>
#include <string.h>
#include "Soundengine/DSPAudio/FX/VerbTools/VerbKernels.h"

#define VERB_INLINE static inline __attribute__((always_inline))

/* Two half floats in one word, the first in its low half. The M7 has no half-word load into an FPU
 * register, and the compiler no name for vcvtt, the conversion of the upper half. A read position may
 * be odd: the M7 loads a word from there too, but only into a core register */
#if defined(__arm__)
typedef float VerbPair;

VERB_INLINE uint32_t verb_load(const __fp16 *p)
{
	uint32_t w;
	memcpy(&w, p, sizeof w);
	__asm__("" : "+r"(w));	/* load it here, not at its use */
	return w;
}

VERB_INLINE VerbPair verb_pair(uint32_t w)
{
	VerbPair v;
	__asm__("vmov %0, %1" : "=t"(v) : "r"(w));
	return v;
}

VERB_INLINE uint32_t verb_word(VerbPair v)
{
	uint32_t w;
	__asm__("vmov %0, %1" : "=r"(w) : "t"(v));
	return w;
}

VERB_INLINE float verb_lo(VerbPair v)
{
	float f;
	__asm__("vcvtb.f32.f16 %0, %1" : "=t"(f) : "t"(v));
	return f;
}

VERB_INLINE float verb_hi(VerbPair v)
{
	float f;
	__asm__("vcvtt.f32.f16 %0, %1" : "=t"(f) : "t"(v));
	return f;
}

VERB_INLINE VerbPair verb_setLo(float a)
{
	VerbPair v;
	__asm__("vcvtb.f16.f32 %0, %1" : "=t"(v) : "t"(a));
	return v;
}

VERB_INLINE VerbPair verb_setHi(VerbPair v, float b)
{
	__asm__("vcvtt.f16.f32 %0, %1" : "+t"(v) : "t"(b));
	return v;
}

/* a b + c */
VERB_INLINE float verb_fma(float a, float b, float c)
{
	return __builtin_fmaf(a, b, c);
}
#else
typedef uint32_t VerbPair;

VERB_INLINE uint32_t verb_load(const __fp16 *p)
{
	uint32_t w;
	memcpy(&w, p, sizeof w);
	return w;
}

VERB_INLINE VerbPair verb_pair(uint32_t w)
{
	return w;
}

VERB_INLINE uint32_t verb_word(VerbPair v)
{
	return v;
}

VERB_INLINE float verb_lo(VerbPair v)
{
	__fp16 h[2];
	memcpy(h, &v, sizeof h);
	return (float)h[0];
}

VERB_INLINE float verb_hi(VerbPair v)
{
	__fp16 h[2];
	memcpy(h, &v, sizeof h);
	return (float)h[1];
}

VERB_INLINE VerbPair verb_setLo(float a)
{
	const __fp16 h[2] = { (__fp16)a, 0 };
	VerbPair v;
	memcpy(&v, h, sizeof v);
	return v;
}

VERB_INLINE VerbPair verb_setHi(VerbPair v, float b)
{
	__fp16 h[2];
	memcpy(h, &v, sizeof h);
	h[1] = (__fp16)b;
	memcpy(&v, h, sizeof v);
	return v;
}

VERB_INLINE float verb_fma(float a, float b, float c)
{
	return a * b + c;
}
#endif

VERB_INLINE void verb_store(__fp16 *p, uint32_t w)
{
	memcpy(p, &w, sizeof w);
}

/* the samples from position p to the end of the ring, at most n */
VERB_INLINE uint32_t verb_run(uint32_t p, uint32_t n)
{
	const uint32_t left = MAX_ALLPASS_SIZE - p;
	return (n < left) ? n : left;
}

void verb_allpass(__fp16 *buf, uint32_t r, uint32_t w, float g, float *x, uint32_t n)
{
	const float gm = -g;
	while(n)
	{
		uint32_t run = verb_run(w, verb_run(r, n));
		const __fp16 *rp = buf + r;
		__fp16 *wp = buf + w;
		r = (r + run) & VERB_MASK;
		w = (w + run) & VERB_MASK;
		n -= run;
		for(; run >= 8; run -= 8)
		{
			const uint32_t ra = verb_load(rp), rb = verb_load(rp + 2);
			const VerbPair a = verb_pair(ra), b = verb_pair(rb);
			const uint32_t rc = verb_load(rp + 4), rd = verb_load(rp + 6);
			rp += 8;
			const float o0 = verb_lo(a);
			const VerbPair c = verb_pair(rc);
			const float o1 = verb_hi(a);
			const VerbPair d = verb_pair(rd);
			const float o2 = verb_lo(b), o3 = verb_hi(b), o4 = verb_lo(c), o5 = verb_hi(c), o6 = verb_lo(d), o7 = verb_hi(d);
			const float i0 = verb_fma(g, o0, x[0]), i1 = verb_fma(g, o1, x[1]), i2 = verb_fma(g, o2, x[2]), i3 = verb_fma(g, o3, x[3]);
			const float i4 = verb_fma(g, o4, x[4]), i5 = verb_fma(g, o5, x[5]), i6 = verb_fma(g, o6, x[6]), i7 = verb_fma(g, o7, x[7]);
			VerbPair p0 = verb_setLo(i0), p1 = verb_setLo(i2), p2 = verb_setLo(i4), p3 = verb_setLo(i6);
			p0 = verb_setHi(p0, i1);
			p1 = verb_setHi(p1, i3);
			p2 = verb_setHi(p2, i5);
			p3 = verb_setHi(p3, i7);
			const float y0 = verb_fma(gm, i0, o0);
			const uint32_t w0 = verb_word(p0);
			const float y1 = verb_fma(gm, i1, o1);
			verb_store(wp, w0);
			const float y2 = verb_fma(gm, i2, o2);
			const uint32_t w1 = verb_word(p1);
			const float y3 = verb_fma(gm, i3, o3);
			verb_store(wp + 2, w1);
			const float y4 = verb_fma(gm, i4, o4);
			const uint32_t w2 = verb_word(p2);
			x[0] = y0;
			const float y5 = verb_fma(gm, i5, o5);
			verb_store(wp + 4, w2);
			const float y6 = verb_fma(gm, i6, o6);
			const uint32_t w3 = verb_word(p3);
			x[1] = y1;
			const float y7 = verb_fma(gm, i7, o7);
			verb_store(wp + 6, w3);
			wp += 8;
			x[2] = y2;
			x[3] = y3;
			x[4] = y4;
			x[5] = y5;
			x[6] = y6;
			x[7] = y7;
			x += 8;
		}
#pragma GCC unroll 1
		for(; run; run--)
		{
			const float o = (float)*rp++;
			const float i = verb_fma(g, o, *x);
			*wp++ = (__fp16)i;
			*x++ = verb_fma(gm, i, o);
		}
	}
}

void verb_delay(__fp16 *buf, uint32_t r, uint32_t w, float g, float *x, uint32_t n)
{
	while(n)
	{
		uint32_t run = verb_run(w, verb_run(r, n));
		const __fp16 *rp = buf + r;
		__fp16 *wp = buf + w;
		r = (r + run) & VERB_MASK;
		w = (w + run) & VERB_MASK;
		n -= run;
		for(; run >= 8; run -= 8)
		{
			const uint32_t ra = verb_load(rp), rb = verb_load(rp + 2);
			const VerbPair a = verb_pair(ra), b = verb_pair(rb);
			const uint32_t rc = verb_load(rp + 4), rd = verb_load(rp + 6);
			rp += 8;
			const float x0 = x[0];
			const float o0 = verb_lo(a);
			const VerbPair c = verb_pair(rc);
			const float x1 = x[1];
			const float o1 = verb_hi(a);
			const VerbPair d = verb_pair(rd);
			const float x2 = x[2];
			const float o2 = verb_lo(b);
			const float x3 = x[3];
			const float o3 = verb_hi(b);
			const float x4 = x[4];
			const float o4 = verb_lo(c);
			const float x5 = x[5];
			const float o5 = verb_hi(c);
			const float x6 = x[6];
			const float o6 = verb_lo(d);
			const float x7 = x[7];
			const float o7 = verb_hi(d);
			VerbPair p0 = verb_setLo(x0), p1 = verb_setLo(x2), p2 = verb_setLo(x4), p3 = verb_setLo(x6);
			p0 = verb_setHi(p0, x1);
			p1 = verb_setHi(p1, x3);
			p2 = verb_setHi(p2, x5);
			p3 = verb_setHi(p3, x7);
			const float y0 = o0 * g;
			const uint32_t w0 = verb_word(p0);
			const float y1 = o1 * g;
			verb_store(wp, w0);
			const float y2 = o2 * g;
			const uint32_t w1 = verb_word(p1);
			x[0] = y0;
			const float y3 = o3 * g;
			verb_store(wp + 2, w1);
			const float y4 = o4 * g;
			const uint32_t w2 = verb_word(p2);
			x[1] = y1;
			const float y5 = o5 * g;
			verb_store(wp + 4, w2);
			const float y6 = o6 * g;
			const uint32_t w3 = verb_word(p3);
			x[2] = y2;
			const float y7 = o7 * g;
			verb_store(wp + 6, w3);
			wp += 8;
			x[3] = y3;
			x[4] = y4;
			x[5] = y5;
			x[6] = y6;
			x[7] = y7;
			x += 8;
		}
#pragma GCC unroll 1
		for(; run; run--)
		{
			const float o = (float)*rp++;
			*wp++ = (__fp16)*x;
			*x++ = o * g;
		}
	}
}

float verb_delayDamp(__fp16 *buf, uint32_t r, uint32_t w, float g, const float *x, float k, float lp, float *y, uint32_t n)
{
	while(n)
	{
		uint32_t run = verb_run(w, verb_run(r, n));
		const __fp16 *rp = buf + r;
		__fp16 *wp = buf + w;
		r = (r + run) & VERB_MASK;
		w = (w + run) & VERB_MASK;
		n -= run;
		for(; run >= 4; run -= 4)
		{	/* the low-pass is one chain of nine cycles a sample; the delay runs in its gaps */
			const uint32_t ra = verb_load(rp), rb = verb_load(rp + 2);
			rp += 4;
			const VerbPair a = verb_pair(ra), b = verb_pair(rb);
			const float x0 = x[0];
			const float o0 = verb_lo(a), o1 = verb_hi(a);
			const float x1 = x[1];
			VerbPair p = verb_setLo(x0);
			const float d0 = o0 * g;
			const float d1 = o1 * g;
			const float x2 = x[2];
			p = verb_setHi(p, x1);
			const float e0 = d0 - lp;
			const float o2 = verb_lo(b);
			const float x3 = x[3];
			VerbPair q = verb_setLo(x2);
			const float l0 = fmaf(k, e0, lp);
			const float o3 = verb_hi(b);
			const uint32_t w0 = verb_word(p);
			x += 4;
			const float d2 = o2 * g;
			q = verb_setHi(q, x3);
			verb_store(wp, w0);
			const float d3 = o3 * g;
			const float e1 = d1 - l0;
			const float y0 = y[0] + l0;
			const uint32_t w1 = verb_word(q);
			const float l1 = fmaf(k, e1, l0);
			y[0] = y0;
			verb_store(wp + 2, w1);
			wp += 4;
			const float e2 = d2 - l1;
			const float y1 = y[1] + l1;
			const float l2 = fmaf(k, e2, l1);
			y[1] = y1;
			const float e3 = d3 - l2;
			const float y2 = y[2] + l2;
			lp = fmaf(k, e3, l2);
			y[2] = y2;
			y[3] = y[3] + lp;
			y += 4;
		}
#pragma GCC unroll 1
		for(; run; run--)
		{
			const float d = (float)*rp++ * g;
			*wp++ = (__fp16)*x++;
			lp = fmaf(k, d - lp, lp);
			*y++ += lp;
		}
	}
	return lp;
}

void verb_addRead(const __fp16 *buf, uint32_t r, float g, float *y, uint32_t n)
{
	while(n)
	{
		uint32_t run = verb_run(r, n);
		const __fp16 *rp = buf + r;
		r = (r + run) & VERB_MASK;
		n -= run;
		for(; run >= 4; run -= 4)
		{
			const uint32_t ra = verb_load(rp), rb = verb_load(rp + 2);
			rp += 4;
			const VerbPair a = verb_pair(ra), b = verb_pair(rb);
			const float o0 = verb_lo(a), o1 = verb_hi(a), o2 = verb_lo(b), o3 = verb_hi(b);
			const float d0 = o0 * g, d1 = o1 * g, d2 = o2 * g, d3 = o3 * g;
			const float y0 = y[0] + d0, y1 = y[1] + d1, y2 = y[2] + d2, y3 = y[3] + d3;
			y[0] = y0;
			y[1] = y1;
			y[2] = y2;
			y[3] = y3;
			y += 4;
		}
#pragma GCC unroll 1
		for(; run; run--)
		{
			const float d = (float)*rp++ * g;
			*y++ += d;
		}
	}
}

void verb_write(__fp16 *buf, uint32_t w, const float *x, uint32_t n)
{
	while(n)
	{
		uint32_t run = verb_run(w, n);
		__fp16 *wp = buf + w;
		w = (w + run) & VERB_MASK;
		n -= run;
		for(; run >= 8; run -= 8)
		{
			VerbPair p0 = verb_setLo(x[0]), p1 = verb_setLo(x[2]), p2 = verb_setLo(x[4]), p3 = verb_setLo(x[6]);
			p0 = verb_setHi(p0, x[1]);
			p1 = verb_setHi(p1, x[3]);
			p2 = verb_setHi(p2, x[5]);
			const uint32_t w0 = verb_word(p0);
			p3 = verb_setHi(p3, x[7]);
			x += 8;
			const uint32_t w1 = verb_word(p1);
			verb_store(wp, w0);
			const uint32_t w2 = verb_word(p2);
			verb_store(wp + 2, w1);
			const uint32_t w3 = verb_word(p3);
			verb_store(wp + 4, w2);
			verb_store(wp + 6, w3);
			wp += 8;
		}
#pragma GCC unroll 1
		for(; run; run--)
			*wp++ = (__fp16)*x++;
	}
}

void verb_copy(const __fp16 *from, uint32_t r, __fp16 *to, uint32_t w, uint32_t n)
{
	while(n)
	{
		uint32_t run = verb_run(w, verb_run(r, n));
		const __fp16 *rp = from + r;
		__fp16 *wp = to + w;
		r = (r + run) & VERB_MASK;
		w = (w + run) & VERB_MASK;
		n -= run;
		for(; run >= 8; run -= 8)
		{
			const uint32_t a = verb_load(rp), b = verb_load(rp + 2);
			const uint32_t c = verb_load(rp + 4), d = verb_load(rp + 6);
			rp += 8;
			verb_store(wp, a);
			verb_store(wp + 2, b);
			verb_store(wp + 4, c);
			verb_store(wp + 6, d);
			wp += 8;
		}
#pragma GCC unroll 1
		for(; run; run--)
			*wp++ = *rp++;
	}
}

void verb_taps4(const VerbTap t[4], const float g[4], float *y, uint32_t n)
{
	uint32_t r0 = t[0].r, r1 = t[1].r, r2 = t[2].r, r3 = t[3].r;
	const float g0 = g[0], g1 = g[1], g2 = g[2], g3 = g[3];
	while(n)
	{
		uint32_t run = verb_run(r0, verb_run(r1, verb_run(r2, verb_run(r3, n))));
		const __fp16 *p0 = t[0].buf + r0, *p1 = t[1].buf + r1, *p2 = t[2].buf + r2, *p3 = t[3].buf + r3;
		r0 = (r0 + run) & VERB_MASK;
		r1 = (r1 + run) & VERB_MASK;
		r2 = (r2 + run) & VERB_MASK;
		r3 = (r3 + run) & VERB_MASK;
		n -= run;
		for(; run >= 4; run -= 4)
		{
			uint32_t ra = verb_load(p0), rb = verb_load(p0 + 2);
			p0 += 4;
			VerbPair a = verb_pair(ra), b = verb_pair(rb);
			ra = verb_load(p1);
			rb = verb_load(p1 + 2);
			p1 += 4;
			float s0 = verb_lo(a);
			VerbPair c = verb_pair(ra);
			float s1 = verb_hi(a);
			VerbPair d = verb_pair(rb);
			float s2 = verb_lo(b);
			ra = verb_load(p2);
			float s3 = verb_hi(b);
			s0 *= g0;
			rb = verb_load(p2 + 2);
			p2 += 4;
			s1 *= g0;
			a = verb_pair(ra);
			s2 *= g0;
			b = verb_pair(rb);
			s3 *= g0;
			float u0 = verb_lo(c), u1 = verb_hi(c), u2 = verb_lo(d), u3 = verb_hi(d);
			s0 = verb_fma(g1, u0, s0);
			ra = verb_load(p3);
			s1 = verb_fma(g1, u1, s1);
			rb = verb_load(p3 + 2);
			p3 += 4;
			s2 = verb_fma(g1, u2, s2);
			c = verb_pair(ra);
			s3 = verb_fma(g1, u3, s3);
			d = verb_pair(rb);
			u0 = verb_lo(a);
			u1 = verb_hi(a);
			u2 = verb_lo(b);
			u3 = verb_hi(b);
			s0 = verb_fma(g2, u0, s0);
			s1 = verb_fma(g2, u1, s1);
			s2 = verb_fma(g2, u2, s2);
			s3 = verb_fma(g2, u3, s3);
			u0 = verb_lo(c);
			u1 = verb_hi(c);
			u2 = verb_lo(d);
			u3 = verb_hi(d);
			s0 = verb_fma(g3, u0, s0);
			s1 = verb_fma(g3, u1, s1);
			s2 = verb_fma(g3, u2, s2);
			s3 = verb_fma(g3, u3, s3);
			y[0] = s0;
			y[1] = s1;
			y[2] = s2;
			y[3] = s3;
			y += 4;
		}
#pragma GCC unroll 1
		for(; run; run--)
			*y++ = g0 * (float)*p0++ + g1 * (float)*p1++ + g2 * (float)*p2++ + g3 * (float)*p3++;
	}
}

void verb_taps5(const VerbTap t[5], float g, const float *base, float *y, uint32_t n)
{
	uint32_t r0 = t[0].r, r1 = t[1].r, r2 = t[2].r, r3 = t[3].r, r4 = t[4].r;
	while(n)
	{
		uint32_t run = verb_run(r0, verb_run(r1, verb_run(r2, verb_run(r3, verb_run(r4, n)))));
		const __fp16 *p0 = t[0].buf + r0, *p1 = t[1].buf + r1, *p2 = t[2].buf + r2, *p3 = t[3].buf + r3, *p4 = t[4].buf + r4;
		r0 = (r0 + run) & VERB_MASK;
		r1 = (r1 + run) & VERB_MASK;
		r2 = (r2 + run) & VERB_MASK;
		r3 = (r3 + run) & VERB_MASK;
		r4 = (r4 + run) & VERB_MASK;
		n -= run;
		for(; run >= 4; run -= 4)
		{
			uint32_t ra = verb_load(p0), rb = verb_load(p0 + 2);
			p0 += 4;
			VerbPair a = verb_pair(ra), b = verb_pair(rb);
			ra = verb_load(p1);
			rb = verb_load(p1 + 2);
			p1 += 4;
			float s0 = verb_lo(a);
			VerbPair c = verb_pair(ra);
			float s1 = verb_hi(a);
			VerbPair d = verb_pair(rb);
			float s2 = verb_lo(b);
			ra = verb_load(p2);
			float s3 = verb_hi(b);
			rb = verb_load(p2 + 2);
			p2 += 4;
			float u0 = verb_lo(c);
			a = verb_pair(ra);
			float u1 = verb_hi(c);
			b = verb_pair(rb);
			float u2 = verb_lo(d), u3 = verb_hi(d);
			s0 -= u0;
			ra = verb_load(p3);
			s1 -= u1;
			rb = verb_load(p3 + 2);
			p3 += 4;
			s2 -= u2;
			c = verb_pair(ra);
			s3 -= u3;
			d = verb_pair(rb);
			u0 = verb_lo(a);
			u1 = verb_hi(a);
			u2 = verb_lo(b);
			u3 = verb_hi(b);
			s0 += u0;
			ra = verb_load(p4);
			s1 += u1;
			rb = verb_load(p4 + 2);
			p4 += 4;
			s2 += u2;
			a = verb_pair(ra);
			s3 += u3;
			b = verb_pair(rb);
			u0 = verb_lo(c);
			u1 = verb_hi(c);
			u2 = verb_lo(d);
			u3 = verb_hi(d);
			s0 -= u0;
			s1 -= u1;
			s2 -= u2;
			s3 -= u3;
			u0 = verb_lo(a);
			u1 = verb_hi(a);
			u2 = verb_lo(b);
			u3 = verb_hi(b);
			s0 -= u0;
			s1 -= u1;
			s2 -= u2;
			s3 -= u3;
			const float y0 = verb_fma(g, s0, base[0]), y1 = verb_fma(g, s1, base[1]);
			const float y2 = verb_fma(g, s2, base[2]), y3 = verb_fma(g, s3, base[3]);
			base += 4;
			y[0] = y0;
			y[1] = y1;
			y[2] = y2;
			y[3] = y3;
			y += 4;
		}
#pragma GCC unroll 1
		for(; run; run--)
			*y++ = *base++ + g * ((float)*p0++ - (float)*p1++ + (float)*p2++ - (float)*p3++ - (float)*p4++);
	}
}

void verb_input(const int16_t *in, float g, __fp16 *to, uint32_t n)
{
	for(; n >= 4; n -= 4, in += 16)
	{
		const int32_t s0 = in[0] + in[1] + in[2] + in[3], s1 = in[4] + in[5] + in[6] + in[7];
		const int32_t s2 = in[8] + in[9] + in[10] + in[11], s3 = in[12] + in[13] + in[14] + in[15];
		const float f0 = (float)s0, f1 = (float)s1, f2 = (float)s2, f3 = (float)s3;
		const float x0 = f0 * g, x1 = f1 * g, x2 = f2 * g, x3 = f3 * g;
		VerbPair p = verb_setLo(x0), q = verb_setLo(x2);
		p = verb_setHi(p, x1);
		q = verb_setHi(q, x3);
		const uint32_t w0 = verb_word(p), w1 = verb_word(q);
		verb_store(to, w0);
		verb_store(to + 2, w1);
		to += 4;
	}
#pragma GCC unroll 1
	for(; n; n--, in += 4)
		*to++ = (__fp16)((float)(in[0] + in[1] + in[2] + in[3]) * g);
}

void verb_entry(const __fp16 *in, VerbEq *eq, float *a, float *b, VerbGlide *m0, VerbGlide *m1, uint32_t n)
{
	const float a0 = eq->a0, b1 = eq->b1, gi = eq->gi, gl = eq->gl;
	const float to0 = m0->to, to1 = m1->to, k0 = m0->k, k1 = m1->k;
	float lp = eq->lp, l0 = m0->at, l1 = m1->at;
	float *t0 = m0->path, *t1 = m1->path;
	for(; n >= 2; n -= 2)
	{	/* three chains of nine and seven cycles a sample, interleaved */
		const uint32_t ra = verb_load(in);
		in += 2;
		const float d0 = to0 - l0;
		const float d1 = to1 - l1;
		const VerbPair p = verb_pair(ra);
		const float mA = b1 * lp;
		l0 = fmaf(k0, d0, l0);
		const float xA = verb_lo(p);
		l1 = fmaf(k1, d1, l1);
		const float xB = verb_hi(p);
		const float lpA = verb_fma(a0, xA, mA);
		const float oA = gi * xA;
		const float e0 = to0 - l0;
		t0[0] = l0;
		const float e1 = to1 - l1;
		t1[0] = l1;
		const float mB = b1 * lpA;
		l0 = fmaf(k0, e0, l0);
		const float yA = verb_fma(gl, lpA, oA);
		l1 = fmaf(k1, e1, l1);
		lp = verb_fma(a0, xB, mB);
		const float oB = gi * xB;
		a[0] = yA;
		b[0] = yA;
		t0[1] = l0;
		t0 += 2;
		const float yB = verb_fma(gl, lp, oB);
		t1[1] = l1;
		t1 += 2;
		a[1] = yB;
		a += 2;
		b[1] = yB;
		b += 2;
	}
	if(n)
	{
		const float x = (float)*in;
		l0 = fmaf(k0, to0 - l0, l0);
		l1 = fmaf(k1, to1 - l1, l1);
		const float m = b1 * lp;
		lp = verb_fma(a0, x, m);
		const float o = gi * x;
		*a = *b = verb_fma(gl, lp, o);
		*t0 = l0;
		*t1 = l1;
	}
	eq->lp = lp;
	m0->at = l0;
	m1->at = l1;
}

void verb_output(const float *xL, const float *xR, VerbEq *eqL, VerbEq *eqR, float *prev, float *yL, float *yR, uint32_t n)
{
	const float a0 = eqL->a0, b1 = eqL->b1, gi = eqL->gi, gl = eqL->gl;
	float lL = eqL->lp, lR = eqR->lp, pL = prev[0], pR = prev[1];
	for(; n >= 2; n -= 2)
	{
		const float xL0 = xL[0];
		const float mL0 = b1 * lL;
		const float xR0 = xR[0];
		const float mR0 = b1 * lR;
		const float lL0 = verb_fma(a0, xL0, mL0);
		const float xL1 = xL[1];
		xL += 2;
		const float lR0 = verb_fma(a0, xR0, mR0);
		const float xR1 = xR[1];
		xR += 2;
		const float oL0 = gi * xL0;
		const float oR0 = gi * xR0;
		const float oL1 = gi * xL1;
		const float oR1 = gi * xR1;
		const float mL1 = b1 * lL0;
		const float mR1 = b1 * lR0;
		const float yL0 = verb_fma(gl, lL0, oL0);
		const float yR0 = verb_fma(gl, lR0, oR0);
		lL = verb_fma(a0, xL1, mL1);
		lR = verb_fma(a0, xR1, mR1);
		const float sL0 = pL + yL0;
		const float sR0 = pR + yR0;
		pL = verb_fma(gl, lL, oL1);
		pR = verb_fma(gl, lR, oR1);
		const float hL0 = 0.5f * sL0;
		yL[1] = yL0;
		const float hR0 = 0.5f * sR0;
		yR[1] = yR0;
		const float sL1 = yL0 + pL;
		yL[0] = hL0;
		const float sR1 = yR0 + pR;
		yR[0] = hR0;
		const float hL1 = 0.5f * sL1;
		yL[3] = pL;
		const float hR1 = 0.5f * sR1;
		yR[3] = pR;
		yL[2] = hL1;
		yL += 4;
		yR[2] = hR1;
		yR += 4;
	}
	if(n)
	{
		lL = a0 * *xL + b1 * lL;
		lR = a0 * *xR + b1 * lR;
		const float l = gi * *xL + gl * lL, r = gi * *xR + gl * lR;
		yL[0] = 0.5f * (pL + l);
		yR[0] = 0.5f * (pR + r);
		yL[1] = pL = l;
		yR[1] = pR = r;
	}
	eqL->lp = lL;
	eqR->lp = lR;
	prev[0] = pL;
	prev[1] = pR;
}
