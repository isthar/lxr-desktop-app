/*
 * bed.h
 *
 * LICHOMAT v0.14: the bed: what lies under the groove. The void (perfFx.h) is its room; this is the room's
 * colour, its movement, and what else lives in it.
 *
 *  colour    from a cellar that rumbles with the kick, over the room as it is, to nothing but air
 *  movement  how far and how fast the room opens and closes by itself, never the same way twice
 *  sounds    four strings, tuned to the kit's kick, that swell and go in the room only, far under the groove
 *  kind      what they are: a hum, wind, far calls, steel, steam; the knob goes from one to the next string
 *            by string
 *
 * None of it has memory of its own: the strings, and the allpasses that smear the groove on its way into the
 * room, live in the rings of the reverb's input allpasses, in the parts it never reads.
 *
 * Copyright (C) 2026 Tomasz Krzywicki
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * Licensed under the GNU General Public License version 3, with the additional
 * permission and terms in NOTICE.md. See LICENSE and NOTICE.md in the root of
 * the repository.
 */
#ifndef BED_H_
#define BED_H_

#include <stdint.h>

typedef enum { BED_COLOUR, BED_MOVE, BED_SOUND, BED_KIND, BED_KNOBS } bed_knob_t;
#define BED_COLOUR_HOME 64

/** what the strings are, in the order of the knob */
typedef enum { BED_HUM, BED_WIND, BED_CALL, BED_STEEL, BED_STEAM, BED_KINDS } bed_kind_t;

/** n samples at half the rate of what the room is to hear of the groove, within +-1, smeared in place */
void bed_smear(float *x, uint32_t n);
/** and what is still in it is gone */
void bed_smearClear(void);

/** a knob, 0..127 (main loop); the colour is the room's own at BED_COLOUR_HOME, the others do nothing at 0 */
void bed_set(bed_knob_t knob, uint8_t value);
/** the kind most of the strings are at a value of its knob */
bed_kind_t bed_kindAt(uint8_t value);

/** whether the strings need the room in this block */
uint8_t bed_sounding(void);

/** the strings are gone at once */
void bed_cut(void);

/** a block of the strings, n samples at half the rate, into out at the level they are to have in the mix.
 * send: the groove above the bass, which strikes them and sets how loud they are; note: the kick's pitch in Hz;
 * running: the sequencer plays */
void bed_play(const float *send, float note, uint8_t running, float *out, uint32_t n);

/** what the colour and the movement make of the room, looked at once in some blocks */
typedef struct
{
	float lowL, lowR;		/**< the corners of its low-pass, left and right, Hz */
	float high;			/**< and of its low cut, Hz */
	float send;			/**< the low cut of what goes into it, Hz */
	float gain;
} bed_way_t;
/** bars: the time since the last look; without: how many bars there was no kick */
const bed_way_t *bed_look(float bars, float without);

#endif /* BED_H_ */
