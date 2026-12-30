/*
 * VerbKernels.h
 *
 * LICHOMAT v0.12: the reverb's units over a run of ticks, see VerbKernels.c.
 *
 * Copyright (C) 2026 Tomasz Krzywicki
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * Licensed under the GNU General Public License version 3, with the additional
 * permission and terms in NOTICE.md. See LICENSE and NOTICE.md in the root of
 * the repository.
 */
#ifndef VERBKERNELS_H_
#define VERBKERNELS_H_

#include <stdint.h>
#include "Soundengine/DSPAudio/FX/FxRamBuffer.h"

/* a unit's buffer is a ring of MAX_ALLPASS_SIZE samples; r and w are its read and write positions */
#define VERB_MASK (MAX_ALLPASS_SIZE - 1)

/* x through an allpass, in place: fw 1.7's AllpassDelay_process() */
void verb_allpass(__fp16 *buf, uint32_t r, uint32_t w, float g, float *x, uint32_t n);

/* x through a delay, in place, its output times g: fw 1.7's VerbDelay_process() */
void verb_delay(__fp16 *buf, uint32_t r, uint32_t w, float g, float *x, uint32_t n);

/* the same, then a one-pole low-pass lp += k (out - lp), which is added to y; returns lp */
float verb_delayDamp(__fp16 *buf, uint32_t r, uint32_t w, float g, const float *x, float k, float lp, float *y, uint32_t n);

/* g times n samples from r, added to y; n samples of x to w; n samples from r of one ring to w of another */
void verb_addRead(const __fp16 *buf, uint32_t r, float g, float *y, uint32_t n);
void verb_write(__fp16 *buf, uint32_t w, const float *x, uint32_t n);
void verb_copy(const __fp16 *from, uint32_t r, __fp16 *to, uint32_t w, uint32_t n);

typedef struct
{
	const __fp16 *buf;
	uint32_t r;
} VerbTap;

/* y = g0 t0 + g1 t1 + g2 t2 + g3 t3 */
void verb_taps4(const VerbTap t[4], const float g[4], float *y, uint32_t n);

/* y = base + g (t0 - t1 + t2 - t3 - t4) */
void verb_taps5(const VerbTap t[5], float g, const float *base, float *y, uint32_t n);

/* a TiltEq as its low-pass lp = a0 x + b1 lp and its output gi x + gl lp */
typedef struct
{
	float a0, b1, gi, gl, lp;
} VerbEq;

/* a one-pole on its way to a value: at += k (to - at), each step into path[] */
typedef struct
{
	float to, k, at;
	float *path;
} VerbGlide;

/* g times the sum of two stereo frames, for each of n ticks */
void verb_input(const int16_t *in, float g, __fp16 *to, uint32_t n);

/* n samples through the input's EQ into a and into b, and n steps of the two glides */
void verb_entry(const __fp16 *in, VerbEq *eq, float *a, float *b, VerbGlide *m0, VerbGlide *m1, uint32_t n);

/* n ticks through the output's EQs, two samples a tick: half way from the tick before, and the tick;
 * prev[] holds the last tick's L and R */
void verb_output(const float *xL, const float *xR, VerbEq *eqL, VerbEq *eqR, float *prev, float *yL, float *yR, uint32_t n);

#endif /* VERBKERNELS_H_ */
