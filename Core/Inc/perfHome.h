/*
 * perfHome.h
 *
 * LICHOMAT v0.11: the way back from the PLAY screen's knobs to their defaults, at once or as a
 * morph that arrives on a bar line. v0.13: each says on the display what it does (menu_say()).
 * v0.14: neither touches the groove: the pattern plays as it is written.
 *
 * Copyright (C) 2026 Tomasz Krzywicki
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * Licensed under the GNU General Public License version 3, with the additional
 * permission and terms in NOTICE.md. See LICENSE and NOTICE.md in the root of
 * the repository.
 */
#ifndef PERFHOME_H_
#define PERFHOME_H_

#include <stdint.h>

/** all from the main loop but perfHome_boundary().
 * At once: every PLAY knob to its default, the effects' tails cut, the freeze off */
void perfHome_now(void);
/** the knobs glide home and arrive on the first line of a 4-bar phrase at least two bars away (stopped: in
 * two seconds); a bass that the filter held back comes there. Called again on the way it arrives on the next
 * bar line. A knob turned meanwhile stays in the hand */
void perfHome_morph(void);
/** moves the knobs; every main loop */
void perfHome_tick(void);
uint8_t perfHome_moving(void);
/** LICHOMAT v0.13: a knob is away from home or the freeze is on: there is something to bring back */
uint8_t perfHome_away(void);
/** at each master boundary, from the sequencer: its 16th */
void perfHome_boundary(uint32_t absStep);

#endif /* PERFHOME_H_ */
