/*
 * CcNr2Text.h
 *
 * Created: 16.02.2013 13:57:05
 *  Author: Julian
 *
 * Copyright (C) 2012-2026 Erica Synths
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * This file is part of the LXR firmware. It is licensed under the GNU General
 * Public License version 3, with the additional permission and terms in
 * NOTICE.md. See LICENSE and NOTICE.md in the root of the repository.
 */ 


#ifndef CCNR2TEXT_H_
#define CCNR2TEXT_H_

#include "menu.h"

//typedef struct Cc2NameStruct
//{
//	uint8_t voiceNr; // 1-6 => 0x6 = 0b110
//	uint8_t nameIdx;//
//} Cc2Name;

// initialize the above array
void paramToModTargetInit();

// return the total number of mod targets that exist (all voices)
uint8_t getNumModTargets();

// returns 1 based index or 0 for invalid
uint8_t voiceFromModTargValue(uint8_t val);

// returns an index into modTargets based on a 0 based voice # and an index into modtarget gaps array
uint8_t getModTargetIdxFromGapIdx(uint8_t v, uint8_t gapidx);

// return an index into mod target gap array given an index into modTargets
uint8_t getModTargetGapIndex(uint8_t modTargetIdx);

// LICHOMAT v0.14: modTargets[] goes on after the voices' own with the PLAY knobs, for every voice
#define MOD_TARGET_PLAY 229
// what a turn (way < 0: down) that came to value stands on in voice's list (0-5): off, its own, the PLAY knobs
uint8_t modTarget_limit(uint8_t voice, uint8_t value, int16_t way);
// the target of an LFO that goes over to another voice: the same of that voice; a PLAY knob is nobody's
uint8_t modTarget_onVoice(uint8_t target, uint8_t voice, uint8_t gapidx);

#endif /* CCNR2TEXT_H_ */
