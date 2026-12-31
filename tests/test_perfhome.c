/*
 * test_perfhome.c
 *
 * LICHOMAT v0.11: the way back to the defaults (perfHome.c) with a clock and a sequencer of the
 * test's own. PH1 at once; PH2 the glide arrives on its line with every knob home and the tails
 * cut at the boundary; PH3 a knob in the hand stays there; PH4 pressed again; PH5 the landing;
 * PH6 stopped; PH7 to PH9 the landing called off, transport changes, pressed again late; PH10 what
 * the display says; PH11 whether anything is away from home.
 *
 * Copyright (C) 2026 Tomasz Krzywicki
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * Licensed under the GNU General Public License version 3, with the additional
 * permission and terms in NOTICE.md. See LICENSE and NOTICE.md in the root of
 * the repository.
 */
#include <stdlib.h>
#include <string.h>
#include "seqc_test.h"

#include "perfHome.h"
#include "menu/menu.h"
#include "Soundengine/globals.h"
#include "Soundengine/DSPAudio/FX/atmo.h"
#include "Soundengine/DSPAudio/FX/perfFx.h"
#include "Soundengine/Sequencer/seq_core.h"
#include "Soundengine/Sequencer/sequencer.h"

#define TICK 4u			/* systick_ticks a millisecond, 4 kHz as in the firmware */
#define STEP_MS (125u * TICK)	/* 120 BPM */

volatile uint32_t systick_ticks;
uint8_t activeParameters[NUM_PARAMS];

static int drops, freezes, holds, running = 1;
static uint32_t now, landStep;	/* the 16th that plays, the landing set (0: none) */
static uint8_t landHole, landings;
static uint32_t dropAt;

void perfFx_drop(void) { drops++; dropAt = now; }
void atmo_toggleFreeze(void) { freezes++; activeParameters[PAR_REV_FREEZE] ^= 1u; }
void atmo_setParam(uint16_t paramNr, float v) { (void)paramNr; (void)v; }
void menu_parseGlobalParam(uint16_t paramNr, uint8_t value) { (void)paramNr; (void)value; }
void menu_repaint(void) {}
void menu_repaintAll(void) {}
static char said[17];		/* LICHOMAT v0.13: the last menu_say() */
static int saidMs, says;
void menu_say(const char *text, uint16_t ms) { snprintf(said, sizeof said, "%s", text); saidMs = ms; says++; }
uint8_t menu_getActivePage(void) { return PERF_PAGE; }
uint8_t seq_isRunning(void) { return (uint8_t)running; }
void seq_landHold(void) { holds++; landStep = 0; }
static int offs;
void seq_landOff(void) { offs++; landStep = 0; }
void seq_landAt(uint32_t absStep, uint8_t hole) { landStep = absStep; landHole = hole; }
float seqc_currentBpm(void) { return 120.f; }
uint8_t seqc_landings(void) { return landings; }
uint32_t seq_nextLine(uint8_t unit, uint8_t least) { return (now + least + unit - 1u) / unit * unit; }

static const struct { uint16_t par; uint8_t home; } knob[] = {
	{ PAR_DJ_FILTER, 64 }, { PAR_FX_DUB, 0 }, { PAR_FX_VOID, 0 }, { PAR_FX_DIRT, 0 }, { PAR_FX_WARP, PERFFX_WARP_OFF },
	{ PAR_SCT_GHOST, 0 }, { PAR_SCT_ROLL, 0 }, { PAR_SCT_TRI, 0 }, { PAR_SCT_GAP, 0 },
};
#define KNOBS (sizeof knob / sizeof knob[0])

static void setUp(uint32_t step)
{
	now = step;
	systick_ticks = (systick_ticks + STEP_MS - 1u) / STEP_MS * STEP_MS;
	perfHome_boundary(now, landings);
	systick_ticks += 100u * TICK;		/* somewhere in this 16th */
	drops = freezes = holds = offs = 0;
	landStep = dropAt = 0;
	running = 1;
	for(size_t k = 0; k < KNOBS; k++)
		activeParameters[knob[k].par] = 110;
	activeParameters[PAR_REV_FREEZE] = 0;
}

static int home(void)
{
	for(size_t k = 0; k < KNOBS; k++)
		if(activeParameters[knob[k].par] != knob[k].home)
			return 0;
	return 1;
}

/** one 16th: its boundary, as the sequencer calls it, then 5 ms turns of the main loop. The
 * largest move of a knob in one turn goes into *most, but for the landing's */
static void step(int *most)
{
	now++;
	systick_ticks = (systick_ticks + STEP_MS - 1u) / STEP_MS * STEP_MS;
	if(landStep && now == landStep) {
		landStep = 0;
		landings++;
	}
	perfHome_boundary(now, landings);
	const int landing = landStep == 0;
	for(uint32_t i = 0; i < STEP_MS / (5u * TICK); i++) {
		uint8_t was[KNOBS];
		for(size_t k = 0; k < KNOBS; k++)
			was[k] = activeParameters[knob[k].par];
		perfHome_tick();
		systick_ticks += 5u * TICK;
		for(size_t k = 0; k < KNOBS && !landing; k++) {
			const int d = abs((int)activeParameters[knob[k].par] - (int)was[k]);
			if(most && d > *most)
				*most = d;
		}
	}
}

TEST(PH1_at_once)
{
	setUp(5);
	activeParameters[PAR_REV_FREEZE] = 1;
	perfHome_now();
	ASSERT_TRUE(home());
	ASSERT_EQ(drops, 1);
	ASSERT_EQ(freezes, 1);
	ASSERT_EQ(activeParameters[PAR_REV_FREEZE], 0);
	perfHome_now();			/* once more does no harm */
	ASSERT_TRUE(home());
	ASSERT_EQ(freezes, 1);
}

TEST(PH2_the_glide_lands_on_the_phrase)
{
	int most = 0;
	perfHome_now();
	setUp(6);
	perfHome_morph();
	ASSERT_EQ(landStep, 64u);
	ASSERT_EQ(landHole, 4);
	while(now < 63) {
		step(&most);
		ASSERT_EQ(drops, 0);
		/* the bass stays out until the one, the pickup leads into it */
		ASSERT_TRUE(activeParameters[PAR_DJ_FILTER] >= 90);
		ASSERT_EQ(activeParameters[PAR_SCT_ROLL], 110);
	}
	ASSERT_TRUE(most <= 2);		/* no jumps on the way */
	ASSERT_EQ(activeParameters[PAR_FX_DUB], 0);
	ASSERT_EQ(activeParameters[PAR_FX_VOID], 0);
	step(NULL);
	ASSERT_EQ(dropAt, 64u);
	ASSERT_TRUE(home());
	ASSERT_EQ(perfHome_moving(), 0);
	/* nothing goes on afterwards */
	activeParameters[PAR_FX_DUB] = 50;
	for(int i = 0; i < 40; i++)
		step(NULL);
	ASSERT_EQ(activeParameters[PAR_FX_DUB], 50);
	/* close to home there is no hole; the low-pass opens by itself */
	setUp(6);
	for(size_t k = 0; k < KNOBS; k++)
		activeParameters[knob[k].par] = knob[k].home;
	activeParameters[PAR_DJ_FILTER] = 50;
	perfHome_morph();
	ASSERT_EQ(landHole, 0);
	while(now < 64)
		step(NULL);
	ASSERT_TRUE(home());
}

TEST(PH3_a_knob_in_the_hand_stays)
{
	setUp(0);
	perfHome_morph();
	while(now < 10)
		step(NULL);
	activeParameters[PAR_FX_VOID] = 77;	/* turned */
	while(now < 70)
		step(NULL);
	ASSERT_EQ(activeParameters[PAR_FX_VOID], 77);
	ASSERT_EQ(drops, 0);		/* its space rings on */
	activeParameters[PAR_FX_VOID] = 0;
	ASSERT_TRUE(home());
}

TEST(PH4_again_lands_on_the_next_bar)
{
	int most = 0;
	setUp(1);
	perfHome_morph();
	ASSERT_EQ(landStep, 64u);
	while(now < 20)
		step(&most);
	perfHome_morph();
	ASSERT_EQ(landStep, 32u);
	while(now < 31)
		step(&most);
	ASSERT_TRUE(most <= 6);
	step(NULL);
	ASSERT_EQ(dropAt, 32u);
	ASSERT_TRUE(home());
}

TEST(PH5_the_landing)
{
	setUp(3);
	perfHome_hold();
	ASSERT_EQ(holds, 1);
	while(now < 50)
		step(NULL);
	ASSERT_EQ(activeParameters[PAR_FX_DUB], 110);	/* held: the knobs stay */
	perfHome_morph();			/* and the glide waits its turn */
	ASSERT_EQ(landStep, 0u);
	perfHome_release();
	ASSERT_EQ(landStep, 64u);
	while(now < 63)
		step(NULL);
	ASSERT_EQ(drops, 0);
	step(NULL);
	ASSERT_EQ(dropAt, 64u);
	ASSERT_TRUE(home());
	perfHome_release();			/* a release without a hold does nothing */
	ASSERT_EQ(landStep, 0u);
}

TEST(PH6_stopped)
{
	setUp(0);
	running = 0;
	perfHome_hold();
	ASSERT_EQ(holds, 0);
	perfHome_morph();
	ASSERT_EQ(landStep, 0u);
	for(int i = 0; i < 100; i++) {
		perfHome_tick();
		systick_ticks += 5u * TICK;
	}
	ASSERT_TRUE(!home());
	for(int i = 0; i < 400; i++) {
		perfHome_tick();
		systick_ticks += 5u * TICK;
	}
	ASSERT_TRUE(home());
	/* stopped while held: the release is home at once; stopped on the way: too */
	setUp(5);
	perfHome_hold();
	running = 0;
	perfHome_release();
	ASSERT_TRUE(home());
	setUp(5);
	perfHome_morph();
	step(NULL);
	running = 0;
	perfHome_tick();
	ASSERT_TRUE(home());
}

TEST(PH7_nothing_comes_after_going_home_at_once)
{
	/* the glide, then home at once, then new moves: the old line passes and takes nothing away */
	setUp(5);
	perfHome_morph();
	while(now < 20)
		step(NULL);
	perfHome_now();
	ASSERT_EQ(landStep, 0u);
	activeParameters[PAR_FX_DUB] = 90;
	activeParameters[PAR_DJ_FILTER] = 30;
	while(now < 80)
		step(NULL);
	ASSERT_EQ(activeParameters[PAR_FX_DUB], 90);
	ASSERT_EQ(activeParameters[PAR_DJ_FILTER], 30);
	/* the same out of a hold; its release is no landing any more */
	perfHome_hold();
	perfHome_now();
	ASSERT_TRUE(home());
	perfHome_release();
	ASSERT_EQ(landStep, 0u);
}

TEST(PH8_stopped_and_started_on_the_way)
{
	/* a stop between the release and the line */
	setUp(5);
	perfHome_hold();
	step(NULL);
	perfHome_release();
	ASSERT_EQ(landStep, 16u);
	step(NULL);
	ASSERT_EQ(activeParameters[PAR_FX_DUB], 110);
	running = 0;
	perfHome_tick();
	ASSERT_TRUE(home());
	/* a MIDI Start in one tick: the main loop never sees it stopped, and the landing is gone */
	setUp(5);
	perfHome_morph();
	while(now < 30)
		step(NULL);
	landStep = 0;
	now = 0;
	perfHome_boundary(now, landings);
	perfHome_tick();
	ASSERT_TRUE(home());
	/* stopped while held: the core must not hold on */
	setUp(5);
	perfHome_hold();
	running = 0;
	perfHome_release();
	ASSERT_TRUE(offs > 0);
}

TEST(PH9_pressed_again_when_it_is_about_to_land)
{
	setUp(5);
	perfHome_morph();
	while(now < 61)
		step(NULL);
	perfHome_morph();		/* the next line would be after its own: it lands as it was */
	ASSERT_EQ(landStep, 64u);
	/* and nothing changes the landing of a hold */
	perfHome_now();
	setUp(5);
	perfHome_hold();
	perfHome_release();
	perfHome_morph();
	ASSERT_EQ(landStep, 16u);
	perfHome_now();
}

TEST(PH10_the_display_says_it)
{
	setUp(5);
	perfHome_now();
	ASSERT_EQ(strcmp(said, "home"), 0);
	ASSERT_EQ(saidMs, 1000);
	/* the glide counts the bars down, each once, and says home when it is there */
	setUp(5);
	perfHome_morph();
	ASSERT_EQ(strcmp(said, "morph 4 bars"), 0);
	says = 0;
	for(uint32_t n = 6; n < 64; n++) {
		static const char *const bars[4] = { "morph 4 bars", "morph 3 bars", "morph 2 bars", "morph 1 bar" };
		step(NULL);
		ASSERT_EQ(now, n);
		ASSERT_EQ(strcmp(said, bars[n / 16]), 0);
	}
	ASSERT_EQ(says, 3);
	step(NULL);
	ASSERT_EQ(strcmp(said, "home"), 0);
	ASSERT_EQ(says, 4);
	/* pressed again: the bars left are fewer */
	setUp(65);
	perfHome_morph();
	step(NULL);
	perfHome_morph();
	ASSERT_EQ(strcmp(said, "morph 1 bar"), 0);
	/* once more, when it cannot be sooner: it says so again, a knob may have taken the words away */
	said[0] = 0;
	perfHome_morph();
	ASSERT_EQ(strcmp(said, "morph 1 bar"), 0);
	perfHome_now();
	/* the landing by hand */
	setUp(5);
	perfHome_hold();
	ASSERT_EQ(strcmp(said, "land"), 0);
	perfHome_release();
	ASSERT_EQ(strcmp(said, "land on the 1"), 0);
	while(now < 16)
		step(NULL);
	ASSERT_EQ(strcmp(said, "home"), 0);
	/* stopped there are no bars to count */
	setUp(5);
	running = 0;
	perfHome_morph();
	ASSERT_EQ(strcmp(said, "morph"), 0);
	perfHome_now();
	/* and there is nothing to land in */
	holds = 0;
	perfHome_hold();
	ASSERT_EQ(strcmp(said, "not playing"), 0);
	ASSERT_EQ(holds, 0);
	perfHome_release();
}

TEST(PH11_away_from_home)
{
	setUp(5);
	ASSERT_EQ(perfHome_away(), 1);
	perfHome_now();
	ASSERT_EQ(perfHome_away(), 0);
	for(size_t k = 0; k < KNOBS; k++) {
		activeParameters[knob[k].par] = (uint8_t)(knob[k].home + 1);
		ASSERT_EQ(perfHome_away(), 1);
		activeParameters[knob[k].par] = knob[k].home;
	}
	activeParameters[PAR_REV_FREEZE] = 1;
	ASSERT_EQ(perfHome_away(), 1);
	perfHome_now();
	/* the void's kind is a setting: it is not away, and going home leaves it */
	activeParameters[PAR_VOID_KIND] = 2;
	ASSERT_EQ(perfHome_away(), 0);
	perfHome_now();
	ASSERT_EQ(activeParameters[PAR_VOID_KIND], 2);
}

TEST_MAIN()
