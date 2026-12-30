/*
 * rhythm.c
 *
 * LICHOMAT v0.11: claves and even spreads for a track; see rhythm.h.
 *
 * Copyright (C) 2026 Tomasz Krzywicki
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * Licensed under the GNU General Public License version 3, with the additional
 * permission and terms in NOTICE.md. See LICENSE and NOTICE.md in the root of
 * the repository.
 */
#include "Soundengine/Sequencer/rhythm.h"

/* one bar each, the first 16th on the left */
#define BAR(a, b, c, d, e, f, g, h, i, j, k, l, m, n, o_, p) \
	(a | b << 1 | c << 2 | d << 3 | e << 4 | f << 5 | g << 6 | h << 7 | i << 8 | j << 9 | k << 10 | l << 11 \
	| m << 12 | n << 13 | o_ << 14 | p << 15)
enum { o, X };
static const uint16_t rhythm_bar[RHYTHM_COUNT] = {
	BAR(o,o,o,o, o,o,o,o, o,o,o,o, o,o,o,o),
	BAR(X,o,o,o, X,o,o,o, X,o,o,o, X,o,o,o),	/* four on the floor */
	BAR(o,o,X,o, o,o,X,o, o,o,X,o, o,o,X,o),	/* the offbeat */
	BAR(o,o,o,o, X,o,o,o, o,o,o,o, X,o,o,o),	/* the backbeat */
	BAR(o,X,o,X, o,X,o,X, o,X,o,X, o,X,o,X),	/* the 16ths between the 8ths */
	BAR(o,o,X,X, o,o,X,X, o,o,X,X, o,o,X,X),	/* gallop */
	BAR(o,X,X,X, o,X,X,X, o,X,X,X, o,X,X,X),	/* the rolling bass under a kick */
	BAR(X,o,o,X, o,o,X,o, o,X,o,o, X,o,o,X),	/* three over four */
	BAR(X,o,o,X, o,o,X,o, X,o,o,X, o,o,X,o),	/* tresillo */
	BAR(X,o,X,X, o,X,X,o, X,o,X,X, o,X,X,o),	/* cinquillo */
	BAR(X,o,o,X, o,o,X,o, o,o,X,o, X,o,o,o),	/* son clave, 3-2 */
	BAR(o,o,X,o, X,o,o,o, X,o,o,X, o,o,X,o),	/* and 2-3 */
	BAR(X,o,o,X, o,o,o,X, o,o,X,o, X,o,o,o),	/* rumba clave, 3-2 */
	BAR(o,o,X,o, X,o,o,o, X,o,o,X, o,o,o,X),	/* and 2-3 */
	BAR(X,o,o,X, o,o,X,o, o,o,X,o, o,X,o,o),	/* bossa nova */
	BAR(X,o,o,o, X,o,X,o, o,o,X,o, X,o,o,o),	/* shiko */
	BAR(X,o,o,X, o,o,X,o, o,o,X,X, o,o,o,o),	/* soukous */
	BAR(X,o,o,X, o,o,X,o, o,o,X,o, o,o,X,o),	/* gahu */
	BAR(X,o,X,o, X,o,X,X, o,X,o,X, o,X,X,o),	/* samba */
	BAR(o,o,o,X, o,o,X,o, o,o,o,X, o,o,X,o),	/* the dembow's snare */
	BAR(o,o,X,o, o,X,o,X, o,o,X,o, o,X,o,o),	/* a hard groove tom: across the beat, never on it */
};

static uint64_t rhythm_mask(uint8_t len)
{
	return (len >= RHYTHM_MAX_LEN) ? ~(uint64_t)0 : (((uint64_t)1 << len) - 1u);
}

uint64_t rhythm_clave(uint8_t id)
{
	return (id < RHYTHM_COUNT) ? rhythm_bar[id] * 0x0001000100010001ull : 0;
}

uint64_t rhythm_spread(uint8_t hits, uint8_t len)
{
	if(len == 0)
		return 0;
	if(len > RHYTHM_MAX_LEN)
		len = RHYTHM_MAX_LEN;
	if(hits > len)
		hits = len;
	uint64_t steps = 0;
	for(uint8_t s = 0; s < len; s++)
		if(((uint32_t)s * hits) % len < hits)
			steps |= (uint64_t)1 << s;
	return steps;
}

uint8_t rhythm_find(uint64_t steps, uint8_t len)
{
	const uint64_t mask = rhythm_mask(len);
	/* under a bar several claves start the same way: then the steps past the length tell */
	for(uint8_t pass = 0; pass < 2; pass++)
		for(uint8_t id = 1; id < RHYTHM_COUNT; id++)
		{
			const uint64_t c = rhythm_clave(id);
			if((pass == 0) ? (steps == c) : (((steps ^ c) & mask) == 0 && (c & mask) != 0 && len >= 16u))
				return id;
		}
	return RHYTHM_NONE;
}

uint8_t rhythm_hits(uint64_t steps, uint8_t len)
{
	uint8_t n = 0;
	for(steps &= rhythm_mask(len); steps != 0; steps &= steps - 1u)
		n++;
	return n;
}

/* len 16ths, later by rot */
static uint64_t rhythm_turn(uint64_t steps, uint8_t len, uint8_t rot)
{
	rot %= len;
	return (rot == 0) ? steps : (((steps << rot) | (steps >> (len - rot))) & rhythm_mask(len));
}

/* what the track plays, by name. It may be rebuilt from the name only where nothing else is lost: steps
 * past the length that are neither empty nor the clave's are the user's */
static void rhythm_name(RhythmTrack *r)
{
	const uint64_t past = ~rhythm_mask(r->len);
	r->clave = rhythm_find(r->steps, r->len);
	r->hits = rhythm_hits(r->steps, r->len);
	r->rot = 0;
	r->kind = (r->clave != RHYTHM_NONE && ((r->steps & past) == 0 || ((r->steps ^ rhythm_clave(r->clave)) & past) == 0))
			? RHYTHM_CLAVE : RHYTHM_OWN;
}

static void rhythm_make(RhythmTrack *r)
{
	if(r->kind == RHYTHM_CLAVE)
	{
		const uint64_t bar = rhythm_turn(rhythm_clave(r->clave) & 0xFFFFu, 16, r->rot);
		r->steps = bar * 0x0001000100010001ull;
	}
	else if(r->kind == RHYTHM_SPREAD)
		r->steps = rhythm_turn(rhythm_spread(r->hits, r->len), r->len, r->rot);
	if(r->kind != RHYTHM_SPREAD)
		r->hits = rhythm_hits(r->steps, r->len);
}

uint8_t rhythm_look(RhythmTrack *r, uint8_t pattern, uint64_t steps, uint8_t len)
{
	if(r->pattern == pattern && r->steps == steps && r->len != 0)
	{
		if(r->len != len)
		{	/* the length was set elsewhere: the rhythm is still what the page made */
			r->len = len;
			r->hits = rhythm_hits(steps, len);
			if(r->kind == RHYTHM_OWN && r->clave != RHYTHM_NONE)
				r->clave = rhythm_find(steps, len);
		}
		return 0;
	}
	r->pattern = pattern;
	r->own = r->steps = steps;
	r->len = len;
	rhythm_name(r);
	return 1;
}

void rhythm_setClave(RhythmTrack *r, uint8_t clave)
{
	if(clave == RHYTHM_NONE || clave >= RHYTHM_COUNT)
	{
		r->steps = r->own;		/* as it was, even if it is a clave itself */
		r->kind = RHYTHM_OWN;
		r->clave = RHYTHM_NONE;
		r->rot = 0;
		rhythm_make(r);
		return;
	}
	r->kind = RHYTHM_CLAVE;
	r->clave = clave;
	r->rot = 0;
	rhythm_make(r);
}

void rhythm_setLen(RhythmTrack *r, uint8_t len)
{
	r->len = (len == 0) ? 1 : (len > RHYTHM_MAX_LEN) ? RHYTHM_MAX_LEN : len;
	rhythm_make(r);
	if(r->kind == RHYTHM_OWN && r->clave != RHYTHM_NONE)
		r->clave = rhythm_find(r->steps, r->len);
}

void rhythm_setHits(RhythmTrack *r, uint8_t hits)
{
	if(r->kind != RHYTHM_SPREAD)
		r->rot = 0;
	r->kind = RHYTHM_SPREAD;
	r->clave = RHYTHM_NONE;
	r->hits = (hits > r->len) ? r->len : hits;
	rhythm_make(r);
}

void rhythm_setRot(RhythmTrack *r, uint8_t rot)
{
	if(r->kind == RHYTHM_OWN)
		return;
	r->rot = rot;
	rhythm_make(r);
}
