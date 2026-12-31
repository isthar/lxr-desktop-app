/*
 * ordered.h
 *
 * LICHOMAT v0.12: C whose arithmetic and whose order of operations are both fixed, for the few
 * loops that run six times per block for every sample (the filter, the voices' output stage).
 *
 * The firmware is built with -ffast-math: GCC takes fw 1.7's lines apart as it likes, and the
 * order of operations it found is what the LXR plays. Another way to write a loop gives another
 * order, so other last bits. In a function marked DSP_ORDERED it keeps the C code's operations
 * (DSP_MLA() is a*b + c, rounded once) and their order. The order is worth cycles too: the
 * Cortex-M7 runs in order, a division holds up the FPU for 15 cycles, and most results come 3 to
 * 6 cycles later, so the loops do the next samples' work in this one's gaps. Those orders were
 * found by a search over the core's latencies; GCC's own scheduler lost a third more.
 *
 * A host build (tests/, the emulator) is strict IEEE arithmetic in the order of the source, and
 * fw 1.7's lines have another result there than on the device (a division by 32767 is one, not a
 * multiplication). Where the two differ, a loop has a line for each under __arm__.
 *
 * Copyright (C) 2026 Tomasz Krzywicki
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * Licensed under the GNU General Public License version 3, with the additional
 * permission and terms in NOTICE.md. See LICENSE and NOTICE.md in the root of
 * the repository.
 */
#ifndef ORDERED_H_
#define ORDERED_H_

#include <stdint.h>
#include <math.h>
#include "Soundengine/DSPAudio/f2u32.h"

#if defined(__arm__)
#define DSP_ORDERED __attribute__((optimize("no-schedule-insns","no-schedule-insns2","no-tree-ter","no-associative-math","no-reciprocal-math","fp-contract=off")))
#define DSP_INLINE static inline __attribute__((always_inline)) DSP_ORDERED
#define DSP_MLA(a,b,c)	fmaf((a),(b),(c))	/* a*b + c, rounded once */
#define DSP_MLAD(a,b,c)	fma((a),(b),(c))	/* in double */

/* A conversion between float and int is two instructions, through an integer in an FPU register
 * (dsp_word_t), and other work fits between the two: one instruction each */
typedef float dsp_word_t;
#define DSP_ASM(name, to, from, out, in, insn) \
DSP_INLINE to name(const from a) { to r; __asm__(insn : out (r) : in (a)); return r; }
DSP_ASM(dsp_load, dsp_word_t, int32_t, "=t", "r", "vmov %0, %1")
DSP_ASM(dsp_store, int32_t, dsp_word_t, "=r", "t", "vmov %0, %1")
DSP_ASM(dsp_float, float, dsp_word_t, "=t", "t", "vcvt.f32.s32 %0, %1")
DSP_ASM(dsp_trunc, dsp_word_t, float, "=t", "t", "vcvt.s32.f32 %0, %1")
DSP_ASM(dsp_truncU, dsp_word_t, float, "=t", "t", "vcvt.u32.f32 %0, %1")
DSP_ASM(dsp_floatD, double, dsp_word_t, "=w", "t", "vcvt.f64.s32 %P0, %1")
DSP_ASM(dsp_truncD, dsp_word_t, double, "=t", "w", "vcvt.s32.f64 %0, %P1")
DSP_ASM(dsp_copy, float, float, "=t", "t", "vmov.f32 %0, %1")
/* a*b + c into another register than c's: GCC may copy the result out of that one, and waits there for it (LICHOMAT v0.13) */
DSP_INLINE double dsp_mlaTo(const double a, const double b, const double c) { double r; __asm__("vmov.f64 %P0, %P3\n\tvfma.f64 %P0, %P1, %P2" : "=&w"(r) : "w"(a), "w"(b), "w"(c)); return r; }
/* a > b, without a branch */
DSP_INLINE uint32_t dsp_above(const float a, const float b)
{
	uint32_t r;
	__asm__("vcmpe.f32 %1, %2\n\tvmrs APSR_nzcv, fpscr\n\tite gt\n\tmovgt %0, #1\n\tmovle %0, #0" : "=r"(r) : "t"(a), "t"(b) : "cc");
	return r;
}
/* a phase that passed 1 goes on from phase - 1, and *held takes next; without a branch */
DSP_INLINE float dsp_phaseWrap(float phase, const float phase1, int32_t* held, const int32_t next)
{
	int32_t h = *held;
	__asm__("vcmpe.f32 %0, %3\n\tvmrs APSR_nzcv, fpscr\n\titt ge\n\tvmovge.f32 %0, %2\n\tmovge %1, %4" : "+t"(phase), "+r"(h) : "t"(phase1), "t"(1.f), "r"(next) : "cc");
	*held = h;
	return phase;
}
#else
#define DSP_ORDERED
#define DSP_INLINE static inline __attribute__((always_inline))
#define DSP_MLA(a,b,c)	((a)*(b) + (c))
#define DSP_MLAD(a,b,c)	((a)*(b) + (c))
typedef int32_t dsp_word_t;
DSP_INLINE dsp_word_t dsp_load(const int32_t a) { return a; }
DSP_INLINE int32_t dsp_store(const dsp_word_t a) { return a; }
DSP_INLINE float dsp_float(const dsp_word_t a) { return (float)a; }
DSP_INLINE dsp_word_t dsp_trunc(const float a) { return f2i32_sat(a); }
DSP_INLINE dsp_word_t dsp_truncU(const float a) { return (dsp_word_t)f2u32_sat(a); }
DSP_INLINE double dsp_floatD(const dsp_word_t a) { return a; }
DSP_INLINE dsp_word_t dsp_truncD(const double a)
{
	if(!(a == a)) return 0;
	if(a >= 2147483648.) return INT32_MAX;
	if(a <= -2147483649.) return INT32_MIN;
	return (dsp_word_t)a;
}
DSP_INLINE float dsp_copy(const float a) { return a; }
DSP_INLINE uint32_t dsp_above(const float a, const float b) { return a > b; }
DSP_INLINE float dsp_phaseWrap(const float phase, const float phase1, int32_t* held, const int32_t next)
{
	if(!(phase >= 1.f)) return phase;
	*held = next;
	return phase1;
}
#endif

/* LICHOMAT v0.13: the loops read the samples to come without a look at the block's end, which cost each of them
 * a tenth: every buffer they read has this many samples more than the block. What those hold is read, and
 * reaches no output and no state */
#define DSP_AHEAD 4

/* an int as an int16_t stores it: beyond +-32767 it wraps round (LICHOMAT F15) */
DSP_INLINE int32_t dsp_wrap(const int32_t a) { return (int16_t)a; }

#endif /* ORDERED_H_ */
