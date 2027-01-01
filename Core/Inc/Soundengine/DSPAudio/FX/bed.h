/*
 * bed.h
 *
 * LICHOMAT v0.14: the bed: what lies under the groove. The void (perfFx.h) is its room; this is the room's
 * colour, its movement, and what else lives in it.
 *
 *  colour    how far the room is open: its floor stands, and over it a top comes and goes; which sounds are in it; and
 *            how bright the echo is
 *  movement  how far the room opens and closes by itself over the bars, never the same way twice
 *  sounds    four strings, tuned to the kit's kick, that swell and go in the room, far under the groove: a hum, a
 *            wash into the line, far tones, steel. Each kit has its own, and they come back every sixteen bars
 *  gate      how the beat cuts it: from a pump on the beat to the off-beat alone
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

typedef enum { BED_COLOUR, BED_MOVE, BED_SOUND, BED_GATE, BED_KNOBS } bed_knob_t;
#define BED_COLOUR_HOME 64

/** what the strings can be */
typedef enum { BED_HUM, BED_WASH, BED_CALL, BED_STEEL, BED_KINDS } bed_kind_t;

/** n samples at half the rate of what the room is to hear of the groove, within +-1, smeared in place */
void bed_smear(float *x, uint32_t n);
/** and what is still in it is gone */
void bed_smearClear(void);

/** a knob, 0..127 (main loop); the colour is the room's own at BED_COLOUR_HOME, the others do nothing at 0 */
void bed_set(bed_knob_t knob, uint8_t value);

/** where the colour stands, 0 dark to 1 bright, its home the exact middle: the echo goes with it */
float bed_colour(void);

/** whether the strings need the room in this block */
uint8_t bed_sounding(void);

/** the strings are gone at once */
void bed_cut(void);

/** where the sounds' knob has got to, 0..1 */
float bed_soundKnob(void);

/** LICHOMAT v0.15: 1: the bed stays over a change of kit or pattern, and its sounds are as loud as they were before it */
void bed_keep(uint8_t stays);

/** the room is closed: when it opens again, the kick was never away */
void bed_forget(void);
/** the sequencer begins anew, and the phrases count from there, though the room may be closed */
void bed_started(void);

/** a block of the strings, n samples at half the rate, into out at the level they are to have in the mix.
 * send: the groove above the bass, which strikes them and sets how loud they are; note: the kick's pitch in Hz;
 * kit: which one is loaded; running: the sequencer plays; side: if it is wanted, what the left has more of them than out, and the right less */
void bed_play(const float *send, float note, uint8_t kit, uint8_t running, float *out, float *side, uint32_t n);

/** what the colour and the movement make of the room, looked at once in BED_LOOK blocks. Its floor, what lies under
 * BED_SPLIT, stands; over it lies the top, up to its corner, and over that the air */
#define BED_SPLIT 260.f			/* Hz */
#define BED_LOOK 8u
typedef struct
{
	float floor, top, air;		/**< their gains */
	float lowL, lowR;		/**< the top's corner, left and right, Hz */
	float soft;			/**< the corner of the floor's second pole, Hz, 0: it has none */
	float rise;			/**< the power the tide and the bright end add, 1 or more */
	float open;			/**< how far it has come up since the kick went: 1 from four bars on */
} bed_way_t;
/** bars: the time since the last look; without: how many bars there was no kick; off: a hand has taken it away, so
 * there is none to wait for; at: the bar the sequencer is in, counted from its start; groove: how much of the room is
 * the groove's, 0 when the sounds are alone in it */
const bed_way_t *bed_look(float bars, float without, uint8_t off, float at, float groove);

/** the chord: n samples of the room at half the rate, every other one of l and of r, and in them, in place, what rings in
 * the key of the kick, whose pitch is note in Hz; the level of each of its lines and of each part of the room goes its own
 * way. While the note is 0 the key stays, and the first one after that is the key at once; under 0 it is the pitch that
 * is to come, and the chord goes there. part: how much of the room is the bed's, 0..1: the kit's own reverb has no chord */
void bed_chord(float *l, float *r, float note, float part, uint32_t n);
/** and it begins anew */
void bed_chordClear(void);

/** what the beat makes of the room's floor, of its top and of the sounds in it, in decibels, a block at a time: how far
 * down each is now, and what each gets back for it on the whole; and how much of the sounds comes past the room.
 * tick: the sequencer's position, 96 a sixteenth */
typedef struct { float down[3], back[3], past; } bed_gate_t;
void bed_gate(double tick, uint8_t running, bed_gate_t *p);

#endif /* BED_H_ */
