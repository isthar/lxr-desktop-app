/*
 * playTarget.c
 *
 * LICHOMAT v0.14: the PLAY knobs as targets; see playTarget.h.
 *
 * Copyright (C) 2026 Tomasz Krzywicki
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * Licensed under the GNU General Public License version 3, with the additional
 * permission and terms in NOTICE.md. See LICENSE and NOTICE.md in the root of
 * the repository.
 */
#include "Soundengine/MIDI/playTarget.h"
#include <math.h>

static const uint16_t play_target[PLAY_TARGETS] = { PAR_FX_VOID, PAR_BED_COLOUR, PAR_BED_SOUND, PAR_FX_DUB };

uint8_t playTarget_id(uint16_t par)
{
	for(uint8_t k = 0; k < PLAY_TARGETS; k++)
		if(play_target[k] == par)
			return (uint8_t)(PLAY_TARGET_FIRST + k);
	return 0;
}

uint16_t playTarget_par(uint16_t id)
{
	return ((id >= PLAY_TARGET_FIRST) && (id < PLAY_TARGET_FIRST + PLAY_TARGETS)) ? play_target[id - PLAY_TARGET_FIRST] : id;
}

/* A knob that is down stays down whatever turns it, so a kit with such an LFO begins dry (modulationNode.c). One that is up
 * is not shut by it: the room would fall silent at each low point and begin again empty */
float playTarget_mod(uint16_t id, uint8_t par, float by)
{
	const float knob = par / 127.f;
	/* LICHOMAT v0.15: from the middle as far as ever, both ways; a knob that is nearer to an end goes there as much less, so a wave
	 * that just reaches the ends from the middle just reaches them from anywhere, and does not stand there */
	const float way = (by < 0.f) ? knob : 1.f - knob, value = knob + by * fminf(2.f * way, 1.f);
	const float least = (playTarget_par(id) == PAR_BED_COLOUR) ? 0.f : 1.5f / 127.f;
	return (value < least) ? least : (value > 1.f) ? 1.f : value;
}
