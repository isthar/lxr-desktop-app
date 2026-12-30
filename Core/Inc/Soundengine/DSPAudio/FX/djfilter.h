/*
 * djfilter.h
 *
 * The LICHOMAT v0.4 DJ filter: one knob, a low-pass to the left and a high-pass to
 * the right of a flat centre, on both stereo outputs (plan D39). The math is here,
 * the 4-channel block in DjFilter.c.
 *
 * Copyright (C) 2026 Tomasz Krzywicki
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * Licensed under the GNU General Public License version 3, with the additional
 * permission and terms in NOTICE.md. See LICENSE and NOTICE.md in the root of
 * the repository.
 */
#ifndef DJFILTER_H_
#define DJFILTER_H_

#include <stdint.h>
#include <math.h>

/** LICHOMAT v0.4: the DJ filter, a TPT state-variable filter (plan D39) */
enum { DJF_FLAT, DJF_LP, DJF_HP };
typedef struct { float ic1, ic2; } DjSvfState;
typedef struct { float a1, a2, a3, k, drive; uint8_t mode; } DjSvfCoef;

/* LICHOMAT v0.11: a line through (x0, y0) and (x1, y1), held outside */
static inline float djf_line(float x, float x0, float y0, float x1, float y1)
{
	return (x <= x0) ? y0 : (x >= x1) ? y1 : y0 + (y1 - y0) * (x - x0) / (x1 - x0);
}

/** LICHOMAT v0.11: pos 0..127, between the knob's steps too. The low-pass goes from 16 kHz to
 * 110 Hz, so the kick's note stays under it; the high-pass from 16 Hz to 5 kHz. Both sing in the
 * middle of their way and calm down at its end; the high-pass keeps still while it crosses the
 * kick. reso adds up to 2.5 times the Q */
static inline void djf_coef(DjSvfCoef *c, float pos, uint8_t reso, float fs)
{
	float fc, q, far;
	if((pos > 62.f) && (pos < 66.f)) { c->mode = DJF_FLAT; return; }
	/* 2^x as expf(x ln 2) and tan as sinf/cosf: the emulator vendors expf, sinf and cosf,
	 * not exp2f or tanf (M19) */
	if(pos < 64.f)
	{
		far = (62.f - pos) / 62.f;
		c->mode = DJF_LP;
		fc = 16000.f * expf(-4.98f * far);
		q = (far < 0.75f) ? djf_line(far, 0.f, 0.7f, 0.75f, 2.8f) : djf_line(far, 0.75f, 2.8f, 1.f, 1.1f);
	}
	else
	{
		far = (pos - 66.f) / 61.f;
		c->mode = DJF_HP;
		fc = 16.f * expf(5.745f * far);
		q = (far < 0.75f) ? djf_line(far, 0.38f, 0.75f, 0.53f, 2.6f) : djf_line(far, 0.75f, 2.6f, 1.f, 1.4f);
	}
	/* up to 6 dB more into it */
	c->drive = 0.5f + 0.5f * far;
	if(fc > 0.45f * fs)
		fc = 0.45f * fs;
	const float w = 3.14159265f * fc / fs;
	const float g = sinf(w) / cosf(w);
	c->k  = 1.f / (q * (1.f + 1.5f * (float)reso / 127.f));
	c->a1 = 1.f / (1.f + g * (g + c->k));
	c->a2 = g * c->a1;
	c->a3 = g * c->a2;
}

static inline float djf_tick(DjSvfState *s, const DjSvfCoef *c, float v0)
{
	const float v3 = v0 - s->ic2;
	/* LICHOMAT v0.11: the band-pass gives way when the resonance gets loud, so it growls and does not whistle */
	const float v = c->a1 * s->ic1 + c->a2 * v3;
	const float v1 = v / (1.f + 0.25f * v * v);
	const float v2 = s->ic2 + c->a2 * s->ic1 + c->a3 * v3;
	s->ic1 = 2.f * v1 - s->ic1;
	s->ic2 = 2.f * v2 - s->ic2;
	return (c->mode == DJF_LP) ? v2 : (v0 - c->k * v1 - v2);
}

/** LICHOMAT v0.4: the filter's position and resonance, 0..127 (atmo_setParam()) */
void djFilter_set(uint8_t pos, uint8_t reso);
/** filters output 1 and output 2, each an interleaved stereo buffer of frames frames,
 * in place (mixer_calcNextSampleBlock(), after FxBus_process()) */
void djFilter_process(int16_t *out1, int16_t *out2, uint32_t frames);
/** LICHOMAT v0.11: the kit's reverb while the void has taken it out of the bus (perfFx.c), after
 * djFilter_process() in the same block: the same filter with a state of its own; fromRest: it starts here */
void djFilter_kit(float *l, float *r, uint32_t frames, uint8_t fromRest);
/** and back into the bus of output 1 (pair 0) or 2 (pair 2) with gain: that output's filter goes on from there */
void djFilter_kitEnd(uint8_t pair, float gain);

#endif /* DJFILTER_H_ */
