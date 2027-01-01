/*
 * perfHome.h
 *
 * LICHOMAT v0.11: the way back from the PLAY screen's knobs to their defaults, at once or as a
 * glide that arrives on a bar line. v0.14: the BAR keys of the PLAY page, both ways: home, and back to
 * what stood before. Neither touches the groove: the pattern plays as it is written.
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
 * BAR<. Something is heard of the PLAY knobs, or of the steps' own voi, snd and dub: all of them to their defaults at
 * once, these steps silent, the effects' tails cut, the freeze off, no way into the other kit. Nothing is: the setting
 * that last stood for a bar is back at once, and the steps, whatever it was that the key took home */
void perfHome_now(void);
/** BAR>. The same slowly: the knobs arrive on the first line of a 4-bar phrase at least two bars away (stopped: in
 * two seconds); a bass that the filter held back comes there. Called again on the way it arrives on the next
 * bar line. A knob turned meanwhile, the way into the other kit too, stays in the hand */
void perfHome_glide(void);
/** a hand turns the knob of par, whatever it is, and whether or not it can go further */
void perfHome_touch(uint16_t par);
/** moves the knobs; every main loop */
void perfHome_tick(void);
uint8_t perfHome_moving(void);
/** the bars to the line on which the knobs arrive, the one that plays included; 0: no line to count to */
uint8_t perfHome_bars(void);
/** something is heard of them, or the freeze is on: BAR< has something to take home */
uint8_t perfHome_away(void);
/** at each master boundary, from the sequencer: its 16th. fresh: another pattern begins with it, whose steps are heard.
 * 1: the knobs arrive at home with it: what the steps of the pattern before still have in the sound goes now */
uint8_t perfHome_boundary(uint32_t absStep, uint8_t fresh);

#endif /* PERFHOME_H_ */
