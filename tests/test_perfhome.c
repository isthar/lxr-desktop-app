/*
 * test_perfhome.c
 *
 * LICHOMAT v0.11, v0.14: the BAR keys of the PLAY page (perfHome.c), home and back, with a clock and a
 * sequencer of the test's own. PH0 from power-up; PH1 at once; PH2 the glide arrives on its line with every knob home and
 * nothing cut; PH3 a knob in the hand stays there; PH4 pressed again; PH5 the bass comes back on the one; PH6
 * stopped; PH7 to PH9 called off, transport changes, pressed again late; PH10 the bars it counts; PH11
 * whether anything is up; PH12 back at once, PH13 as a glide; PH14 which setting comes back; PH15 the way into the
 * other kit; PH16 the steps' own values; PH17 what is no setting, and what is set before the bed is up; PH18 a step
 * that is held; PH19 a knob held at its end, and a clock that stops; PH20 an echo that rings on; PH21 a glide that arrives
 * as another pattern begins; PH22 the way into the other kit in the hand.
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
#include "buttonHandler.h"
#include "menu/menu.h"
#include "Soundengine/globals.h"
#include "Soundengine/DSPAudio/FX/atmo.h"
#include "Soundengine/DSPAudio/FX/bed.h"
#include "Soundengine/DSPAudio/FX/perfFx.h"
#include "Soundengine/MIDI/playTarget.h"
#include "Soundengine/Sequencer/seq_core.h"
#include "Soundengine/Sequencer/sequencer.h"

#define TICK 4u			/* systick_ticks a millisecond, 4 kHz as in the firmware */
#define STEP_MS (125u * TICK)	/* 120 BPM */

volatile uint32_t systick_ticks;
uint8_t activeParameters[NUM_PARAMS];
uint8_t midiParser_originalCcValues[0xff];	/* where a step's own value goes back to */

static int drops, freezes, running = 1;
static uint32_t now;		/* the 16th that plays */
static uint32_t newAt = UINT32_MAX;	/* and the one in which another pattern begins */
static float filter;		/* what the DJ filter was last told, 0..1, and in which 16th */
static uint32_t filterAt;

void perfFx_drop(void) { drops++; }
void atmo_toggleFreeze(void) { freezes++; activeParameters[PAR_REV_FREEZE] ^= 1u; }
void atmo_setParam(uint16_t paramNr, float v) { if(paramNr == PAR_DJ_FILTER) { filter = v; filterAt = now; } }
static uint8_t told[NUM_PARAMS];	/* what reached the sound */
void menu_parseGlobalParam(uint16_t paramNr, uint8_t value) { told[paramNr] = value; }
void menu_repaint(void) {}
void menu_repaintAll(void) {}
uint8_t menu_getActivePage(void) { return PERF_PAGE; }
uint8_t seq_isRunning(void) { return (uint8_t)running; }
static int lost;		/* the clock from outside has stopped */
bool seqc_clockLost(void) { return lost; }
static int rings;		/* the echo goes on by itself */
uint8_t perfFx_rings(void) { return (uint8_t)rings; }
/* the steps that have a voi, snd or dub of their own, and those of them that are silent: a bit a target */
static uint8_t stepsOf, silent;
void seq_silenceMixSteps(uint8_t targets, uint8_t off) { silent = (uint8_t)(off ? (silent | targets) : (silent & ~targets)); }
uint8_t seq_mixSteps(void) { return (stepsOf & ~silent) != 0; }
#define VOI PLAY_TARGET_BIT(247)
#define SND PLAY_TARGET_BIT(249)
#define DUB PLAY_TARGET_BIT(250)
/* a held step shows its own value for this knob; the knob's own is aside */
static uint16_t heldPar;
static uint8_t heldPot;
uint8_t *buttonHandler_pot(uint16_t paramNr) { return (heldPar && paramNr == heldPar) ? &heldPot : &activeParameters[paramNr]; }
float seqc_currentBpm(void) { return 120.f; }
uint32_t seq_nextLine(uint8_t unit, uint8_t least) { return (now + least + unit - 1u) / unit * unit; }

static const struct { uint16_t par; uint8_t home; } knob[] = {
	{ PAR_DJ_FILTER, 64 }, { PAR_FX_DUB, 0 }, { PAR_FX_VOID, 0 }, { PAR_FX_DIRT, 0 },
	{ PAR_BED_COLOUR, BED_COLOUR_HOME }, { PAR_BED_MOVE, 0 }, { PAR_BED_SOUND, 0 }, { PAR_BED_GATE, 0 },
};
#define KNOBS (sizeof knob / sizeof knob[0])

static void setUp(uint32_t step)
{
	now = step;
	systick_ticks = (systick_ticks + STEP_MS - 1u) / STEP_MS * STEP_MS;
	perfHome_boundary(now, now == newAt);
	systick_ticks += 100u * TICK;		/* somewhere in this 16th */
	drops = freezes = 0;
	filter = -1.f;
	running = 1;
	for(size_t k = 0; k < KNOBS; k++)
		activeParameters[knob[k].par] = told[knob[k].par] = 110;
	activeParameters[PAR_REV_FREEZE] = activeParameters[PAR_MORPH] = 0;
	lost = rings = 0;
	stepsOf = silent = 0;
	heldPar = 0;
	perfHome_tick();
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
	perfHome_boundary(now, now == newAt);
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

TEST(PH0_from_power_up_there_is_a_bed_to_come_back_to)
{
	/* the first of all: no other setting has stood yet */
	setUp(5);
	for(size_t k = 0; k < KNOBS; k++)
		activeParameters[knob[k].par] = knob[k].home;
	perfHome_tick();
	perfHome_now();
	ASSERT_EQ(activeParameters[PAR_FX_VOID], 64);
	ASSERT_TRUE(activeParameters[PAR_BED_SOUND] > 0);
	ASSERT_EQ(activeParameters[PAR_BED_COLOUR], BED_COLOUR_HOME);
	ASSERT_EQ(activeParameters[PAR_DJ_FILTER], 64);
	ASSERT_EQ(activeParameters[PAR_FX_DUB], 0);
	ASSERT_EQ(activeParameters[PAR_FX_DIRT], 0);
	ASSERT_EQ(drops, 0);
	perfHome_now();
	ASSERT_TRUE(home());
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
	/* v0.14: a step's own value sounds, and no knob shows it: it goes too, and what the filter's steps go back to */
	ASSERT_EQ(midiParser_originalCcValues[PAR_DJ_FILTER], 64);
	for(size_t k = 0; k < KNOBS; k++)
		told[knob[k].par] = 110;
	filter = 1.f;
	activeParameters[PAR_FX_DUB] = 1;
	perfHome_now();
	for(size_t k = 0; k < KNOBS; k++)
		if(knob[k].par != PAR_DJ_FILTER)
			ASSERT_EQ(told[knob[k].par], knob[k].home);
	ASSERT_NEAR(filter, 64.f / 127.f, 1e-6);
}

TEST(PH2_the_glide_arrives_on_the_phrase)
{
	int most = 0;
	setUp(6);
	perfHome_glide();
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
	perfHome_glide();
	while(now < 64)
		step(NULL);
	ASSERT_TRUE(home());
}

TEST(PH3_a_knob_in_the_hand_stays)
{
	setUp(0);
	perfHome_glide();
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
	perfHome_glide();
	while(now < 20)
		step(&most);
	perfHome_glide();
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
	perfHome_glide();
	while(now < 63) {
		step(NULL);
		ASSERT_TRUE(activeParameters[PAR_DJ_FILTER] >= 90);
	}
	filter = -1.f;
	now++;
	systick_ticks = (systick_ticks + STEP_MS - 1u) / STEP_MS * STEP_MS;
	perfHome_boundary(now, now == newAt);
	ASSERT_TRUE(filter == 64.f / 127.f);
	ASSERT_EQ(filterAt, 64u);
	perfHome_tick();
	ASSERT_TRUE(home());
	/* unless the hand has it */
	setUp(6);
	perfHome_glide();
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
	perfHome_glide();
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
	perfHome_glide();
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
	perfHome_glide();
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
	perfHome_glide();
	while(now < 63)
		step(NULL);
	now++;
	systick_ticks = (systick_ticks + STEP_MS - 1u) / STEP_MS * STEP_MS;
	perfHome_boundary(now, now == newAt);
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
	perfHome_glide();
	while(now < 30)
		step(NULL);
	now = 0;
	perfHome_boundary(now, now == newAt);
	perfHome_tick();
	ASSERT_TRUE(home());
}

TEST(PH9_pressed_again_when_it_is_about_to_arrive)
{
	setUp(5);
	perfHome_glide();
	while(now < 61)
		step(NULL);
	perfHome_glide();		/* the next line would be after its own: it arrives as it was */
	while(now < 64)
		step(NULL);
	ASSERT_TRUE(home());
}

TEST(PH10_the_bars_it_counts)
{
	setUp(5);
	ASSERT_EQ(perfHome_bars(), 0);
	perfHome_glide();
	ASSERT_EQ(perfHome_bars(), 4);
	for(uint32_t n = 6; n < 64; n++) {
		step(NULL);
		ASSERT_EQ(now, n);
		ASSERT_EQ(perfHome_bars(), 4 - n / 16);
	}
	step(NULL);
	ASSERT_EQ(perfHome_bars(), 0);
	ASSERT_EQ(perfHome_moving(), 0);
	/* pressed again: the bars left are fewer */
	setUp(65);
	perfHome_glide();
	step(NULL);
	ASSERT_EQ(perfHome_bars(), 4);
	perfHome_glide();
	ASSERT_EQ(perfHome_bars(), 1);
	perfHome_now();
	ASSERT_EQ(perfHome_bars(), 0);
	/* stopped there are none to count */
	setUp(5);
	running = 0;
	perfHome_glide();
	ASSERT_EQ(perfHome_moving(), 1);
	ASSERT_EQ(perfHome_bars(), 0);
	perfHome_now();
}

TEST(PH11_whether_anything_is_up)
{
	setUp(5);
	ASSERT_EQ(perfHome_away(), 1);
	perfHome_now();
	ASSERT_EQ(perfHome_away(), 0);
	for(size_t k = 0; k < KNOBS; k++) {
		/* the bed's colour, movement and gate are nothing without it */
		const int heard = (knob[k].par != PAR_BED_COLOUR) && (knob[k].par != PAR_BED_MOVE) && (knob[k].par != PAR_BED_GATE);
		activeParameters[knob[k].par] = (uint8_t)(knob[k].home + 1);
		ASSERT_EQ(perfHome_away(), heard);
		activeParameters[knob[k].par] = knob[k].home;
	}
	activeParameters[PAR_REV_FREEZE] = 1;
	ASSERT_EQ(perfHome_away(), 1);
	perfHome_now();
	ASSERT_EQ(perfHome_away(), 0);
}

/** a setting of its own on every knob, and whether it is there again: all but the filter, which stays open */
static void put(int n) { for(size_t k = 0; k < KNOBS; k++) activeParameters[knob[k].par] = (uint8_t)(n + 3 * k); }
static int is(int n)
{
	for(size_t k = 0; k < KNOBS; k++)
		if(activeParameters[knob[k].par] != ((knob[k].par == PAR_DJ_FILTER) ? 64 : n + 3 * k))
			return 0;
	return 1;
}
static void bars(int n) { for(int i = 0; i < 16 * n; i++) step(NULL); }

TEST(PH12_back_at_once)
{
	setUp(5);
	/* what stood goes home and comes back, as often as the key is pressed */
	put(20);
	bars(2);
	for(int i = 0; i < 5; i++) {
		perfHome_now();
		ASSERT_TRUE(home());
		ASSERT_EQ(drops, i + 1);
		perfHome_now();
		ASSERT_TRUE(is(20));
		for(size_t k = 0; k < KNOBS; k++)
			if(knob[k].par != PAR_DJ_FILTER)
				ASSERT_EQ(told[knob[k].par], 20 + 3 * k);
		ASSERT_NEAR(filter, 64.f / 127.f, 1e-6);	/* shut for a break it would take the hats out of the groove */
		ASSERT_EQ(drops, i + 1);
	}
	/* a freeze is thawed on the way home and stays so */
	atmo_toggleFreeze();
	perfHome_now();
	ASSERT_EQ(activeParameters[PAR_REV_FREEZE], 0);
	perfHome_now();
	ASSERT_EQ(activeParameters[PAR_REV_FREEZE], 0);
	ASSERT_TRUE(is(20));
}

TEST(PH13_back_as_a_glide)
{
	int most = 0;
	setUp(5);
	put(20);
	bars(2);
	perfHome_now();
	setUp(6);
	for(size_t k = 0; k < KNOBS; k++)
		activeParameters[knob[k].par] = knob[k].home;
	filter = 64.f / 127.f;
	perfHome_glide();
	ASSERT_EQ(perfHome_bars(), 4);
	int voidUp = 0, dubUp = 0;
	while(now < 62) {
		step(&most);
		ASSERT_TRUE(!is(20));
		ASSERT_NEAR(filter, 64.f / 127.f, 1e-6);
		voidUp += activeParameters[PAR_FX_VOID] > 0;
		dubUp += activeParameters[PAR_FX_DUB] > 0;
		ASSERT_TRUE(!(dubUp > voidUp));		/* the bed first */
	}
	ASSERT_TRUE(voidUp > dubUp + 16);
	step(&most);
	step(&most);
	ASSERT_TRUE(is(20));
	ASSERT_TRUE(most <= 2);
	ASSERT_EQ(drops, 0);
	ASSERT_EQ(perfHome_moving(), 0);
	ASSERT_NEAR(filter, 64.f / 127.f, 1e-6);
	/* half-way there BAR< takes all of it home, and the setting is still the whole one */
	bars(1);
	perfHome_now();
	perfHome_glide();
	bars(2);
	ASSERT_TRUE(!is(20) && !home());
	perfHome_now();
	ASSERT_TRUE(home());
	ASSERT_EQ(perfHome_moving(), 0);
	perfHome_now();
	ASSERT_TRUE(is(20));
	/* and half-way home it comes back whole too */
	perfHome_glide();
	bars(2);
	perfHome_now();
	ASSERT_TRUE(home());
	perfHome_now();
	ASSERT_TRUE(is(20));
	perfHome_now();
}

TEST(PH14_which_setting_comes_back)
{
	setUp(5);
	put(20);
	bars(2);
	/* a turn just before the key counts */
	put(30);
	step(NULL);
	perfHome_now();
	perfHome_now();
	ASSERT_TRUE(is(30));
	perfHome_now();
	/* a slip of the hand on the way does not */
	activeParameters[PAR_FX_DUB] = 9;
	for(int i = 0; i < 6; i++)
		step(NULL);
	perfHome_now();
	ASSERT_TRUE(home());
	perfHome_now();
	ASSERT_TRUE(is(30));
	/* one that a hand closes knob by knob is there too, as it stood */
	put(40);
	bars(2);
	for(int v = 40; v >= 0; v--) {
		for(size_t k = 0; k < KNOBS; k++)
			if(activeParameters[knob[k].par] != knob[k].home)
				activeParameters[knob[k].par] = (uint8_t)((knob[k].home * (40 - v) + (int)(40 + 3 * k) * v) / 40);
		step(NULL);
	}
	ASSERT_TRUE(home());
	bars(3);
	perfHome_now();
	ASSERT_TRUE(is(40));
	perfHome_now();
}

TEST(PH15_the_way_into_the_other_kit_goes_home_and_stays)
{
	setUp(5);
	perfHome_now();
	ASSERT_EQ(perfHome_away(), 0);
	activeParameters[PAR_MORPH] = told[PAR_MORPH] = 30;
	ASSERT_EQ(perfHome_away(), 1);
	perfHome_now();
	ASSERT_EQ(activeParameters[PAR_MORPH], 0);
	ASSERT_EQ(told[PAR_MORPH], 0);
	ASSERT_EQ(perfHome_away(), 0);
	perfHome_now();		/* back: without it */
	ASSERT_EQ(activeParameters[PAR_MORPH], 0);
	perfHome_now();
}

TEST(PH16_the_steps_own_values)
{
	setUp(5);
	put(20);
	bars(2);
	stepsOf = VOI | DUB;
	/* the way home silences them, the way back brings them too */
	perfHome_now();
	ASSERT_TRUE(home());
	ASSERT_EQ(silent, VOI | SND | DUB);
	ASSERT_EQ(perfHome_away(), 0);
	perfHome_now();
	ASSERT_TRUE(is(20));
	ASSERT_EQ(silent, 0);
	perfHome_now();
	/* a hand that takes a knob has its steps too, the others stay silent */
	activeParameters[PAR_FX_DUB] = 1;
	perfHome_touch(PAR_FX_DUB);
	ASSERT_EQ(silent, VOI | SND);
	activeParameters[PAR_FX_VOID] = 1;	/* from outside: no key and no knob says so */
	perfHome_tick();
	ASSERT_EQ(silent, SND);
	activeParameters[PAR_FX_DUB] = activeParameters[PAR_FX_VOID] = 0;
	perfHome_tick();
	/* with every knob at home the steps alone are something to take home. What comes back is the whole setting, as ever */
	ASSERT_EQ(perfHome_away(), 1);
	perfHome_now();
	ASSERT_EQ(perfHome_away(), 0);
	ASSERT_EQ(silent, VOI | SND | DUB);
	perfHome_now();
	ASSERT_TRUE(is(20));
	ASSERT_EQ(silent, 0);
	/* with what was set of the bed while it was down and only the steps were heard */
	perfHome_now();
	silent = 0;
	activeParameters[PAR_BED_COLOUR] = 110;
	activeParameters[PAR_BED_GATE] = 31;
	perfHome_tick();
	ASSERT_EQ(perfHome_away(), 1);
	perfHome_now();
	ASSERT_TRUE(home());
	perfHome_now();
	ASSERT_EQ(activeParameters[PAR_BED_COLOUR], 110);
	ASSERT_EQ(activeParameters[PAR_BED_GATE], 31);
	ASSERT_EQ(activeParameters[PAR_FX_VOID], 20 + 3 * 2);
	put(20);
	bars(2);
	/* a glide silences them on its line, but for a knob in the hand */
	stepsOf = VOI | DUB;
	perfHome_glide();
	bars(1);
	ASSERT_EQ(silent, 0);
	perfHome_touch(PAR_FX_DUB);
	const uint8_t held = activeParameters[PAR_FX_DUB];
	bars(6);
	ASSERT_EQ(perfHome_moving(), 0);
	ASSERT_EQ(silent, VOI | SND);
	ASSERT_EQ(activeParameters[PAR_FX_DUB], held);
	ASSERT_EQ(activeParameters[PAR_FX_VOID], 0);
	perfHome_now();
	ASSERT_EQ(silent, VOI | SND | DUB);
}

TEST(PH17_what_is_no_setting)
{
	setUp(5);
	put(20);
	bars(2);
	perfHome_now();
	/* a filter shut for two bars, a freeze: gone home again, the bed is still what comes back */
	activeParameters[PAR_DJ_FILTER] = 9;
	activeParameters[PAR_REV_FREEZE] = 1;
	bars(3);
	perfHome_now();
	ASSERT_TRUE(home());
	perfHome_now();
	ASSERT_TRUE(is(20));
	perfHome_now();
	/* colour, movement and gate turned while the bed is down are its own when it comes */
	activeParameters[PAR_BED_COLOUR] = 100;
	activeParameters[PAR_BED_MOVE] = 90;
	activeParameters[PAR_BED_GATE] = 80;
	step(NULL);
	ASSERT_EQ(perfHome_away(), 0);
	perfHome_now();
	ASSERT_EQ(activeParameters[PAR_BED_COLOUR], 100);
	ASSERT_EQ(activeParameters[PAR_BED_MOVE], 90);
	ASSERT_EQ(activeParameters[PAR_BED_GATE], 80);
	ASSERT_EQ(activeParameters[PAR_FX_VOID], 20 + 3 * 2);
	perfHome_now();
	ASSERT_TRUE(home());		/* and that is no turn of a hand */
	step(NULL);
	perfHome_now();
	ASSERT_EQ(activeParameters[PAR_BED_COLOUR], 100);
	perfHome_now();
	/* the filter swept all along, never still for a bar, and the rest closed by hand: that setting stood, and it comes back */
	put(50);
	for(int i = 0; i < 48; i++) {
		activeParameters[PAR_DJ_FILTER] = (uint8_t)(30 + 5 * (i % 8));
		step(NULL);
	}
	for(size_t k = 0; k < KNOBS; k++)
		activeParameters[knob[k].par] = knob[k].home;
	bars(3);
	perfHome_now();
	ASSERT_TRUE(is(50));
	perfHome_now();
}

TEST(PH18_a_step_that_is_held)
{
	/* the display shows the step's own value for voi. The knob's is what goes home, what is remembered and what a
	 * glide moves; the shown one is the step's and stays */
	setUp(5);
	put(20);
	heldPar = PAR_FX_VOID;
	heldPot = 26;				/* as put(20) has it */
	activeParameters[PAR_FX_VOID] = 111;
	bars(3);
	perfHome_now();
	ASSERT_EQ(heldPot, 0);
	ASSERT_EQ(activeParameters[PAR_FX_VOID], 111);
	activeParameters[PAR_FX_VOID] = heldPot;	/* released */
	heldPar = 0;
	ASSERT_TRUE(home());
	perfHome_now();
	ASSERT_TRUE(is(20));
	/* on the way it is not the hand's */
	perfHome_glide();
	bars(1);
	heldPar = PAR_FX_VOID;
	heldPot = activeParameters[PAR_FX_VOID];
	activeParameters[PAR_FX_VOID] = 111;
	bars(1);
	ASSERT_TRUE(heldPot < 26);
	activeParameters[PAR_FX_VOID] = heldPot;
	heldPar = 0;
	bars(4);
	ASSERT_EQ(perfHome_moving(), 0);
	ASSERT_TRUE(home());
	/* nothing is up, but a step that is held shows something: nothing to take home */
	heldPar = PAR_FX_VOID;
	heldPot = 0;
	activeParameters[PAR_FX_VOID] = 111;
	ASSERT_EQ(perfHome_away(), 0);
	/* and a turn that goes into the step is none of the knob's, on the way either */
	silent = VOI;
	perfHome_glide();
	perfHome_touch(PAR_FX_VOID);
	ASSERT_EQ(silent, 0);
	activeParameters[PAR_FX_VOID] = heldPot;
	heldPar = 0;
	bars(6);
	ASSERT_TRUE(is(20));
	perfHome_now();
}

TEST(PH19_a_knob_at_its_end_and_a_clock_that_stops)
{
	/* turned against its end it does not move, and it is in the hand */
	setUp(5);
	activeParameters[PAR_FX_VOID] = 127;
	perfHome_glide();
	bars(1);
	const uint8_t at = activeParameters[PAR_FX_VOID];
	perfHome_touch(PAR_FX_VOID);
	bars(6);
	ASSERT_EQ(activeParameters[PAR_FX_VOID], at);
	ASSERT_EQ(activeParameters[PAR_FX_DUB], 0);
	perfHome_now();
	/* any other knob of the page is none of its business */
	perfHome_touch(PAR_BPM);
	/* the clock from outside goes away on the way: there at once, as with STOP; and from then on a glide takes two
	 * seconds, for no line comes */
	setUp(5);
	perfHome_glide();
	step(NULL);
	lost = 1;
	perfHome_tick();
	ASSERT_EQ(perfHome_moving(), 0);
	ASSERT_TRUE(home());
	perfHome_glide();
	ASSERT_EQ(perfHome_bars(), 0);
	for(int i = 0; i < 500; i++) {
		perfHome_tick();
		systick_ticks += 5u * TICK;
	}
	ASSERT_EQ(perfHome_moving(), 0);
	ASSERT_TRUE(!home());
	lost = 0;
	perfHome_now();
}

TEST(PH20_an_echo_that_rings_on)
{
	setUp(5);
	put(20);
	bars(2);
	perfHome_now();
	/* its knob is at 0, and it goes on: BAR< cuts it and brings nothing back; BAR> brings the setting */
	const int cut = drops;
	rings = 1;
	ASSERT_EQ(perfHome_away(), 1);
	perfHome_now();
	ASSERT_EQ(drops, cut + 1);
	ASSERT_TRUE(home());
	perfHome_glide();
	bars(6);
	rings = 0;
	ASSERT_EQ(perfHome_moving(), 0);
	ASSERT_TRUE(is(20));
	perfHome_now();
}

TEST(PH21_it_arrives_as_another_pattern_begins)
{
	/* the steps of that pattern have played when the knobs get there, in the main loop: they are heard. The next time they
	 * are silent, and at once they always are */
	for(int fresh = 0; fresh < 2; fresh++) {
		setUp(5);
		put(20);
		bars(2);
		stepsOf = VOI;
		perfHome_glide();
		newAt = fresh ? seq_nextLine(64, 32) : UINT32_MAX;
		bars(6);
		ASSERT_EQ(perfHome_moving(), 0);
		ASSERT_TRUE(home());
		ASSERT_EQ(silent, fresh ? 0 : VOI | SND | DUB);
		ASSERT_EQ(perfHome_away(), fresh);
		newAt = UINT32_MAX;
		silent = 0;
		perfHome_glide();
		bars(6);
		ASSERT_TRUE(home());
		ASSERT_EQ(silent, VOI | SND | DUB);
		perfHome_now();
	}
	put(20);
	perfHome_glide();
	newAt = seq_nextLine(64, 32);
	while(now + 1 < newAt)
		step(NULL);
	now++;
	systick_ticks = (systick_ticks + STEP_MS - 1u) / STEP_MS * STEP_MS;
	ASSERT_EQ(perfHome_boundary(now, 1), 1);		/* the sequencer takes back what the pattern before has in the sound */
	perfHome_now();
	ASSERT_TRUE(home());
	ASSERT_EQ(silent, VOI | SND | DUB);
	newAt = UINT32_MAX;
}

TEST(PH21b_what_the_pattern_before_has_in_the_sound_goes_home_with_the_knobs)
{
	/* only on the way home, only at its line, only with another pattern */
	for(int back = 0; back < 2; back++)
		for(int fresh = 0; fresh < 2; fresh++) {
			setUp(5);
			put(20);
			bars(2);
			if(back)
				perfHome_now();
			ASSERT_EQ(perfHome_boundary(now, 1), 0);	/* nothing is on its way */
			perfHome_glide();
			const uint32_t line = seq_nextLine(64, 32);
			while(now + 1 < line) {
				step(NULL);
				ASSERT_EQ(perfHome_boundary(now, 1), 0);
			}
			now++;
			systick_ticks = (systick_ticks + STEP_MS - 1u) / STEP_MS * STEP_MS;
			ASSERT_EQ(perfHome_boundary(now, (uint8_t)fresh), fresh && !back);
			perfHome_tick();
			ASSERT_EQ(perfHome_moving(), 0);
			ASSERT_EQ(home(), !back);
			if(!home())
				perfHome_now();
		}
}

TEST(PH22_the_way_into_the_other_kit_in_the_hand)
{
	/* turned while the knobs go home it stays where the hand has it, as any of them; turned before, it goes home */
	for(int hand = 0; hand < 2; hand++) {
		setUp(5);
		activeParameters[PAR_MORPH] = 30;
		perfHome_touch(PAR_MORPH);
		perfHome_glide();
		bars(1);
		if(hand) {
			activeParameters[PAR_MORPH] = 90;
			perfHome_touch(PAR_MORPH);
		}
		bars(5);
		ASSERT_EQ(perfHome_moving(), 0);
		ASSERT_EQ(activeParameters[PAR_MORPH], hand ? 90 : 0);
		ASSERT_EQ(perfHome_away(), hand);
	}
	/* BAR< takes it home from there, and so does the next glide */
	perfHome_glide();
	bars(6);
	ASSERT_EQ(activeParameters[PAR_MORPH], 0);
	activeParameters[PAR_MORPH] = 30;
	perfHome_glide();
	bars(1);
	perfHome_touch(PAR_MORPH);
	perfHome_now();
	ASSERT_EQ(activeParameters[PAR_MORPH], 0);
}

TEST_MAIN()
