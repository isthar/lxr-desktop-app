/*
 * test_perfhome.c
 *
 * LICHOMAT v0.11: the way back to the defaults (perfHome.c) with a clock and a sequencer of the
 * test's own. PH1 at once; PH2 the glide arrives on its line with every knob home and nothing cut;
 * PH3 a knob in the hand stays there; PH4 pressed again; PH5 the bass comes back on the one; PH6
 * stopped; PH7 to PH9 called off, transport changes, pressed again late; PH10 what the display says;
 * PH11 whether anything is away from home.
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
#include "Soundengine/DSPAudio/FX/bed.h"
#include "Soundengine/DSPAudio/FX/perfFx.h"
#include "Soundengine/Sequencer/seq_core.h"
#include "Soundengine/Sequencer/sequencer.h"

#define TICK 4u			/* systick_ticks a millisecond, 4 kHz as in the firmware */
#define STEP_MS (125u * TICK)	/* 120 BPM */

volatile uint32_t systick_ticks;
uint8_t activeParameters[NUM_PARAMS];
uint8_t midiParser_originalCcValues[0xff];	/* where a step's own value goes back to */

static int drops, freezes, running = 1;
static uint32_t now;		/* the 16th that plays */
static float filter;		/* what the DJ filter was last told, 0..1, and in which 16th */
static uint32_t filterAt;

void perfFx_drop(void) { drops++; }
void atmo_toggleFreeze(void) { freezes++; activeParameters[PAR_REV_FREEZE] ^= 1u; }
void atmo_setParam(uint16_t paramNr, float v) { if(paramNr == PAR_DJ_FILTER) { filter = v; filterAt = now; } }
static uint8_t told[NUM_PARAMS];	/* what reached the sound */
void menu_parseGlobalParam(uint16_t paramNr, uint8_t value) { told[paramNr] = value; }
void menu_repaint(void) {}
void menu_repaintAll(void) {}
static char said[17];		/* LICHOMAT v0.13: the last menu_say() */
static int saidMs, says;
void menu_say(const char *text, uint16_t ms) { snprintf(said, sizeof said, "%s", text); saidMs = ms; says++; }
uint8_t menu_getActivePage(void) { return PERF_PAGE; }
uint8_t seq_isRunning(void) { return (uint8_t)running; }
float seqc_currentBpm(void) { return 120.f; }
uint32_t seq_nextLine(uint8_t unit, uint8_t least) { return (now + least + unit - 1u) / unit * unit; }

static const struct { uint16_t par; uint8_t home; } knob[] = {
	{ PAR_DJ_FILTER, 64 }, { PAR_FX_DUB, 0 }, { PAR_FX_VOID, 0 }, { PAR_FX_DIRT, 0 },
	{ PAR_BED_COLOUR, BED_COLOUR_HOME }, { PAR_BED_MOVE, 0 }, { PAR_BED_SOUND, 0 },
};
#define KNOBS (sizeof knob / sizeof knob[0])

static void setUp(uint32_t step)
{
	now = step;
	systick_ticks = (systick_ticks + STEP_MS - 1u) / STEP_MS * STEP_MS;
	perfHome_boundary(now);
	systick_ticks += 100u * TICK;		/* somewhere in this 16th */
	drops = freezes = 0;
	filter = -1.f;
	running = 1;
	for(size_t k = 0; k < KNOBS; k++)
		activeParameters[knob[k].par] = told[knob[k].par] = 110;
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
 * largest move of a knob in one turn goes into *most */
static void step(int *most)
{
	now++;
	systick_ticks = (systick_ticks + STEP_MS - 1u) / STEP_MS * STEP_MS;
	perfHome_boundary(now);
	for(uint32_t i = 0; i < STEP_MS / (5u * TICK); i++) {
		uint8_t was[KNOBS];
		for(size_t k = 0; k < KNOBS; k++)
			was[k] = activeParameters[knob[k].par];
		perfHome_tick();
		systick_ticks += 5u * TICK;
		for(size_t k = 0; k < KNOBS; k++) {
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
	/* v0.14: a step's own value sounds, and no knob shows it: it goes too, and what the filter's steps go back to */
	ASSERT_EQ(midiParser_originalCcValues[PAR_DJ_FILTER], 64);
	for(size_t k = 0; k < KNOBS; k++)
		told[knob[k].par] = 110;
	filter = 1.f;
	perfHome_now();
	for(size_t k = 0; k < KNOBS; k++)
		if(knob[k].par != PAR_DJ_FILTER)
			ASSERT_EQ(told[knob[k].par], knob[k].home);
	ASSERT_NEAR(filter, 64.f / 127.f, 1e-6);
}

TEST(PH2_the_glide_arrives_on_the_phrase)
{
	int most = 0;
	perfHome_now();
	setUp(6);
	perfHome_morph();
	while(now < 63) {
		step(&most);
		ASSERT_TRUE(!home());
		for(size_t k = 0; k < KNOBS; k++)	/* and what the display shows is what sounds */
			if(knob[k].par != PAR_DJ_FILTER)
				ASSERT_EQ(told[knob[k].par], activeParameters[knob[k].par]);
	}
	ASSERT_EQ(activeParameters[PAR_FX_DUB], 0);
	ASSERT_EQ(activeParameters[PAR_FX_DIRT], 0);
	ASSERT_TRUE(activeParameters[PAR_FX_VOID] < 8);
	int last = 0;
	step(&last);
	ASSERT_TRUE(home());
	ASSERT_EQ(perfHome_moving(), 0);
	ASSERT_TRUE(most <= 2);		/* no jumps on the way */
	ASSERT_EQ(drops, 0);		/* and nothing is cut at its end */
	/* nothing goes on afterwards */
	activeParameters[PAR_FX_DUB] = 50;
	for(int i = 0; i < 40; i++)
		step(NULL);
	ASSERT_EQ(activeParameters[PAR_FX_DUB], 50);
	/* a low-pass opens by itself */
	setUp(6);
	for(size_t k = 0; k < KNOBS; k++)
		activeParameters[knob[k].par] = knob[k].home;
	activeParameters[PAR_DJ_FILTER] = 50;
	perfHome_morph();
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
	ASSERT_EQ(drops, 0);
	activeParameters[PAR_FX_VOID] = 0;
	ASSERT_TRUE(home());
}

TEST(PH4_again_arrives_on_the_next_bar)
{
	int most = 0;
	setUp(1);
	perfHome_morph();
	while(now < 20)
		step(&most);
	perfHome_morph();
	while(now < 31) {
		step(&most);
		ASSERT_TRUE(!home());
	}
	ASSERT_TRUE(most <= 6);
	step(NULL);
	ASSERT_TRUE(home());
}

TEST(PH5_the_bass_comes_back_on_the_one)
{
	/* a high-pass opens to 150 Hz and waits: at the boundary itself the filter is flat, before the main loop */
	setUp(6);
	perfHome_morph();
	while(now < 63) {
		step(NULL);
		ASSERT_TRUE(activeParameters[PAR_DJ_FILTER] >= 90);
	}
	filter = -1.f;
	now++;
	systick_ticks = (systick_ticks + STEP_MS - 1u) / STEP_MS * STEP_MS;
	perfHome_boundary(now);
	ASSERT_TRUE(filter == 64.f / 127.f);
	ASSERT_EQ(filterAt, 64u);
	perfHome_tick();
	ASSERT_TRUE(home());
	/* unless the hand has it */
	setUp(6);
	perfHome_morph();
	while(now < 20)
		step(NULL);
	activeParameters[PAR_DJ_FILTER] = 120;
	while(now < 63)
		step(NULL);
	filter = -1.f;
	step(NULL);
	ASSERT_TRUE(filter == -1.f);
	ASSERT_EQ(activeParameters[PAR_DJ_FILTER], 120);
	perfHome_now();
}

TEST(PH6_stopped)
{
	setUp(0);
	running = 0;
	perfHome_morph();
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
	/* stopped on the way: at once */
	setUp(5);
	perfHome_morph();
	step(NULL);
	running = 0;
	perfHome_tick();
	ASSERT_TRUE(home());
	ASSERT_EQ(drops, 1);
}

TEST(PH7_nothing_comes_after_going_home_at_once)
{
	/* the glide, then home at once, then new moves: the old line passes and takes nothing away */
	setUp(5);
	perfHome_morph();
	while(now < 20)
		step(NULL);
	perfHome_now();
	activeParameters[PAR_FX_DUB] = 90;
	activeParameters[PAR_DJ_FILTER] = 30;
	filter = -1.f;
	while(now < 80)
		step(NULL);
	ASSERT_EQ(activeParameters[PAR_FX_DUB], 90);
	ASSERT_EQ(activeParameters[PAR_DJ_FILTER], 30);
	ASSERT_TRUE(filter == -1.f);
	/* and pressed between the line and the main loop */
	setUp(5);
	perfHome_morph();
	while(now < 63)
		step(NULL);
	now++;
	systick_ticks = (systick_ticks + STEP_MS - 1u) / STEP_MS * STEP_MS;
	perfHome_boundary(now);
	perfHome_now();
	activeParameters[PAR_FX_DUB] = 90;
	step(NULL);
	ASSERT_EQ(activeParameters[PAR_FX_DUB], 90);
	perfHome_now();
}

TEST(PH8_started_again_on_the_way)
{
	/* a MIDI Start in one tick: the main loop never sees it stopped, and the line is gone */
	setUp(5);
	perfHome_morph();
	while(now < 30)
		step(NULL);
	now = 0;
	perfHome_boundary(now);
	perfHome_tick();
	ASSERT_TRUE(home());
}

TEST(PH9_pressed_again_when_it_is_about_to_arrive)
{
	setUp(5);
	perfHome_morph();
	while(now < 61)
		step(NULL);
	perfHome_morph();		/* the next line would be after its own: it arrives as it was */
	while(now < 64)
		step(NULL);
	ASSERT_TRUE(home());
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
	/* stopped there are no bars to count */
	setUp(5);
	running = 0;
	perfHome_morph();
	ASSERT_EQ(strcmp(said, "morph"), 0);
	perfHome_now();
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
	/* what the bed's sounds are is a choice: it is not away, and going home leaves it */
	activeParameters[PAR_BED_GATE] = 70;
	ASSERT_EQ(perfHome_away(), 0);
	perfHome_now();
	perfHome_morph();
	while(now < 80)
		step(NULL);
	ASSERT_EQ(activeParameters[PAR_BED_GATE], 70);
}

TEST_MAIN()
