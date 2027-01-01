/*
 * DjFilter.c
 *
 * The LICHOMAT v0.4 DJ filter on the four output channels (output 1 L/R, output 2
 * L/R), after the FX bus (plan D39). The math is in djfilter.h.
 *
 * Copyright (C) 2026 Tomasz Krzywicki
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * Licensed under the GNU General Public License version 3, with the additional
 * permission and terms in NOTICE.md. See LICENSE and NOTICE.md in the root of
 * the repository.
 */
#include "Soundengine/DSPAudio/FX/djfilter.h"
#include "Soundengine/config.h"	/* REAL_FS */
#include "stm32f7xx_hal.h"	/* __SSAT */
#include <stddef.h>

#define DJF_IN_SCALE (1.f / 32768.f)
#define DJF_OUT_SCALE 32768.f

/* the requested position and resonance, and those of djf_c; 64 is flat */
static uint8_t djf_pos = 64, djf_reso = 0;
static float djf_coefPos = 64.f;
static uint8_t djf_coefReso = 0;
static DjSvfCoef djf_c = { 0.f, 0.f, 0.f, 2.f, 1.f, DJF_FLAT };
/* output 1 L, output 1 R, output 2 L, output 2 R */
static DjSvfState djf_s[4];

void djFilter_set(uint8_t pos, uint8_t reso)
{
	djf_pos = (pos > 127) ? 127 : pos;
	djf_reso = (reso > 127) ? 127 : reso;
}

/* LICHOMAT v0.11: the further from flat, the harder the mix is pushed into the filter */
static inline float djf_push(float x, float drive, float back)
{
	const float a = x * drive;
	return (fabsf(a) < 3.f) ? back * a * (27.f + a * a) / (27.f + 9.f * a * a) : ((a > 0.f) ? back : -back);
}

static inline int16_t djf_out(float y)
{
	/* LICHOMAT v0.11: the resonance bends into full scale instead of clipping there */
	const float a = fabsf(y);
	if(a > 0.8f)
	{
		const float o = (a - 0.8f) * 5.f, b = 0.8f + 0.2f * o / (1.f + o);
		y = (y < 0.f) ? -b : b;
	}
	return (int16_t)__SSAT((int32_t)(y * DJF_OUT_SCALE), 16);
}

/* the filter over one block; fade 0: filtered only, 1: from dry to filtered, 2: from
 * filtered to dry, with the weight (i + 1)/frames; LICHOMAT v0.14: 3: from old's coefficients to
 * c's: an LFO goes a long way in a block, and clicked. No set of them lets the state grow, so none
 * on the straight line between two does */
static void djf_run(int16_t *out1, int16_t *out2, uint32_t frames, const DjSvfCoef *c, uint8_t fade, const DjSvfCoef *old)
{
	int16_t *const ch[4] = { &out1[0], &out1[1], &out2[0], &out2[1] };
	const float step = 1.f / (float)frames;
	const float drive = c->drive, back = (0.8f + 0.4f * drive) / drive;	/* unity next to flat */
	for(uint8_t k = 0; k < 4; k++)
	{
		int16_t *p = ch[k];
		DjSvfState *s = &djf_s[k];
		/* LICHOMAT v0.11: an output that carries nothing costs nothing */
		if((fabsf(s->ic1) < 1e-5f) && (fabsf(s->ic2) < 1e-5f))
		{
			int32_t any = 0;
			for(uint32_t i = 0; i < frames; i++)
				any |= p[2 * i];
			if(any == 0)
			{
				s->ic1 = s->ic2 = 0.f;
				continue;
			}
		}
		if(fade == 3)
		{
			DjSvfCoef m = *old;
			float g = (0.8f + 0.4f * m.drive) / m.drive;
			const float d1 = (c->a1 - m.a1) * step, d2 = (c->a2 - m.a2) * step, d3 = (c->a3 - m.a3) * step;
			const float dk = (c->k - m.k) * step, dd = (drive - m.drive) * step, dg = (back - g) * step;
			for(uint32_t i = 0; i < frames; i++)
			{
				m.a1 += d1; m.a2 += d2; m.a3 += d3; m.k += dk; m.drive += dd; g += dg;
				p[2 * i] = djf_out(djf_tick(s, &m, djf_push((float)p[2 * i] * DJF_IN_SCALE, m.drive, g)));
			}
		}
		else if(fade == 0)
		{
			for(uint32_t i = 0; i < frames; i++)
			{
				p[2 * i] = djf_out(djf_tick(s, c, djf_push((float)p[2 * i] * DJF_IN_SCALE, drive, back)));
			}
		}
		else
		{
			for(uint32_t i = 0; i < frames; i++)
			{
				const float x = (float)p[2 * i] * DJF_IN_SCALE;
				const float y = djf_tick(s, c, djf_push(x, drive, back));
				const float w = (float)(i + 1) * step;
				p[2 * i] = djf_out((fade == 1) ? (x + w * (y - x)) : (y + w * (x - y)));
			}
		}
	}
}

uint8_t djFilter_on(void) { return djf_c.mode != DJF_FLAT; }

void djFilter_process(int16_t *out1, int16_t *out2, uint32_t frames)
{
	const DjSvfCoef old = djf_c;
	/* LICHOMAT v0.11: a knob's step glides in about 30 ms; flat, a side change and a jump are at once */
	float to = (float)djf_pos;
	const float way = to - djf_coefPos;
	const uint8_t near = (fabsf(way) <= 12.f) && ((to - 64.f) * (djf_coefPos - 64.f) > 0.f) && (djf_c.mode != DJF_FLAT);
	if(near && (fabsf(way) > 0.05f) && ((djf_pos < 62) || (djf_pos > 66)))
		to = djf_coefPos + 0.07f * way;
	if((to != djf_coefPos) || (djf_reso != djf_coefReso))
	{
		djf_coef(&djf_c, to, djf_reso, REAL_FS);
		djf_coefPos = to;
		djf_coefReso = djf_reso;
	}
	if(old.mode == DJF_FLAT)
	{
		if(djf_c.mode == DJF_FLAT)
			return;	/* flat: not computed, bit for bit */
		/* entering the filter: from its rest state, crossfaded in from the dry signal */
		for(uint8_t k = 0; k < 4; k++)
			djf_s[k].ic1 = djf_s[k].ic2 = 0.f;
		djf_run(out1, out2, frames, &djf_c, 1, NULL);
	}
	else if(djf_c.mode == DJF_FLAT)
	{
		/* leaving it: the last coefficients, crossfaded out to the dry signal */
		djf_run(out1, out2, frames, &old, 2, NULL);
	}
	else if(djf_c.mode != old.mode)
	{
		/* from one side straight to the other (a p-lock, a CC jump, a square LFO): the output
		 * formula changes, which stepped by up to the signal itself. As the knob does, through
		 * the flat centre: out to the dry signal here, and the new side comes in from flat in
		 * the next block, from its rest state. Two blocks of one filter each, as entering and
		 * leaving cost, not two filters in one block. djf_coefPos 64 makes the next block
		 * compute the new side again, unless the knob is flat by then. */
		djf_run(out1, out2, frames, &old, 2, NULL);
		djf_c.mode = DJF_FLAT;
		djf_coefPos = 64.f;
	}
	else
	{
		djf_run(out1, out2, frames, &djf_c, (djf_c.a1 != old.a1) ? 3 : 0, &old);
	}
}
