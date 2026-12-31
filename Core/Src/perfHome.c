/*
 * perfHome.c
 *
 * LICHOMAT v0.11: the way back from the PLAY screen's knobs to their defaults; see perfHome.h.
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
#include "menu/menu.h"
#include "Soundengine/globals.h"	/* systick_ticks */
#include "Soundengine/DSPAudio/FX/atmo.h"
#include "Soundengine/DSPAudio/FX/bed.h"
#include "Soundengine/DSPAudio/FX/perfFx.h"
#include "Soundengine/MIDI/MidiParser.h"
#include "Soundengine/Sequencer/seq_core.h"
#include "Soundengine/Sequencer/sequencer.h"

#define BAR 16u
#define PHRASE 64u
#define TICKS_A_MS 4u			/* systick_ticks run at 4 kHz */
#define STOPPED (2000u * TICKS_A_MS)	/* the glide's time without a sequencer */
#define REPAINT (60u * TICKS_A_MS)
#define SAY 1000u		/* ms a word stays on the display */
#define FLAT 64			/* the DJ filter's middle */
#define HP_WAIT 90		/* its high-pass at 150 Hz: the bass comes back on the one, not before */

/* where each knob goes, and the part of the way in which it moves, in 1/16: the dirt and the echo go
 * first, then the bed sinks, and the filter opens all along. What the bed's sounds are is no amount: that
 * knob stays */
static const struct { uint16_t par; uint8_t home, from, to; } ph_knob[] = {
	{ PAR_FX_DIRT, 0, 0, 8 }, { PAR_FX_DUB, 0, 0, 8 }, { PAR_BED_MOVE, 0, 0, 12 }, { PAR_BED_SOUND, 0, 0, 14 },
	{ PAR_FX_VOID, 0, 2, 16 }, { PAR_BED_COLOUR, BED_COLOUR_HOME, 0, 16 }, { PAR_DJ_FILTER, FLAT, 0, 16 },
};
#define KNOBS (sizeof ph_knob / sizeof ph_knob[0])
#define FILTER (KNOBS - 1u)		/* the last */

static struct
{
	volatile uint8_t moving;	/* on the way home */
	volatile uint8_t arrived;	/* the sequencer reached the line: the main loop's turn */
	uint8_t bars;			/* v0.13: the bars to the line that the display shows, 0: none yet */
	uint8_t start[KNOBS], last[KNOBS];
	volatile uint16_t hand;		/* a bit per knob the hand has taken over */
	volatile uint32_t to;		/* the line's 16th; stopped: 0 */
	float from;			/* the 16th and the part of it at which the glide began */
	uint32_t startAt, paintAt;
	volatile uint32_t step, stepAt;	/* the 16th that plays and its start, from the sequencer */
} ph;

static void ph_set(uint8_t k, uint8_t v, uint8_t always)
{
	const uint16_t par = ph_knob[k].par;
	ph.last[k] = v;
	if(!always && (activeParameters[par] == v))
		return;
	activeParameters[par] = v;
	if(par == PAR_DJ_FILTER)
	{
		atmo_setParam(par, v / 127.f);
		midiParser_originalCcValues[par] = v;	/* v0.14: a step's own djf goes back to it too */
	}
	else
		menu_parseGlobalParam(par, v);
}

/* every knob but those in the hand is home. At once the tails are cut too; at the end of a glide they have
 * gone, and what still rings of the room may. At once counts for a step's value too, which the knob does not show */
static void ph_home(uint16_t hand, uint8_t cut)
{
	for(uint8_t k = 0; k < KNOBS; k++)
		if(!(hand & (1u << k)))
			ph_set(k, ph_knob[k].home, cut);
	if(cut && (hand == 0))
		perfFx_drop();
	if(activeParameters[PAR_REV_FREEZE])
		atmo_toggleFreeze();
	ph.moving = 0;
	menu_say("home", SAY);
	menu_repaintAll();
}

/* the countdown: the bars left, the one that plays included. Each stays until the next takes its
 * place, but a hand on a knob has the names back until then */
static void ph_sayBars(void)
{
	const uint32_t bars = (ph.to - ph.step + BAR - 1u) / BAR;
	if((bars == ph.bars) || (bars == 0) || (bars > 9))
		return;
	ph.bars = (uint8_t)bars;
	char text[] = "morph 0 bars";
	text[6] = (char)('0' + bars);
	if(bars == 1)
		text[11] = 0;
	menu_say(text, 60000);
}

void perfHome_now(void)
{
	ph.moving = 0;		/* the line that is still to come does nothing any more */
	ph.arrived = 0;
	ph_home(0, 1);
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

void perfHome_boundary(uint32_t absStep)
{
	ph.stepAt = systick_ticks;
	ph.step = absStep;
	if(!ph.moving || (ph.to == 0) || (absStep != ph.to))
		return;
	if(!(ph.hand & (1u << FILTER)))
		atmo_setParam(PAR_DJ_FILTER, FLAT / 127.f);	/* here and now, so the one has its bass; the knobs follow in the main loop */
	ph.arrived = 1;
}

void perfHome_morph(void)
{
	const uint8_t again = ph.moving && (ph.to != 0);
	if(again && seq_isRunning() && (seq_nextLine(BAR, 4) >= ph.to))
	{	/* it arrives there or sooner; v0.13: the count once more, a hand may have taken it away */
		ph.bars = 0;
		ph_sayBars();
		return;
	}
	if(!again)
		ph.hand = 0;
	for(uint8_t k = 0; k < KNOBS; k++)
		ph.start[k] = ph.last[k] = activeParameters[ph_knob[k].par];
	ph.startAt = ph.paintAt = systick_ticks;
	if(seq_isRunning())
	{
		ph.from = ph_place();
		ph.to = again ? seq_nextLine(BAR, 4) : seq_nextLine(PHRASE, 2u * BAR);
	}
	else
		ph.to = 0;
	ph.moving = 1;
	ph.bars = 0;
	if(ph.to != 0)
		ph_sayBars();
	else
		menu_say("morph", 60000);
}

uint8_t perfHome_moving(void) { return ph.moving; }
uint8_t perfHome_away(void)
{
	uint8_t away = activeParameters[PAR_REV_FREEZE] != 0;
	for(uint8_t k = 0; k < KNOBS; k++)
		away |= activeParameters[ph_knob[k].par] != ph_knob[k].home;
	return away;
}

void perfHome_tick(void)
{
	if(ph.arrived)
	{
		ph.arrived = 0;
		ph_home(ph.hand, 0);
		ph.hand = 0;
		return;
	}
	if(!ph.moving)
		return;
	const uint32_t now = systick_ticks;
	float way;
	if(ph.to != 0)
	{
		const float place = ph_place();
		if(!seq_isRunning() || (place < ph.from - 1.f) || (place > (float)ph.to + 1.5f))
		{	/* stopped or started again on the way: at home at once */
			ph_home(ph.hand, 1);
			return;
		}
		ph_sayBars();
		way = (place - ph.from) / ((float)ph.to - ph.from);
	}
	else
	{
		way = (float)(now - ph.startAt) / (float)STOPPED;
		if(way >= 1.f)
		{
			ph_home(ph.hand, 0);
			return;
		}
	}
	way = (way <= 0.f) ? 0.f : (way < 1.f) ? way * 16.f : 16.f;
	for(uint8_t k = 0; k < KNOBS; k++)
	{
		if(ph.hand & (1u << k))
			continue;
		if(activeParameters[ph_knob[k].par] != ph.last[k])
		{
			ph.hand |= (uint16_t)(1u << k);
			continue;
		}
		float w = (way - (float)ph_knob[k].from) / (float)(ph_knob[k].to - ph_knob[k].from);
		w = (w < 0.f) ? 0.f : (w > 1.f) ? 1.f : w;
		int home = ph_knob[k].home;
		if(ph_knob[k].par == PAR_DJ_FILTER)
		{
			w *= w;		/* slow at first */
			if(ph.start[k] > HP_WAIT)
				home = HP_WAIT;
			else if(ph.start[k] > FLAT)
				home = ph.start[k];
		}
		ph_set(k, (uint8_t)((float)ph.start[k] + w * (float)(home - (int)ph.start[k]) + 0.5f), 0);
	}
	if((now - ph.paintAt) >= REPAINT)
	{
		ph.paintAt = now;
		if(menu_getActivePage() == PERF_PAGE)
			menu_repaint();
	}
}
