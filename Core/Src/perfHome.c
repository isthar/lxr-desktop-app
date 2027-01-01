/*
 * perfHome.c
 *
 * LICHOMAT v0.11: the way back from the PLAY screen's knobs to their defaults, v0.14: and from there to what
 * stood before; see perfHome.h.
 *
 * Copyright (C) 2026 Tomasz Krzywicki
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * Licensed under the GNU General Public License version 3, with the additional
 * permission and terms in NOTICE.md. See LICENSE and NOTICE.md in the root of
 * the repository.
 */
#include "perfHome.h"
#include "Parameters.h"
#include "buttonHandler.h"
#include "menu/menu.h"
#include "Soundengine/globals.h"	/* systick_ticks */
#include "Soundengine/DSPAudio/FX/atmo.h"
#include "Soundengine/DSPAudio/FX/bed.h"
#include "Soundengine/DSPAudio/FX/perfFx.h"
#include "Soundengine/MIDI/MidiParser.h"
#include "Soundengine/MIDI/playTarget.h"
#include "Soundengine/Sequencer/seq_core.h"
#include "Soundengine/Sequencer/sequencer.h"

#define BAR 16u
#define PHRASE 64u
#define TICKS_A_MS 4u			/* systick_ticks run at 4 kHz */
#define STOPPED (2000u * TICKS_A_MS)	/* the glide's time without a sequencer */
#define REPAINT (60u * TICKS_A_MS)
#define FLAT 64			/* the DJ filter's middle */
#define HP_WAIT 90		/* its high-pass at 150 Hz: the bass comes back on the one, not before */

/* where each knob goes, and the part of the way in which it moves, in 1/16: the dirt and the echo go first, then the
 * bed sinks, and the filter opens all along. The way back is the same film from its end: the bed comes first */
static const struct { uint16_t par; uint8_t home, from, to; } ph_knob[] = {
	{ PAR_FX_DIRT, 0, 0, 8 }, { PAR_FX_DUB, 0, 0, 8 }, { PAR_BED_MOVE, 0, 0, 12 }, { PAR_BED_GATE, 0, 0, 12 },
	{ PAR_BED_SOUND, 0, 0, 14 }, { PAR_FX_VOID, 0, 2, 16 }, { PAR_BED_COLOUR, BED_COLOUR_HOME, 0, 16 },
	{ PAR_DJ_FILTER, FLAT, 0, 16 },
};
#define KNOBS (sizeof ph_knob / sizeof ph_knob[0])
#define FILTER (KNOBS - 1u)		/* the last */

enum { STANDS, HOMEWARD, BACK };

static struct
{
	volatile uint8_t moving;	/* STANDS, or on which way the knobs are */
	volatile uint8_t arrived;	/* the sequencer reached the line: the main loop's turn, */
	volatile uint8_t fresh;		/* and another pattern began there */
	uint8_t bars;			/* v0.13: the bars to the line that the display shows, 0: none */
	uint8_t start[KNOBS], last[KNOBS];
	uint8_t kept[KNOBS];		/* v0.14: the setting to come back to, its filter always open: one that was shut for a break would
					 * take the hats out of the groove. From power-up a quiet bed, so that the key always has one */
	uint8_t goal[KNOBS];		/* where each knob goes now */
	volatile uint16_t hand;		/* a bit per knob the hand has taken over, */
	uint8_t morphHand;		/* and the way into the other kit */
	volatile uint32_t to;		/* the line's 16th; stopped: 0 */
	float from;			/* the 16th and the part of it at which the glide began */
	uint32_t startAt, paintAt;
	uint32_t upAt, stillAt;		/* v0.14: since when something is up, and no knob has moved */
	volatile uint32_t step, stepAt;	/* the 16th that plays and its start, from the sequencer */
} ph = { .kept = { 0, 0, 40, 0, 28, 64, BED_COLOUR_HOME, FLAT } };

/* a knob's own value; the display may show a held step's instead */
static uint8_t *ph_pot(uint8_t k) { return buttonHandler_pot(ph_knob[k].par); }

static void ph_set(uint8_t k, uint8_t v, uint8_t always)
{
	const uint16_t par = ph_knob[k].par;
	uint8_t *const pot = ph_pot(k);
	ph.last[k] = v;
	if(!always && (*pot == v))
		return;
	*pot = v;
	if(par == PAR_DJ_FILTER)
	{
		atmo_setParam(par, v / 127.f);
		midiParser_originalCcValues[par] = v;	/* v0.14: a step's own djf goes back to it too */
	}
	else
		menu_parseGlobalParam(par, v);
}

/* v0.14: a step's own voi, snd or dub is heard with the knob at 0 too. The way home silences them, and a hand that
 * takes such a knob, or the way back, lets them be heard again; so do START and another pattern (sequencer.c) */
static uint8_t ph_stepsOf(uint8_t k)
{
	return playTarget_heard(playTarget_id(ph_knob[k].par));
}

static void ph_touched(uint8_t k)
{
	if(ph_stepsOf(k))
		seq_silenceMixSteps(ph_stepsOf(k), 0);
	if(ph.moving)
		ph.hand |= (uint16_t)(1u << k);
}

/* every knob but those in the hand is where it goes. Home at once cuts the tails too; at the end of a glide they have
 * gone, and what still rings of the room may. At once counts for a step's value too, which the knob does not show */
static void ph_land(uint8_t way, uint16_t hand, uint8_t atOnce)
{
	uint8_t steps = 0;
	for(uint8_t k = 0; k < KNOBS; k++)
		if(!(hand & (1u << k)))
			steps |= ph_stepsOf(k);
	seq_silenceMixSteps(steps, (way == HOMEWARD) && (atOnce || !ph.fresh));
	ph.fresh = 0;
	for(uint8_t k = 0; k < KNOBS; k++)
		if(!(hand & (1u << k)))
			ph_set(k, ph.goal[k], atOnce);
	if(way == HOMEWARD)
	{
		if(atOnce && (hand == 0))
			perfFx_drop();
		if(activeParameters[PAR_REV_FREEZE])
			atmo_toggleFreeze();
		if(activeParameters[PAR_MORPH] && !(ph.moving && ph.morphHand))
		{	/* the way into the other kit: every kit that is loaded goes that far into it, and the two screens do not show it */
			activeParameters[PAR_MORPH] = 0;
			menu_parseGlobalParam(PAR_MORPH, 0);
		}
		ph.upAt = systick_ticks;	/* what is up from here on is new */
	}
	ph.moving = STANDS;
	ph.bars = 0;
	menu_repaintAll();
}

static uint32_t ph_barTime(void)
{
	const float bpm = seqc_currentBpm();
	return (uint32_t)(240000.f * TICKS_A_MS / ((bpm > 20.f) ? bpm : 120.f));
}

static void ph_keep(void)
{
	for(uint8_t k = 0; k < FILTER; k++)
		ph.kept[k] = *ph_pot(k);
}

/* nothing is up: what a hand has set of the bed meanwhile, its colour, its movement, its gate. The others are at home */
static void ph_keepBed(void)
{
	for(uint8_t k = 0; k < FILTER; k++)
		if(*ph_pot(k) != ph_knob[k].home)
			ph.kept[k] = *ph_pot(k);
}

/* what makes a setting: the bed, the echo, the dirt; the filter and the freeze do not */
static uint8_t ph_up(void)
{
	return *buttonHandler_pot(PAR_FX_VOID) || *buttonHandler_pot(PAR_BED_SOUND) || *buttonHandler_pot(PAR_FX_DUB)
		|| *buttonHandler_pot(PAR_FX_DIRT);
}

/* the bed's colour, movement and gate are nothing without it: they may be set before it is up */
static uint8_t ph_away(void)
{
	return ph_up() || (*buttonHandler_pot(PAR_DJ_FILTER) != FLAT) || activeParameters[PAR_REV_FREEZE] || activeParameters[PAR_MORPH]
		|| (seq_mixSteps() == 1);
}

/* v0.14: a setting that stands for a bar is one to come back to, so one that a hand closes is not lost either */
static void ph_watch(uint32_t now)
{
	const uint8_t up = ph_up();
	if(!up)
		ph.upAt = now;
	for(uint8_t k = 0; k < KNOBS; k++)
	{
		const uint8_t v = *ph_pot(k);
		if(ph.last[k] == v)
			continue;
		ph.last[k] = v;
		if(k != FILTER)
			ph.stillAt = now;	/* the filter is no part of it: a sweep may go on and on */
		ph_touched(k);
	}
	if(up && ((now - ph.stillAt) >= ph_barTime()))
	{
		ph_keep();
		ph.stillAt = now;
	}
}

/* which way a key leads now, and where each knob goes. On the way home what was up is what comes back, a turn just
 * before the key included; but not what a slip of the hand has opened for less than a bar. What a hand has set of the bed
 * while it was down comes back with the setting. And the way back is always the whole setting, also when the key has
 * taken nothing home but a filter, or the steps' own values */
static uint8_t ph_choose(uint8_t away)
{
	const uint8_t up = ph_up();
	if(!ph.moving && !up)
		ph_keepBed();
	if(!ph.moving && !away)
	{
		for(uint8_t k = 0; k < KNOBS; k++)
			ph.goal[k] = ph.kept[k];
		return BACK;
	}
	if(!ph.moving && up && ((systick_ticks - ph.upAt) >= ph_barTime()))
		ph_keep();
	for(uint8_t k = 0; k < KNOBS; k++)
		ph.goal[k] = ph_knob[k].home;
	return HOMEWARD;
}

void perfHome_now(void)
{
	const uint8_t way = ph_choose(perfHome_away());
	ph.moving = STANDS;	/* the line that is still to come does nothing any more */
	ph.arrived = 0;
	ph_land(way, 0, 1);
}

/* the place in the pattern in 16ths. The sequencer may step in between: then once more */
static float ph_place(void)
{
	uint32_t step, at;
	do
	{
		step = ph.step;
		at = ph.stepAt;
	} while(step != ph.step);
	const float bpm = seqc_currentBpm();
	const float in = (float)(systick_ticks - at) * ((bpm > 20.f) ? bpm : 120.f) / (15000.f * TICKS_A_MS);
	return (float)step + ((in < 1.f) ? in : 1.f);
}

static void ph_countBars(void)
{
	const uint32_t bars = (ph.to - ph.step + BAR - 1u) / BAR;
	if((bars > 0) && (bars < 10))
		ph.bars = (uint8_t)bars;
}

uint8_t perfHome_boundary(uint32_t absStep, uint8_t fresh)
{
	ph.stepAt = systick_ticks;
	ph.step = absStep;
	if(!ph.moving || (ph.to == 0) || (absStep != ph.to))
		return 0;
	if((ph.moving == HOMEWARD) && !(ph.hand & (1u << FILTER)))
		atmo_setParam(PAR_DJ_FILTER, FLAT / 127.f);	/* here and now, so the one has its bass; the knobs follow in the main loop */
	ph.fresh = fresh;
	ph.arrived = 1;
	return fresh && (ph.moving == HOMEWARD);
}

/* without a clock from outside the pattern stands, as after STOP */
static uint8_t ph_runs(void) { return seq_isRunning() && !seqc_clockLost(); }

void perfHome_glide(void)
{
	const uint8_t again = ph.moving;
	const uint32_t line = ph_runs() ? (again ? seq_nextLine(BAR, 4) : seq_nextLine(PHRASE, 2u * BAR)) : 0;
	if(again)
	{
		if((ph.to == 0) || (line == 0))
		{	/* no line to wait for */
			ph_land(ph.moving, ph.hand, 0);
			return;
		}
		if(line >= ph.to)
			return;		/* it arrives there or sooner */
	}
	else
	{
		const uint8_t way = ph_choose(ph_away());	/* an echo that rings on by itself is gone before the line */
		ph.hand = 0;
		ph.morphHand = 0;
		ph.arrived = 0;
		ph.to = 0;
		ph.moving = way;
	}
	for(uint8_t k = 0; k < KNOBS; k++)
		if(!(ph.hand & (1u << k)))
			ph.start[k] = ph.last[k] = *ph_pot(k);
	ph.startAt = ph.paintAt = systick_ticks;
	ph.from = ph_place();
	ph.to = line;
	ph.bars = 0;
	if(line)
		ph_countBars();
	menu_repaint();
}

uint8_t perfHome_moving(void) { return ph.moving != STANDS; }
uint8_t perfHome_bars(void) { return ph.bars; }
uint8_t perfHome_away(void) { return ph_away() || perfFx_rings(); }

void perfHome_touch(uint16_t par)
{
	if(par == PAR_MORPH)
		ph.morphHand = 1;
	for(uint8_t k = 0; k < KNOBS; k++)
		if(ph_knob[k].par == par)
		{
			if(ph_pot(k) == &activeParameters[par])
				ph_touched(k);
			else if(ph_stepsOf(k))		/* the turn goes into the step that is held */
				seq_silenceMixSteps(ph_stepsOf(k), 0);
		}
}

void perfHome_tick(void)
{
	const uint32_t now = systick_ticks;
	if(ph.arrived)
	{
		ph.arrived = 0;
		ph_land(ph.moving, ph.hand, 0);
		return;
	}
	if(!ph.moving)
	{
		ph_watch(now);
		return;
	}
	float way;
	if(ph.to != 0)
	{
		const float place = ph_place();
		if(!ph_runs() || (place < ph.from - 1.f) || (place > (float)ph.to + 1.5f))
		{	/* stopped or started again on the way: there at once */
			ph_land(ph.moving, ph.hand, 1);
			return;
		}
		ph_countBars();
		way = (place - ph.from) / ((float)ph.to - ph.from);
	}
	else
	{
		way = (float)(now - ph.startAt) / (float)STOPPED;
		if(way >= 1.f)
		{
			ph_land(ph.moving, ph.hand, 0);
			return;
		}
	}
	way = (way <= 0.f) ? 0.f : (way < 1.f) ? way * 16.f : 16.f;
	const uint8_t back = ph.moving == BACK;
	for(uint8_t k = 0; k < KNOBS; k++)
	{
		if(ph.hand & (1u << k))
			continue;
		if(*ph_pot(k) != ph.last[k])
		{	/* from outside too */
			ph_touched(k);
			continue;
		}
		const float from = back ? 16u - ph_knob[k].to : ph_knob[k].from, to = back ? 16u - ph_knob[k].from : ph_knob[k].to;
		float w = (way - from) / (to - from);
		w = (w < 0.f) ? 0.f : (w > 1.f) ? 1.f : w;
		int end = ph.goal[k];
		if(k == FILTER)
		{
			w *= w;		/* slow at first */
			if(!back && (ph.start[k] > FLAT))
				end = (ph.start[k] > HP_WAIT) ? HP_WAIT : ph.start[k];
		}
		ph_set(k, (uint8_t)((float)ph.start[k] + w * (float)(end - (int)ph.start[k]) + 0.5f), 0);
	}
	if((now - ph.paintAt) >= REPAINT)
	{
		ph.paintAt = now;
		if(menu_getActivePage() == PERF_PAGE)
			menu_repaint();
	}
}
