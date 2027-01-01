/*
 * playTarget.h
 *
 * LICHOMAT v0.14: the PLAY knobs that an LFO, the velocity, a step and MIDI reach: voi, col, snd, dub.
 *
 * Copyright (C) 2026 Tomasz Krzywicki
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * Licensed under the GNU General Public License version 3, with the additional
 * permission and terms in NOTICE.md. See LICENSE and NOTICE.md in the root of
 * the repository.
 */
#ifndef PLAYTARGET_H_
#define PLAYTARGET_H_

#include <stdint.h>
#include "Parameters.h"

/* The knobs' own numbers do not fit the byte that an LFO and a step keep, so they have four right after the sound
 * parameters: 247-250, which fw 1.7 and LICHOMAT up to 0.13 play as nothing. Not one more: in those versions a held
 * step with 251-254 changes the step itself */
#define PLAY_TARGET_FIRST	END_OF_SOUND_PARAMETERS
#define PLAY_TARGETS		4
#define PLAY_TARGET_BIT(id)	((uint8_t)(1u << ((id) - PLAY_TARGET_FIRST)))
#define PLAY_TARGETS_HEARD	0x0du	/* voi, snd, dub: a step's own is heard with the knob at 0 too; its col needs the bed */

/* one of the four, or djf: what an LFO, the velocity or a step does to it, the whole mix has */
static inline uint8_t playTarget_onMix(uint16_t id)
{
	return (id == PAR_DJ_FILTER) || ((id >= PLAY_TARGET_FIRST) && (id < PLAY_TARGET_FIRST + PLAY_TARGETS));
}
/* voi, snd or dub: its bit, 0 for any other */
static inline uint8_t playTarget_heard(uint8_t id)
{
	return (playTarget_onMix(id) && (id != PAR_DJ_FILTER)) ? (PLAY_TARGET_BIT(id) & PLAY_TARGETS_HEARD) : 0;
}
uint8_t playTarget_id(uint16_t par);		/* 247-250 for one of the four knobs, 0 for any other parameter */
uint16_t playTarget_par(uint16_t id);		/* and back; any other id is the parameter itself */
float playTarget_mod(uint16_t id, uint8_t par, float by);	/* what an LFO or the velocity makes of a knob that is up, by: -1..1 */
void playTarget_apply(uint16_t id, uint8_t value);	/* to the sound; the knob stays where it is (ParameterArray.c) */

#endif /* PLAYTARGET_H_ */
