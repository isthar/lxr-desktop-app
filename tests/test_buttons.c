/*
 * test_buttons.c
 *
 * Host test of the front-panel button logic (Core/Src/buttonHandler.c, task
 * E2.7). The firmware file is compiled as it is, against the stand-in headers in
 * tests/stubs/ and the stand-in functions below, which record what it asks the
 * menu, the LEDs and the sequencer to do. The test presses buttons the way the
 * panel scan (IO/DIO.c) does: the input bit first, then the handler call.
 *
 * fw 1.7 put SEQ_CONFIG (11, a step button number) into the button mode when
 * SHIFT + step 12 opened the global menu. 11 is also SELECT_MODE_LAST_STEP_ALL,
 * so a step button pressed without SHIFT there set the length of every track.
 *
 * SHIFT + a select button held in voice mode arms automation step
 * selectedStep * 8 + button (E4.6). fw 1.7 armed it also past the 64 steps of a
 * track, up to 127: it played the lock of a step of the next track while the
 * button was held, and a knob turn wrote that step.
 *
 * Copyright (C) 2026 Tomasz Krzywicki
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * Licensed under the GNU General Public License version 3, with the additional
 * permission and terms in NOTICE.md. See LICENSE and NOTICE.md in the root of
 * the repository.
 */
#include "seqc_test.h"

#include "buttonHandler.h"
#include "frontPanelParser_ui.h"
#include "IO/DIO.h"
#include "ledHandler.h"
#include "menu/copyClearTools.h"
#include "menu/menu.h"
#include "menu/screensaver.h"
#include "Preset/PresetManager.h"
#include "Soundengine/FxBus.h"
#include "Soundengine/globals.h"
#include "Soundengine/MIDI/playTarget.h"
#include "Soundengine/Sequencer/sequencer.h"

//------------------------------------------------------------------------------
// What the test looks at
//------------------------------------------------------------------------------
static uint8_t trackLength[NUM_TRACKS];	/* seq_setTrackLength() / seq_getTrackLength() */
static int setTrackLengthCalls;
static int toggleMainStepCalls;
static int updateSeqLedsCalls;
static int switchSubPageCalls;
static uint8_t lastSubPage;		/* LICHOMAT v0.4: menu_switchSubPage(), read back by menu_getSubPage() */
static uint8_t blinking[256];		/* led_setBlinkLed() per LED number */
static int armCalls;			/* ARM_AUTOMATION_STEP sent with the arm bit */
static uint8_t armedStep;		/* the step of the last one */
static uint8_t armedNow;		/* and it has not been disarmed */

//------------------------------------------------------------------------------
// Firmware state that buttonHandler.c reads and writes
//------------------------------------------------------------------------------
uint8_t din_inputData[NUM_INPUTS / 8];
volatile uint32_t systick_ticks;
uint8_t activeParameters[NUM_PARAMS];
uint8_t menu_activePage;
uint8_t menu_activeVoice;
uint8_t menu_activeBar;
uint8_t menu_activePatternBank;
uint8_t menu_muteModeActive;
uint8_t menu_selectedPresetNr[NUM_PRESET_LOCATIONS];
uint32_t sucessTimer;
uint8_t copyClear_Mode;
uint8_t seq_activePattern;
PatternSet seq_patternSet;
FxBus fxBus;
TIM_HandleTypeDef htim2;
DWT_Type host_dwt;

//------------------------------------------------------------------------------
// Stand-ins for the functions it calls
//------------------------------------------------------------------------------
void seq_setTrackLength(uint8_t trackNr, uint8_t length)
{
	setTrackLengthCalls++;
	if (trackNr < NUM_TRACKS)
		trackLength[trackNr] = length;
}
uint8_t seq_getTrackLength(uint8_t trackNr) { return trackNr < NUM_TRACKS ? trackLength[trackNr] : 16; }
void seq_toggleMainStep(uint8_t voice, uint8_t stepNr, uint8_t patternNr)
{
	(void)voice; (void)stepNr; (void)patternNr;
	toggleMainStepCalls++;
}
uint8_t seq_isMainStepActive(uint8_t voice, uint8_t mainStepNr, uint8_t pattern)
{
	(void)voice; (void)mainStepNr; (void)pattern;
	return 0;
}
uint8_t seq_getStepIndex(uint8_t trackNr) { (void)trackNr; return 255; }
void seq_addPatternToSong(uint8_t patternNr) { (void)patternNr; }
void seq_deleteRow(void) {}
void seq_insertRow(void) {}
void seq_setSongModeEnabled(uint8_t onOff) { (void)onOff; }
PatternSet *get_seq_patternSet_p(void) { return &seq_patternSet; }

void menu_switchPage(uint8_t pageNr) { menu_activePage = pageNr; }
static uint8_t lastToggle;
void menu_switchSubPage(uint8_t subPageNr, uint8_t toggle) { lastToggle = toggle; lastSubPage = subPageNr; switchSubPageCalls++; }
uint8_t menu_getSubPage(void) { return lastSubPage; }
uint8_t menu_getActivePage(void) { return menu_activePage; }
uint8_t menu_getActiveVoice(void) { return menu_activeVoice; }
void menu_setActiveVoice(uint8_t voiceNr) { menu_activeVoice = voiceNr; }
uint8_t menu_getViewedPattern(void) { return 0; }
void menu_setShownPattern(uint8_t patternNr) { (void)patternNr; }
void menu_setLoadSaveCategory(uint8_t cat) { (void)cat; }
static uint8_t globalSent[NUM_PARAMS];	/* what each parameter had last from menu_parseGlobalParam(), as in the sound */
void menu_parseGlobalParam(uint16_t paramNr, uint8_t value) { if (paramNr < NUM_PARAMS) globalSent[paramNr] = value; }
static int repaintCalls;
void menu_repaint(void) { repaintCalls++; }
static int firstScreenCalls;		/* LICHOMAT v0.11 */
void menu_firstScreen(void) { firstScreenCalls++; }
static int forgetCalls;
void seq_forgetTrackRhythm(uint8_t trackNr, uint8_t pattern) { (void)trackNr; (void)pattern; forgetCalls++; }
void menu_repaintAll(void) {}
void menu_resetActiveParameter(void) {}
/* LICHOMAT v0.13: the words on the display */
static char said[17];			/* the last menu_say(), "" after a look */
static int saidMs, helpState = -1;
void menu_say(const char *text, uint16_t ms) { snprintf(said, sizeof said, "%s", text); saidMs = ms; }
void menu_help(uint8_t on) { helpState = on; }
void menu_wordsTick(void) {}
static uint8_t playScreen;		/* LICHOMAT v0.14: the PLAY page's screen */
uint8_t menu_playScreen(void) { return playScreen; }
void menu_showPlayScreen(uint8_t n) { playScreen = n; }
uint8_t seq_isRunning(void) { return 1; }
static uint8_t away;			/* perfHome_away() */
uint8_t perfHome_away(void) { return away; }
static uint8_t gliding;			/* perfHome_moving() */
uint8_t perfHome_moving(void) { return gliding; }

static int blinkCalls;
static uint8_t shown[256];		/* v0.13: the LED itself; the real led_setBlinkLed() begins with a toggle */
void led_setBlinkLed(const uint8_t ledNr, const uint8_t onOff) { blinking[ledNr] = onOff; blinkCalls++; shown[ledNr] ^= onOff; }
void led_setValueTemp(uint8_t val, uint8_t ledNr) { shown[ledNr] = val; }
uint8_t led_isBlinking(uint8_t ledNr) { return blinking[ledNr]; }
void led_clearAllBlinkLeds(void) { memset(blinking, 0, sizeof blinking); }
void led_updateSeqLeds(void) { updateSeqLedsCalls++; }
uint8_t led_idx2StepLed(uint8_t idx)
{
	static const uint8_t leds[16] = { LED_STEP1, LED_STEP2, LED_STEP3, LED_STEP4, LED_STEP5, LED_STEP6,
		LED_STEP7, LED_STEP8, LED_STEP9, LED_STEP10, LED_STEP11, LED_STEP12, LED_STEP13, LED_STEP14,
		LED_STEP15, LED_STEP16 };
	return leds[idx % 16];
}
void led_clearSelectLeds(void) {}
void led_clearSequencerLeds(void) {}
void led_clearVoiceLeds(void) {}
void led_initPatternSelectLeds(void) {}
void led_setActiveSelectButton(uint8_t butNr) { (void)butNr; }
void led_setActiveVoice(uint8_t voiceNr) { (void)voiceNr; }
void led_setActiveVoiceLeds(uint8_t pattern) { (void)pattern; }
void led_setMode2(uint8_t status) { (void)status; }
static uint8_t ledValue[256];		/* led_setValue() per LED number */
void led_setValue(uint8_t val, uint8_t ledNr) { ledValue[ledNr] = shown[ledNr] = val; }
uint8_t led_isOn(uint8_t ledNr) { return ledValue[ledNr]; }
/** LICHOMAT v0.13: steps 1-8 as the panel shows them after a turn of the main loop: '-' off, 'o' on,
 * '*' blinking */
static const char *steps1to8(void)
{
	static char s[9];
	buttonHandler_tick();
	for (uint8_t i = 0; i < 8; i++) {
		const uint8_t led = led_idx2StepLed(i);
		s[i] = blinking[led] ? '*' : ledValue[led] ? 'o' : '-';
	}
	return s;
}
static int barLeds;			/* LICHOMAT v0.14 */
void led_updateBarLeds(void) { barLeds++; }

static int rollCalls;			/* LICHOMAT v0.4: SEQ_ROLL_ON_OFF sent */
static uint8_t lastRoll;		/* its data byte: voice, bit 4 on */
static int rollOns;			/* and those that begin one; a release ends one that never was */
void frontPanel_sendData(uint8_t status, uint8_t data1, uint8_t data2)
{
	if (status == SEQ_CC && data1 == SEQ_ROLL_ON_OFF) {
		rollCalls++;
		rollOns += (data2 & 0x10) != 0;
		lastRoll = data2;
	}
	if (status == ARM_AUTOMATION_STEP)
		armedNow = (data2 & 0x40) != 0;
	if (status == ARM_AUTOMATION_STEP && (data2 & 0x40)) {	/* buttonHandler.c ARM_AUTOMATION */
		armCalls++;
		armedStep = data1;
	}
}
void copyClear_armClearMenu(uint8_t isShown) { (void)isShown; }
void copyClear_copyTrack(void) {}
void copyClear_executeClear(void) {}
void copyClear_reset(void) {}
void copyClear_setDst(int8_t dst, uint8_t type) { (void)dst; (void)type; }
void copyClear_setSrc(int8_t src, uint8_t type) { (void)src; (void)type; }
uint8_t copyClear_srcSet(void) { return 0; }
void preset_loadDrumsetRam(uint8_t presetNr, uint8_t isMorph, uint8_t sendImmediate)
{
	(void)presetNr; (void)isMorph; (void)sendImmediate;
}
FRESULT preset_savePatternRAM(uint8_t presetNr) { (void)presetNr; return FR_OK; }
FRESULT preset_savePatternSD(uint8_t presetNr) { (void)presetNr; return FR_OK; }
void preset_touchTimer(PresetTimer type) { (void)type; }
void screensaver_touch(void) {}
HAL_StatusTypeDef HAL_TIM_Base_Start_IT(TIM_HandleTypeDef *htim) { (void)htim; return HAL_OK; }
HAL_StatusTypeDef HAL_TIM_Base_Stop_IT(TIM_HandleTypeDef *htim) { (void)htim; return HAL_OK; }
uint32_t HAL_RCC_GetHCLKFreq(void) { return 216000000u; }

//------------------------------------------------------------------------------
// Pressing buttons
//------------------------------------------------------------------------------
/** voice mode on the page of voice 1, every track 16 steps, nothing pressed */
static void reset(void)
{
	memset(din_inputData, 0, sizeof din_inputData);
	memset(trackLength, 16, sizeof trackLength);
	memset(blinking, 0, sizeof blinking);
	setTrackLengthCalls = 0;
	toggleMainStepCalls = 0;
	updateSeqLedsCalls = 0;
	switchSubPageCalls = 0;
	lastSubPage = 0;
	armCalls = 0;
	armedStep = 0;
	menu_activePage = VOICE1_PAGE;
	menu_activeVoice = 0;
	menu_activeBar = 0;
	copyClear_Mode = MODE_NONE;
	buttonHandler_setMode(SELECT_MODE_VOICE);
}

/* the panel scan updates din_inputData first; BUT_PAGE_DOWN has no input bit */
static void down(uint8_t button)
{
	if (button < NUM_INPUTS)
		din_inputData[button / 8] |= (uint8_t)(1u << (button & 7));
	buttonHandler_buttonPressed(button);
}

static void up(uint8_t button)
{
	if (button < NUM_INPUTS)
		din_inputData[button / 8] &= (uint8_t)~(1u << (button & 7));
	buttonHandler_buttonReleased(button);
}

static void press(uint8_t button)
{
	down(button);
	up(button);
}

/** press `button` while `modifier` (SHIFT, LOAD or SAVE) is held */
static void pressWith(uint8_t modifier, uint8_t button)
{
	down(modifier);
	press(button);
	up(modifier);
}

//------------------------------------------------------------------------------
// The global menu (SHIFT + step 12)
//------------------------------------------------------------------------------
TEST(buttons_global_menu_step_keeps_track_lengths)
{
	reset();
	pressWith(BUT_SHIFT, BUT_SEQ12);
	ASSERT_EQ(menu_activePage, MENU_MIDI_PAGE);
	ASSERT_TRUE(blinking[LED_STEP12]);

	press(BUT_SEQ5);			/* fw 1.7: every track became 5 steps long */
	ASSERT_EQ(setTrackLengthCalls, 0);
	for (int t = 0; t < NUM_TRACKS; t++)
		ASSERT_EQ(trackLength[t], 16);
	ASSERT_EQ(toggleMainStepCalls, 0);	/* and no step is set either */
	ASSERT_EQ(menu_activePage, MENU_MIDI_PAGE);
	ASSERT_TRUE(blinking[LED_STEP12]);
	ASSERT_EQ(buttonHandler_getMode(), SELECT_MODE_MENU);
}

TEST(buttons_global_menu_page_buttons_keep_the_menu_led)
{
	reset();
	pressWith(BUT_SHIFT, BUT_SEQ12);
	press(BUT_PAGE_UP);			/* fw 1.7 redrew the LEDs of the Last Step page */
	ASSERT_EQ(menu_activeBar, 1);
	ASSERT_EQ(updateSeqLedsCalls, 1);
	ASSERT_TRUE(blinking[LED_STEP12]);
	press(BUT_PAGE_DOWN);
	ASSERT_EQ(menu_activeBar, 0);
	ASSERT_EQ(updateSeqLedsCalls, 2);
	ASSERT_TRUE(blinking[LED_STEP12]);
	ASSERT_EQ(menu_activePage, MENU_MIDI_PAGE);
	ASSERT_EQ(setTrackLengthCalls, 0);
}

TEST(buttons_global_menu_other_buttons_stay_in_the_menu)
{
	reset();
	pressWith(BUT_SHIFT, BUT_SEQ12);
	press(BUT_SELECT1);			/* select buttons do nothing here */
	ASSERT_EQ(menu_activePage, MENU_MIDI_PAGE);
	ASSERT_EQ(switchSubPageCalls, 0);
	press(BUT_VOICE_3);			/* a voice button selects the voice, the menu stays */
	ASSERT_EQ(menu_activeVoice, 2);
	ASSERT_EQ(menu_activePage, MENU_MIDI_PAGE);
	pressWith(BUT_SHIFT, BUT_SEQ12);	/* the next page of the menu (menu.c) */
	ASSERT_EQ(menu_activePage, MENU_MIDI_PAGE);
	ASSERT_EQ(buttonHandler_getMode(), SELECT_MODE_MENU);
	press(BUT_SEQ16);
	ASSERT_EQ(setTrackLengthCalls, 0);
	ASSERT_EQ(toggleMainStepCalls, 0);
}

TEST(buttons_voice_mode_after_the_global_menu)
{
	reset();
	press(BUT_SEQ5);			/* voice mode: a step button sets a step */
	ASSERT_EQ(toggleMainStepCalls, 1);
	pressWith(BUT_SHIFT, BUT_SEQ12);
	press(BUT_MODE1);			/* back to the voice pages */
	ASSERT_EQ(menu_activePage, VOICE1_PAGE);
	ASSERT_EQ(buttonHandler_getMode(), SELECT_MODE_VOICE);
	press(BUT_SEQ5);
	ASSERT_EQ(toggleMainStepCalls, 2);
	ASSERT_EQ(setTrackLengthCalls, 0);
}

TEST(buttons_the_selected_voice_again_is_its_rhythm)
{
	reset();
	press(BUT_VOICE_3);
	ASSERT_EQ(menu_activePage, 2);
	ASSERT_EQ(buttonHandler_getMode(), SELECT_MODE_VOICE);
	press(BUT_VOICE_3);			/* the rhythm of voice 3 */
	ASSERT_EQ(menu_activePage, EUKLID_PAGE);
	ASSERT_EQ(buttonHandler_getMode(), SELECT_MODE_PAT_GEN);
	ASSERT_EQ(menu_activeVoice, 2);
	press(BUT_VOICE_5);			/* another voice: its rhythm */
	ASSERT_EQ(menu_activePage, EUKLID_PAGE);
	ASSERT_EQ(menu_activeVoice, 4);
	press(BUT_VOICE_5);			/* and its sound */
	ASSERT_EQ(menu_activePage, 4);
	ASSERT_EQ(buttonHandler_getMode(), SELECT_MODE_VOICE);
	pressWith(BUT_SHIFT, BUT_VOICE_5);	/* SHIFT still mutes */
	ASSERT_EQ(menu_activePage, 4);
	press(BUT_MODE1);			/* the step page: the voice button goes back to the sound */
	ASSERT_EQ(buttonHandler_getMode(), SELECT_MODE_STEP);
	press(BUT_VOICE_5);
	ASSERT_EQ(menu_activePage, 4);
	ASSERT_EQ(buttonHandler_getMode(), SELECT_MODE_VOICE);
}

TEST(buttons_a_step_is_a_hit_only_if_it_was_pressed_as_one)
{
	reset();
	press(BUT_VOICE_3);
	press(BUT_VOICE_3);
	ASSERT_EQ(buttonHandler_getMode(), SELECT_MODE_PAT_GEN);
	press(BUT_SEQ5);			/* the rhythm page: a hit by hand */
	ASSERT_EQ(toggleMainStepCalls, 1);
	down(BUT_SHIFT);			/* SHIFT + step 1 rotates; SHIFT goes up first */
	down(BUT_SEQ1);
	up(BUT_SHIFT);
	up(BUT_SEQ1);
	ASSERT_EQ(toggleMainStepCalls, 1);
	press(BUT_VOICE_3);			/* on the sound page the same */
	ASSERT_EQ(buttonHandler_getMode(), SELECT_MODE_VOICE);
	down(BUT_SHIFT);
	down(BUT_SEQ1);
	up(BUT_SHIFT);
	up(BUT_SEQ1);
	ASSERT_EQ(toggleMainStepCalls, 1);
	down(BUT_SEQ5);				/* held until its automation is armed, then the rhythm page */
	systick_ticks += 10000;
	buttonHandler_tick();
	ASSERT_TRUE(armedNow);
	press(BUT_VOICE_3);
	ASSERT_EQ(buttonHandler_getMode(), SELECT_MODE_PAT_GEN);
	up(BUT_SEQ5);
	ASSERT_EQ(toggleMainStepCalls, 1);
	ASSERT_TRUE(!armedNow);
	press(BUT_SEQ5);
	ASSERT_EQ(toggleMainStepCalls, 2);
	/* pressed on PLAY, up on the sound page: no hit, and its roll ends */
	press(BUT_MODE2);
	ASSERT_EQ(buttonHandler_getMode(), SELECT_MODE_PERF);
	down(BUT_SEQ5);
	ASSERT_EQ(lastRoll, 0x14);
	press(BUT_MODE1);
	ASSERT_EQ(buttonHandler_getMode(), SELECT_MODE_VOICE);
	up(BUT_SEQ5);
	ASSERT_EQ(toggleMainStepCalls, 2);
	ASSERT_EQ(lastRoll, 0x04);
}

TEST(buttons_a_step_that_is_up_ends_its_automation_on_any_page)
{
	reset();
	down(BUT_SEQ5);				/* tapped while the page changes: nothing is armed later */
	press(BUT_MODE2);
	up(BUT_SEQ5);
	systick_ticks += 10000;
	buttonHandler_tick();
	ASSERT_EQ(armCalls, 0);
	press(BUT_MODE1);
	down(BUT_SEQ5);				/* armed, and up on PLAY; armed, and up under SHIFT */
	systick_ticks += 10000;
	buttonHandler_tick();
	ASSERT_TRUE(armedNow);
	press(BUT_MODE2);
	up(BUT_SEQ5);
	ASSERT_TRUE(!armedNow);
	press(BUT_MODE1);
	down(BUT_SEQ5);
	systick_ticks += 10000;
	buttonHandler_tick();
	down(BUT_SHIFT);
	up(BUT_SEQ5);
	up(BUT_SHIFT);
	ASSERT_TRUE(!armedNow);
	ASSERT_EQ(toggleMainStepCalls, 0);
}

TEST(buttons_a_select_button_from_play)
{
	reset();
	press(BUT_VOICE_3);
	press(BUT_MODE2);
	ASSERT_EQ(menu_activePage, PERF_PAGE);
	firstScreenCalls = 0;
	press(BUT_SELECT1);			/* the sound page, its first screen */
	ASSERT_EQ(menu_activePage, 2);
	ASSERT_EQ(lastToggle, 0);
	ASSERT_EQ(firstScreenCalls, 1);
	press(BUT_SELECT1);			/* again: the other screen */
	ASSERT_EQ(lastToggle, 1);
	press(BUT_VOICE_3);			/* the selected voice again: its rhythm, from here too */
	ASSERT_EQ(menu_activePage, EUKLID_PAGE);
	ASSERT_EQ(buttonHandler_getMode(), SELECT_MODE_PAT_GEN);
	repaintCalls = 0;
	pressWith(BUT_SHIFT, BUT_SEQ2);		/* the page shows what SHIFT did to the track */
	ASSERT_TRUE(repaintCalls >= 1);
	repaintCalls = 0;
	pressWith(BUT_SHIFT, BUT_PAGE_UP);
	ASSERT_TRUE(repaintCalls >= 1);
	forgetCalls = 0;
	pressWith(BUT_COPY, BUT_PAGE_UP);	/* a copied bar is the track's own */
	ASSERT_EQ(forgetCalls, 1);
}

TEST(buttons_load_or_save_with_step_12_does_nothing)
{
	reset();
	pressWith(BUT_MODE3, BUT_SEQ12);	/* LOAD + step 12 */
	pressWith(BUT_MODE4, BUT_SEQ12);	/* SAVE + step 12 */
	ASSERT_EQ(menu_activePage, VOICE1_PAGE);
	ASSERT_EQ(buttonHandler_getMode(), SELECT_MODE_VOICE);
	ASSERT_EQ(setTrackLengthCalls, 0);
	ASSERT_EQ(toggleMainStepCalls, 0);
}

//------------------------------------------------------------------------------
// The Last Step page (SHIFT + step 14) keeps its two modes
//------------------------------------------------------------------------------
TEST(buttons_last_step_track_sets_the_active_track)
{
	reset();
	menu_activeVoice = 2;
	pressWith(BUT_SHIFT, BUT_SEQ14);
	ASSERT_EQ(menu_activePage, MENU_LAST_STEP_PAGE);
	ASSERT_EQ(buttonHandler_getMode(), SELECT_MODE_LAST_STEP_TRACK);
	press(BUT_SEQ5);
	ASSERT_EQ(setTrackLengthCalls, 1);
	for (int t = 0; t < NUM_TRACKS; t++)
		ASSERT_EQ(trackLength[t], t == 2 ? 5 : 16);
}

TEST(buttons_last_step_all_sets_every_track)
{
	reset();
	pressWith(BUT_SHIFT, BUT_SEQ14);
	pressWith(BUT_SHIFT, BUT_SEQ14);	/* the second press: all tracks */
	ASSERT_EQ(buttonHandler_getMode(), SELECT_MODE_LAST_STEP_ALL);
	press(BUT_SEQ5);
	ASSERT_EQ(setTrackLengthCalls, NUM_TRACKS);
	for (int t = 0; t < NUM_TRACKS; t++)
		ASSERT_EQ(trackLength[t], 5);
}

TEST(buttons_last_step_from_the_global_menu_starts_with_one_track)
{
	reset();
	pressWith(BUT_SHIFT, BUT_SEQ12);
	pressWith(BUT_SHIFT, BUT_SEQ14);	/* as in fw 1.7: the active track first */
	ASSERT_EQ(menu_activePage, MENU_LAST_STEP_PAGE);
	ASSERT_EQ(buttonHandler_getMode(), SELECT_MODE_LAST_STEP_TRACK);
	press(BUT_SEQ3);
	ASSERT_EQ(setTrackLengthCalls, 1);
	ASSERT_EQ(trackLength[0], 3);
	ASSERT_EQ(trackLength[1], 16);
}

//------------------------------------------------------------------------------
// SHIFT + a held select button arms an automation step (E4.6)
//------------------------------------------------------------------------------
/** no parameter locks in the first two tracks of pattern 0, as after a clear */
static void clearLocks(void)
{
	for (int t = 0; t < 2; t++)
		for (int s = 0; s < NUM_STEPS; s++) {
			seq_patternSet.seq_subStepPattern[0][t][s].param1Nr = NO_AUTOMATION;
			seq_patternSet.seq_subStepPattern[0][t][s].param2Nr = NO_AUTOMATION;
		}
}

/** hold SHIFT and select button `select` for longer than BUTTON_TIMEOUT */
static void holdShiftAndSelect(uint8_t select)
{
	down(BUT_SHIFT);
	down(select);
	systick_ticks += BUTTON_TIMEOUT + 1;
	buttonHandler_tick();
}

static void releaseShiftAndSelect(uint8_t select)
{
	up(select);
	up(BUT_SHIFT);
}

TEST(buttons_automation_step_in_range)
{
	/* step 1 selected: select 3 arms step 3 of the voice, as in fw 1.7 (step 1 * 8
	 * + 2, a leftover of 8 sub-steps per step), and plays its lock while held */
	reset();
	clearLocks();
	press(BUT_SEQ1);
	ASSERT_EQ(buttonHandler_selectedStep, 0);
	seq_patternSet.seq_subStepPattern[0][0][2].param1Nr = 10;	/* parameter 9 */
	seq_patternSet.seq_subStepPattern[0][0][2].param1Val = 99;
	activeParameters[9] = 3;
	holdShiftAndSelect(BUT_SELECT3);
	ASSERT_EQ(armCalls, 1);
	ASSERT_EQ(armedStep, 2);
	ASSERT_EQ(activeParameters[9], 99);
	releaseShiftAndSelect(BUT_SELECT3);
	ASSERT_EQ(activeParameters[9], 3);
}

/** a step's place k as the sequencer keeps it: a parameter below 128 one higher */
static void lock(int track, int step, int k, uint8_t nr, uint8_t value)
{
	Step *s = &seq_patternSet.seq_subStepPattern[0][track][step];
	*(k ? &s->param2Nr : &s->param1Nr) = nr;
	*(k ? &s->param2Val : &s->param1Val) = value;
}

TEST(buttons_held_step_shows_what_its_own_track_locks)
{
	/* LICHOMAT v0.14: fw 1.7 looked at the kick's step on every track, and took 200 for 199 */
	reset();
	clearLocks();
	for (int t = 2; t < NUM_TRACKS; t++)
		for (int s = 0; s < NUM_STEPS; s++)
			lock(t, s, 0, NO_AUTOMATION, 0), lock(t, s, 1, NO_AUTOMATION, 0);
	press(BUT_SEQ1);
	for (int p = 0; p < NUM_PARAMS; p++)
		activeParameters[p] = 11;
	menu_activeVoice = 3;
	lock(0, 2, 0, 10, 99);				/* the kick's: 9 */
	lock(3, 2, 0, 200, 88);				/* the snare's: 200, and voi */
	lock(3, 2, 1, PLAY_TARGET_FIRST, 77);
	holdShiftAndSelect(BUT_SELECT3);
	for (int p = 0; p < NUM_PARAMS; p++)
		ASSERT_EQ(activeParameters[p], p == 200 ? 88 : p == PAR_FX_VOID ? 77 : 11);
	releaseShiftAndSelect(BUT_SELECT3);
	for (int p = 0; p < NUM_PARAMS; p++)
		ASSERT_EQ(activeParameters[p], 11);
	/* both places with one parameter: the knob's own value comes back */
	lock(3, 2, 1, 200, 55);
	holdShiftAndSelect(BUT_SELECT3);
	releaseShiftAndSelect(BUT_SELECT3);
	ASSERT_EQ(activeParameters[200], 11);
}

/** a knob turns p to v while a step is held, as menu_parseKnobValue() does it */
static int lockPlace;				/* seq_setActiveAutomationTrack() */
void seq_setActiveAutomationTrack(uint8_t trackNr) { lockPlace = trackNr; }
static int turnLocked(uint16_t p, uint8_t v)
{
	buttonHandler_lockParameter(p);
	activeParameters[p] = v;
	return lockPlace;
}

TEST(buttons_held_step_takes_two_parameters)
{
	reset();
	clearLocks();
	press(BUT_SEQ1);
	for (int p = 0; p < NUM_PARAMS; p++)
		activeParameters[p] = 11;
	for (int round = 0; round < 3; round++) {	/* each held step begins anew */
		holdShiftAndSelect(BUT_SELECT3);
		ASSERT_EQ(turnLocked(30, 1), 0);
		ASSERT_EQ(turnLocked(30, 2), 0);
		ASSERT_EQ(turnLocked(140, 3), 1);
		ASSERT_EQ(turnLocked(30, 4), 0);
		/* a third takes the place of the first, and that knob is as it was; nothing is cleared elsewhere */
		lock(0, 40, 0, 10, 99);
		lock(1, 41, 1, 10, 98);
		ASSERT_EQ(turnLocked(50, 5), 0);
		ASSERT_EQ(activeParameters[30], 11);
		ASSERT_EQ(turnLocked(60, 6), 1);
		ASSERT_EQ(activeParameters[140], 11);
		ASSERT_EQ(turnLocked(50, 7), 0);
		ASSERT_EQ(seq_patternSet.seq_subStepPattern[0][0][40].param1Nr, 10);
		ASSERT_EQ(seq_patternSet.seq_subStepPattern[0][1][41].param2Nr, 10);
		releaseShiftAndSelect(BUT_SELECT3);
		for (int p = 0; p < NUM_PARAMS; p++)
			ASSERT_EQ(activeParameters[p], 11);
	}
	/* a step that has one keeps it, the next goes beside it */
	lock(0, 2, 0, 31, 20);
	holdShiftAndSelect(BUT_SELECT3);
	ASSERT_EQ(turnLocked(50, 5), 1);
	ASSERT_EQ(turnLocked(30, 6), 0);
	releaseShiftAndSelect(BUT_SELECT3);
	ASSERT_EQ(activeParameters[30], 11);
	ASSERT_EQ(activeParameters[50], 11);
}

TEST(buttons_held_step_leaves_the_pots_their_own_values)
{
	/* LICHOMAT v0.14: what goes by where a pot stands (the way home, a step's end) finds that while the step shows its own;
	 * and one that a third parameter puts out, heard while it was turned (the dirt), is heard where it stands again */
	reset();
	clearLocks();
	press(BUT_SEQ1);
	for (int p = 0; p < NUM_PARAMS; p++)
		activeParameters[p] = globalSent[p] = 11;
	ASSERT_TRUE(buttonHandler_pot(PAR_FX_VOID) == &activeParameters[PAR_FX_VOID]);
	lock(0, 2, 0, PLAY_TARGET_FIRST, 77);
	holdShiftAndSelect(BUT_SELECT3);
	ASSERT_EQ(activeParameters[PAR_FX_VOID], 77);
	ASSERT_EQ(*buttonHandler_pot(PAR_FX_VOID), 11);
	ASSERT_TRUE(buttonHandler_pot(PAR_FX_DUB) == &activeParameters[PAR_FX_DUB]);
	*buttonHandler_pot(PAR_FX_VOID) = 3;		/* BAR< */
	turnLocked(PAR_FX_DIRT, 50);
	menu_parseGlobalParam(PAR_FX_DIRT, 50);
	turnLocked(PAR_BED_MOVE, 60);
	turnLocked(PAR_BED_GATE, 70);
	ASSERT_EQ(activeParameters[PAR_FX_DIRT], 11);
	ASSERT_EQ(globalSent[PAR_FX_DIRT], 11);
	ASSERT_EQ(activeParameters[PAR_FX_VOID], 3);
	ASSERT_EQ(globalSent[PAR_FX_VOID], 3);
	releaseShiftAndSelect(BUT_SELECT3);
	ASSERT_EQ(activeParameters[PAR_BED_MOVE], 11);
	ASSERT_EQ(activeParameters[PAR_BED_GATE], 11);
	ASSERT_TRUE(buttonHandler_pot(PAR_BED_MOVE) == &activeParameters[PAR_BED_MOVE]);
}

TEST(buttons_automation_step_past_63_is_not_armed)
{
	/* step 10 selected: fw 1.7 armed step 9 * 8 + 7 = 79, past the 64 steps of the
	 * track, which is step 16 of the next track in memory: it played that step's
	 * lock while held and a knob turn wrote that step */
	reset();
	clearLocks();
	press(BUT_SEQ10);
	ASSERT_EQ(buttonHandler_selectedStep, 9);
	seq_patternSet.seq_subStepPattern[0][1][15].param1Nr = 10;
	seq_patternSet.seq_subStepPattern[0][1][15].param1Val = 99;
	activeParameters[9] = 3;
	holdShiftAndSelect(BUT_SELECT8);
	ASSERT_EQ(armCalls, 0);
	ASSERT_EQ(activeParameters[9], 3);
	releaseShiftAndSelect(BUT_SELECT8);
	ASSERT_EQ(activeParameters[9], 3);
	ASSERT_EQ(armCalls, 0);
}

//------------------------------------------------------------------------------
// LICHOMAT v0.2 (plan V9): SHIFT + step 1 and 2 rotate the selected track
//------------------------------------------------------------------------------
static int rotateCalls;
static uint8_t rotateTrack, rotatePattern;
static int8_t rotateDir;
void seq_rotateTrack(uint8_t trackNr, uint8_t pattern, int8_t dir)
{
	rotateCalls++;
	rotateTrack = trackNr;
	rotatePattern = pattern;
	rotateDir = dir;
}

TEST(buttons_shift_step1_and_step2_rotate_the_active_track)
{
	reset();
	rotateCalls = 0;
	menu_activeVoice = 3;
	pressWith(BUT_SHIFT, BUT_SEQ1);
	ASSERT_EQ(rotateCalls, 1);
	ASSERT_EQ(rotateTrack, 3);
	ASSERT_EQ(rotatePattern, 0);
	ASSERT_EQ(rotateDir, -1);
	pressWith(BUT_SHIFT, BUT_SEQ2);
	ASSERT_EQ(rotateCalls, 2);
	ASSERT_EQ(rotateDir, 1);
	ASSERT_EQ(toggleMainStepCalls, 0);	/* no step changed */
	ASSERT_TRUE(updateSeqLedsCalls >= 2);	/* the step LEDs show the result */
	press(BUT_SEQ1);			/* without SHIFT: a step, no rotation */
	ASSERT_EQ(rotateCalls, 2);
}

//------------------------------------------------------------------------------
// LICHOMAT v0.3 (plan P5, P6): fill and mute scenes in the performance mode
//------------------------------------------------------------------------------
static int fillCalls, recallCalls, storeCalls;
static uint8_t fillOn, recallScene, storeScene;
void seq_setFill(uint8_t on) { fillCalls++; fillOn = on; }
uint8_t seq_recallMuteScene(uint8_t scene) { recallCalls++; recallScene = scene; return 1; }
void seq_storeMuteScene(uint8_t scene) { storeCalls++; storeScene = scene; }
static uint8_t appliedSerial;		/* seq_appliedMuteScene(): the count of applied scenes */
uint8_t seq_appliedMuteScene(uint8_t *mutes) { *mutes = 0; return appliedSerial; }

static void enterPerf(void)
{
	reset();
	press(BUT_MODE2);
	fillCalls = recallCalls = storeCalls = 0;
}

TEST(buttons_perf_step8_holds_fill)
{
	enterPerf();
	ASSERT_EQ(buttonHandler_getMode(), SELECT_MODE_PERF);	/* the state struct is static */
	down(BUT_SEQ8);
	ASSERT_EQ(fillCalls, 1);
	ASSERT_EQ(fillOn, 1);
	up(BUT_SEQ8);
	ASSERT_EQ(fillCalls, 2);
	ASSERT_EQ(fillOn, 0);
	down(BUT_SEQ8); down(BUT_SHIFT); up(BUT_SEQ8);	/* SHIFT while held: the release ends it */
	ASSERT_EQ(fillOn, 0);
	up(BUT_SHIFT);
	down(BUT_SEQ8); down(BUT_MODE3); up(BUT_SEQ8);	/* LOAD too */
	ASSERT_EQ(fillOn, 0);
	up(BUT_MODE3);
	ASSERT_EQ(fillCalls, 6);
}

TEST(buttons_voice_mode_step8_is_no_fill)
{
	enterPerf();
	press(BUT_MODE1);
	press(BUT_SEQ8);
	ASSERT_EQ(fillCalls, 0);
}

TEST(buttons_perf_steps_9_to_16_recall_and_copy_stores)
{
	enterPerf();
	press(BUT_SEQ9);
	ASSERT_EQ(recallCalls, 1);
	ASSERT_EQ(recallScene, 0);
	press(BUT_SEQ16);
	ASSERT_EQ(recallCalls, 2);
	ASSERT_EQ(recallScene, 7);
	pressWith(BUT_COPY, BUT_SEQ11);
	ASSERT_EQ(storeCalls, 1);
	ASSERT_EQ(storeScene, 2);
	ASSERT_EQ(recallCalls, 2);
	ASSERT_EQ(copyClear_Mode, MODE_NONE);
	press(BUT_SEQ8);				/* fill, not a scene */
	ASSERT_EQ(recallCalls, 2);
	ASSERT_EQ(storeCalls, 1);
}

// the P5-P8 review: the release of step 8 in another mode ends fill, but leaves that mode's
// step 8 LED alone
TEST(buttons_fill_release_in_voice_mode_keeps_the_step_led)
{
	enterPerf();
	down(BUT_SEQ8);
	ASSERT_EQ(fillOn, 1);
	press(BUT_MODE1);
	ledValue[LED_STEP8] = 0x55;
	up(BUT_SEQ8);
	ASSERT_EQ(fillOn, 0);
	ASSERT_EQ(ledValue[LED_STEP8], 0x55);
}

// the P5-P8 review: a scene that applies in another mode (here the FX mode, which blinks step
// 15's LED itself) stops no blink; back in the performance mode a waiting recall blinks again
TEST(buttons_scene_apply_leaves_other_modes_blinking)
{
	enterPerf();
	press(BUT_SEQ15);
	ASSERT_EQ(blinking[LED_STEP15], 1);
	pressWith(BUT_SHIFT, BUT_SEQ15);		/* the FX mode */
	ASSERT_EQ(blinking[LED_STEP15], 1);
	appliedSerial++;
	buttonHandler_tick();
	ASSERT_EQ(blinking[LED_STEP15], 1);
	press(BUT_MODE2);
	ASSERT_EQ(blinking[LED_STEP15], 0);		/* applied: no blink */
}

TEST(buttons_scene_blink_back_after_a_mode_change)
{
	enterPerf();
	press(BUT_SEQ10);
	ASSERT_EQ(blinking[LED_STEP10], 1);
	press(BUT_MODE1);
	press(BUT_MODE2);
	ASSERT_EQ(blinking[LED_STEP10], 1);		/* still waiting */
	appliedSerial++;
	buttonHandler_tick();
	ASSERT_EQ(blinking[LED_STEP10], 0);
}

TEST(buttons_voice_mode_steps_do_not_recall_scenes)
{
	enterPerf();
	press(BUT_MODE1);
	press(BUT_SEQ9);
	ASSERT_EQ(recallCalls, 0);
}

//------------------------------------------------------------------------------
// LICHOMAT v0.4 (plan A4, D37): SHIFT + step 15 on the FX page steps the slot's
// sub-page -> reverb (6) -> rumble (7) -> the slot's
//------------------------------------------------------------------------------
TEST(buttons_fx_page_cycles_reverb)
{
	reset();
	fxBus.fxType = 4;
	pressWith(BUT_SHIFT, BUT_SEQ15);		/* fw 1.7: the slot's sub-page */
	ASSERT_EQ(menu_activePage, FX_MODE_PAGE);
	ASSERT_EQ(lastSubPage, 4);
	pressWith(BUT_SHIFT, BUT_SEQ15);
	ASSERT_EQ(lastSubPage, 6);
	pressWith(BUT_SHIFT, BUT_SEQ15);
	ASSERT_EQ(lastSubPage, 7);
	pressWith(BUT_SHIFT, BUT_SEQ15);
	ASSERT_EQ(lastSubPage, 4);
	ASSERT_EQ(menu_activePage, FX_MODE_PAGE);
	ASSERT_EQ(buttonHandler_getMode(), SELECT_MODE_FX);
	ASSERT_TRUE(blinking[LED_STEP15]);
	pressWith(BUT_SHIFT, BUT_SEQ15);
	ASSERT_EQ(lastSubPage, 6);
	press(BUT_SELECT1);				/* a select button still returns to voice mode */
	ASSERT_EQ(buttonHandler_getMode(), SELECT_MODE_VOICE);
	ASSERT_TRUE(menu_activePage != FX_MODE_PAGE);
	fxBus.fxType = 0;
}

//------------------------------------------------------------------------------
// LICHOMAT v0.4 (plan A8, D37): SHIFT + step 3 in the performance mode toggles the freeze
//------------------------------------------------------------------------------
static int freezeCalls;
void atmo_toggleFreeze(void)
{
	freezeCalls++;
	activeParameters[PAR_REV_FREEZE] = !activeParameters[PAR_REV_FREEZE];
}

TEST(buttons_perf_shift_tap_keeps_a_rolls_led)
{
	/* v0.4 review: step 3 held (its roll on, its LED on), SHIFT tapped: v0.14: SHIFT's keys are lit beside
	 * it, and on SHIFT's release it shows the roll again while step 3 is held, and its usual 0 once it is up */
	enterPerf();
	rollCalls = 0;
	down(BUT_SEQ3);
	ASSERT_EQ(rollCalls, 1);
	ASSERT_EQ(lastRoll, 0x12);
	ASSERT_EQ(ledValue[LED_STEP3], 1);
	down(BUT_SHIFT);
	ASSERT_EQ(strcmp(steps1to8(), "--o----o"), 0);
	up(BUT_SHIFT);
	ASSERT_EQ(strcmp(steps1to8(), "--o-----"), 0);	/* the roll goes on */
	ASSERT_EQ(lastRoll, 0x12);
	up(BUT_SEQ3);
	ASSERT_EQ(lastRoll, 0x02);
	ASSERT_EQ(ledValue[LED_STEP3], 0);
	/* a key of SHIFT's held as a roll and let go under SHIFT: the roll ends there, the LED is SHIFT's */
	down(BUT_SEQ5);
	down(BUT_SHIFT);
	steps1to8();
	up(BUT_SEQ5);
	ASSERT_EQ(lastRoll, 0x04);
	ASSERT_EQ(strcmp(steps1to8(), "-------o"), 0);
	up(BUT_SHIFT);
	ASSERT_EQ(strcmp(steps1to8(), "--------"), 0);
}

//------------------------------------------------------------------------------
// LICHOMAT v0.14: the BAR keys in the performance mode, the pots home and back; behind SHIFT there is only the
// pattern's undo (v0.9, plan v0.9 S4)
//------------------------------------------------------------------------------
static int undoCalls;
/* the way home and back, tested in test_perfhome.c */
static int homeCalls, glideCalls;
void perfHome_now(void) { homeCalls++; }
void perfHome_glide(void) { glideCalls++; }
void perfHome_tick(void) {}
uint8_t seq_undoAll(void) { undoCalls++; return 7; }

TEST(buttons_perf_shift_holds_only_undo)
{
	/* steps 1 to 7 with SHIFT do nothing on PLAY: no way home, no freeze, no roll, no rotation */
	static const uint8_t free_[] = { BUT_SEQ1, BUT_SEQ2, BUT_SEQ3, BUT_SEQ4, BUT_SEQ5, BUT_SEQ6, BUT_SEQ7 };
	enterPerf();
	freezeCalls = rollOns = rotateCalls = homeCalls = glideCalls = undoCalls = fillCalls = 0;
	for (size_t i = 0; i < sizeof free_; i++) {
		said[0] = 0;
		down(BUT_SHIFT);
		down(free_[i]);
		ASSERT_EQ(strcmp(steps1to8(), "-------o"), 0);
		up(free_[i]);
		up(BUT_SHIFT);
		ASSERT_EQ(strcmp(steps1to8(), "--------"), 0);
		ASSERT_EQ(said[0], 0);
	}
	ASSERT_EQ(freezeCalls + rollOns + rotateCalls + homeCalls + glideCalls + undoCalls + fillCalls, 0);
	/* without SHIFT they are the rolls */
	for (size_t i = 0; i < sizeof free_; i++)
		press(free_[i]);
	ASSERT_EQ(rollOns, 7);
}

TEST(buttons_perf_bar_goes_home_and_back)
{
	/* BAR< at once, BAR> as a glide, from every screen of PLAY and from a voice page opened there */
	enterPerf();
	menu_activeBar = 1;
	homeCalls = glideCalls = setTrackLengthCalls = forgetCalls = 0;
	for (playScreen = 0; playScreen < 3; playScreen++) {
		press(BUT_PAGE_DOWN);
		press(BUT_PAGE_UP);
		ASSERT_EQ(homeCalls, playScreen + 1);
		ASSERT_EQ(glideCalls, playScreen + 1);
		ASSERT_EQ(menu_activePage, PERF_PAGE);
	}
	press(BUT_SELECT1);
	ASSERT_TRUE(menu_activePage != PERF_PAGE);
	press(BUT_PAGE_DOWN);
	press(BUT_PAGE_UP);
	ASSERT_EQ(homeCalls, 4);
	ASSERT_EQ(glideCalls, 4);
	ASSERT_TRUE(menu_activePage != PERF_PAGE);
	/* no bar is chosen, copied or added there unseen */
	pressWith(BUT_SHIFT, BUT_PAGE_UP);
	pressWith(BUT_COPY, BUT_PAGE_UP);
	pressWith(BUT_SHIFT, BUT_PAGE_DOWN);
	ASSERT_EQ(setTrackLengthCalls + forgetCalls, 0);
	ASSERT_EQ(menu_activeBar, 1);
	/* elsewhere BAR is the bar */
	reset();
	homeCalls = glideCalls = 0;
	press(BUT_PAGE_UP);
	ASSERT_EQ(menu_activeBar, 1);
	pressWith(BUT_SHIFT, BUT_PAGE_UP);
	ASSERT_EQ(setTrackLengthCalls, 1);
	press(BUT_PAGE_DOWN);
	ASSERT_EQ(homeCalls + glideCalls, 0);
}

/** the LEDs of PLAY and of BAR< and BAR>: - dark, o lit, * blinking */
static const char *playLeds(void)
{
	static char s[4];
	static const uint8_t led[3] = { LED_MODE2, LED_PAGE_DOWN, LED_PAGE_UP };
	buttonHandler_tick();
	for (int i = 0; i < 3; i++)
		s[i] = blinking[led[i]] ? '*' : ledValue[led[i]] ? 'o' : '-';
	return s;
}

TEST(buttons_perf_leds_tell_the_screen_and_the_way_home)
{
	enterPerf();
	playScreen = 0;
	menu_activeBar = 1;
	ledValue[LED_MODE2] = 1;		/* led_setMode2() is the test's own */
	ASSERT_EQ(strcmp(playLeds(), "o--"), 0);
	/* the second screen of pots blinks, as VOICE's second page does; on the tempo row, whose pots are others, it is dark */
	playScreen = 1;
	ASSERT_EQ(strcmp(playLeds(), "*--"), 0);
	ASSERT_EQ(shown[LED_MODE2], 1);		/* lit until the blink turns, which takes a clock */
	playScreen = 2;
	ASSERT_EQ(strcmp(playLeds(), "---"), 0);
	/* BAR< is lit while there is something to take home, on a voice page opened from PLAY too */
	playScreen = 0;
	away = 1;
	ASSERT_EQ(strcmp(playLeds(), "oo-"), 0);
	press(BUT_SELECT1);
	ASSERT_EQ(strcmp(playLeds(), "oo-"), 0);
	/* BAR> blinks on the way */
	gliding = 1;
	ASSERT_EQ(strcmp(playLeds(), "oo*"), 0);
	blinkCalls = 0;				/* once set nothing is written again and again: a blink would start anew */
	for (int i = 0; i < 100; i++)
		buttonHandler_tick();
	ASSERT_EQ(blinkCalls, 0);
	away = 0;
	ASSERT_EQ(strcmp(playLeds(), "o-*"), 0);
	gliding = 0;
	ASSERT_EQ(strcmp(playLeds(), "o--"), 0);
	/* out of PLAY they are the bar's again, once, and from its second screen PLAY's blink does not stay behind */
	enterPerf();
	playScreen = 1;
	away = gliding = 1;
	ASSERT_EQ(strcmp(playLeds(), "*o*"), 0);
	barLeds = 0;
	press(BUT_MODE1);
	ASSERT_TRUE(buttonHandler_getMode() != SELECT_MODE_PERF);
	buttonHandler_tick();
	ASSERT_EQ(blinking[LED_PAGE_UP], 0);
	ASSERT_EQ(blinking[LED_MODE2], 0);
	ASSERT_TRUE(barLeds >= 1);
	barLeds = 0;
	for (int i = 0; i < 10; i++)
		buttonHandler_tick();
	ASSERT_EQ(barLeds, 0);
	away = gliding = 0;
	/* the pattern page and the song page put out no blinks themselves: PLAY's stayed, which is the rhythm page's sign */
	static const uint8_t page[2] = { BUT_SEQ16, BUT_SEQ10 };
	for (int i = 0; i < 2; i++) {
		enterPerf();
		playScreen = 1;
		ASSERT_EQ(strcmp(playLeds(), "*--"), 0);
		pressWith(BUT_SHIFT, page[i]);
		ASSERT_EQ(buttonHandler_getMode(), i ? SELECT_MODE_SONG : SELECT_MODE_PATTERN);
		buttonHandler_tick();
		ASSERT_EQ(blinking[LED_MODE2], 0);
	}
	playScreen = 0;
}

TEST(buttons_perf_shift_steps_1_and_2_do_not_rotate)
{
	reset();
	rotateCalls = 0;
	pressWith(BUT_SHIFT, BUT_SEQ1);
	pressWith(BUT_SHIFT, BUT_SEQ2);
	ASSERT_EQ(rotateCalls, 2);		/* on the voice page as before */
	enterPerf();
	pressWith(BUT_SHIFT, BUT_SEQ1);
	pressWith(BUT_SHIFT, BUT_SEQ2);
	ASSERT_EQ(rotateCalls, 2);
}

TEST(buttons_perf_shift_step8_undoes)
{
	enterPerf();
	undoCalls = homeCalls = fillCalls = 0;
	pressWith(BUT_SHIFT, BUT_SEQ8);
	ASSERT_EQ(undoCalls, 1);
	ASSERT_EQ(homeCalls, 0);		/* v0.14: the knobs stay, BAR< is theirs */
	ASSERT_EQ(strcmp(said, "undo"), 0);
	ASSERT_EQ(fillCalls, 0);		/* not a fill */
	/* step 8 without SHIFT is still the fill */
	down(BUT_SEQ8);
	ASSERT_EQ(fillOn, 1);
	up(BUT_SEQ8);
	ASSERT_EQ(fillOn, 0);
	ASSERT_EQ(undoCalls, 1);
	/* outside the performance mode SHIFT + step 8 does nothing of this */
	reset();
	pressWith(BUT_SHIFT, BUT_SEQ8);
	ASSERT_EQ(undoCalls, 1);
}

//------------------------------------------------------------------------------
// LICHOMAT v0.13: SHIFT shows its keys
//------------------------------------------------------------------------------
TEST(buttons_perf_shift_lights_its_key)
{
	enterPerf();
	ASSERT_EQ(strcmp(steps1to8(), "--------"), 0);
	down(BUT_SHIFT);
	ASSERT_EQ(helpState, 1);
	ASSERT_EQ(strcmp(steps1to8(), "-------o"), 0);
	/* what else clears the LEDs, a bar that follows, is set right */
	ledValue[LED_STEP8] = 0;
	ASSERT_EQ(strcmp(steps1to8(), "-------o"), 0);
	up(BUT_SHIFT);
	ASSERT_EQ(helpState, 0);
	ASSERT_EQ(strcmp(steps1to8(), "--------"), 0);
	/* another key ends the help, SHIFT held on or not; the LED stays */
	down(BUT_SHIFT);
	press(BUT_SEQ5);
	ASSERT_EQ(helpState, 0);
	ASSERT_EQ(strcmp(steps1to8(), "-------o"), 0);
	up(BUT_SHIFT);
	/* a held roll and the fill are lit again after it */
	down(BUT_SEQ4);
	down(BUT_SEQ8);
	down(BUT_SHIFT);
	ASSERT_EQ(strcmp(steps1to8(), "---o---o"), 0);
	up(BUT_SHIFT);
	ASSERT_EQ(strcmp(steps1to8(), "---o---o"), 0);
	up(BUT_SEQ8);
	up(BUT_SEQ4);
	ASSERT_EQ(strcmp(steps1to8(), "--------"), 0);
	/* SHIFT opens another page: its LEDs are its own */
	down(BUT_SHIFT);
	ASSERT_EQ(strcmp(steps1to8(), "-------o"), 0);
	press(BUT_SEQ15);
	ASSERT_TRUE(buttonHandler_getMode() != SELECT_MODE_PERF);
	ASSERT_EQ(strcmp(steps1to8(), "--------"), 0);
	up(BUT_SHIFT);
	ASSERT_EQ(strcmp(steps1to8(), "--------"), 0);
	/* and SHIFT on a voice page lights nothing and says nothing */
	reset();
	helpState = -1;
	down(BUT_SHIFT);
	ASSERT_EQ(helpState, -1);
	ASSERT_EQ(strcmp(steps1to8(), "--------"), 0);
	up(BUT_SHIFT);
}

TEST(buttons_a_roll_let_go_under_load_is_dark)
{
	/* LICHOMAT v0.13: LOAD or SAVE held as the step comes up: the roll ends and so does its LED */
	static const uint8_t mod[2] = { BUT_MODE3, BUT_MODE4 };
	for (int m = 0; m < 2; m++) {
		enterPerf();
		down(BUT_SEQ3);
		ASSERT_EQ(ledValue[LED_STEP3], 1);
		down(mod[m]);
		up(BUT_SEQ3);
		ASSERT_EQ(lastRoll, 2);
		ASSERT_EQ(ledValue[LED_STEP3], 0);
		up(mod[m]);
		/* the page was left meanwhile: the roll ends, the LED is the pattern's */
		enterPerf();
		down(BUT_SEQ3);
		press(BUT_MODE1);
		ASSERT_TRUE(buttonHandler_getMode() != SELECT_MODE_PERF);
		ledValue[LED_STEP3] = 1;
		rollCalls = 0;
		down(mod[m]);
		up(BUT_SEQ3);
		ASSERT_EQ(rollCalls, 1);
		ASSERT_EQ(lastRoll, 2);
		ASSERT_EQ(ledValue[LED_STEP3], 1);
		up(mod[m]);
		reset();
	}
}

TEST_MAIN()
