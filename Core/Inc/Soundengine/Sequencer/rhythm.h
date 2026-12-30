/*
 * rhythm.h
 *
 * LICHOMAT v0.11: a track's rhythm in three moves: a clave from the list, a length, or hits spread
 * evenly over the length. Plain C: the track page's state of a track is the caller's.
 *
 * Copyright (C) 2026 Tomasz Krzywicki
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * Licensed under the GNU General Public License version 3, with the additional
 * permission and terms in NOTICE.md. See LICENSE and NOTICE.md in the root of
 * the repository.
 */
#ifndef RHYTHM_H_
#define RHYTHM_H_

#include <stdint.h>

/* 0 is none; the names are claveNames in MenuText.h, in this order */
enum
{
	RHYTHM_NONE,
	RHYTHM_FOUR, RHYTHM_OFFBEAT, RHYTHM_BACKBEAT, RHYTHM_OFF16, RHYTHM_GALLOP, RHYTHM_ROLLING, RHYTHM_THREE,
	RHYTHM_TRESILLO, RHYTHM_CINQUILLO, RHYTHM_SON32, RHYTHM_SON23, RHYTHM_RUMBA32, RHYTHM_RUMBA23,
	RHYTHM_BOSSA, RHYTHM_SHIKO, RHYTHM_SOUKOUS, RHYTHM_GAHU, RHYTHM_SAMBA, RHYTHM_DEMBOW, RHYTHM_HARD,
	RHYTHM_COUNT
};

#define RHYTHM_MAX_LEN 64u

/** the clave over 64 16ths, bit 0 the first; 0 if id is none or past the list */
uint64_t rhythm_clave(uint8_t id);
/** hits spread as evenly as they go over len 16ths, the first on the one */
uint64_t rhythm_spread(uint8_t hits, uint8_t len);
/** the clave a track of len 16ths plays, RHYTHM_NONE if it plays something else */
uint8_t rhythm_find(uint64_t steps, uint8_t len);
/** how many of the first len 16ths play */
uint8_t rhythm_hits(uint64_t steps, uint8_t len);

/* what a track's rhythm is made of */
enum { RHYTHM_OWN, RHYTHM_CLAVE, RHYTHM_SPREAD };

/** a track on the rhythm page. All 0: not looked at yet */
typedef struct
{
	uint64_t own;		/**< what it played before the page changed it: clave 0 brings it back */
	uint64_t steps;		/**< what it plays */
	uint8_t pattern, len;
	uint8_t kind;		/**< RHYTHM_OWN.. */
	uint8_t clave, hits, rot;	/**< as the page shows them; rot in 16ths */
} RhythmTrack;

/** what the track plays now. If the page did not write these steps, they are the track's own rhythm from
 * here on, and the answer is 1. r->len 0: forget what was there */
uint8_t rhythm_look(RhythmTrack *r, uint8_t pattern, uint64_t steps, uint8_t len);
/** a knob of the page: r->steps and r->len are what the track plays then. A clave leaves the length
 * alone and the length only cuts it; hits take the clave out, and the length spreads them again. An
 * own rhythm keeps its steps at any length and has no rotation */
void rhythm_setClave(RhythmTrack *r, uint8_t clave);
void rhythm_setLen(RhythmTrack *r, uint8_t len);
void rhythm_setHits(RhythmTrack *r, uint8_t hits);
void rhythm_setRot(RhythmTrack *r, uint8_t rot);

#endif /* RHYTHM_H_ */
