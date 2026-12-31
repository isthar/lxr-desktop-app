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
#include "Soundengine/DSPAudio/FX/perfFx.h"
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

/* where each knob goes, and the part of the way in which it moves, in 1/16: first it gets dry, then
 * the groove closes up and fills in, and the filter opens all along. The roll leads into the one */
static const struct { uint16_t par; uint8_t home, from, to; } ph_knob[] = {
	{ PAR_FX_DIRT, 0, 0, 8 }, { PAR_FX_DUB, 0, 0, 8 }, { PAR_FX_WARP, PERFFX_WARP_OFF, 0, 8 },
	{ PAR_FX_VOID, 0, 0, 12 }, { PAR_SCT_GHOST, 0, 0, 12 }, { PAR_SCT_TRI, 0, 0, 12 },
	{ PAR_SCT_GAP, 0, 4, 16 }, { PAR_SCT_ROLL, 0, 16, 17 }, { PAR_DJ_FILTER, FLAT, 0, 16 },
};
#define KNOBS (sizeof ph_knob / sizeof ph_knob[0])

enum { PH_IDLE, PH_GLIDE, PH_LANDING };	/* PH_LANDING: step 6 is up, the knobs stay until the line */

static struct
{
	uint8_t moving, held;		/* PH_*, and step 6 is down */
	volatile uint8_t landed;	/* the sequencer reached the landing: the main loop's turn */
	volatile uint8_t cut;		/* the tails go at the landing */
	uint8_t seen;			/* the landings counted so far */
	uint8_t bars;			/* v0.13: the bars to the landing that the display shows, 0: none yet */
	uint8_t start[KNOBS], last[KNOBS];
	uint16_t hand;			/* a bit per knob the hand has taken over */
	uint32_t to;			/* the landing's 16th; stopped: 0 */
	float from;			/* the 16th and the part of it at which the glide began */
	uint32_t startAt, paintAt;
	volatile uint32_t step, stepAt;	/* the 16th that plays and its start, from the sequencer */
} ph;

static void ph_set(uint8_t k, uint8_t v)
{
	const uint16_t par = ph_knob[k].par;
	ph.last[k] = v;
	if(activeParameters[par] == v)
		return;
	activeParameters[par] = v;
	if(par == PAR_DJ_FILTER)
		atmo_setParam(par, v / 127.f);
	else
		menu_parseGlobalParam(par, v);
}

/* every knob but those in the hand is home */
static void ph_home(uint16_t hand)
{
	for(uint8_t k = 0; k < KNOBS; k++)
		if(!(hand & (1u << k)))
			ph_set(k, ph_knob[k].home);
	if(hand == 0)
		perfFx_drop();
	if(activeParameters[PAR_REV_FREEZE])
		atmo_toggleFreeze();
	ph.moving = PH_IDLE;
	ph.cut = 0;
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
	seq_landOff();		/* no landing that is still to come takes the knobs or the groove away */
	ph.held = 0;
	ph.landed = 0;
	ph_home(0);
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

void perfHome_boundary(uint32_t absStep, uint8_t landings)
{
	ph.stepAt = systick_ticks;
	ph.step = absStep;
	if(landings == ph.seen)
		return;
	ph.seen = landings;
	if(ph.cut)
	{	/* here and now, so the one is whole; the knobs follow in the main loop */
		perfFx_drop();
		atmo_setParam(PAR_DJ_FILTER, FLAT / 127.f);
	}
	ph.landed = 1;
}

void perfHome_hold(void)
{
	if(!seq_isRunning())
	{	/* v0.13: there is nothing to land in */
		menu_say("not playing", SAY);
		return;
	}
	ph.moving = PH_IDLE;
	ph.cut = 0;
	ph.held = 1;
	seq_landHold();
	menu_say("land", SAY);
}

void perfHome_release(void)
{
	if(!ph.held)
		return;
	ph.held = 0;
	if(!seq_isRunning())
	{	/* the core would hold on after a MIDI Continue */
		perfHome_now();
		return;
	}
	ph.hand = 0;
	ph.cut = 1;
	ph.from = ph_place();
	ph.to = seq_nextLine(BAR, 4);
	ph.moving = PH_LANDING;
	seq_landAt(ph.to, 4);
	menu_say("land on the 1", SAY);
}

/* the longest way a knob has to go, 0..127 */
static uint8_t ph_distance(void)
{
	uint8_t most = 0;
	for(uint8_t k = 0; k < KNOBS; k++)
	{
		const int d = (int)activeParameters[ph_knob[k].par] - (int)ph_knob[k].home;
		int a = (d < 0) ? -d : d;
		if(ph_knob[k].home == FLAT)
			a *= 2;
		if(a > most)
			most = (uint8_t)((a > 127) ? 127 : a);
	}
	return most;
}

void perfHome_morph(void)
{
	if(ph.held || (ph.moving == PH_LANDING))
		return;
	const uint8_t again = (ph.moving == PH_GLIDE) && (ph.to != 0);
	if(again && seq_isRunning() && (seq_nextLine(BAR, 4) >= ph.to))
	{	/* it lands there or sooner; v0.13: the count once more, a hand may have taken it away */
		ph.bars = 0;
		ph_sayBars();
		return;
	}
	const uint8_t far = ph_distance();
	if(!again)
		ph.hand = 0;
	for(uint8_t k = 0; k < KNOBS; k++)
		ph.start[k] = ph.last[k] = activeParameters[ph_knob[k].par];
	ph.startAt = ph.paintAt = systick_ticks;
	if(seq_isRunning())
	{
		ph.from = ph_place();
		ph.to = again ? seq_nextLine(BAR, 4) : seq_nextLine(PHRASE, 2u * BAR);
		seq_landAt(ph.to, (far < 32) ? 0 : (far < 80) ? 2 : 4);
	}
	else
		ph.to = 0;
	ph.cut = (ph.hand == 0);
	ph.moving = PH_GLIDE;
	ph.bars = 0;
	if(ph.to != 0)
		ph_sayBars();
	else
		menu_say("morph", 60000);
}

uint8_t perfHome_moving(void) { return ph.moving; }
uint8_t perfHome_away(void) { return (ph_distance() != 0) || (activeParameters[PAR_REV_FREEZE] != 0); }

void perfHome_tick(void)
{
	if(ph.landed)
	{
		ph.landed = 0;
		ph_home(ph.hand);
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
		{	/* stopped or started again on the way, so nobody lands: at home at once */
			seq_landOff();
			ph_home(ph.hand);
			return;
		}
		if(ph.moving == PH_LANDING)
			return;
		ph_sayBars();
		way = (place - ph.from) / ((float)ph.to - ph.from);
	}
	else
	{
		way = (float)(now - ph.startAt) / (float)STOPPED;
		if(way >= 1.f)
		{
			ph_home(ph.hand);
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
			ph.cut = 0;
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
		ph_set(k, (uint8_t)((float)ph.start[k] + w * (float)(home - (int)ph.start[k]) + 0.5f));
	}
	if((now - ph.paintAt) >= REPAINT)
	{
		ph.paintAt = now;
		if(menu_getActivePage() == PERF_PAGE)
			menu_repaint();
	}
}
