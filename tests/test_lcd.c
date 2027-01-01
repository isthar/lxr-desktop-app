/*
 * test_lcd.c
 *
 * LICHOMAT v0.14: the display from the menu down to its pins. The firmware's own menu.c, lcd.c and
 * screensaver.c draw and send; below them is a model of the HD44780, which takes the nibbles from
 * the port at the falling edge of E.
 *
 * The main loop draws (and the sequencer in TIM2), TIM14 sends, four steps every 250 us, and comes
 * in between any two instructions; the audio in TIM2 holds the main loop up for a millisecond, two
 * dozen steps. Up to v0.13 TIM14 read the character anew at each step and marked as shown what the
 * buffer held at the end: a repaint in between gave a character of two halves (the upper one of ' ',
 * the lower one of 'J': '*'), or a wrong one that stayed, being marked as the right one.
 *
 * The tests let the interrupts in at every place where the main loop has left the memory otherwise
 * than at the place before. The three files are compiled for ThreadSanitizer (CMakeLists.txt), which
 * puts a call before each access; its library is not linked, the __tsan_ functions are the test's.
 *
 * Copyright (C) 2026 Tomasz Krzywicki
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * Licensed under the GNU General Public License version 3, with the additional
 * permission and terms in NOTICE.md. See LICENSE and NOTICE.md in the root of
 * the repository.
 */
#include <stdlib.h>
#include "seqc_test.h"

#include "buttonHandler.h"
#include "frontPanelParser_ui.h"
#include "lcd.h"
#include "ledHandler.h"
#include "menu/CcNr2Text.h"
#include "menu/copyClearTools.h"
#include "menu/menu.h"
#include "menu/screensaver.h"
#include "Preset/PresetManager.h"
#include "Soundengine/cpuMeter.h"
#include "Soundengine/Soundengine.h"
#include "Soundengine/DSPAudio/modulationNode.h"
#include "perfHome.h"
#include "Soundengine/DSPAudio/FX/atmo.h"
#include "Soundengine/DSPAudio/FX/bed.h"
#include "Soundengine/DSPAudio/FX/perfFx.h"
#include "Soundengine/MIDI/CortexParser.h"
#include "Soundengine/MIDI/MidiParser.h"
#include "Soundengine/MIDI/playTarget.h"
#include "Soundengine/Sequencer/sequencer.h"

//------------------------------------------------------------------------------
// The rest of the firmware, as far as the three files ask
//------------------------------------------------------------------------------
volatile uint32_t systick_ticks;
TIM_HandleTypeDef htim2;
DWT_Type host_dwt;
volatile uint16_t buttonHandler_originalParameter[2];
uint8_t buttonHandler_originalValue[2], buttonHandler_resetLock1, buttonHandler_resetLock2;
uint8_t copyClear_Mode, copyClear_clearTarget, copyClear_showClearMenu;
uint8_t frontParser_activeStep, frontParser_activeTrack, frontParser_shownPattern;
char savefileNames[NUM_KIT_SLOTS][NUM_SAVEFILE_NAMES][8];
uint8_t seq_activePattern, seq_songPositionPointer, seq_songData[NUM_KIT_SLOTS][MAX_SONG_LENGTH];
uint8_t *seq_activeSong = seq_songData[0];
PatternSet seq_patternSet;
ModulationNode velocityModulators[6];

static uint8_t mode;
uint8_t buttonHandler_getMode(void) { return mode; }
void buttonHandler_setMode(uint8_t m) { mode = m; }
int8_t buttonHandler_getArmedAutomationStep(void) { return NO_STEP_SELECTED; }
void buttonHandler_showMuteLEDs(void) {}
void copyClear_executeClear(void) {}
uint8_t copyClear_getClearTarget(void) { return 0; }
uint8_t copyClear_isClearModeActive(void) { return 0; }
void copyClear_setClearTarget(uint8_t target) { (void)target; }
void led_clearAllBlinkLeds(void) {}
void led_clearSequencerLeds(void) {}
void led_initPatternSelectLeds(void) {}
void led_setActiveSelectButton(uint8_t butNr) { (void)butNr; }
void led_setActiveVoice(uint8_t voiceNr) { (void)voiceNr; }
void led_setActiveVoiceLeds(uint8_t pattern) { (void)pattern; }
void led_setMode2(uint8_t status) { (void)status; }
void led_updateSeqLeds(void) {}
void frontPanel_sendData(uint8_t status, uint8_t data1, uint8_t data2) { (void)status; (void)data1; (void)data2; }
void midiParser_ccHandler(MidiMsg msg, uint8_t u, uint8_t f, float v) { (void)msg; (void)u; (void)f; (void)v; }
void modNode_setDestination(ModulationNode *vm, uint16_t dest) { (void)vm; (void)dest; }
void atmo_setParam(uint16_t paramNr, float v) { (void)paramNr; (void)v; }
void atmo_setVoid(uint8_t value) { (void)value; }
void perfFx_set(perfFx_knob_t knob, uint8_t value) { (void)knob; (void)value; }
void bed_set(bed_knob_t knob, uint8_t value) { (void)knob; (void)value; }
void buttonHandler_lockParameter(uint16_t paramNr) { (void)paramNr; }
uint8_t perfHome_bars(void) { return 0; }
void perfHome_touch(uint16_t par) { (void)par; }
void seq_silenceMixSteps(uint8_t targets, uint8_t silent) { (void)targets; (void)silent; }
void playTarget_apply(uint16_t id, uint8_t value) { (void)id; (void)value; }
void cpuMeter_get(cpuMeter_reading_t *out) { *out = (cpuMeter_reading_t){ .avgPct = 60, .peakPct = 84 }; }
FRESULT preset_createProject(uint8_t nr) { (void)nr; return FR_OK; }
uint8_t preset_getMorphValue(uint16_t index, uint8_t morph) { (void)index; return morph; }
void preset_initTmpFolder(void) {}
uint8_t preset_isNameEmpty(char *name) { (void)name; return 0; }
void preset_loadDrumsetRam(uint8_t nr, uint8_t isMorph, uint8_t now) { (void)nr; (void)isMorph; (void)now; }
uint8_t preset_loadGlobals(void) { return 0; }
FRESULT preset_loadPatternRAM(uint8_t nr) { (void)nr; return FR_OK; }
FRESULT preset_loadProject(uint8_t nr, uint8_t clearTmp) { (void)nr; (void)clearTmp; return FR_OK; }
void preset_morph(uint8_t morph) { (void)morph; }
void preset_saveDrumsetRam(uint8_t nr, uint8_t isMorph) { (void)nr; (void)isMorph; }
FRESULT preset_saveDrumsetSD(uint8_t nr, uint8_t isMorph) { (void)nr; (void)isMorph; return FR_OK; }
FRESULT preset_saveGlobals(void) { return FR_OK; }
FRESULT preset_savePatternRAM(uint8_t nr) { (void)nr; return FR_OK; }
FRESULT preset_savePatternSD(uint8_t nr) { (void)nr; return FR_OK; }
FRESULT preset_saveProject(uint8_t nr) { (void)nr; return FR_OK; }
FRESULT preset_saveUserTemplates(uint8_t always) { (void)always; return FR_OK; }
void preset_touchTimer(PresetTimer type) { (void)type; }
uint8_t seq_captureUserTemplate(uint8_t t, uint8_t p, uint8_t slot) { (void)t; (void)p; (void)slot; return 0; }
void seq_clearAutomation(uint8_t t, uint8_t p, uint8_t a) { (void)t; (void)p; (void)a; }
uint8_t seq_genUndo(uint8_t t, uint8_t p) { (void)t; (void)p; return 0; }
uint8_t seq_getTrackLength(uint8_t trackNr) { (void)trackNr; return 16; }
uint8_t seq_isRunning(void) { return 1; }
void seq_loadStepMicro(uint8_t p, uint8_t t, uint8_t s) { (void)p; (void)t; (void)s; }
void seq_setActiveAutomationTrack(uint8_t trackNr) { (void)trackNr; }
uint8_t seq_setGenParam(uint8_t t, uint8_t p, uint16_t par, uint8_t v) { (void)t; (void)p; (void)par; (void)v; return 0; }
void seq_setGrooveParam(uint8_t t, uint8_t p, uint16_t par, uint8_t v) { (void)t; (void)p; (void)par; (void)v; }
void seq_setMuteSceneQuant(uint8_t step) { (void)step; }
void seq_setRhythm(uint8_t t, uint8_t p, uint16_t par, uint8_t v) { (void)t; (void)p; (void)par; (void)v; }
void seq_setStepMicro(uint8_t p, uint8_t t, uint8_t s, uint8_t v) { (void)p; (void)t; (void)s; (void)v; }
void seq_setTrackLength(uint8_t trackNr, uint8_t length) { (void)trackNr; (void)length; }
int32_t seq_stepMicroTenthsMs(uint8_t t, uint8_t p, uint8_t v) { (void)t; (void)p; return v; }
HAL_StatusTypeDef HAL_TIM_Base_Start(TIM_HandleTypeDef *htim) { (void)htim; return HAL_OK; }
HAL_StatusTypeDef HAL_TIM_Base_Stop(TIM_HandleTypeDef *htim) { (void)htim; return HAL_OK; }
HAL_StatusTypeDef HAL_TIM_Base_Start_IT(TIM_HandleTypeDef *htim) { (void)htim; return HAL_OK; }
HAL_StatusTypeDef HAL_TIM_Base_Stop_IT(TIM_HandleTypeDef *htim) { (void)htim; return HAL_OK; }
uint32_t HAL_RCC_GetHCLKFreq(void) { return 216000000u; }

/* menu.c's own, without a header */
extern char editDisplayBuffer[2][17];
extern uint8_t display_refresh_state, display_needs_refresh, display_needs_clear_all;
extern uint32_t sucessTimer;
extern volatile uint32_t screensaver_timer, screensaver_Timeout;

//------------------------------------------------------------------------------
// The display: the HD44780 on the port, 4 bits, E on PE11, RS on PE12, data on PE7-PE10
//------------------------------------------------------------------------------
#define US 216u			/* cycles */
#define E_HIGH (US / 2u)	/* a pulse of 450 ns at the least, at 3 V */
#define LINE2 0x40

static uint32_t now;		/* DWT->CYCCNT */
static GPIO_TypeDef port;
static struct {
	uint8_t ddram[128], cgram[64];
	uint8_t at, inCg;	/* where the next byte goes */
	uint8_t on;		/* display 4, cursor 2 */
	uint8_t narrow;		/* 4 bits at a time; 8 after power on */
	uint8_t second, high;	/* the upper nibble is here, the lower one is due */
	uint32_t pins, rose, ready;
	long hurried;		/* a short E, or a byte while the last one is being done */
} lcd;

static void latched(uint8_t at, uint8_t c);	/* a character arrives at the address */
static void cursorOn(uint8_t at);		/* the cursor is lit there */

static void lcdByte(int rs, uint8_t b)
{
	uint32_t us = 41;
	if (rs) {
		if (lcd.inCg)
			lcd.cgram[lcd.at++ & 63] = b;
		else {
			latched(lcd.at & 127, b);
			lcd.ddram[lcd.at++ & 127] = b;
		}
	} else if (b & 0x80) {
		lcd.at = b & 0x7F;
		lcd.inCg = 0;
	} else if (b & 0x40) {
		lcd.at = b & 0x3F;
		lcd.inCg = 1;
	} else if (b & 0x20) {
		lcd.narrow = !(b & 0x10);
		lcd.second = 0;
	} else if (b & 0x10) {
		;			/* shift; on this display the power too */
	} else if (b & 0x08) {
		lcd.on = b & 7;
		if (b & 2)
			cursorOn(lcd.at);
	} else if (b & 0x04) {
		;			/* left to right */
	} else if (b) {
		us = 1520;
		lcd.at = lcd.inCg = 0;
		if (b == 1)
			memset(lcd.ddram, ' ', sizeof lcd.ddram);
	}
	lcd.ready = now + us * US;
}

/** what the last access has done to the port */
static void pins(void)
{
	if (port.BSRR) {
		port.ODR = (port.ODR & ~(port.BSRR >> 16)) | (port.BSRR & 0xFFFFu);
		port.BSRR = 0;
	}
	const uint32_t is = port.ODR, was = lcd.pins;
	lcd.pins = is;
	if (is & ~was & LCD_E_Pin) {
		lcd.rose = now;
		lcd.hurried += (int32_t)(now - lcd.ready) < 0;
	}
	if (!(was & ~is & LCD_E_Pin))
		return;
	lcd.hurried += now - lcd.rose < E_HIGH;
	const uint8_t nibble = (is >> 7) & 15;
	const int rs = (is & LCD_RS_Pin) != 0;
	if (!lcd.narrow)
		lcdByte(rs, (uint8_t)(nibble << 4));
	else if (!lcd.second) {
		lcd.high = nibble;
		lcd.second = 1;
	} else {
		lcd.second = 0;
		lcdByte(rs, (uint8_t)(lcd.high << 4 | nibble));
	}
}

GPIO_TypeDef *lcdTest_port(void)
{
	pins();
	now += 8;
	return &port;
}

DWT_Type *lcdTest_dwt(void)
{
	pins();
	now += 8;
	host_dwt.CYCCNT = now;
	return &host_dwt;
}

typedef struct { char cell[32]; } frame_t;

static frame_t onLcd(void)
{
	frame_t f;
	memcpy(f.cell, lcd.ddram, 16);
	memcpy(f.cell + 16, lcd.ddram + LINE2, 16);
	return f;
}

static uint32_t msRead, usReal;	/* HAL_GetTick(): the screensaver's half seconds pass at once, or in real time */
static int realTime;
uint32_t HAL_GetTick(void) { return realTime ? usReal / 1000u : (msRead += 500); }

void soundengine_process(void)
{
	now += 50u * US;
	usReal += 50;
}

static frame_t atDelay;		/* what the main loop shows while it waits */
void HAL_Delay(uint32_t ms)
{
	pins();
	now += ms * 1000u * US;
	atDelay = onLcd();
}

static frame_t drawn(void)
{
	frame_t f;
	for (int c = 0; c < 32; c++) {
		const char e = editDisplayBuffer[c / 16][c % 16];
		f.cell[c] = e ? e : ' ';
	}
	return f;
}

static int same(frame_t a, frame_t b) { return memcmp(&a, &b, sizeof a) == 0; }

/** a frame as text: "row 0|row 1" */
static const char *text(frame_t f)
{
	static char s[4][34];
	static int n;
	char *t = s[n++ & 3];
	for (int c = 0; c < 32; c++)
		t[c + c / 16] = (f.cell[c] >= ' ' && f.cell[c] < 127) ? f.cell[c] : '?';
	t[16] = '|';
	t[33] = 0;
	return t;
}

//------------------------------------------------------------------------------
// The interrupts and the places where they come
//------------------------------------------------------------------------------
enum { MAIN, TIM2, TIM14 };
static int level;		/* who runs */

static int watching;
static uint8_t everDrawn[32][256];	/* what the buffer held when TIM14 came or went, half drawn or not */

static void sample(void)
{
	for (int c = 0; c < 32; c++)
		everDrawn[c][(uint8_t)editDisplayBuffer[c / 16][c % 16]] = 1;
}

static void tim14(void)
{
	const int from = level;
	level = TIM14;
	now += 54004u;
	usReal += 250;
	systick_ticks++;
	if (watching)
		sample();
	for (int i = 0; i < 4; i++)
		if (lcd_process_display_interrupt)
			menu_tick();
	pins();
	if (watching)
		sample();
	level = from;
}

/** the interrupts TIM14 needs until the display has nothing left to do */
static int settle(void)
{
	int n = 0;
	do {
		tim14();
		n++;
	} while ((display_refresh_state || display_needs_refresh || display_needs_clear_all) && n < 2000);
	return n;
}

static int counting, everyAccess;	/* the main loop's places; those too that find the same memory */
static long place, cutAt;
static int cutTicks;			/* TIM14 comes so often there, in one hold-up of the main loop */
static void (*cutTim2)(void);		/* TIM2 does this first */

static void hereItComes(void)
{
	if (place++ != cutAt)
		return;
	if (cutTim2) {
		level = TIM2;
		cutTim2();
		level = MAIN;
	}
	for (int i = 0; i < cutTicks; i++)
		tim14();
}

static void (*atRefresh)(void);		/* the flag of a finished frame is about to be written */

/** before an access of size bytes at p, by whoever runs; NULL: a function ends */
static void atAccess(void *p, unsigned size, int writes)
{
	static uint8_t *last, was[16];
	static unsigned lastSize;
	static int changed;
	if (atRefresh && writes && p == &display_needs_refresh)
		atRefresh();
	if (level != MAIN || !counting)
		return;
	/* the main loop's own variables are nobody else's */
	if (p && (uintptr_t)p - (uintptr_t)__builtin_frame_address(0) < 1u << 20)
		return;
	changed |= lastSize && memcmp(last, was, lastSize) != 0;
	lastSize = 0;
	if (changed || everyAccess) {
		changed = 0;
		hereItComes();
	}
	if (writes && p) {
		last = p;
		lastSize = size;
		memcpy(was, p, size);
	}
}

/* what a compiler puts in for -fsanitize=thread: Clang the first two rows, GCC the ranges too */
#define ACCESS(size) \
	void __tsan_read##size(void *p); void __tsan_read##size(void *p) { atAccess(p, size, 0); } \
	void __tsan_write##size(void *p); void __tsan_write##size(void *p) { atAccess(p, size, 1); } \
	void __tsan_unaligned_read##size(void *p); void __tsan_unaligned_read##size(void *p) { atAccess(p, size, 0); } \
	void __tsan_unaligned_write##size(void *p); void __tsan_unaligned_write##size(void *p) { atAccess(p, size, 1); }
ACCESS(1) ACCESS(2) ACCESS(4) ACCESS(8) ACCESS(16)
void __tsan_read_range(void *p, unsigned long n);
void __tsan_read_range(void *p, unsigned long n) { (void)n; atAccess(p, 1, 0); }
void __tsan_write_range(void *p, unsigned long n);
void __tsan_write_range(void *p, unsigned long n) { atAccess(p, n < 16 ? (unsigned)n : 16u, 1); }
void __tsan_atomic_signal_fence(int order);
void __tsan_atomic_signal_fence(int order) { (void)order; }
void __tsan_init(void);
void __tsan_init(void) {}
void __tsan_func_entry(void *pc);
void __tsan_func_entry(void *pc) { (void)pc; }
void __tsan_func_exit(void);
void __tsan_func_exit(void) { atAccess(NULL, 0, 0); }

void *lcdTest_copy(void *to, const void *from, size_t n)
{
	for (size_t i = 0; i < n; i++) {
		atAccess((char *)to + i, 1, 1);
		((char *)to)[i] = ((const char *)from)[i];
	}
	atAccess(NULL, 0, 0);
	return to;
}

void *lcdTest_fill(void *to, int byte, size_t n)
{
	for (size_t i = 0; i < n; i++) {
		atAccess((char *)to + i, 1, 1);
		((char *)to)[i] = (char)byte;
	}
	atAccess(NULL, 0, 0);
	return to;
}

char *lcdTest_text(char *to, const char *from) { return lcdTest_copy(to, from, strlen(from) + 1); }

/* the first values of a struct or an array, from Clang */
void *__tsan_memcpy(void *to, const void *from, unsigned long n);
void *__tsan_memcpy(void *to, const void *from, unsigned long n) { return lcdTest_copy(to, from, n); }
void *__tsan_memset(void *to, int byte, unsigned long n);
void *__tsan_memset(void *to, int byte, unsigned long n) { return lcdTest_fill(to, byte, n); }

//------------------------------------------------------------------------------
// What may be seen, and what was
//------------------------------------------------------------------------------
#define FRAMES 16
static frame_t frames[FRAMES];		/* the whole frames of a scene */
static uint8_t cursors[FRAMES];		/* and where the cursor is lit */
static int frameCount, cursorCount, learning;
static const char *besides = "";	/* and other characters */

static struct {
	long runs;
	long halves;		/* characters that were never in the buffer */
	long torn;		/* characters of a frame that was not finished */
	long cursors;		/* the cursor lit in a wrong place */
	long stays;		/* runs that end with a wrong display */
	char half[100], tear[100], stay[160];
} found;

static void learnFrame(void)
{
	const frame_t f = drawn();
	for (int i = 0; i < frameCount; i++)
		if (same(frames[i], f))
			return;
	if (frameCount < FRAMES)
		frames[frameCount++] = f;
}

static void latched(uint8_t at, uint8_t c)
{
	if (!watching)
		return;
	const int cell = at < 16 ? at : (at >= LINE2 && at < LINE2 + 16) ? at - LINE2 + 16 : -1;
	for (int i = 0; i < frameCount && cell >= 0; i++)
		if ((uint8_t)frames[i].cell[cell] == c)
			return;
	if (c && strchr(besides, c))
		return;
	const int torn = cell >= 0 && everDrawn[cell][c];
	char *t = torn ? found.tear : found.half;
	if (*t == 0)
		snprintf(t, sizeof found.half, "'%c' (0x%02X) at row %d column %d, place %ld, %d interrupts",
			c >= ' ' && c < 127 ? c : '?', c, cell / 16, cell % 16, cutAt, cutTicks);
	if (torn)
		found.torn++;
	else
		found.halves++;
}

static void cursorOn(uint8_t at)
{
	for (int i = 0; i < cursorCount; i++)
		if (cursors[i] == at)
			return;
	if (learning && cursorCount < FRAMES)
		cursors[cursorCount++] = at;
	found.cursors += watching;
}

//------------------------------------------------------------------------------
// Scenes
//------------------------------------------------------------------------------
typedef struct {
	void (*before)(void);	/* this is on the display */
	void (*first)(void);	/* a repaint that TIM14 is still sending */
	void (*then)(void);	/* when the main loop does this */
	void (*tim2)(void);	/* and TIM2 this in between; NULL: only TIM14 comes */
} scene_t;

static frame_t wanted;		/* at the end: what a repaint of everything gives */

/** the scene without anybody in between, both ways round */
static void learn(const scene_t *s)
{
	frameCount = cursorCount = 0;
	learning = 1;
	atRefresh = learnFrame;
	for (int way = 0; way < (s->tim2 ? 2 : 1); way++) {
		s->before();
		settle();
		s->first();
		settle();
		if (way)
			s->tim2();
		settle();
		s->then();
		settle();
		if (s->tim2 && !way)
			s->tim2();
		settle();
	}
	atRefresh = NULL;
	menu_repaintAll();
	settle();
	learning = 0;
	wanted = onLcd();
}

/** once, TIM14 lead times after the first repaint, then ticks times at the place cut; the places there are */
static long run(const scene_t *s, int lead, long cut, int ticks)
{
	s->before();
	settle();
	memset(everDrawn, 0, sizeof everDrawn);
	watching = 1;
	s->first();
	while (lead--)
		tim14();
	place = 0;
	cutAt = cut;
	cutTicks = ticks;
	cutTim2 = s->tim2;
	counting = 1;
	s->then();
	atAccess(NULL, 0, 0);
	counting = 0;
	settle();
	watching = 0;
	found.runs++;
	const frame_t f = onLcd();
	if (!same(f, wanted)) {
		if (found.stays++ == 0)
			snprintf(found.stay, sizeof found.stay, "\"%s\" for \"%s\", place %ld, %d interrupts",
				text(f), text(wanted), cut, ticks);
	}
	return place;
}

/** at every place, after 0..leads interrupts, for hold-ups of 1 to 6 */
static void everywhere(const scene_t *s, int leads)
{
	learn(s);
	memset(&found, 0, sizeof found);
	if (!same(wanted, drawn())) {
		found.stays++;
		snprintf(found.stay, sizeof found.stay, "\"%s\" for \"%s\", with nobody in between", text(wanted), text(drawn()));
	}
	for (int lead = 0; lead <= leads; lead++)
		for (int ticks = 1; ticks <= 6; ticks++)
			for (long cut = 0, places = 1; cut < places; cut++)
				places = run(s, lead, cut, ticks);
	printf("  %ld runs, characters of two halves %ld, of an unfinished frame %ld, wrong cursors %ld, wrong at the end %ld\n",
		found.runs, found.halves, found.torn, found.cursors, found.stays);
	if (found.halves)
		printf("  two halves: %s\n", found.half);
	if (found.torn)
		printf("  unfinished: %s\n", found.tear);
	if (found.stays)
		printf("  at the end: %s\n", found.stay);
}

#define NOTHING_WRONG() do { \
	ASSERT_EQ(found.halves, 0); \
	ASSERT_EQ(found.torn, 0); \
	ASSERT_EQ(found.cursors, 0); \
	ASSERT_EQ(found.stays, 0); \
	ASSERT_EQ(lcd.hurried, 0); } while (0)

static void powerOn(void)
{
	static int once;
	if (once++)
		return;
	lcd_init();
	pins();
	lcd.hurried = 0;	/* its three commands of 8 bits come as two each, the second one means nothing */
	menu_init();
	lcd_process_display_interrupt = 1;
	settle();
}

static void voicePage(void)
{
	mode = SELECT_MODE_VOICE;
	activeParameters[PAR_DJ_FILTER] = 64;
	activeParameters[PAR_FX_DUB] = 10;
	menu_switchPage(VOICE1_PAGE);
}

/** its button: buttonHandler_handleModeButtons() */
static void openPlay(void)
{
	mode = SELECT_MODE_PERF;
	menu_switchPage(PERF_PAGE);
	menu_repaintAll();
}

static void playPage(void)
{
	voicePage();
	openPlay();
}

/** its first knob: adc_checkPots() */
static void knob(void)
{
	if (menu_parseKnobValue(0, 1))
		menu_repaint();
}

//------------------------------------------------------------------------------
// A repaint while the frame before is on its way
//------------------------------------------------------------------------------
TEST(LC1_the_pattern_ends_while_the_play_page_opens)
{
	static const scene_t s = { voicePage, openPlay, menu_repaint, NULL };
	powerOn();
	everywhere(&s, 24);
	NOTHING_WRONG();
}

static void say(void) { menu_say("throw", 1000); }

TEST(LC2_a_knob_after_words)
{
	static const scene_t s = { playPage, say, knob, NULL };
	powerOn();
	everywhere(&s, 24);
	NOTHING_WRONG();
}

/** SHIFT held, and let go */
static void helpComes(void)
{
	menu_help(1);
	systick_ticks += 400 * 4;
	menu_wordsTick();
}

static void helpGoes(void) { menu_help(0); }

TEST(LC3_the_help_goes_as_it_comes)
{
	static const scene_t s = { playPage, helpComes, helpGoes, NULL };
	powerOn();
	everywhere(&s, 24);
	NOTHING_WRONG();
}

static void click(void)
{
	menu_parseEncoder(0, 1);
	menu_parseEncoder(0, 0);
}

/** a kit to save, the first character of its name in brackets: a click makes a cursor of them */
static void kitsName(void)
{
	voicePage();
	menu_setLoadSaveCategory(SAVE_TYPE_KIT);
	menu_switchPage(SAVE_PAGE);
	menu_resetSaveParameters();
	click();
	menu_parseEncoder(-1, 0);
	click();
	click();
}

TEST(LC4_the_cursor_comes_as_the_pattern_ends)
{
	static const scene_t s = { kitsName, menu_repaint, click, menu_repaint };
	powerOn();
	everywhere(&s, 24);
	ASSERT_EQ(cursorCount, 1);
	ASSERT_EQ(cursors[0], LINE2 + 5);
	NOTHING_WRONG();
}

//------------------------------------------------------------------------------
// A repaint in the middle of another one
//------------------------------------------------------------------------------
static void nothing(void) {}

/** a new value and its repaint, from the sequencer */
static void automation(void)
{
	activeParameters[PAR_FX_DUB] = 99;
	menu_repaint();
}

TEST(LC5_a_repaint_from_tim2_in_the_main_loops)
{
	static const scene_t s = { playPage, nothing, menu_repaint, automation };
	powerOn();
	everyAccess = 1;
	everywhere(&s, 0);
	everyAccess = 0;
	ASSERT_TRUE(strstr(text(wanted), " 99 ") != NULL);
	NOTHING_WRONG();
}

/** "Save Kit success!", for a second: menu_tick() goes back to the voice then */
static void kitSaved(void)
{
	voicePage();
	menu_activePage = KIT_SAVE_PAGE_OK;
	sucessTimer = systick_ticks;
	menu_repaint();
}

static void aSecondLater(void) { systick_ticks += 4000; }

TEST(LC6_a_page_times_out_in_the_main_loops_repaint)
{
	static const scene_t s = { kitSaved, aSecondLater, menu_repaint, NULL };
	powerOn();
	everyAccess = 1;
	everywhere(&s, 0);
	everyAccess = 0;
	ASSERT_EQ(menu_activePage, VOICE1_PAGE);
	NOTHING_WRONG();
}

//------------------------------------------------------------------------------
// The main loop sends itself
//------------------------------------------------------------------------------
static void screensaverComes(void)
{
	activeParameters[PAR_SCREENSAVER_ON_OFF] = 1;
	screensaver_timer = screensaver_Timeout;
	screensaver_check();
}

/** some passes of the main loop with a dot, a ring and a star, then a key */
static void screensaverGoes(void)
{
	for (int pass = 0; pass < 40; pass++) {
		screensaver_check();
		for (int i = 0; i < 5; i++)
			tim14();
	}
	screensaver_touch();
	activeParameters[PAR_SCREENSAVER_ON_OFF] = 0;
}

TEST(LC7_the_songs_next_pattern_in_the_screensaver)
{
	static const scene_t s = { playPage, screensaverComes, screensaverGoes, menu_repaintAll };
	powerOn();
	besides = ".o*";
	everywhere(&s, 0);
	besides = "";
	NOTHING_WRONG();
}

TEST(LC8_the_text_of_a_card_error_goes)
{
	powerOn();
	playPage();
	settle();
	const frame_t page = onLcd();
	menu_showSdError(FR_NOT_READY);
	settle();
	ASSERT_TRUE(strcmp(text(atDelay), "SD Card error:  |No Card!        ") == 0);
	ASSERT_TRUE(same(onLcd(), page));
	ASSERT_EQ(lcd.hurried, 0);
}

/** a card that cannot be read is put in (appMain_loopOnce()) with a byte of the screensaver on its way */
TEST(LC10_a_card_error_in_the_screensaver)
{
	int texts = 0, pages = 0;
	powerOn();
	playPage();
	settle();
	const frame_t page = onLcd();
	for (int passes = 0; passes < 200; passes++) {	/* of the main loop; a round of the signs is 90 */
		screensaverComes();
		for (int pass = 0; pass < passes; pass++) {
			screensaver_check();
			tim14();
		}
		menu_showSdError(FR_NOT_READY);
		settle();
		texts += strcmp(text(atDelay), "SD Card error:  |No Card!        ") != 0;
		pages += !same(onLcd(), page);
		if (texts + pages == 1)
			printf("  after %d passes: \"%s\", then \"%s\"\n", passes, text(atDelay), text(onLcd()));
	}
	printf("  200 errors, wrong texts %d, wrong pages after them %d\n", texts, pages);
	ASSERT_EQ(texts, 0);
	ASSERT_EQ(pages, 0);
	ASSERT_EQ(lcd.hurried, 0);
}

/** the screensaver pauses for half a second between two signs, and the first key waited for the end of it */
TEST(LC11_the_first_key_does_not_wait)
{
	uint32_t longest = 0;
	powerOn();
	playPage();
	settle();
	const frame_t page = onLcd();
	realTime = 1;
	for (int at = 0; at < 150; at++) {
		screensaverComes();
		for (uint32_t from = usReal; usReal - from < at * 17000u; tim14())	/* a round is 2 s */
			screensaver_check();
		const uint32_t pressed = usReal;
		screensaver_touch();
		if (usReal - pressed > longest)
			longest = usReal - pressed;
		settle();
		ASSERT_TRUE(same(onLcd(), page));
	}
	printf("  150 keys, the longest wait %u us\n", (unsigned)longest);
	ASSERT_TRUE(longest < 11000);	/* the display's own time for a clear is 10 ms */
	ASSERT_EQ(lcd.hurried, 0);
}

/** the cursor off, 32 times the place and the character, the place of the cursor and the cursor: three
 * interrupts each, 50 ms in all, as in fw 1.7 */
TEST(LC9_a_whole_frame_takes_no_longer)
{
	powerOn();
	playPage();
	settle();
	menu_repaintAll();
	ASSERT_EQ(settle(), 202);
}

TEST_MAIN()
