/*
 * test_sequencer.c
 *
 * Host test of the firmware's sequencer glue (Core/Src/Soundengine/Sequencer/
 * sequencer.c, task E4.6), compiled as it is, with the timing core seq_core and
 * against the stand-in headers in tests/stubs/ and the stand-in functions below.
 * seq_tick() runs the core on a time that the test moves on; the sync input
 * queues are empty.
 *
 * The song page (fw 1.7 bug): the song cursor of the menu, menu_songMenuPosition,
 * follows the song pointer at every pattern switch. The pointer is 0xff before
 * entry 0, after every rewind (each stop) and after song mode is switched on, and
 * fw 1.7 copied that too. A step button on the song page then wrote the pattern
 * number at seq_activeSong[255]: the last entry of the song three slots up, or
 * past seq_songData into patternBackupBuffer. Here seq_activeSong points into a
 * buffer with guard bytes after the 64 entries, so the test sees a store past the
 * song also without a sanitizer.
 *
 * The automation step (fw 1.7 bug): seq_armAutomationStep() took any step and
 * track, and seq_recordAutomation() wrote the armed one. SHIFT + a held select
 * button (buttonHandler.c) asked for steps up to 127, and a knob turn wrote a step
 * of the next track, or of the next pattern. An armed step or track out of range
 * now disarms.
 *
 * The probability draw (stage 1b F5): seq_cbRandom() returns SEQ_RANDOM(), which
 * a host build sets to a random stream of its own. stubs/seq_random_test.h, which
 * tests/CMakeLists.txt forces into sequencer.c, makes it seqTest_random() here.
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
#include "ledHandler.h"
#include "menu/menu.h"
#include "Preset/PresetManager.h"
#include "Soundengine/DSPAudio/DrumVoice.h"
#include "Soundengine/DSPAudio/automationNode.h"
#include "Soundengine/DSPAudio/random.h"
#include "Soundengine/FxBus.h"
#include "Soundengine/globals.h"
#include "Soundengine/MIDI/MidiParser.h"
#include "Soundengine/MIDI/MidiVoiceControl.h"
#include "Soundengine/MIDI/Uart.h"
#include "Soundengine/Sequencer/seq_platform.h"
#include "Soundengine/Sequencer/sequencer.h"
#include "Soundengine/TriggerOut.h"
#include "Soundengine/USB/usb_manager.h"
#include "Soundengine/vsched.h"
#include "seq_random_test.h"
static uint32_t freshAt, freshes;	/* the last 16th in which another pattern began, and how many did */
static uint8_t homeThere;		/* the knobs arrive at home with it */
uint8_t perfHome_boundary(uint32_t absStep, uint8_t fresh)	/* LICHOMAT v0.11, test_perfhome.c */
{
	if (fresh) { freshAt = absStep; freshes++; }
	return fresh && homeThere;
}
#undef patternGen_generate	/* the seam is sequencer.c's; here the generator itself (LICHOMAT v0.8) */
#include "Soundengine/Sequencer/PatternGen.h"

#define GUARD_AFTER 256		/* past index 255, where fw 1.7 put the pattern */
#define GUARD_BYTE 0xA5
#define MS (SEQC_CPU_HZ / 1000u)

//------------------------------------------------------------------------------
// The song and its guard bytes
//------------------------------------------------------------------------------
static uint8_t songAndGuard[MAX_SONG_LENGTH + GUARD_AFTER];

/** guard bytes after the song that a store changed */
static int changedAfterSong(void)
{
	int n = 0;
	for (int i = MAX_SONG_LENGTH; i < (int)sizeof songAndGuard; i++)
		if (songAndGuard[i] != GUARD_BYTE)
			n++;
	return n;
}

//------------------------------------------------------------------------------
// Firmware state that sequencer.c reads and writes
//------------------------------------------------------------------------------
uint8_t activeParameters[NUM_PARAMS];
FxBus fxBus;
DWT_Type host_dwt;
uint8_t frontParser_activeTrack;
uint8_t frontParser_shownPattern;
uint8_t menu_activeBar;
uint8_t menu_activePage;
uint8_t menu_loadedPresetNr[NUM_CURRENT];
uint8_t menu_playedPattern;
uint8_t menu_selectedPresetNr[NUM_PRESET_LOCATIONS];
uint8_t menu_shownPattern;
uint8_t menu_songMenuPosition;
uint8_t midiParser_txRxFilter;
uint8_t midi_MidiChannels[8];

//------------------------------------------------------------------------------
// Stand-ins for the functions it calls
//------------------------------------------------------------------------------
static seqc_time_t hostNow = 1;		/* seqp_now(), in cycles */

void seqp_init(void) {}
seqc_time_t seqp_now(void) { return hostNow; }
bool seqp_syncWaiting(void) { return true; }	/* so that every seq_tick() here does all of its work */
bool seqp_syncPop(seqc_time_t now, seqp_src_t *source, seqq_entry_t *entry, seqc_time_t *stamp)
{
	(void)now; (void)source; (void)entry; (void)stamp;
	return false;
}

uint32_t GetRngValue(void) { return 0x12345678u; }
/* the steps' own values: what each parameter has in the sound, 200 is where its knob stands (LICHOMAT v0.14) */
#define KNOB 200
static uint8_t inSound[256];
void autoNode_init(AutomationNode *node) { node->destination = NO_AUTOMATION; }
void autoNode_setDestination(AutomationNode *node, uint16_t dest)
{
	inSound[node->destination & 0xffu] = KNOB;
	node->destination = dest;
}
void autoNode_updateValue(AutomationNode *node, uint8_t val) { if (node->destination != NO_AUTOMATION) inSound[node->destination & 0xffu] = val; }
uint8_t buttonHandler_getMode(void) { return SELECT_MODE_VOICE; }
void led_blinkHandler(void) {}
void led_clearActive_step(void) {}
void led_clearAllBlinkLeds(void) {}
void led_clearSequencerLeds(void) {}
uint8_t led_idx2StepLed(uint8_t idx) { return idx; }
void led_initPatternSelectLeds(void) {}
void led_resetBlinkTimer(void) {}
static int chaseCalls;			/* led_setActive_step() */
static uint8_t chaseStep[64];
static int noteOns;			/* voiceControl_noteOn() */
float adc_getFaderVolume(uint8_t idx) { (void)idx; return 1.f; }	/* v0.12: every fader is up */
static uint8_t noteOnVoice[64];
static seqc_time_t noteOnAt[64];
void led_setActive_step(uint8_t stepNr)
{
	if (chaseCalls < 64)
		chaseStep[chaseCalls] = stepNr;
	chaseCalls++;
}
void led_setBlinkLed(const uint8_t ledNr, const uint8_t onOff) { (void)ledNr; (void)onOff; }
void led_setValue(uint8_t val, uint8_t ledNr) { (void)val; (void)ledNr; }
void led_updateSeqLeds(void) {}
void lfo_recalcSync(void) {}
uint8_t menu_getActiveVoice(void) { return 0; }
uint8_t menu_getViewedPattern(void) { return 0; }
void menu_repaint(void) {}
void menu_repaintAll(void) {}
void menu_setShownPattern(uint8_t patternNr) { (void)patternNr; }
void midiParser_checkMtc(void) {}
void midiParser_parseMidiMessage(volatile MidiMsg msg) { (void)msg; }
void preset_loadDrumsetRam(uint8_t presetNr, uint8_t isMorph, uint8_t sendImmediate)
{
	(void)presetNr; (void)isMorph; (void)sendImmediate;
}
static int patTouches;			/* preset_touchTimer(PRESET_PAT_TIMER), LICHOMAT v0.8 */
void preset_touchTimer(PresetTimer type) { if (type == PRESET_PAT_TIMER) patTouches++; }
void trigger_clockTick(uint8_t onOff, uint8_t cnt) { (void)onOff; (void)cnt; }
void trigger_reset(uint8_t value) { (void)value; }
void trigger_setClockPhase(uint8_t pulse) { (void)pulse; }
/* LICHOMAT v0.6 (review of Task 7): seq_addNoteAt() records inside seq_tick() only; the MIDI
 * parser's place there, seq_parseMidiInput(), calls this stand-in, which plays one note */
static struct { bool on, stamped; uint8_t track, vel, note; seqc_time_t t; } tickNote;
void uart_processMidi(uint8_t maxBytes)
{
	(void)maxBytes;
	if (!tickNote.on)
		return;
	tickNote.on = false;
	if (tickNote.stamped)
		seq_addNoteAt(tickNote.track, tickNote.vel, tickNote.note, tickNote.t);
	else
		seq_addNote(tickNote.track, tickNote.vel, tickNote.note);
}
void uart_sendFrontpanelByte(uint8_t data) { (void)data; }
void uart_sendFrontpanelSysExByte(uint8_t data) { (void)data; }
static int midiOns;			/* LICHOMAT v0.7 (plan v0.7 Task 4): the Note Ons given to uart_sendMidi() */
static uint8_t midiOnStatus[64], midiOnVel[64];
void uart_sendMidi(MidiMsg msg)
{
	if ((msg.status & 0xF0) != 0x90)
		return;
	if (midiOns < 64)
	{
		midiOnStatus[midiOns] = msg.status;
		midiOnVel[midiOns] = msg.data2;
	}
	midiOns++;
}
uint8_t usb_getMidi(MidiMsg *msg) { (void)msg; return 0; }
uint8_t usb_midiWaiting(void) { return 1; }
uint8_t uart_midiWaiting(void) { return 1; }
void usb_sendMidi(MidiMsg msg) { (void)msg; }
static int slideCalls;			/* Drum_setSlide() (LICHOMAT v0.3, plan P4) */
static uint8_t slideVoice[64], slideOn[64];
static int slideAtNoteOn[64];		/* noteOns at the call */
void Drum_setSlide(const uint8_t voiceNr, const uint8_t on)
{
	if (slideCalls < 64)
	{
		slideVoice[slideCalls] = voiceNr;
		slideOn[slideCalls] = on;
		slideAtNoteOn[slideCalls] = noteOns;
	}
	slideCalls++;
}
void voiceControl_noteOff(uint8_t voice) { (void)voice; }
static int fillOnNoteOn = -1;		/* >= 0: the next Note On calls seq_setFill() with it, once */
void voiceControl_noteOn(uint8_t voice, uint8_t note, uint8_t vel)
{
	(void)note; (void)vel;
	if (noteOns < 64)
	{
		noteOnVoice[noteOns] = voice;
		noteOnAt[noteOns] = hostNow;
	}
	noteOns++;
	if (fillOnNoteOn >= 0)
	{
		const int on = fillOnNoteOn;
		fillOnNoteOn = -1;
		seq_setFill((uint8_t)on);
	}
}
static vsched_rec_t posted[64];		/* vsched_post() (LICHOMAT v0.5, plan Task 10) */
static seqc_time_t postedAt[64];
static int posts, noteOnEvents;
void vsched_post(const vsched_rec_t *r)
{
	if (posts < 64)
	{
		posted[posts] = *r;
		postedAt[posts] = hostNow;
	}
	posts++;
}
void voiceControl_noteOnEvent(uint8_t voice) { (void)voice; noteOnEvents++; }

//------------------------------------------------------------------------------
// Driving the sequencer
//------------------------------------------------------------------------------
/** seq_tick() every millisecond for ms milliseconds */
static void run(int ms)
{
	for (int i = 0; i < ms; i++) {
		hostNow += MS;
		seq_tick();
	}
}

/** a fresh sequencer, stopped, in pattern mode on pattern 0, with the test's
 * song: patterns 0, 1, 2, then SONG_END, and guard bytes after it. The backup
 * buffer holds the active pattern, as the boot's project load leaves it
 * (preset_loadProject(), appMain.c): seq_init() does not touch it, and the
 * pattern switch below copies it back into the active pattern, so a stale or
 * zeroed buffer would give pattern 0 lengths of 0 and silent steps. */
/** LICHOMAT v0.6: a note at time t recorded inside one more seq_tick() at the host's time */
static void addNoteAtInTick(uint8_t track, uint8_t vel, uint8_t note, seqc_time_t t)
{
	tickNote.on = true;
	tickNote.stamped = true;
	tickNote.track = track;
	tickNote.vel = vel;
	tickNote.note = note;
	tickNote.t = t;
	seq_tick();
}

/** LICHOMAT v0.6: an unstamped note (seq_addNote()) recorded inside one more seq_tick() */
static void addNoteInTick(uint8_t track, uint8_t vel, uint8_t note)
{
	tickNote.on = true;
	tickNote.stamped = false;
	tickNote.track = track;
	tickNote.vel = vel;
	tickNote.note = note;
	seq_tick();
}

static void reset(void)
{
	activeParameters[PAR_TRIG_TIMING] = 1;	/* LICHOMAT v0.5: blk, v0.4's path, which the cases above were written for (plan P11) */
	seq_init();
	seq_copyPatternToBackupBuffer(seq_activePattern);
	seq_setRunning(0);
	seq_setSongModeEnabled(0);
	seq_setNextPattern(0);
	run(1);
	memset(songAndGuard, GUARD_BYTE, sizeof songAndGuard);
	memset(songAndGuard, SONG_END, MAX_SONG_LENGTH);
	songAndGuard[0] = 0;
	songAndGuard[1] = 1;
	songAndGuard[2] = 2;
	seq_activeSong = songAndGuard;
	seq_songPositionPointer = 0;
	menu_songMenuPosition = 0;
}

/** play for ms milliseconds, then the stop button (CortexParser.c,
 * FRONT_SEQ_RUN_STOP 0): rewind and stop */
static void playAndStop(int ms)
{
	seq_setRunning(1);
	run(ms);
	seq_resetPosition();
	seq_setRunning(0);
	run(1);
}

//------------------------------------------------------------------------------
// The song page
//------------------------------------------------------------------------------
TEST(sequencer_song_page_after_a_stop)
{
	reset();
	playAndStop(500);
	ASSERT_EQ(seq_songPositionPointer, 0xff);	/* before entry 0 */

	seq_setNextPattern(1);			/* a pattern selected while stopped */
	run(1);
	seq_addPatternToSong(5);		/* a step button on the song page */
	ASSERT_EQ(changedAfterSong(), 0);	/* fw 1.7: song[255] = 5 */
	ASSERT_EQ(songAndGuard[0], 5);
	ASSERT_EQ(menu_songMenuPosition, 1);
	ASSERT_EQ(songAndGuard[1], 1);
}

TEST(sequencer_song_page_after_song_mode_on)
{
	reset();
	seq_setSongModeEnabled(1);
	ASSERT_EQ(seq_songPositionPointer, 0xff);
	seq_setNextPattern(2);
	run(1);
	ASSERT_EQ(menu_songMenuPosition, 0);	/* fw 1.7: 255 */
	seq_addPatternToSong(7);
	ASSERT_EQ(changedAfterSong(), 0);
	ASSERT_EQ(songAndGuard[0], 7);
	ASSERT_EQ(menu_songMenuPosition, 1);
}

TEST(sequencer_song_page_follows_the_song)
{
	/* the cursor follows the song pointer, as in fw 1.7: entry 0 at the start,
	 * entries 1 and 2 at the pattern ends 2 s and 4 s later (16 steps at 120 BPM).
	 * The END in entry 3 would stop at 6 s. */
	reset();
	seq_setSongModeEnabled(1);
	seq_setRunning(1);
	int moves = 0;
	uint8_t lastPointer = seq_songPositionPointer;
	for (int ms = 0; ms < 5000; ms++) {
		run(1);
		if (seq_songPositionPointer != lastPointer) {
			lastPointer = seq_songPositionPointer;
			moves++;
			ASSERT_TRUE(seq_songPositionPointer < MAX_SONG_LENGTH);
			ASSERT_EQ(menu_songMenuPosition, seq_songPositionPointer);
		}
	}
	ASSERT_EQ(moves, 3);
	ASSERT_EQ(menu_songMenuPosition, 2);
	ASSERT_EQ(changedAfterSong(), 0);
	seq_resetPosition();
	seq_setRunning(0);
	run(1);
}

//------------------------------------------------------------------------------
// The automation step that a held button arms (CortexParser.c
// FRONT_ARM_AUTOMATION_STEP), and a knob turn writes (seq_recordAutomation())
//------------------------------------------------------------------------------
TEST(sequencer_automation_step_in_range)
{
	reset();
	seq_armAutomationStep(5, 1, 1);
	ASSERT_TRUE(seq_isAutomationStepArmed());
	seq_recordAutomation(1, 10, 11);
	ASSERT_EQ(seq_patternSet.seq_subStepPattern[seq_activePattern][1][5].param1Nr, 10);
	ASSERT_EQ(seq_patternSet.seq_subStepPattern[seq_activePattern][1][5].param1Val, 11);
	seq_armAutomationStep(0, 0, 0);
	ASSERT_FALSE(seq_isAutomationStepArmed());
	seq_recordAutomation(1, 12, 13);
	ASSERT_EQ(seq_patternSet.seq_subStepPattern[seq_activePattern][1][5].param1Nr, 10);
}

TEST(sequencer_automation_step_past_63_is_not_armed)
{
	/* fw 1.7 armed step 79 of track 1, and the knob turn wrote step 16 of track 2 */
	reset();
	const Step before = seq_patternSet.seq_subStepPattern[seq_activePattern][1][15];
	seq_armAutomationStep(79, 0, 1);
	ASSERT_FALSE(seq_isAutomationStepArmed());
	seq_recordAutomation(0, 10, 11);
	ASSERT_EQ(memcmp(&before, &seq_patternSet.seq_subStepPattern[seq_activePattern][1][15], sizeof before), 0);

	/* nor a track past the last one: the next pattern's track 1 */
	const Step nextPattern = seq_patternSet.seq_subStepPattern[seq_activePattern + 1][0][5];
	seq_armAutomationStep(5, NUM_TRACKS, 1);
	ASSERT_FALSE(seq_isAutomationStepArmed());
	seq_recordAutomation(0, 10, 11);
	ASSERT_EQ(memcmp(&nextPattern, &seq_patternSet.seq_subStepPattern[seq_activePattern + 1][0][5], sizeof nextPattern), 0);
}

//------------------------------------------------------------------------------
// LICHOMAT v0.2 (plan V1): the per-track settings follow the pattern operations
//------------------------------------------------------------------------------
TEST(sequencer_groove_follows_copy_clear_and_backup)
{
	reset();
	static const TrackGroove none[NUM_TRACKS];
	const TrackGroove g = { .tempo = -1, .humTime = 4, .humVol = 10, .delay = -3 };
	seq_patternSet.groove[3][2] = g;
	seq_copyTrack(2, 5, 3);
	ASSERT_EQ(memcmp(&seq_patternSet.groove[3][5], &g, sizeof g), 0);
	seq_copyPattern(3, 7);
	ASSERT_EQ(memcmp(seq_patternSet.groove[7], seq_patternSet.groove[3], sizeof none), 0);
	seq_copyPatternToBackupBuffer(3);
	memset(seq_patternSet.groove[3], 0, sizeof none);
	seq_copyBackupBufferToPattern(3);
	ASSERT_EQ(memcmp(&seq_patternSet.groove[3][2], &g, sizeof g), 0);
	seq_clearTrack(2, 3);
	ASSERT_EQ(memcmp(&seq_patternSet.groove[3][2], &none[0], sizeof g), 0);
	ASSERT_EQ(memcmp(&seq_patternSet.groove[3][5], &g, sizeof g), 0);	/* the other track stays */
	seq_clearPattern(7);
	ASSERT_EQ(memcmp(seq_patternSet.groove[7], none, sizeof none), 0);
}

//------------------------------------------------------------------------------
// The probability draw (stage 1b F5): seq_cbRandom() returns SEQ_RANDOM(), which
// stubs/seq_random_test.h makes seqTest_random() for this target. The firmware
// keeps GetRngValue(), the hardware RNG.
//------------------------------------------------------------------------------
static int seqTestRandomCalls;

uint32_t seqTest_random(void)
{
	seqTestRandomCalls++;
	return 0;
}

TEST(sequencer_probability_draw_takes_seq_random)
{
	reset();
	seq_setMainStep(0, 0, 0, 1);		/* pattern 0, track 1, step 1 */
	seqTestRandomCalls = 0;
	playAndStop(500);
	seq_setMainStep(0, 0, 0, 0);
	ASSERT_TRUE(seqTestRandomCalls > 0);
}

//------------------------------------------------------------------------------
// LICHOMAT v0.2 (plan V6): a track at x3/4 through the glue. The start is applied
// by the seq_tick() 1 ms after seq_setRunning(1); a step of the track is 166.667 ms.
//------------------------------------------------------------------------------
/** the ms after start + 1 of voice's Note Ons */
static int voiceOns(uint8_t voice, seqc_time_t start, double *out, int max)
{
	int n = 0;
	for (int i = 0; i < noteOns && i < 64; i++)
		if (noteOnVoice[i] == voice && n < max)
			out[n++] = (double)(noteOnAt[i] - start) / MS - 1.0;
	return n;
}

TEST(sequencer_track_tempo_steps_and_chase_light)
{
	reset();
	seq_patternSet.groove[0][1].tempo = -1;		/* x3/4 */
	for (uint8_t s = 0; s < 3; s++)
		seq_setMainStep(0, 1, s, 1);
	frontParser_activeTrack = 1;
	noteOns = chaseCalls = 0;
	const seqc_time_t start = hostNow;
	seq_setRunning(1);
	run(250);
	ASSERT_EQ(seq_getStepIndex(1), 1);		/* own step 1: 166.7 .. 333.3 ms */
	ASSERT_EQ(seq_getStepIndex(0), 1);		/* master step 1: 125 .. 250 ms */
	run(150);
	double at[8];
	ASSERT_EQ(voiceOns(1, start, at, 8), 3);
	static const double want[3] = { 0.0, 166.667, 333.333 };
	for (int k = 0; k < 3; k++)
		ASSERT_TRUE(at[k] >= want[k] - 0.01 && at[k] < want[k] + 1.0);
	/* the chase light follows the track's own steps: 0 at the master boundary 0, then
	 * 1 and 2 at its own boundaries, none at the master boundaries 1 to 3 */
	ASSERT_EQ(chaseCalls, 3);
	for (int k = 0; k < 3; k++)
		ASSERT_EQ(chaseStep[k], k);
	seq_setRunning(0);
	run(1);
}

TEST(sequencer_recording_quantizes_to_the_tracks_own_steps)
{
	reset();
	seq_patternSet.groove[0][1].tempo = -1;		/* x3/4 */
	seq_setMainStep(0, 1, 0, 1);
	seq_setMainStep(0, 1, 1, 1);
	seq_setRecordingMode(1);
	noteOns = 0;
	const seqc_time_t start = hostNow;
	seq_setRunning(1);
	run(278);		/* own step 1 began at 167.7 ms: its phase is 0.66 */
	addNoteInTick(1, 100, 64);	/* LICHOMAT v0.6: inside seq_tick(), as the MIDI parser */
	ASSERT_TRUE(seq_isMainStepActive(1, 2, 0));	/* own step 2, not master step 2 */
	run(122);		/* step 2 at 334.3 ms is skipped once */
	double at[8];
	ASSERT_EQ(voiceOns(1, start, at, 8), 2);
	seq_setRecordingMode(0);
	seq_setRunning(0);
	run(1);
}

//------------------------------------------------------------------------------
// LICHOMAT v0.2 (plan V9): rotation within the track length
//------------------------------------------------------------------------------
TEST(sequencer_rotate_moves_steps_within_the_length)
{
	reset();
	const uint8_t p = 4, t = 2;
	seq_patternSet.length[p][t] = 5;
	for (uint8_t s = 0; s < NUM_STEPS; s++)
	{
		seq_patternSet.seq_subStepPattern[p][t][s] = (Step){ .volume = (uint8_t)(0x80 | s), .prob = (uint8_t)(101 + s % 15),
			.note = (uint8_t)(30 + s), .param1Nr = s, .param1Val = (uint8_t)(2 * s), .param2Nr = (uint8_t)(s + 1),
			.param2Val = (uint8_t)(3 * s) };
		seq_patternSet.seq_stepTiming[p][t][s] = (StepTiming){ .flam = (uint8_t)(s % 6), .shift = (uint8_t)(s % 15) };
		seq_setMainStep(p, t, s, (uint8_t)(s % 3 == 0));
	}
	static Step steps[NUM_STEPS];
	static StepTiming timing[NUM_STEPS];
	uint8_t on[NUM_STEPS];
	memcpy(steps, seq_patternSet.seq_subStepPattern[p][t], sizeof steps);
	memcpy(timing, seq_patternSet.seq_stepTiming[p][t], sizeof timing);
	for (uint8_t s = 0; s < NUM_STEPS; s++)
		on[s] = seq_isMainStepActive(t, s, p);
	seq_rotateTrack(t, p, 1);		/* later: step s takes step s - 1, step 0 takes step 4 */
	for (uint8_t s = 0; s < NUM_STEPS; s++)
	{
		const uint8_t from = s < 5 ? (uint8_t)((s + 4) % 5) : s;
		ASSERT_EQ(memcmp(&seq_patternSet.seq_subStepPattern[p][t][s], &steps[from], sizeof(Step)), 0);
		ASSERT_EQ(memcmp(&seq_patternSet.seq_stepTiming[p][t][s], &timing[from], 1), 0);
		ASSERT_EQ(seq_isMainStepActive(t, s, p), on[from]);
	}
	seq_rotateTrack(t, p, -1);		/* back */
	ASSERT_EQ(memcmp(seq_patternSet.seq_subStepPattern[p][t], steps, sizeof steps), 0);
	ASSERT_EQ(memcmp(seq_patternSet.seq_stepTiming[p][t], timing, sizeof timing), 0);
	/* raw length 0 is 16 steps; length 1 has nothing to rotate; the next track is untouched */
	seq_patternSet.length[p][t] = 0;
	seq_rotateTrack(t, p, -1);
	ASSERT_EQ(memcmp(&seq_patternSet.seq_subStepPattern[p][t][15], &steps[0], sizeof(Step)), 0);
	ASSERT_EQ(memcmp(&seq_patternSet.seq_subStepPattern[p][t][0], &steps[1], sizeof(Step)), 0);
	ASSERT_EQ(memcmp(&seq_patternSet.seq_subStepPattern[p][t][16], &steps[16], sizeof(Step)), 0);
	seq_patternSet.length[p][3] = 1;
	const Step s3 = seq_patternSet.seq_subStepPattern[p][3][0];
	seq_rotateTrack(3, p, 1);
	ASSERT_EQ(memcmp(&seq_patternSet.seq_subStepPattern[p][3][0], &s3, sizeof s3), 0);
}

//------------------------------------------------------------------------------
// LICHOMAT v0.3 (plan P4): the slide flag and the probability share Step.prob
TEST(sequencer_step_slide_and_probability_keep_each_other)
{
	Step *s = &seq_patternSet.seq_subStepPattern[3][1][5];
	s->prob = 50;
	seq_setStepSlide(3, 1, 5, 1);
	ASSERT_EQ(s->prob, 0xB2);
	seq_setStepProbKeepSlide(3, 1, 5, 110);
	ASSERT_EQ(s->prob, 0xEE);
	seq_setStepSlide(3, 1, 5, 0);
	ASSERT_EQ(s->prob, 110);
	seq_setStepProbKeepSlide(3, 1, 5, 0xC0);	/* only 7 bits of the edit value count */
	ASSERT_EQ(s->prob, 0x40);
	seq_setStepSlide(64, 1, 5, 1);			/* out of range: nothing */
	seq_setStepSlide(3, 7, 5, 1);
	ASSERT_EQ(s->prob, 0x40);
}

// LICHOMAT v0.3 (plan P4): a slide step of track 0 sets Drum voice 0's slide before
// its Note On; a step of track 3 (not a Drum voice) calls nothing
TEST(sequencer_slide_step_arms_the_drum_voice_before_its_note)
{
	reset();
	Step *s0 = &seq_patternSet.seq_subStepPattern[0][0][0];
	Step *s3 = &seq_patternSet.seq_subStepPattern[0][3][0];
	const Step old0 = *s0, old3 = *s3;
	seq_setMainStep(0, 0, 0, 1);
	seq_setMainStep(0, 3, 0, 1);
	s0->volume |= STEP_ACTIVE_MASK;
	s3->volume |= STEP_ACTIVE_MASK;
	s0->prob = 100 | STEP_SLIDE_FLAG;
	s3->prob = 100;
	noteOns = slideCalls = 0;
	seq_setRunning(1);
	run(100);					/* step 0 only: step 1 is at 125 ms */
	seq_setRunning(0);
	run(1);
	int on0 = -1, on3 = -1;
	for (int i = 0; i < noteOns && i < 64; i++)
	{
		if (noteOnVoice[i] == 0 && on0 < 0) on0 = i;
		if (noteOnVoice[i] == 3 && on3 < 0) on3 = i;
	}
	ASSERT_TRUE(on0 >= 0);
	ASSERT_TRUE(on3 >= 0);
	int calls0 = 0;
	for (int i = 0; i < slideCalls && i < 64; i++)
	{
		ASSERT_TRUE(slideVoice[i] < 3);
		if (slideVoice[i] == 0)
		{
			calls0++;
			ASSERT_EQ(slideOn[i], 1);
			ASSERT_EQ(slideAtNoteOn[i], on0);	/* right before voice 0's Note On */
		}
	}
	ASSERT_EQ(calls0, 1);
	seq_setMainStep(0, 0, 0, 0);
	seq_setMainStep(0, 3, 0, 0);
	*s0 = old0;
	*s3 = old3;
}

/** the modes of Drum_setSlide() for voice 0 since slideCalls was 0, in order */
static int slideModes0(uint8_t *out, int max)
{
	int n = 0;
	for (int i = 0; i < slideCalls && i < 64; i++)
		if (slideVoice[i] == 0 && n < max)
			out[n++] = slideOn[i];
	return n;
}

/* LICHOMAT v0.3 (review of P3): the later hits of a slide step let its glide go on; the
 * first hit of the next step without the flag ends it */
TEST(sequencer_slide_keeps_gliding_through_its_ratchets)
{
	reset();
	seq_setMainStep(0, 0, 0, 1);
	seq_setMainStep(0, 0, 1, 1);
	seq_patternSet.seq_subStepPattern[0][0][0].prob = 100 | STEP_SLIDE_FLAG;
	seq_patternSet.seq_stepTiming[0][0][0].flam = 1;	/* x2: hit 1 at 62.5 ms */
	slideCalls = 0;
	seq_setRunning(1);
	run(200);					/* step 1 at 125 ms, step 2 at 250 ms */
	seq_setRunning(0);
	run(1);
	uint8_t m[8];
	ASSERT_EQ(slideModes0(m, 8), 3);
	ASSERT_EQ(m[0], DRUM_SLIDE_ON);
	ASSERT_EQ(m[1], DRUM_SLIDE_KEEP);
	ASSERT_EQ(m[2], DRUM_SLIDE_OFF);
}

TEST(sequencer_slide_keeps_gliding_through_its_roll_hits)
{
	reset();
	seq_setMainStep(0, 0, 1, 1);			/* step 1 slides, step 2 is off */
	seq_patternSet.seq_subStepPattern[0][0][1].prob = 100 | STEP_SLIDE_FLAG;
	seq_setRollRate(10);				/* 1/32: hits at 0 and 62.5 ms of each step */
	seq_setRunning(1);
	run(120);
	seq_setRoll(0, 1);				/* from step 1's boundary on */
	slideCalls = 0;
	run(160);					/* to 280 ms */
	seq_setRoll(0, 0);
	seq_setRunning(0);
	run(1);
	seq_setRollRate(8);				/* 1/16, as before */
	uint8_t m[8];
	/* step 1: its hit 0 (the roll hit of the same tick is dropped), the roll hit at 187.5 ms;
	 * step 2: the roll hit at 250 ms */
	ASSERT_EQ(slideModes0(m, 8), 3);
	ASSERT_EQ(m[0], DRUM_SLIDE_ON);
	ASSERT_EQ(m[1], DRUM_SLIDE_KEEP);
	ASSERT_EQ(m[2], DRUM_SLIDE_OFF);
}

//------------------------------------------------------------------------------
// LICHOMAT v0.3 (plan P6): mute scenes
//------------------------------------------------------------------------------
TEST(sequencer_mute_scene_store_and_recall_at_the_bar)
{
	uint8_t m;
	seq_clearMuteScenes();
	seq_setMuteSceneQuant(0);
	seq_setMute(7, 0);			/* unmute all */
	seq_setMute(1, 1);
	seq_setMute(4, 1);
	seq_storeMuteScene(2);
	ASSERT_EQ(seq_muteScenes[2], 0x92);	/* stored, tracks 1 and 4 */
	seq_setMute(7, 0);
	const uint8_t serial0 = seq_appliedMuteScene(&m);
	ASSERT_EQ(seq_recallMuteSceneAt(2, 1), 1);
	ASSERT_EQ(seq_isTrackMuted(1), 0);
	seq_muteSceneBoundary(5);
	seq_muteSceneBoundary(255);		/* SEQC_NO_STEP */
	ASSERT_EQ(seq_isTrackMuted(1), 0);
	seq_muteSceneBoundary(32);
	ASSERT_EQ(seq_isTrackMuted(1), 1);
	ASSERT_EQ(seq_isTrackMuted(4), 1);
	ASSERT_EQ(seq_isTrackMuted(0), 0);
	ASSERT_EQ((uint8_t)(seq_appliedMuteScene(&m) - serial0), 1);
	ASSERT_EQ(m, 0x12);
	seq_muteSceneBoundary(48);		/* nothing waits */
	ASSERT_EQ((uint8_t)(seq_appliedMuteScene(&m) - serial0), 1);
	seq_setMute(7, 0);
}

/** LICHOMAT v0.14: a step of a track in pattern 0 with values of its own; nr 255: none */
static void lockStep(uint8_t track, uint8_t step, uint8_t nr1, uint8_t val1, uint8_t nr2, uint8_t val2)
{
	Step *s = &seq_patternSet.seq_subStepPattern[0][track][step];
	seq_setMainStep(0, track, step, 1);
	s->volume = STEP_ACTIVE_MASK | 100;
	s->prob = 100;
	s->param1Nr = nr1;
	s->param1Val = val1;
	s->param2Nr = nr2;
	s->param2Val = val2;
}
#define VOI 247
#define COL 248
#define SND 249
#define DUB 250

// LICHOMAT v0.14: what a step does to the whole mix goes back to the knob's when its track has not played for a turn and a
// step: with the step taken out, with one for the fill, in a pattern that goes without the track. A track that plays on
// takes it back with its next hit, as ever
TEST(sequencer_a_steps_value_on_the_mix_goes_back_after_a_turn)
{
	for (int slow = 0; slow < 2; slow++)
	{	/* 16 steps, and 6 of a track at half the tempo: 12 16ths */
		const int turn = slow ? 12 : 16, at = slow ? 4 : 2;
		reset();
		memset(inSound, KNOB, sizeof inSound);
		seq_clearPattern(0);
		seq_copyPatternToBackupBuffer(0);
		if (slow)
		{
			seq_patternSet.length[0][3] = 6;
			seq_patternSet.groove[0][3].tempo = -3;		/* 192 ticks a step */
		}
		lockStep(3, 2, DUB, 120, PAR_DJ_FILTER, 20);
		seq_setRunning(1);
		run(at * 125 + 60);
		ASSERT_EQ(inSound[DUB], 120);
		ASSERT_EQ(inSound[PAR_DJ_FILTER], 20);
		seq_setMainStep(0, 3, 2, 0);		/* the step is taken out */
		run(turn * 125);
		ASSERT_EQ(inSound[DUB], 120);		/* it may still come, late */
		run(3 * 125);
		ASSERT_EQ(inSound[DUB], KNOB);
		ASSERT_EQ(inSound[PAR_DJ_FILTER], KNOB);
		/* a hit without one takes it back at once */
		seq_setMainStep(0, 3, 2, 1);
		lockStep(3, 4, 255, 0, 255, 0);
		seq_setRunning(0);
		run(1);
		seq_resetPosition();
		seq_setRunning(1);
		run(at * 125 + 60);
		ASSERT_EQ(inSound[DUB], 120);
		run(at * 125);
		ASSERT_EQ(inSound[DUB], KNOB);
		/* STOP takes it back too, and a mute */
		run(turn * 125 - at * 125);
		ASSERT_EQ(inSound[DUB], 120);
		seq_setMute(3, 1);
		run(1);
		ASSERT_EQ(inSound[DUB], KNOB);
		seq_setMute(7, 0);
		run(turn * 125);
		ASSERT_EQ(inSound[DUB], 120);
		seq_setRunning(0);
		run(2);
		ASSERT_EQ(inSound[DUB], KNOB);
	}
	reset();
	seq_clearPattern(0);
}

// LICHOMAT v0.14: BAR< silences the steps' own voi, snd and dub, which are heard with the knobs at 0 too; their colour and the
// DJ filter it leaves. START lets all of them be heard
TEST(sequencer_steps_on_the_mix_are_silenced)
{
	reset();
	memset(inSound, KNOB, sizeof inSound);
	seq_clearPattern(0);
	seq_copyPatternToBackupBuffer(0);
	lockStep(3, 0, VOI, 110, COL, 30);
	lockStep(3, 8, DUB, 90, PAR_DJ_FILTER, 20);
	lockStep(4, 4, SND, 0, 255, 0);			/* one that shuts it is not heard */
	ASSERT_EQ(seq_mixSteps(), 0);
	seq_setRunning(1);
	run(60);
	ASSERT_EQ(inSound[VOI], 110);
	ASSERT_EQ(seq_mixSteps(), 1);
	seq_silenceMixSteps(0x0f, 1);
	ASSERT_EQ(seq_mixSteps(), 0);
	run(1);
	ASSERT_EQ(inSound[VOI], KNOB);			/* at once */
	ASSERT_EQ(inSound[COL], 30);
	run(8 * 125);
	ASSERT_EQ(inSound[DUB], KNOB);
	ASSERT_EQ(inSound[PAR_DJ_FILTER], 20);
	run(8 * 125);
	ASSERT_EQ(inSound[VOI], KNOB);
	ASSERT_EQ(inSound[COL], 30);
	ASSERT_EQ(seq_mixSteps(), 0);
	seq_silenceMixSteps(0x08, 0);			/* a hand on dub */
	ASSERT_EQ(seq_mixSteps(), 1);
	run(8 * 125);
	ASSERT_EQ(inSound[DUB], 90);
	run(8 * 125);
	ASSERT_EQ(inSound[VOI], KNOB);
	seq_setMute(3, 1);
	ASSERT_EQ(seq_mixSteps(), 0);
	seq_setMute(7, 0);
	seq_setRunning(0);
	run(1);
	ASSERT_EQ(seq_mixSteps(), 0);
	seq_resetPosition();
	seq_setRunning(1);
	run(60);
	ASSERT_EQ(inSound[VOI], 110);
	ASSERT_EQ(seq_mixSteps(), 1);
	/* taken out: a turn later there is none */
	seq_setMainStep(0, 3, 0, 0);
	seq_setMainStep(0, 3, 8, 0);
	run(19 * 125);
	ASSERT_EQ(seq_mixSteps(), 0);
	seq_setRunning(0);
	run(1);
	seq_clearPattern(0);
}

// LICHOMAT v0.14: another pattern plays as it is written, whatever BAR< has silenced in the one before; the same one again
// does not. The knobs that arrive on its first 16th are told (test_perfhome.c)
TEST(sequencer_steps_on_the_mix_are_heard_in_another_pattern)
{
	reset();
	memset(inSound, KNOB, sizeof inSound);
	seq_clearPattern(0);
	lockStep(3, 0, VOI, 110, 255, 0);
	seq_copyPattern(0, 1);
	seq_copyPatternToBackupBuffer(0);
	freshes = 0;
	seq_setRunning(1);
	run(60);
	ASSERT_EQ(inSound[VOI], 110);
	seq_silenceMixSteps(0x0f, 1);
	run(2 * 16 * 125);				/* round and round */
	ASSERT_EQ(inSound[VOI], KNOB);
	ASSERT_EQ(freshes, 0);
	seq_setNextPattern(1);
	run(14 * 125);
	ASSERT_EQ(inSound[VOI], KNOB);
	ASSERT_EQ(freshes, 0);
	run(2 * 125);
	ASSERT_EQ(seq_activePattern, 1);
	ASSERT_EQ(inSound[VOI], 110);
	ASSERT_EQ(seq_mixSteps(), 1);
	ASSERT_EQ(freshes, 1);
	ASSERT_EQ(freshAt % 16, 0);
	run(2 * 16 * 125);
	ASSERT_EQ(freshes, 1);
	seq_setRunning(0);
	run(1);
	seq_setNextPattern(0);
	seq_clearPattern(0);
	seq_clearPattern(1);
}

// LICHOMAT v0.15: another pattern that has no such steps: what BAR< has silenced in the one before is not heard in it, so
// the key has nothing to take home there, whatever else the step does (its djf stays for the turn, as ever). What was not
// silent is heard for the turn. Where the knobs arrive at home with that pattern it goes there and then, but not what the
// new pattern's own first step has brought, also when that came early
TEST(sequencer_steps_on_the_mix_of_the_pattern_before)
{
	enum { SILENT, SILENT_AND_DJF, GOES_ON, HOME, HOME_EARLY, HOME_EARLY_NONE, WAYS };
	for (int way = 0; way < WAYS; way++)
	{
		const int silent = way <= SILENT_AND_DJF;
		const int after = (way == GOES_ON) ? 110 : (way == HOME_EARLY) ? 90 : KNOB;
		reset();
		memset(inSound, KNOB, sizeof inSound);
		seq_clearPattern(0);
		seq_clearPattern(1);
		if (way >= HOME_EARLY)
		{	/* the new one's step 1, 30 ticks early, with a value of its own or without */
			lockStep(3, 0, (way == HOME_EARLY) ? VOI : 255, 90, 255, 0);
			seq_setStepMicro(0, 3, 0, 84 - 30);
			seq_copyPattern(0, 1);
			seq_clearPattern(0);
		}
		lockStep(3, 12, VOI, 110, (way == SILENT_AND_DJF) ? PAR_DJ_FILTER : 255, 20);
		seq_copyPatternToBackupBuffer(0);
		homeThere = way >= HOME;
		seq_setRunning(1);
		run(12 * 125 + 60);
		ASSERT_EQ(inSound[VOI], 110);
		ASSERT_EQ(seq_mixSteps(), 1);
		if (silent)
			seq_silenceMixSteps(0x0f, 1);
		run(1);
		ASSERT_EQ(inSound[VOI], silent ? KNOB : 110);
		seq_setNextPattern(1);
		run(4 * 125);
		ASSERT_EQ(seq_activePattern, 1);
		ASSERT_EQ(inSound[VOI], after);
		ASSERT_EQ(seq_mixSteps(), after != KNOB);
		ASSERT_EQ(inSound[PAR_DJ_FILTER], (way == SILENT_AND_DJF) ? 20 : KNOB);
		run(16 * 125);
		ASSERT_EQ(inSound[VOI], (way == HOME_EARLY) ? 90 : KNOB);
		ASSERT_EQ(inSound[PAR_DJ_FILTER], KNOB);
		ASSERT_EQ(seq_mixSteps(), way == HOME_EARLY);
		homeThere = 0;
		seq_setRunning(0);
		run(1);
		seq_setNextPattern(0);
		seq_clearPattern(0);
		seq_clearPattern(1);
	}
}

// LICHOMAT v0.14: for how many blocks a hit's velocity counts on the mix: until its track comes round again
TEST(sequencer_the_turn_of_a_voice)
{
	reset();
	seq_clearPattern(0);
	ASSERT_EQ(seq_voiceTurn(3), 1380u);		/* stopped: two seconds */
	seq_setRunning(1);
	run(10);
	ASSERT_EQ(seq_voiceTurn(3), 17u * 10346u / 120u);
	seq_patternSet.length[0][3] = 64;
	ASSERT_EQ(seq_voiceTurn(3), 65u * 10346u / 120u);
	seq_setMute(3, 1);
	ASSERT_EQ(seq_voiceTurn(3), 4u * 10346u / 120u);
	seq_setMute(7, 0);
	seq_patternSet.length[0][3] = 16;
	seq_patternSet.length[0][5] = 4;		/* the two hats are one voice */
	ASSERT_EQ(seq_voiceTurn(5), 17u * 10346u / 120u);
	seq_patternSet.length[0][6] = 32;
	ASSERT_EQ(seq_voiceTurn(5), 33u * 10346u / 120u);
	seq_setRunning(0);
	run(1);
	seq_clearPattern(0);
}

// LICHOMAT v0.3 (the P5-P8 review): seq_setFill() posts to the mailbox, so a call made while
// the core runs (here from a Note On inside seq_tick(); on the device the main loop that the
// audio interrupt's seq_tick() preempts) is applied by the next seq_tick(): the FILL step plays
// and the core counts no reentry
TEST(sequencer_fill_set_while_the_core_runs_applies)
{
	reset();
	Step *s0 = &seq_patternSet.seq_subStepPattern[0][0][0];
	Step *s4 = &seq_patternSet.seq_subStepPattern[0][0][32];
	const Step old0 = *s0, old4 = *s4;
	seq_setMainStep(0, 0, 0, 1);
	seq_setMainStep(0, 0, 4, 1);
	s0->volume |= STEP_ACTIVE_MASK;
	s4->volume |= STEP_ACTIVE_MASK;
	s0->prob = 100;
	s4->prob = STEP_COND_FILL;
	seqc_stats_t st0, st1;
	seqc_stats(&st0);
	noteOns = 0;
	fillOnNoteOn = 1;				/* step 0's Note On turns fill on */
	seq_setRunning(1);
	run(600);					/* steps 0 to 4; step 4 at 500 ms */
	seq_setFill(0);
	seq_setRunning(0);
	run(1);
	fillOnNoteOn = -1;
	int ons0 = 0;
	for (int i = 0; i < noteOns && i < 64; i++)
		if (noteOnVoice[i] == 0)
			ons0++;
	seqc_stats(&st1);
	ASSERT_EQ(st1.reentries, st0.reentries);
	ASSERT_EQ(ons0, 2);				/* step 0 and the FILL step 4 */
	seq_setMainStep(0, 0, 0, 0);
	seq_setMainStep(0, 0, 4, 0);
	*s0 = old0;
	*s4 = old4;
}

// LICHOMAT v0.3 (the P5-P8 review): clearing the scenes (a new or loaded project) drops a
// waiting recall; the panel sees it as applied with the mutes unchanged, so its LED stops
TEST(sequencer_mute_scene_clear_drops_a_waiting_recall)
{
	uint8_t m;
	seq_clearMuteScenes();
	seq_setMuteSceneQuant(0);
	seq_setMute(7, 0);
	seq_setMute(2, 1);
	seq_storeMuteScene(0);
	seq_setMute(7, 0);
	seq_setMute(5, 1);
	const uint8_t serial0 = seq_appliedMuteScene(&m);
	ASSERT_EQ(seq_recallMuteSceneAt(0, 1), 1);
	seq_clearMuteScenes();
	ASSERT_EQ((uint8_t)(seq_appliedMuteScene(&m) - serial0), 1);
	ASSERT_EQ(m, 0x20);				/* track 5, as before */
	seq_muteSceneBoundary(0);			/* nothing waits any more */
	ASSERT_EQ(seq_isTrackMuted(2), 0);
	ASSERT_EQ(seq_isTrackMuted(5), 1);
	ASSERT_EQ((uint8_t)(seq_appliedMuteScene(&m) - serial0), 1);
	seq_clearMuteScenes();				/* nothing waits: no count */
	ASSERT_EQ((uint8_t)(seq_appliedMuteScene(&m) - serial0), 1);
	seq_setMute(7, 0);
}

TEST(sequencer_mute_scene_empty_step_stopped_and_latest)
{
	seq_clearMuteScenes();
	seq_setMute(7, 0);
	ASSERT_EQ(seq_recallMuteSceneAt(0, 1), 0);	/* empty: nothing */
	seq_setMute(6, 1);
	seq_storeMuteScene(0);
	seq_setMute(7, 0);
	seq_storeMuteScene(1);				/* nothing muted, but stored */
	ASSERT_EQ(seq_muteScenes[1], 0x80);
	seq_storeMuteScene(8);				/* ignored */
	seq_setMuteSceneQuant(1);
	ASSERT_EQ(seq_recallMuteSceneAt(0, 1), 1);
	seq_muteSceneBoundary(5);			/* any master step */
	ASSERT_EQ(seq_isTrackMuted(6), 1);
	ASSERT_EQ(seq_recallMuteSceneAt(1, 0), 1);	/* stopped: at once */
	ASSERT_EQ(seq_isTrackMuted(6), 0);
	seq_setMuteSceneQuant(0);
	seq_recallMuteSceneAt(1, 1);
	seq_recallMuteSceneAt(0, 1);			/* the latest recall wins */
	seq_muteSceneBoundary(0);
	ASSERT_EQ(seq_isTrackMuted(6), 1);
	seq_setMute(7, 0);
}

//------------------------------------------------------------------------------
// LICHOMAT v0.5 (plan Task 10, S8, S10): trg smp posts the voice side as a record
//------------------------------------------------------------------------------
/** steps 0 (volume 90, p-lock 12 = 34) and 4 (slide) of track 0, played 600 ms */
static void playTwoSteps(uint8_t timing)
{
	reset();
	activeParameters[PAR_TRIG_TIMING] = timing;
	Step *s0 = &seq_patternSet.seq_subStepPattern[0][0][0], *s4 = &seq_patternSet.seq_subStepPattern[0][0][4];
	const Step old0 = *s0, old4 = *s4;
	seq_setMainStep(0, 0, 0, 1);
	seq_setMainStep(0, 0, 4, 1);
	s0->volume = 90 | STEP_ACTIVE_MASK;
	s0->param1Nr = 12;
	s0->param1Val = 34;
	s4->volume |= STEP_ACTIVE_MASK;
	s4->prob = 100 | STEP_SLIDE_FLAG;
	posts = noteOns = noteOnEvents = slideCalls = 0;
	seq_setRunning(1);
	run(600);
	seq_setRunning(0);
	run(1);
	seq_setMainStep(0, 0, 0, 0);
	seq_setMainStep(0, 0, 4, 0);
	*s0 = old0;
	*s4 = old4;
}

TEST(sequencer_smp_posts_the_voice_side)
{
	playTwoSteps(0);
	ASSERT_EQ(posts, 2);
	ASSERT_EQ(noteOnEvents, 2);			/* the LED at fire time */
	ASSERT_EQ(noteOns, 0);				/* no trigger at fire time */
	ASSERT_EQ(slideCalls, 0);			/* the slide mode goes with the record */
	for (int i = 0; i < 2; i++)
	{
		ASSERT_EQ(posted[i].track, 0);
		ASSERT_EQ(posted[i].flags & (VS_TIMED | VS_PLOCKS | VS_SRC_MASK), VS_TIMED | VS_PLOCKS | VS_SRC_SEQ);
		ASSERT_TRUE(posted[i].time <= (uint32_t)postedAt[i]);	/* the event's time, not the tick's */
		ASSERT_TRUE(posted[i].time + MS > (uint32_t)postedAt[i]);
	}
	ASSERT_EQ(posted[0].vel, 90);
	ASSERT_EQ(posted[0].p1Nr, 12);
	ASSERT_EQ(posted[0].p1Val, 34);
	ASSERT_EQ((posted[0].flags & VS_SLIDE_MASK) >> VS_SLIDE_SHIFT, DRUM_SLIDE_OFF);
	ASSERT_EQ((posted[1].flags & VS_SLIDE_MASK) >> VS_SLIDE_SHIFT, DRUM_SLIDE_ON);
	const uint32_t d = posted[1].time - posted[0].time;	/* 4 steps at 120 BPM: 108,000,000 cycles */
	ASSERT_TRUE(d >= 107999999u && d <= 108000001u);
}

TEST(sequencer_blk_triggers_at_once)
{
	playTwoSteps(1);
	ASSERT_EQ(posts, 0);
	ASSERT_EQ(noteOns, 2);
	ASSERT_EQ(noteOnEvents, 0);
}

TEST(sequencer_smp_oneshot_roll_posts_an_untimed_record)
{
	reset();
	activeParameters[PAR_TRIG_TIMING] = 0;
	posts = noteOns = noteOnEvents = 0;
	seq_setRoll(2, 1);				/* stopped: the one-shot roll, through the mailbox */
	run(2);
	seq_setRoll(2, 0);
	ASSERT_EQ(posts, 1);
	ASSERT_EQ(noteOnEvents, 1);
	ASSERT_EQ(noteOns, 0);
	ASSERT_EQ(posted[0].track, 2);
	ASSERT_EQ(posted[0].flags, VS_SRC_ONESHOT);	/* untimed, no p-locks before the first step */
	ASSERT_EQ(posted[0].note, SEQ_DEFAULT_NOTE);
}

//------------------------------------------------------------------------------
// LICHOMAT v0.6 (plan v0.6 Task 4): the fine microtiming and the template follow the
// pattern operations (M13)
//------------------------------------------------------------------------------
TEST(sequencer_micro_follows_copy_clear_rotate_and_backup)
{
	reset();
	static const uint8_t none[STEP_FINE_BYTES];
	const TrackTemplate tp = { .id = 3, .amount = -40 };
	for (uint8_t s = 0; s < NUM_STEPS; s++)
		stepFine_set(seq_patternSet.seq_stepFine[3][2], s, (int8_t)(s % 12 - 6));
	seq_patternSet.tmpl[3][2] = tp;
	seq_copyTrack(2, 5, 3);
	ASSERT_EQ(memcmp(seq_patternSet.seq_stepFine[3][5], seq_patternSet.seq_stepFine[3][2], STEP_FINE_BYTES), 0);
	ASSERT_EQ(memcmp(&seq_patternSet.tmpl[3][5], &tp, sizeof tp), 0);
	seq_copyPattern(3, 7);
	ASSERT_EQ(memcmp(seq_patternSet.seq_stepFine[7], seq_patternSet.seq_stepFine[3], sizeof seq_patternSet.seq_stepFine[3]), 0);
	ASSERT_EQ(memcmp(seq_patternSet.tmpl[7], seq_patternSet.tmpl[3], sizeof seq_patternSet.tmpl[3]), 0);
	seq_copyPatternToBackupBuffer(3);
	memset(seq_patternSet.seq_stepFine[3], 0, sizeof seq_patternSet.seq_stepFine[3]);
	memset(seq_patternSet.tmpl[3], 0, sizeof seq_patternSet.tmpl[3]);
	seq_copyBackupBufferToPattern(3);
	ASSERT_EQ(memcmp(seq_patternSet.seq_stepFine[3], seq_patternSet.seq_stepFine[7], sizeof seq_patternSet.seq_stepFine[3]), 0);
	ASSERT_EQ(memcmp(&seq_patternSet.tmpl[3][2], &tp, sizeof tp), 0);
	seq_clearTrack(2, 3);
	ASSERT_EQ(memcmp(seq_patternSet.seq_stepFine[3][2], none, STEP_FINE_BYTES), 0);
	ASSERT_EQ(seq_patternSet.tmpl[3][2].id, 0);
	ASSERT_EQ(seq_patternSet.tmpl[3][2].amount, 0);
	ASSERT_EQ(memcmp(&seq_patternSet.tmpl[3][5], &tp, sizeof tp), 0);	/* the other track stays */
	seq_clearPattern(7);
	for (uint8_t t = 0; t < NUM_TRACKS; t++)
	{
		ASSERT_EQ(memcmp(seq_patternSet.seq_stepFine[7][t], none, STEP_FINE_BYTES), 0);
		ASSERT_EQ(seq_patternSet.tmpl[7][t].id, 0);
	}
	/* a rotation within the length 5 moves each fine part with its step */
	seq_patternSet.length[4][2] = 5;
	for (uint8_t s = 0; s < NUM_STEPS; s++)
		stepFine_set(seq_patternSet.seq_stepFine[4][2], s, (int8_t)(s % 12 - 6));
	seq_rotateTrack(2, 4, 1);
	static const int8_t right[6] = { -2, -6, -5, -4, -3, -1 };
	for (uint8_t s = 0; s < 6; s++)
		ASSERT_EQ(stepFine_get(seq_patternSet.seq_stepFine[4][2], s), right[s]);
	seq_rotateTrack(2, 4, -1);
	for (uint8_t s = 0; s < NUM_STEPS; s++)
		ASSERT_EQ(stepFine_get(seq_patternSet.seq_stepFine[4][2], s), s % 12 - 6);
}

//------------------------------------------------------------------------------
// LICHOMAT v0.6 (plan v0.6 Task 6): the step page's mic and shf, the track page's tpl and amt
// through their direct calls (M14, M16, M17)
//------------------------------------------------------------------------------
static int microOf(uint8_t p, uint8_t t, uint8_t s)
{
	return stepMicro(seq_patternSet.seq_stepTiming[p][t][s], stepFine_get(seq_patternSet.seq_stepFine[p][t], s));
}

TEST(sequencer_micro_step_page)
{
	reset();
	StepTiming *t = &seq_patternSet.seq_stepTiming[2][1][9];
	*t = (StepTiming){ .flam = 4, .shift = 7 };
	seq_setStepMicro(2, 1, 9, 84 + 19);		/* mic +19: shf +2, fine -5 */
	ASSERT_EQ(t->shift, 9);
	ASSERT_EQ(stepFine_get(seq_patternSet.seq_stepFine[2][1], 9), -5);
	ASSERT_EQ(activeParameters[PAR_STEP_SHIFT], 9);
	ASSERT_EQ(activeParameters[PAR_STEP_MICRO], 84 + 19);
	/* spec 6.1: mic +14, then shf +1 -> +2: mic +26 */
	seq_setStepMicro(2, 1, 9, 84 + 14);
	ASSERT_EQ(t->shift, 8);
	seq_setStepShift(2, 1, 9, 9);
	seq_loadStepMicro(2, 1, 9);
	ASSERT_EQ(activeParameters[PAR_STEP_MICRO], 84 + 26);
	/* U33 step 2: on mic +6, shf +1 -> +2 -> +1 reads +18, then +6 */
	seq_setStepMicro(2, 1, 9, 84 + 6);
	ASSERT_EQ(t->shift, 8);
	seq_setStepShift(2, 1, 9, 9);
	ASSERT_EQ(microOf(2, 1, 9), 18);
	seq_setStepShift(2, 1, 9, 8);
	ASSERT_EQ(microOf(2, 1, 9), 6);
	/* a shf edit past the reach stops mic at +-84 */
	seq_setStepMicro(2, 1, 9, 84 + 77);		/* +6 units, fine +5 */
	seq_setStepShift(2, 1, 9, 14);
	ASSERT_EQ(microOf(2, 1, 9), 84);
	ASSERT_EQ(stepFine_get(seq_patternSet.seq_stepFine[2][1], 9), 0);
	seq_setStepMicro(2, 1, 9, 84 - 78);		/* -6 units, fine -6 */
	seq_setStepShift(2, 1, 9, 0);
	ASSERT_EQ(microOf(2, 1, 9), -84);
	/* a menu value past 168 is 0; the flam stayed throughout */
	seq_setStepMicro(2, 1, 9, 200);
	ASSERT_EQ(microOf(2, 1, 9), 0);
	ASSERT_EQ(t->shift, 7);
	ASSERT_EQ(t->flam, 4);
	/* tpl and amt: the direct calls take values past 127, and out-of-range values are the defaults */
	seq_setGrooveParam(1, 2, PAR_TRACK_TPL, 7);
	seq_setGrooveParam(1, 2, PAR_TRACK_TPL_AMT, 200);
	ASSERT_EQ(seq_patternSet.tmpl[2][1].id, 7);
	ASSERT_EQ(seq_patternSet.tmpl[2][1].amount, 100);
	seq_loadGrooveParams(1, 2);
	ASSERT_EQ(activeParameters[PAR_TRACK_TPL], 7);
	ASSERT_EQ(activeParameters[PAR_TRACK_TPL_AMT], 200);
	seq_setGrooveParam(1, 2, PAR_TRACK_TPL, 12);	/* LICHOMAT v0.7: 8..11 are us1..us4 (plan v0.7 V7-1) */
	seq_setGrooveParam(1, 2, PAR_TRACK_TPL_AMT, 201);
	seq_loadGrooveParams(1, 2);
	ASSERT_EQ(activeParameters[PAR_TRACK_TPL], 0);
	ASSERT_EQ(activeParameters[PAR_TRACK_TPL_AMT], 100);
	/* M16: +19 at 120 BPM and x1 is 24.7 ms, at 142 BPM 20.9; -18 at 120 is -23.4; +19 at x3/4
	 * and 142 BPM is 27.9 */
	seq_setBpm(120);
	ASSERT_EQ(seq_stepMicroTenthsMs(1, 2, 84 + 19), 247);
	ASSERT_EQ(seq_stepMicroTenthsMs(1, 2, 84 - 18), -234);
	seq_setBpm(142);
	ASSERT_EQ(seq_stepMicroTenthsMs(1, 2, 84 + 19), 209);
	seq_patternSet.groove[2][1].tempo = -1;
	ASSERT_EQ(seq_stepMicroTenthsMs(1, 2, 84 + 19), 279);
	seq_patternSet.groove[2][1].tempo = -5;		/* x1/4: +84 at 120 BPM is 437.5 ms */
	seq_setBpm(120);
	ASSERT_EQ(seq_stepMicroTenthsMs(1, 2, 168), 4375);
	seq_patternSet.groove[2][1].tempo = 0;
	seq_setBpm(125);				/* +-1 tick is +-1.25 ms: the half away from zero */
	ASSERT_EQ(seq_stepMicroTenthsMs(1, 2, 85), 13);
	ASSERT_EQ(seq_stepMicroTenthsMs(1, 2, 83), -13);
	seq_setBpm(120);
	run(1);
}

TEST(sequencer_micro_host_callbacks_reach_the_core)
{
	/* review of Tasks 4-5: the glue's fine() and tmpl() (seq_cbFine(), seq_cbTmpl()). Track 0,
	 * steps 0 and 2 in smp: fine +5 on step 0 (shift 7) posts them 192 - 5 = 187 ticks apart;
	 * with drg at 100 % (+6 on step 2) 187 + 6 = 193. 281,250 cycles a tick at 120 BPM */
	static const uint32_t want[2] = { 187u * 281250u, 193u * 281250u };
	for (int k = 0; k < 2; k++)
	{
		reset();
		activeParameters[PAR_TRIG_TIMING] = 0;
		Step *s0 = &seq_patternSet.seq_subStepPattern[0][0][0], *s2 = &seq_patternSet.seq_subStepPattern[0][0][2];
		const Step old0 = *s0, old2 = *s2;
		StepTiming *t0 = &seq_patternSet.seq_stepTiming[0][0][0], *t2 = &seq_patternSet.seq_stepTiming[0][0][2];
		const StepTiming oldT0 = *t0, oldT2 = *t2;
		const uint8_t oldFine = seq_patternSet.seq_stepFine[0][0][0];
		const TrackTemplate oldTmpl = seq_patternSet.tmpl[0][0];
		seq_setMainStep(0, 0, 0, 1);
		seq_setMainStep(0, 0, 2, 1);
		s0->volume |= STEP_ACTIVE_MASK;
		s2->volume |= STEP_ACTIVE_MASK;
		*t0 = (StepTiming){ .flam = 0, .shift = 7 };
		*t2 = (StepTiming){ .flam = 0, .shift = 7 };
		seq_patternSet.seq_stepFine[0][0][0] = 0;
		stepFine_set(seq_patternSet.seq_stepFine[0][0], 0, 5);
		seq_patternSet.tmpl[0][0] = (TrackTemplate){ .id = (uint8_t)(k ? 7 : 0), .amount = 0 };
		posts = 0;
		seq_setRunning(1);
		run(400);
		seq_setRunning(0);
		run(1);
		int on[2], n = 0;
		for (int i = 0; i < posts && i < 64; i++)
			if (posted[i].track == 0 && n < 2)
				on[n++] = i;
		ASSERT_EQ(n, 2);
		const uint32_t d = posted[on[1]].time - posted[on[0]].time;
		ASSERT_TRUE(d >= want[k] - 1u && d <= want[k] + 1u);
		seq_setMainStep(0, 0, 0, 0);
		seq_setMainStep(0, 0, 2, 0);
		*s0 = old0;
		*s2 = old2;
		*t0 = oldT0;
		*t2 = oldT2;
		seq_patternSet.seq_stepFine[0][0][0] = oldFine;
		seq_patternSet.tmpl[0][0] = oldTmpl;
	}
	activeParameters[PAR_TRIG_TIMING] = 1;
}

//------------------------------------------------------------------------------
// LICHOMAT v0.6 (plan v0.6 Task 7, spec 10.1 record_micro): recording keeps the played offset
//------------------------------------------------------------------------------
#define TICK_120 281250u		/* cycles of a tick at 120 BPM */

/** record mode and the start; the time of step 0 (the seq_tick() that applies the start) */
static seqc_time_t recordStart(void)
{
	seq_setRecordingMode(1);
	seq_setRunning(1);
	run(1);
	return hostNow;
}

/** one seq_tick() at time t */
static void tickAt(seqc_time_t t)
{
	hostNow = t;
	seq_tick();
}

/** the Note Ons of voice at or after time from, at most max, into at */
static int voiceOnsFrom(uint8_t voice, seqc_time_t from, seqc_time_t *at, int max)
{
	int n = 0;
	for (int i = 0; i < noteOns && i < 64; i++)
		if (noteOnVoice[i] == voice && noteOnAt[i] >= from && n < max)
			at[n++] = noteOnAt[i];
	return n;
}

static void recordStop(void)
{
	seq_setRecordingMode(0);
	seq_setRunning(0);
	run(1);
	activeParameters[PAR_REC_QUANT] = 0;
}

TEST(record_micro_rqn_off_stores_the_offset)
{
	reset();
	activeParameters[PAR_REC_QUANT] = 0;
	const uint8_t tr = 1;
	seq_patternSet.seq_stepTiming[0][tr][4] = (StepTiming){ .flam = 3, .shift = 7 };	/* x4 */
	Step *s4 = &seq_patternSet.seq_subStepPattern[0][tr][4];
	s4->param1Nr = 5;
	s4->param1Val = 66;
	const seqc_time_t t0 = recordStart();
	/* 19 ticks after step 4's grid tick: step 4, shf +2, fine -5; flam and p-locks kept */
	seqc_time_t t = t0 + (seqc_time_t)(4 * 96 + 19) * TICK_120;
	tickAt(t);
	addNoteAtInTick(tr, 100, 64, t);
	ASSERT_TRUE(seq_isMainStepActive(tr, 4, 0));
	ASSERT_EQ(seq_patternSet.seq_stepTiming[0][tr][4].shift, 9);
	ASSERT_EQ(seq_patternSet.seq_stepTiming[0][tr][4].flam, 3);
	ASSERT_EQ(stepFine_get(seq_patternSet.seq_stepFine[0][tr], 4), -5);
	ASSERT_EQ(s4->param1Nr, 5);
	ASSERT_EQ(s4->param1Val, 66);
	ASSERT_EQ(s4->note, 64);
	ASSERT_EQ(s4->volume & 0x7f, 100);
	/* 30 ticks before step 6's: step 6 at -30, with its skip-once marker */
	t = t0 + (seqc_time_t)(6 * 96 - 30) * TICK_120;
	tickAt(t);
	noteOns = 0;
	addNoteAtInTick(tr, 90, 62, t);
	ASSERT_TRUE(seq_isMainStepActive(tr, 6, 0));
	ASSERT_FALSE(seq_isMainStepActive(tr, 5, 0));
	ASSERT_EQ(microOf(0, tr, 6), -30);
	/* this loop plays neither; the next one step 4's four hits at +19, then step 6 at -30 */
	while (hostNow < t0 + (seqc_time_t)(1536 + 600) * TICK_120)
		run(1);
	seqc_time_t at[8];
	ASSERT_EQ(voiceOnsFrom(tr, t, at, 8), 5);
	ASSERT_TRUE(at[0] >= t0 + (seqc_time_t)(1536 + 384 + 19) * TICK_120);
	ASSERT_TRUE(at[0] < t0 + (seqc_time_t)(1536 + 384 + 19) * TICK_120 + MS);
	ASSERT_TRUE(at[4] >= t0 + (seqc_time_t)(1536 + 546) * TICK_120);
	ASSERT_TRUE(at[4] < t0 + (seqc_time_t)(1536 + 546) * TICK_120 + MS);
	recordStop();
}

TEST(record_micro_rqn_on_keeps_the_timing)
{
	reset();
	activeParameters[PAR_REC_QUANT] = 1;
	const uint8_t tr = 1;
	seq_patternSet.seq_stepTiming[0][tr][4] = (StepTiming){ .flam = 3, .shift = 10 };
	stepFine_set(seq_patternSet.seq_stepFine[0][tr], 4, 2);
	const seqc_time_t t0 = recordStart();
	seqc_time_t t = t0 + (seqc_time_t)(4 * 96 + 19) * TICK_120;
	tickAt(t);
	addNoteAtInTick(tr, 100, 64, t);
	ASSERT_TRUE(seq_isMainStepActive(tr, 4, 0));
	ASSERT_EQ(seq_patternSet.seq_stepTiming[0][tr][4].shift, 10);	/* the timing as it was */
	ASSERT_EQ(stepFine_get(seq_patternSet.seq_stepFine[0][tr], 4), 2);
	t = t0 + (seqc_time_t)(6 * 96 - 30) * TICK_120;
	tickAt(t);
	noteOns = 0;
	addNoteAtInTick(tr, 90, 62, t);
	ASSERT_TRUE(seq_isMainStepActive(tr, 6, 0));
	ASSERT_EQ(microOf(0, tr, 6), 0);
	while (hostNow < t0 + (seqc_time_t)(1536 + 600) * TICK_120)
		run(1);
	seqc_time_t at[8];
	ASSERT_EQ(voiceOnsFrom(tr, t, at, 8), 5);		/* step 6 skipped in this loop, then on the grid */
	ASSERT_TRUE(at[4] >= t0 + (seqc_time_t)(1536 + 576) * TICK_120);
	ASSERT_TRUE(at[4] < t0 + (seqc_time_t)(1536 + 576) * TICK_120 + MS);
	recordStop();
}

TEST(record_micro_stamped_note_after_the_boundary)
{
	/* a MIDI note stamped 2 ms (1.536 ticks) before step 4, parsed 3 ms after it: step 4, -2 */
	reset();
	const seqc_time_t t0 = recordStart();
	tickAt(t0 + (seqc_time_t)384 * TICK_120 + 3 * MS);
	const uint32_t stamp = (uint32_t)(t0 + (seqc_time_t)384 * TICK_120 - 2 * MS);
	addNoteAtInTick(1, 100, 60, seq_noteTime(stamp));
	ASSERT_TRUE(seq_isMainStepActive(1, 4, 0));
	ASSERT_FALSE(seq_isMainStepActive(1, 3, 0));
	ASSERT_EQ(microOf(0, 1, 4), -2);
	recordStop();
	/* seq_noteTime() across the 32-bit wrap of the cycle counter */
	tickAt((1ull << 32) + 1000u);
	ASSERT_TRUE(seq_noteTime((uint32_t)(hostNow - 5000u)) == hostNow - 5000u);
	ASSERT_TRUE(seq_noteTime((uint32_t)(hostNow + 700u)) == hostNow + 700u);
}

TEST(record_micro_template_and_delay_are_left_out)
{
	/* lay at 100 % and delay +10 ms (8 ticks): step 5's reference is 480 + 18 + 8 = 506, so a
	 * note at 510 stores +4, and the next loop plays it at 1536 + 510 */
	reset();
	activeParameters[PAR_REC_QUANT] = 0;
	seq_patternSet.tmpl[0][1] = (TrackTemplate){ .id = 2, .amount = 0 };
	seq_patternSet.groove[0][1].delay = 10;
	const seqc_time_t t0 = recordStart();
	const seqc_time_t t = t0 + (seqc_time_t)510 * TICK_120;
	tickAt(t);
	addNoteAtInTick(1, 100, 60, t);
	ASSERT_EQ(microOf(0, 1, 5), 4);
	while (hostNow < t0 + (seqc_time_t)(1536 + 600) * TICK_120)
		run(1);
	seqc_time_t at[4];
	ASSERT_EQ(voiceOnsFrom(1, t, at, 4), 1);
	ASSERT_TRUE(at[0] >= t + (seqc_time_t)1536 * TICK_120);
	ASSERT_TRUE(at[0] < t + (seqc_time_t)1536 * TICK_120 + MS);
	recordStop();
	seq_patternSet.tmpl[0][1] = (TrackTemplate){ 0, 0 };
	seq_patternSet.groove[0][1].delay = 0;
}

TEST(record_micro_roll_hits_keep_the_timing)
{
	/* M21: roll hits record at their own step, the step's timing as it was */
	reset();
	activeParameters[PAR_REC_QUANT] = 0;
	for (uint8_t s = 0; s < 16; s++)
	{
		seq_patternSet.seq_stepTiming[0][1][s] = (StepTiming){ .flam = 0, .shift = 9 };
		stepFine_set(seq_patternSet.seq_stepFine[0][1], s, 3);
	}
	seq_setRollRate(8);				/* 1/16: one roll hit a step */
	recordStart();
	seq_setRoll(1, 1);
	run(700);
	seq_setRoll(1, 0);
	for (uint8_t s = 1; s <= 4; s++)
	{
		ASSERT_TRUE(seq_isMainStepActive(1, s, 0));
		ASSERT_EQ(microOf(0, 1, s), 27);
	}
	recordStop();
}

TEST(record_micro_oneshot_roll_at_the_apply_time)
{
	/* M21: the one-shot roll records at the core's time when seq_tick() applies it, before
	 * that call's seqc_process(): tick 394, step 4 at +10 */
	reset();
	activeParameters[PAR_REC_QUANT] = 0;
	seq_setRollRate(0);				/* One: through the mailbox */
	const seqc_time_t t0 = recordStart();
	tickAt(t0 + (seqc_time_t)394 * TICK_120);
	seq_setRoll(1, 1);
	tickAt(t0 + (seqc_time_t)394 * TICK_120 + MS);
	seq_setRoll(1, 0);
	ASSERT_TRUE(seq_isMainStepActive(1, 4, 0));
	ASSERT_EQ(microOf(0, 1, 4), 10);
	seq_setRollRate(8);
	recordStop();
}

TEST(record_micro_rqn_2_stores_the_offset)
{
	/* review of Task 7 (M22): any rqn value other than 1 is off, also a stored 2 */
	reset();
	activeParameters[PAR_REC_QUANT] = 2;
	seq_patternSet.seq_stepTiming[0][2][4] = (StepTiming){ .flam = 0, .shift = 7 };
	stepFine_set(seq_patternSet.seq_stepFine[0][2], 4, 0);
	const seqc_time_t t0 = recordStart();
	const seqc_time_t t = t0 + (seqc_time_t)(4 * 96 + 19) * TICK_120;
	tickAt(t);
	addNoteAtInTick(2, 100, 64, t);
	ASSERT_TRUE(seq_isMainStepActive(2, 4, 0));
	ASSERT_EQ(microOf(0, 2, 4), 19);
	recordStop();
}

TEST(record_micro_mu_within_the_reach_of_the_template)
{
	/* review of Task 7 (M19): shuffle 127 (swing 64), drg at 200 % on track 2: step 2's G is
	 * +12 and step 3's reference 288 + 64 = 352, so a note at 277 is step 2's, 73 late; the
	 * stored mu is 84 - 12 = 72, and the next loop plays it where it was played, less the tick
	 * that playback's clamp of P takes */
	reset();
	activeParameters[PAR_REC_QUANT] = 0;
	seq_patternSet.tmpl[0][2] = (TrackTemplate){ .id = 7, .amount = 100 };
	seq_setShuffle(1.0f);
	const seqc_time_t t0 = recordStart();
	const seqc_time_t t = t0 + (seqc_time_t)277 * TICK_120;
	tickAt(t);
	addNoteAtInTick(2, 100, 64, t);
	seq_setShuffle(0.0f);
	ASSERT_TRUE(seq_isMainStepActive(2, 2, 0));
	ASSERT_EQ(microOf(0, 2, 2), 72);
	while (hostNow < t0 + (seqc_time_t)(1536 + 300) * TICK_120)
		run(1);
	seqc_time_t at[4];
	ASSERT_EQ(voiceOnsFrom(2, t, at, 4), 1);
	ASSERT_TRUE(at[0] >= t0 + (seqc_time_t)(1536 + 192 + 72 + 12) * TICK_120);
	ASSERT_TRUE(at[0] < t0 + (seqc_time_t)(1536 + 192 + 72 + 12) * TICK_120 + MS);
	recordStop();
	seq_patternSet.tmpl[0][2] = (TrackTemplate){ 0, 0 };
}

TEST(record_micro_only_inside_seq_tick)
{
	/* review of Task 7: seq_addNoteAt() reads the core directly, so outside seq_tick() it
	 * records nothing; inside it records */
	reset();
	activeParameters[PAR_REC_QUANT] = 0;
	seq_setMainStep(0, 3, 4, 0);
	const seqc_time_t t0 = recordStart();
	const seqc_time_t t = t0 + (seqc_time_t)(4 * 96 + 5) * TICK_120;
	tickAt(t);
	seq_addNoteAt(3, 100, 64, t);
	seq_addNote(3, 100, 64);
	ASSERT_FALSE(seq_isMainStepActive(3, 4, 0));
	addNoteAtInTick(3, 100, 64, t);
	ASSERT_TRUE(seq_isMainStepActive(3, 4, 0));
	recordStop();
}

//------------------------------------------------------------------------------
// LICHOMAT v0.7 (plan v0.7 Task 4): the velocity templates follow the pattern operations, the
// host's vtmpl() and userTemplates reach the core, the own templates' capture, the clear of a
// track's microtiming
//------------------------------------------------------------------------------
TEST(sequencer_dynamics_follow_copy_clear_and_backup)
{
	reset();
	const TrackTemplate vt = { .id = 6, .amount = -25 };
	static const TrackTemplate none[NUM_TRACKS];
	seq_patternSet.vtpl[3][2] = vt;
	seq_patternSet.vtpl[3][6] = (TrackTemplate){ .id = 8, .amount = 70 };	/* spec review of group B: the last track too */
	seq_copyTrack(2, 5, 3);
	ASSERT_EQ(memcmp(&seq_patternSet.vtpl[3][5], &vt, sizeof vt), 0);
	seq_copyPattern(3, 7);
	ASSERT_EQ(memcmp(seq_patternSet.vtpl[7], seq_patternSet.vtpl[3], sizeof seq_patternSet.vtpl[3]), 0);
	seq_copyPatternToBackupBuffer(3);
	TrackTemplate row[NUM_TRACKS];
	memcpy(row, seq_patternSet.vtpl[3], sizeof row);
	memset(seq_patternSet.vtpl[3], 0, sizeof seq_patternSet.vtpl[3]);
	seq_copyBackupBufferToPattern(3);
	ASSERT_EQ(memcmp(&seq_patternSet.vtpl[3][2], &vt, sizeof vt), 0);
	ASSERT_EQ(memcmp(seq_patternSet.vtpl[3], row, sizeof row), 0);	/* the whole row, track 6 too */
	seq_clearTrack(2, 3);
	ASSERT_EQ(seq_patternSet.vtpl[3][2].id, 0);
	ASSERT_EQ(seq_patternSet.vtpl[3][2].amount, 0);
	ASSERT_EQ(memcmp(&seq_patternSet.vtpl[3][5], &vt, sizeof vt), 0);	/* the other track stays */
	seq_clearPattern(7);
	ASSERT_EQ(memcmp(seq_patternSet.vtpl[7], none, sizeof none), 0);
	seq_patternSet.vtpl[4][2] = vt;						/* a rotation moves steps, not the track's settings */
	seq_rotateTrack(2, 4, 1);
	ASSERT_EQ(memcmp(&seq_patternSet.vtpl[4][2], &vt, sizeof vt), 0);
	seq_clearPattern(3);
	seq_clearPattern(4);
}

TEST(sequencer_dynamics_host_callbacks_reach_the_core)
{
	/* the glue's vtmpl() (seq_cbVtmpl()) and userTemplates (seq_userTemplates). Track 0, steps 0 and
	 * 2 at volume 127 in smp, voice 1 on MIDI channel 6. k 0: vtp of8 at 100 %: the records and the
	 * Note Ons carry 40 and 127 (q 0, 2); k 1: vtp us1 with -6 dB at position 0: 64 and 127; k 2: tpl
	 * us1 with +12 ticks at position 2: the records 192 + 12 = 204 ticks apart (281,250 cycles) */
	static const uint8_t vel[3][2] = { { 40, 127 }, { 64, 127 }, { 127, 127 } };
	static const uint32_t apart[3] = { 192u * 281250u, 192u * 281250u, 204u * 281250u };
	for (int k = 0; k < 3; k++)
	{
		reset();
		activeParameters[PAR_TRIG_TIMING] = 0;
		midiParser_txRxFilter = 0x10;		/* MIDI_FILTER_NOTES << 4: Note Ons out */
		midi_MidiChannels[0] = 5;
		Step *s0 = &seq_patternSet.seq_subStepPattern[0][0][0], *s2 = &seq_patternSet.seq_subStepPattern[0][0][2];
		const Step old0 = *s0, old2 = *s2;
		seq_setMainStep(0, 0, 0, 1);
		seq_setMainStep(0, 0, 2, 1);
		s0->volume = (uint8_t)(STEP_ACTIVE_MASK | 127);
		s2->volume = (uint8_t)(STEP_ACTIVE_MASK | 127);
		memset(seq_userTemplates, 0, sizeof seq_userTemplates);
		seq_userTemplates[0].vel[0] = -6;
		seq_userTemplates[0].timing[2] = 12;
		seq_patternSet.vtpl[0][0] = (TrackTemplate){ .id = (uint8_t)(k == 0 ? 1 : (k == 1 ? 5 : 0)), .amount = 0 };
		seq_patternSet.tmpl[0][0] = (TrackTemplate){ .id = (uint8_t)(k == 2 ? 8 : 0), .amount = 0 };
		posts = 0;
		midiOns = 0;
		seq_setRunning(1);
		run(400);
		seq_setRunning(0);
		run(1);
		int on[2], n = 0;
		for (int i = 0; i < posts && i < 64; i++)
			if (posted[i].track == 0 && n < 2)
				on[n++] = i;
		ASSERT_EQ(n, 2);
		ASSERT_EQ(posted[on[0]].vel, vel[k][0]);
		ASSERT_EQ(posted[on[1]].vel, vel[k][1]);
		const uint32_t d = posted[on[1]].time - posted[on[0]].time;
		ASSERT_TRUE(d >= apart[k] - 1u && d <= apart[k] + 1u);
		int m = 0;
		for (int i = 0; i < midiOns && i < 64; i++)
			if (midiOnStatus[i] == 0x95)
			{
				if (m < 2)
					ASSERT_EQ(midiOnVel[i], vel[k][m]);
				m++;
			}
		ASSERT_TRUE(m >= 2);
		seq_setMainStep(0, 0, 0, 0);
		seq_setMainStep(0, 0, 2, 0);
		*s0 = old0;
		*s2 = old2;
		seq_patternSet.vtpl[0][0] = (TrackTemplate){ 0, 0 };
		seq_patternSet.tmpl[0][0] = (TrackTemplate){ 0, 0 };
		memset(seq_userTemplates, 0, sizeof seq_userTemplates);
	}
	midi_MidiChannels[0] = 0;
	midiParser_txRxFilter = 0;
	activeParameters[PAR_TRIG_TIMING] = 1;
}

/** step s of track t in pattern p on, at volume vel, with microtiming T */
static void ownStep(uint8_t p, uint8_t t, uint8_t s, uint8_t vel, int micro)
{
	seq_setMainStep(p, t, s, 1);
	Step *st = &seq_patternSet.seq_subStepPattern[p][t][s];
	st->volume = (uint8_t)((st->volume & STEP_ACTIVE_MASK) | (vel & 0x7F));
	stepFine_set(seq_patternSet.seq_stepFine[p][t], s, stepMicro_split(micro, &seq_patternSet.seq_stepTiming[p][t][s]));
}

TEST(own_capture_takes_steps_1_to_16)
{
	/* V7-6..V7-10: the timing part is each step's T, the velocity part its dB below the loudest
	 * of steps 1-16 (127 here); steps that are off, step 21, and steps past the length give 0 and
	 * 0 dB; the other slots stay; no step on empties the slot; the loudest at 0 gives 0 dB */
	reset();
	seq_clearPattern(40);
	static const struct { uint8_t s, vel; int T; int8_t db; } on[8] = {
		{ 0, 100, 12, -2 }, { 2, 127, -7, 0 }, { 3, 64, 84, -6 }, { 5, 40, -84, -10 },
		{ 8, 20, 0, -16 }, { 11, 10, 5, -22 }, { 13, 1, 30, -42 }, { 15, 0, -1, -42 },
	};
	for (uint8_t s = 0; s < NUM_STEPS; s++)			/* stale values on every step, then off */
	{
		ownStep(40, 2, s, 5, 40);
		seq_setMainStep(40, 2, s, 0);
	}
	for (int k = 0; k < 8; k++)
		ownStep(40, 2, on[k].s, on[k].vel, on[k].T);
	ownStep(40, 2, 20, 127, 50);				/* step 21: not a position */
	memset(seq_userTemplates, 0x5A, sizeof seq_userTemplates);
	ASSERT_EQ(seq_captureUserTemplate(2, 40, 1), 8);
	int8_t wantT[16] = { 0 }, wantV[16] = { 0 };
	for (int k = 0; k < 8; k++)
	{
		wantT[on[k].s] = (int8_t)on[k].T;
		wantV[on[k].s] = on[k].db;
	}
	ASSERT_EQ(memcmp(seq_userTemplates[1].timing, wantT, 16), 0);
	ASSERT_EQ(memcmp(seq_userTemplates[1].vel, wantV, 16), 0);
	ASSERT_EQ(seq_userTemplates[0].timing[0], 0x5A);		/* the other slots stay */
	ASSERT_EQ(seq_userTemplates[2].vel[15], 0x5A);
	/* length 12: steps 13-16 give 0 */
	seq_patternSet.length[40][2] = 12;
	ASSERT_EQ(seq_captureUserTemplate(2, 40, 2), 6);
	for (int s = 12; s < 16; s++)
	{
		ASSERT_EQ(seq_userTemplates[2].timing[s], 0);
		ASSERT_EQ(seq_userTemplates[2].vel[s], 0);
	}
	ASSERT_EQ(seq_userTemplates[2].timing[3], 84);
	ASSERT_EQ(seq_userTemplates[2].vel[5], -10);
	/* the loudest at 0: every step on is 0 dB, the timing taken */
	seq_patternSet.length[40][2] = 16;
	for (int k = 0; k < 8; k++)
		seq_patternSet.seq_subStepPattern[40][2][on[k].s].volume &= STEP_ACTIVE_MASK;
	ASSERT_EQ(seq_captureUserTemplate(2, 40, 3), 8);
	static const int8_t zero[16];
	ASSERT_EQ(memcmp(seq_userTemplates[3].vel, zero, 16), 0);
	ASSERT_EQ(memcmp(seq_userTemplates[3].timing, wantT, 16), 0);
	/* no step on: the slot is empty (V7-9) */
	for (uint8_t s = 0; s < NUM_STEPS; s++)
		seq_setMainStep(40, 2, s, 0);
	ASSERT_EQ(seq_captureUserTemplate(2, 40, 1), 0);
	static const UserTemplate empty;
	ASSERT_EQ(memcmp(&seq_userTemplates[1], &empty, sizeof empty), 0);
	/* out of range: nothing changes */
	const UserTemplate keep = seq_userTemplates[2];
	ASSERT_EQ(seq_captureUserTemplate(2, 40, 4), 0);
	ASSERT_EQ(seq_captureUserTemplate(7, 40, 2), 0);
	ASSERT_EQ(seq_captureUserTemplate(2, 64, 2), 0);
	ASSERT_EQ(memcmp(&seq_userTemplates[2], &keep, sizeof keep), 0);
	seq_clearPattern(40);
	seq_clearUserTemplates();
	ASSERT_EQ(seq_userTemplates[0].timing[0], 0);
}

TEST(own_capture_clear_track_micro)
{
	/* V7-14: every step of the track in the pattern to T 0 (shift 7, fine 0), its flam kept; a
	 * stored shift of 15 also becomes 7; the track's templates, the other tracks and the other
	 * patterns stay */
	reset();
	for (uint8_t s = 0; s < NUM_STEPS; s++)
	{
		StepTiming *a = &seq_patternSet.seq_stepTiming[41][1][s];
		a->flam = (uint8_t)(s % 6);
		stepFine_set(seq_patternSet.seq_stepFine[41][1], s, stepMicro_split((s * 7) % 169 - 84, a));
		stepFine_set(seq_patternSet.seq_stepFine[41][2], s, stepMicro_split(13, &seq_patternSet.seq_stepTiming[41][2][s]));
		stepFine_set(seq_patternSet.seq_stepFine[42][1], s, stepMicro_split(-20, &seq_patternSet.seq_stepTiming[42][1][s]));
	}
	seq_patternSet.seq_stepTiming[41][1][63].shift = 15;
	seq_patternSet.tmpl[41][1] = (TrackTemplate){ .id = 4, .amount = 20 };
	seq_patternSet.vtpl[41][1] = (TrackTemplate){ .id = 2, .amount = -30 };
	const uint32_t locks = host_irqDisables;
	seq_clearTrackMicro(1, 41);
	ASSERT_EQ(host_irqDisables - locks, 64u);			/* spec review of group B: each step masked */
	ASSERT_EQ(host_primask, 0u);				/* quality review of group B: and unmasked again */
	for (uint8_t s = 0; s < NUM_STEPS; s++)
	{
		ASSERT_EQ(seq_patternSet.seq_stepTiming[41][1][s].shift, 7);
		ASSERT_EQ(seq_patternSet.seq_stepTiming[41][1][s].flam, s % 6);
		ASSERT_EQ(stepFine_get(seq_patternSet.seq_stepFine[41][1], s), 0);
		ASSERT_EQ(stepMicro(seq_patternSet.seq_stepTiming[41][2][s], stepFine_get(seq_patternSet.seq_stepFine[41][2], s)), 13);
		ASSERT_EQ(stepMicro(seq_patternSet.seq_stepTiming[42][1][s], stepFine_get(seq_patternSet.seq_stepFine[42][1], s)), -20);
	}
	/* quality review of group B: the stored bytes are 0, not only the values (a nibble of -8 reads
	 * 0, but block 2 would be written for it) */
	static const uint8_t noFine[STEP_FINE_BYTES];
	ASSERT_EQ(memcmp(seq_patternSet.seq_stepFine[41][1], noFine, sizeof noFine), 0);
	ASSERT_EQ(seq_patternSet.tmpl[41][1].id, 4);
	ASSERT_EQ(seq_patternSet.vtpl[41][1].amount, -30);
	seq_clearTrackMicro(7, 41);				/* out of range: nothing */
	seq_clearTrackMicro(1, 64);
	ASSERT_EQ(stepMicro(seq_patternSet.seq_stepTiming[42][1][0], stepFine_get(seq_patternSet.seq_stepFine[42][1], 0)), -20);
	seq_clearPattern(41);
	seq_clearPattern(42);
}

TEST(own_capture_takes_what_plays)
{
	/* V7-10 (Q36): the track's timing template is added to each step's T and the volume goes
	 * through its velocity template: lay and of8 at 100 % on 16 steps of T 0 and volume 127 give
	 * lay's ticks and of8's dB (of8's velocities 40, 23, 127 ... round back to its dB); lay at
	 * 200 % with T 80 on step 2 clamps 80 + 36 to 84 */
	reset();
	seq_clearPattern(43);
	for (uint8_t s = 0; s < 16; s++)
		ownStep(43, 3, s, 127, 0);
	seq_patternSet.tmpl[43][3] = (TrackTemplate){ .id = 2, .amount = 0 };	/* lay, 100 % */
	seq_patternSet.vtpl[43][3] = (TrackTemplate){ .id = 1, .amount = 0 };	/* of8, 100 % */
	ASSERT_EQ(seq_captureUserTemplate(3, 43, 0), 16);
	static const int8_t lay[16] = { 0, 18, 0, 5, 0, 18, 0, 5, 0, 18, 0, 5, 0, 18, 0, 5 };
	static const int8_t of8[16] = { -10, -15, 0, -14, -10, -14, 0, -13, -10, -16, 0, -14, -10, -15, 0, -13 };
	ASSERT_EQ(memcmp(seq_userTemplates[0].timing, lay, 16), 0);
	ASSERT_EQ(memcmp(seq_userTemplates[0].vel, of8, 16), 0);
	seq_patternSet.tmpl[43][3].amount = 100;				/* lay, 200 % */
	ownStep(43, 3, 1, 127, 80);
	ASSERT_EQ(seq_captureUserTemplate(3, 43, 0), 16);
	ASSERT_EQ(seq_userTemplates[0].timing[1], 84);
	ASSERT_EQ(seq_userTemplates[0].timing[3], 10);
	/* capturing into the slot the track plays: the old slot is read first */
	seq_patternSet.tmpl[43][3] = (TrackTemplate){ .id = TEMPLATE_BUILTIN + 0, .amount = 0 };	/* us1 */
	seq_patternSet.vtpl[43][3] = (TrackTemplate){ 0, 0 };
	ownStep(43, 3, 1, 127, 0);
	ASSERT_EQ(seq_captureUserTemplate(3, 43, 0), 16);
	ASSERT_EQ(seq_userTemplates[0].timing[1], 84);			/* T 0 + us1's old 84 */
	ASSERT_EQ(seq_userTemplates[0].timing[3], 10);
	seq_clearPattern(43);
	seq_clearUserTemplates();
}

TEST(sequencer_dynamics_vtmpl_reads_the_track_in_its_pattern)
{
	/* implementer of Task 4 (a mutant with vtpl[track][pattern] passed the plan's track 0 in
	 * pattern 0): track 2 in pattern 0 with of8 at 100 % posts 40 and 127 (q 0, 2) while
	 * vtpl[2][0] is off */
	reset();
	activeParameters[PAR_TRIG_TIMING] = 0;
	Step *s0 = &seq_patternSet.seq_subStepPattern[0][2][0], *s2 = &seq_patternSet.seq_subStepPattern[0][2][2];
	const Step old0 = *s0, old2 = *s2;
	seq_setMainStep(0, 2, 0, 1);
	seq_setMainStep(0, 2, 2, 1);
	s0->volume = (uint8_t)(STEP_ACTIVE_MASK | 127);
	s2->volume = (uint8_t)(STEP_ACTIVE_MASK | 127);
	seq_patternSet.vtpl[0][2] = (TrackTemplate){ .id = 1, .amount = 0 };
	seq_patternSet.vtpl[2][0] = (TrackTemplate){ 0, 0 };
	posts = 0;
	seq_setRunning(1);
	run(400);
	seq_setRunning(0);
	run(1);
	int on[2], n = 0;
	for (int i = 0; i < posts && i < 64; i++)
		if (posted[i].track == 2 && n < 2)
			on[n++] = i;
	ASSERT_EQ(n, 2);
	ASSERT_EQ(posted[on[0]].vel, 40);
	ASSERT_EQ(posted[on[1]].vel, 127);
	const uint32_t d = posted[on[1]].time - posted[on[0]].time;
	ASSERT_TRUE(d >= 192u * 281250u - 1u && d <= 192u * 281250u + 1u);
	seq_setMainStep(0, 2, 0, 0);
	seq_setMainStep(0, 2, 2, 0);
	*s0 = old0;
	*s2 = old2;
	seq_patternSet.vtpl[0][2] = (TrackTemplate){ 0, 0 };
	activeParameters[PAR_TRIG_TIMING] = 1;
}

TEST(own_capture_slots_set_and_clear)
{
	/* implementer of Task 4: seq_setUserTemplate() writes one slot and ignores slot 4 and NULL;
	 * seq_setUserTemplates() writes all four and ignores NULL; seq_clearUserTemplates() empties
	 * them */
	static const UserTemplate none[USER_TEMPLATES];
	static UserTemplate all[USER_TEMPLATES];
	for (int u = 0; u < USER_TEMPLATES; u++)
		for (int q = 0; q < TEMPLATE_STEPS; q++)
		{
			all[u].timing[q] = (int8_t)(u * 16 + q - 30);
			all[u].vel[q] = (int8_t)-(u * 10 + q);
		}
	uint32_t locks = host_irqDisables;			/* spec review of group B: each masked */
	seq_clearUserTemplates();
	ASSERT_TRUE(host_irqDisables - locks >= 1u);
	ASSERT_EQ(host_primask, 0u);				/* quality review of group B: unmasked again */
	locks = host_irqDisables;
	seq_setUserTemplate(2, &all[3]);
	ASSERT_TRUE(host_irqDisables - locks >= 1u);
	ASSERT_EQ(host_primask, 0u);				/* quality review of group B: unmasked again */
	ASSERT_EQ(memcmp(&seq_userTemplates[2], &all[3], sizeof all[3]), 0);
	ASSERT_EQ(memcmp(&seq_userTemplates[0], &none[0], sizeof none[0]), 0);
	ASSERT_EQ(memcmp(&seq_userTemplates[3], &none[0], sizeof none[0]), 0);
	seq_setUserTemplate(USER_TEMPLATES, &all[1]);		/* out of range: nothing */
	seq_setUserTemplate(1, NULL);
	ASSERT_EQ(memcmp(&seq_userTemplates[1], &none[0], sizeof none[0]), 0);
	ASSERT_EQ(memcmp(&seq_userTemplates[2], &all[3], sizeof all[3]), 0);
	locks = host_irqDisables;
	seq_setUserTemplates(all);
	ASSERT_TRUE(host_irqDisables - locks >= 1u);
	ASSERT_EQ(host_primask, 0u);				/* quality review of group B: unmasked again */
	ASSERT_EQ(memcmp(seq_userTemplates, all, sizeof all), 0);
	seq_setUserTemplates(NULL);
	ASSERT_EQ(memcmp(seq_userTemplates, all, sizeof all), 0);
	seq_clearUserTemplates();
	ASSERT_EQ(memcmp(seq_userTemplates, none, sizeof none), 0);
}

TEST(own_capture_edges_of_the_length_and_the_range)
{
	/* implementer of Task 4: the step at index len is past the length; a length of 0 plays as
	 * 16 (the core's rule); T -84 with psh at 200 % (-8 at q 2) clamps to -84; out of range with
	 * steps on returns 0 and writes nothing; seq_clearTrackMicro() of track 7 does not reach
	 * pattern 42's track 0, which lies right after pattern 41's track 6 */
	reset();
	seq_clearPattern(44);
	seq_clearUserTemplates();
	ownStep(44, 4, 0, 127, 3);
	ownStep(44, 4, 2, 64, -84);
	ownStep(44, 4, 12, 100, 20);
	ownStep(44, 4, 15, 90, -9);
	seq_patternSet.length[44][4] = 12;
	ASSERT_EQ(seq_captureUserTemplate(4, 44, 0), 2);
	ASSERT_EQ(seq_userTemplates[0].timing[12], 0);
	ASSERT_EQ(seq_userTemplates[0].vel[12], 0);
	ASSERT_EQ(seq_userTemplates[0].timing[2], -84);
	seq_patternSet.length[44][4] = 0;				/* as 16 */
	ASSERT_EQ(seq_captureUserTemplate(4, 44, 1), 4);
	ASSERT_EQ(seq_userTemplates[1].timing[12], 20);
	ASSERT_EQ(seq_userTemplates[1].timing[15], -9);
	ASSERT_EQ(seq_userTemplates[1].vel[15], -3);			/* 90 of 127: -2.99 dB */
	seq_patternSet.length[44][4] = 16;
	seq_patternSet.tmpl[44][4] = (TrackTemplate){ .id = 6, .amount = 100 };	/* psh, 200 % */
	ASSERT_EQ(seq_captureUserTemplate(4, 44, 2), 4);
	ASSERT_EQ(seq_userTemplates[2].timing[2], -84);		/* -84 - 8 */
	ASSERT_EQ(seq_userTemplates[2].timing[0], 3);
	const UserTemplate keep[USER_TEMPLATES] = { seq_userTemplates[0], seq_userTemplates[1],
		seq_userTemplates[2], seq_userTemplates[3] };
	ASSERT_EQ(seq_captureUserTemplate(4, 44, USER_TEMPLATES), 0);
	ASSERT_EQ(seq_captureUserTemplate(NUM_TRACKS, 44, 2), 0);
	ASSERT_EQ(seq_captureUserTemplate(4, NUM_PATTERN, 2), 0);
	ASSERT_EQ(memcmp(seq_userTemplates, keep, sizeof keep), 0);
	for (uint8_t s = 0; s < NUM_STEPS; s++)
		stepFine_set(seq_patternSet.seq_stepFine[42][0], s, stepMicro_split(-20, &seq_patternSet.seq_stepTiming[42][0][s]));
	seq_clearTrackMicro(NUM_TRACKS, 41);
	for (uint8_t s = 0; s < NUM_STEPS; s++)
		ASSERT_EQ(stepMicro(seq_patternSet.seq_stepTiming[42][0][s], stepFine_get(seq_patternSet.seq_stepFine[42][0], s)), -20);
	seq_clearPattern(42);
	seq_clearPattern(44);
	seq_clearUserTemplates();
}

TEST(own_capture_db_below_the_loudest_heard)
{
	/* spec review of group B (V7-10): the dB is below the loudest of the volumes as they play, not
	 * of the steps' own: of8 at 100 % on steps 1 and 5 alone (both -10 dB: 127 plays as 40) gives
	 * 0 dB on both */
	reset();
	seq_clearPattern(45);
	ownStep(45, 1, 0, 127, 0);
	ownStep(45, 1, 4, 127, 0);
	seq_patternSet.vtpl[45][1] = (TrackTemplate){ .id = 1, .amount = 0 };	/* of8, 100 % */
	const uint32_t locks = host_irqDisables;
	ASSERT_EQ(seq_captureUserTemplate(1, 45, 0), 2);
	ASSERT_TRUE(host_irqDisables - locks >= 1u);		/* the slot written masked */
	ASSERT_EQ(host_primask, 0u);				/* quality review of group B: and unmasked again */
	ASSERT_EQ(seq_userTemplates[0].vel[0], 0);
	ASSERT_EQ(seq_userTemplates[0].vel[4], 0);
	seq_clearPattern(45);
	seq_clearUserTemplates();
}

TEST(own_capture_takes_the_velocity_depth)
{
	/* spec review of group B (V7-10): of8 at 50 % (amount -50) on 16 steps at 127 plays half of
	 * of8's dB (velocities 71, 54, 127, 57, ...), which round back to these */
	reset();
	seq_clearPattern(46);
	for (uint8_t s = 0; s < 16; s++)
		ownStep(46, 5, s, 127, 0);
	seq_patternSet.vtpl[46][5] = (TrackTemplate){ .id = 1, .amount = -50 };	/* of8, 50 % */
	ASSERT_EQ(seq_captureUserTemplate(5, 46, 3), 16);
	static const int8_t half[16] = { -5, -7, 0, -7, -5, -7, 0, -7, -5, -8, 0, -7, -5, -7, 0, -7 };
	ASSERT_EQ(memcmp(seq_userTemplates[3].vel, half, 16), 0);
	seq_clearPattern(46);
	seq_clearUserTemplates();
}

TEST(own_capture_loudest_within_the_length)
{
	/* quality review of group B (V7-8, V7-10): a step past the track's length is no position and
	 * not the loudest either: length 12, step 1 at 100 and step 14 at 127 (T 30) give step 1 0 dB
	 * and leave position 14 at 0 */
	reset();
	seq_clearPattern(47);
	ownStep(47, 6, 0, 100, 0);
	ownStep(47, 6, 13, 127, 30);
	seq_patternSet.length[47][6] = 12;
	ASSERT_EQ(seq_captureUserTemplate(6, 47, 1), 1);
	ASSERT_EQ(seq_userTemplates[1].vel[0], 0);
	ASSERT_EQ(seq_userTemplates[1].vel[13], 0);
	ASSERT_EQ(seq_userTemplates[1].timing[13], 0);
	seq_clearPattern(47);
	seq_clearUserTemplates();
}

TEST(sequencer_dynamics_track_page)
{
	/* plan v0.7 Task 6: vtp, vdp and sav through the direct calls (V7-15); values past the lists
	 * are the defaults; tpl takes us1..us4 (V7-1); sav reads --- on every load */
	reset();
	seq_setGrooveParam(1, 2, PAR_TRACK_VTP, 8);
	seq_setGrooveParam(1, 2, PAR_TRACK_VDP, 200);
	ASSERT_EQ(seq_patternSet.vtpl[2][1].id, 8);
	ASSERT_EQ(seq_patternSet.vtpl[2][1].amount, 100);
	activeParameters[PAR_TRACK_TPL_SAVE] = 3;
	seq_loadGrooveParams(1, 2);
	ASSERT_EQ(activeParameters[PAR_TRACK_VTP], 8);
	ASSERT_EQ(activeParameters[PAR_TRACK_VDP], 200);
	ASSERT_EQ(activeParameters[PAR_TRACK_TPL_SAVE], 0);
	seq_setGrooveParam(1, 2, PAR_TRACK_VTP, 9);
	seq_setGrooveParam(1, 2, PAR_TRACK_VDP, 201);
	ASSERT_EQ(seq_patternSet.vtpl[2][1].id, 0);		/* the setter stores the defaults, off at 100 % */
	ASSERT_EQ(seq_patternSet.vtpl[2][1].amount, 0);
	seq_loadGrooveParams(1, 2);
	ASSERT_EQ(activeParameters[PAR_TRACK_VTP], 0);
	ASSERT_EQ(activeParameters[PAR_TRACK_VDP], 100);
	/* Task 6's mutants: a velocity template from elsewhere (a file, a host) loads checked, as
	 * velTemplate_checked(): id 9 is off, an amount of +101 or -101 is 100 % */
	seq_patternSet.vtpl[2][1] = (TrackTemplate){ 9, 101 };
	seq_loadGrooveParams(1, 2);
	ASSERT_EQ(activeParameters[PAR_TRACK_VTP], 0);
	ASSERT_EQ(activeParameters[PAR_TRACK_VDP], 100);
	seq_patternSet.vtpl[2][1] = (TrackTemplate){ 5, -101 };
	seq_loadGrooveParams(1, 2);
	ASSERT_EQ(activeParameters[PAR_TRACK_VTP], 5);
	ASSERT_EQ(activeParameters[PAR_TRACK_VDP], 100);
	seq_setGrooveParam(1, 2, PAR_TRACK_TPL, 11);
	ASSERT_EQ(seq_patternSet.tmpl[2][1].id, 11);
	seq_setGrooveParam(1, 2, PAR_TRACK_TPL, 12);
	ASSERT_EQ(seq_patternSet.tmpl[2][1].id, 0);
	seq_patternSet.vtpl[2][1] = (TrackTemplate){ 0, 0 };	/* the songs' pattern 2 as it was */
	seq_patternSet.tmpl[2][1] = (TrackTemplate){ 0, 0 };
}

//------------------------------------------------------------------------------
// LICHOMAT v0.8 (plan v0.8 Task 4): the pattern generator's glue
//------------------------------------------------------------------------------
/** track of pattern as the generator reads it */
static void genRead(uint8_t pattern, uint8_t track, PatternGenTrack *t)
{
	memset(t, 0, sizeof *t);
	memcpy(t->step, seq_patternSet.seq_subStepPattern[pattern][track], sizeof t->step);
	memcpy(t->timing, seq_patternSet.seq_stepTiming[pattern][track], sizeof t->timing);
	memcpy(t->fine, seq_patternSet.seq_stepFine[pattern][track], sizeof t->fine);
	for (unsigned b = 0; b < NUM_BARS; b++)
		t->on[b] = seq_patternSet.seq_mainSteps[b][pattern][track];
	t->length = seq_patternSet.length[pattern][track];
}
static int genSame(const PatternGenTrack *a, const PatternGenTrack *b)
{
	return !memcmp(a->step, b->step, sizeof a->step) && !memcmp(a->timing, b->timing, sizeof a->timing)
		&& !memcmp(a->fine, b->fine, sizeof a->fine) && !memcmp(a->on, b->on, sizeof a->on) && a->length == b->length;
}
/** the ten generator values of activeParameters, typ first */
static void genShows(const uint8_t want[10])
{
	for (unsigned i = 0; i < 10; i++)
		ASSERT_EQ(activeParameters[PAR_GEN_TYP + i], want[i]);
}

TEST(gen_glue_parameters)
{
	/* G2, G4: the settings per track as menu values; typ loads its defaults and keeps sed src shf;
	 * values past the ranges read the defaults; und reads --- on every load */
	reset();
	ASSERT_EQ(seq_setGenParam(3, 2, PAR_GEN_DEN, 9), 0);	/* typ ---: stored only */
	ASSERT_EQ(seq_patternSet.length[2][3], 16);
	seq_setGenParam(3, 2, PAR_GEN_SED, 42);
	seq_setGenParam(3, 2, PAR_GEN_SRC, 4);
	seq_setGenParam(3, 2, PAR_GEN_SHF, 13);
	activeParameters[PAR_GEN_UND] = 1;
	seq_loadGrooveParams(3, 2);
	genShows((const uint8_t[10]){ 0, 0, 9, 30, 4, 24, 42, 0, 4, 13 });
	ASSERT_EQ(seq_setGenParam(3, 2, PAR_GEN_TYP, PG_TYPE_HAT), PG_WROTE | PG_SOFT);
	genShows((const uint8_t[10]){ 1, 1, 7, 15, 5, 24, 42, 0, 4, 13 });
	ASSERT_EQ(seq_patternSet.length[2][3], 64);
	static const uint16_t par[8] = { PAR_GEN_LEV, PAR_GEN_VAR, PAR_GEN_NOT, PAR_GEN_SHF, PAR_GEN_SRC, PAR_GEN_SED,
		PAR_GEN_STY, PAR_GEN_DEN };
	static const uint8_t past[8] = { 31, 9, 49, 17, 7, 100, 9, 17 };
	for (unsigned i = 0; i < 8; i++)
		seq_setGenParam(3, 2, par[i], past[i]);
	seq_loadGrooveParams(3, 2);
	genShows((const uint8_t[10]){ 1, 0, 0, 30, 4, 24, 0, 0, 0, 8 });
	/* spec §9: a typ past prp (6..255, e.g. from NRPN) is ---: stored as ---, the track stays */
	PatternGenTrack before, after;
	genRead(2, 3, &before);
	patTouches = 0;
	ASSERT_EQ(seq_setGenParam(3, 2, PAR_GEN_TYP, PG_TYPES), 0);
	seq_loadGrooveParams(3, 2);
	ASSERT_EQ(activeParameters[PAR_GEN_TYP], PG_TYPE_OFF);
	ASSERT_EQ(seq_setGenParam(3, 2, PAR_GEN_TYP, 255), 0);
	ASSERT_EQ(seq_setGenParam(3, 2, PAR_GEN_DEN, 5), 0);	/* and the generator is off */
	genRead(2, 3, &after);
	ASSERT_TRUE(genSame(&before, &after)); ASSERT_EQ(patTouches, 0);
	seq_loadGrooveParams(4, 2);	/* another track, its own settings */
	genShows((const uint8_t[10]){ 0, 0, 0, 30, 4, 24, 0, 0, 0, 8 });
	ASSERT_EQ(seq_setGenParam(7, 2, PAR_GEN_TYP, 1) | seq_setGenParam(3, NUM_PATTERN, PAR_GEN_TYP, 1)
		| seq_setGenParam(3, 2, PAR_TRACK_VTP, 1), 0);	/* no track 8, no pattern 64, not a generator parameter */
	seq_loadGrooveParams(3, 2);
	ASSERT_EQ(activeParameters[PAR_GEN_TYP], PG_TYPE_OFF);
}

TEST(gen_glue_writes_what_the_core_makes_masked)
{
	/* G12: with typ set each change rewrites the track as patternGen_generate() makes it from the
	 * pattern (sub from track 1's kick on 1 and 9), each step and the length with interrupts masked,
	 * and touches the pattern's autosave timer once */
	reset();
	seq_setMainStep(2, 0, 0, 1);
	seq_setMainStep(2, 0, 8, 1);
	seq_patternSet.seq_subStepPattern[2][4][3].param1Nr = 5;
	PatternGenTrack want, got;
	genRead(2, 4, &want);
	const PatternGenSettings s = { PG_TYPE_SUB, 1, 3, -8, 0, 0, 0, 0, 0 };
	const PatternGenSource src = { seq_patternSet.seq_subStepPattern[2][0], { 0x0101u, 0, 0, 0 }, seq_patternSet.length[2][0] };
	ASSERT_EQ(patternGen_generate(&s, 4, &src, &want, NULL), PG_WROTE | PG_SOFT);
	const uint32_t irq = host_irqDisables;
	patTouches = 0;
	ASSERT_EQ(seq_setGenParam(4, 2, PAR_GEN_TYP, PG_TYPE_SUB), PG_WROTE | PG_SOFT);
	ASSERT_TRUE(host_irqDisables - irq >= NUM_STEPS + 1u);
	ASSERT_EQ(host_primask, 0); ASSERT_EQ(patTouches, 1);
	genRead(2, 4, &got);
	ASSERT_TRUE(genSame(&got, &want));
	seq_setGenParam(4, 2, PAR_GEN_TYP, PG_TYPE_OFF);	/* typ ---: a change stores, the track stays */
	seq_setGenParam(4, 2, PAR_GEN_SED, 9);
	genRead(2, 4, &got);
	ASSERT_TRUE(genSame(&got, &want)); ASSERT_EQ(patTouches, 1);
	seq_setGenParam(4, 2, PAR_GEN_SRC, 4);	/* prp from its own track: nothing */
	ASSERT_EQ(seq_setGenParam(4, 2, PAR_GEN_TYP, PG_TYPE_PRP), 0); ASSERT_EQ(patTouches, 1);
}

TEST(gen_glue_keeps_the_raw_fine_nibbles)
{
	/* G6: hat style 0 keeps the accents byte for byte, fine nibbles included as stored: -7 (0x9)
	 * and +7 (0x7), which stepFine_get() reads as 0, stay as the core leaves them. Spec §11: the
	 * accents are the user's, drawn before hat is chosen, which then starts at style 0 */
	reset();
	seq_setMainStep(0, 2, 2, 1);	/* steps 3 and 7 at 127 */
	seq_setMainStep(0, 2, 6, 1);
	seq_patternSet.seq_stepFine[0][2][1] = 0x09;	/* step 3's nibble */
	seq_patternSet.seq_stepFine[0][2][3] = 0x07;	/* step 7's */
	PatternGenTrack want, got;
	genRead(0, 2, &want);
	const PatternGenSettings s = { PG_TYPE_HAT, 0, 7, -15, 1, 0, 0, 0, 0 };
	const PatternGenSource src = { seq_patternSet.seq_subStepPattern[0][0], { 0, 0, 0, 0 }, seq_patternSet.length[0][0] };
	ASSERT_EQ(patternGen_generate(&s, 2, &src, &want, NULL), PG_WROTE | PG_SOFT);
	ASSERT_EQ(want.fine[1] & 0x0F, 0x09); ASSERT_EQ(want.fine[9] & 0x0F, 0x09);	/* steps 3 and 19 */
	ASSERT_EQ(seq_setGenParam(2, 0, PAR_GEN_TYP, PG_TYPE_HAT), PG_WROTE | PG_SOFT);
	ASSERT_EQ(activeParameters[PAR_GEN_STY], 0);
	genRead(0, 2, &got);
	ASSERT_TRUE(genSame(&got, &want));
}

TEST(gen_glue_undo_takes_the_backup_of_the_playing_pattern)
{
	/* G13: und puts back the track's steps, timing, fine (as stored), main steps and length from
	 * the backup, only in the pattern that plays, masked, and touches the timer; typ stays */
	reset();
	seq_setMainStep(0, 5, 3, 1);
	seq_patternSet.seq_subStepPattern[0][5][3].volume = 77;
	seq_patternSet.seq_stepTiming[0][5][3].flam = 2;
	stepFine_set(seq_patternSet.seq_stepFine[0][5], 3, -5);
	seq_patternSet.seq_stepFine[0][5][2] = 0x09;	/* step 4's nibble: -7, read as 0 */
	seq_patternSet.length[0][5] = 12;
	seq_copyPatternToBackupBuffer(0);	/* the "last save" */
	PatternGenTrack saved, got;
	genRead(0, 5, &saved);
	ASSERT_EQ(seq_setGenParam(5, 0, PAR_GEN_TYP, PG_TYPE_HAT), PG_WROTE | PG_SOFT);
	genRead(0, 5, &got);
	ASSERT_FALSE(genSame(&got, &saved));
	ASSERT_EQ(seq_genUndo(5, 2), 0);	/* pattern 2 does not play */
	genRead(0, 5, &got);
	ASSERT_FALSE(genSame(&got, &saved));
	patTouches = 0;
	const uint32_t irq = host_irqDisables;
	ASSERT_EQ(seq_genUndo(5, 0), 1);
	ASSERT_TRUE(host_irqDisables - irq >= NUM_STEPS + 1u);
	ASSERT_EQ(host_primask, 0); ASSERT_EQ(patTouches, 1);
	genRead(0, 5, &got);
	ASSERT_TRUE(genSame(&got, &saved));
	seq_loadGrooveParams(5, 0);
	ASSERT_EQ(activeParameters[PAR_GEN_TYP], PG_TYPE_HAT);
	ASSERT_EQ(seq_genUndo(7, 0), 0);
	ASSERT_EQ(seq_genUndo(5, NUM_PATTERN), 0);
	ASSERT_EQ(patTouches, 1);
}

TEST(gen_glue_armed_values_survive_a_reload)
{
	/* review of group C: led_updateSeqLeds() reloads the track page at every bar change when the
	 * steps follow the play position; a reload of the same track and pattern keeps an armed und and
	 * sav, a reload of another track or pattern, and the first after seq_init(), clears them */
	reset();
	activeParameters[PAR_GEN_UND] = 1;
	activeParameters[PAR_TRACK_TPL_SAVE] = 2;
	seq_loadGrooveParams(2, 0);
	ASSERT_EQ(activeParameters[PAR_GEN_UND], 0); ASSERT_EQ(activeParameters[PAR_TRACK_TPL_SAVE], 0);
	activeParameters[PAR_GEN_UND] = 1;
	activeParameters[PAR_TRACK_TPL_SAVE] = 2;
	seq_loadGrooveParams(2, 0);	/* a bar change */
	ASSERT_EQ(activeParameters[PAR_GEN_UND], 1); ASSERT_EQ(activeParameters[PAR_TRACK_TPL_SAVE], 2);
	seq_loadGrooveParams(3, 0);	/* another track */
	ASSERT_EQ(activeParameters[PAR_GEN_UND], 0); ASSERT_EQ(activeParameters[PAR_TRACK_TPL_SAVE], 0);
	activeParameters[PAR_GEN_UND] = 1;
	activeParameters[PAR_TRACK_TPL_SAVE] = 4;
	seq_loadGrooveParams(3, 1);	/* another pattern */
	ASSERT_EQ(activeParameters[PAR_GEN_UND], 0); ASSERT_EQ(activeParameters[PAR_TRACK_TPL_SAVE], 0);
	activeParameters[PAR_GEN_UND] = 1;
	seq_loadGrooveParams(7, 1);	/* no track 8: nothing */
	ASSERT_EQ(activeParameters[PAR_GEN_UND], 1);
	reset();
	seq_loadGrooveParams(3, 1);	/* the first load after seq_init() */
	ASSERT_EQ(activeParameters[PAR_GEN_UND], 0);
}

TEST(gen_glue_the_same_typ_is_no_change)
{
	/* review of group C: the encoder at the end of typ's list (or a value past it) sends the stored
	 * typ again; it neither loads the type's values nor regenerates */
	reset();
	ASSERT_EQ(seq_setGenParam(1, 0, PAR_GEN_TYP, PG_TYPE_PRP), PG_WROTE);	/* prp from track 1, empty */
	ASSERT_EQ(seq_setGenParam(1, 0, PAR_GEN_DEN, 7), PG_WROTE);
	seq_patternSet.seq_subStepPattern[0][1][9].volume = 33;	/* an edit by hand */
	PatternGenTrack before, after;
	genRead(0, 1, &before);
	patTouches = 0;
	ASSERT_EQ(seq_setGenParam(1, 0, PAR_GEN_TYP, PG_TYPE_PRP), 0);
	seq_loadGrooveParams(1, 0);
	ASSERT_EQ(activeParameters[PAR_GEN_DEN], 7);
	genRead(0, 1, &after);
	ASSERT_TRUE(genSame(&before, &after)); ASSERT_EQ(patTouches, 0);
	ASSERT_EQ(seq_setGenParam(1, 0, PAR_GEN_TYP, PG_TYPE_HAT), PG_WROTE | PG_SOFT);	/* another typ: its values */
	seq_loadGrooveParams(1, 0);
	ASSERT_EQ(activeParameters[PAR_GEN_DEN], 7);	/* hat's den is 7 too */
	ASSERT_EQ(activeParameters[PAR_GEN_LEV], 15);
	ASSERT_EQ(patTouches, 1);
}

static int unmasks, switchAtUnmask;
/** seq_tick()'s pattern change to pattern 1 (sequencer.c) as the interrupt at the switchAtUnmask-th unmask */
static void patternChangeAtUnmask(void)
{
	if (++unmasks != switchAtUnmask)
		return;
	seq_copyBackupBufferToPattern(seq_activePattern);	/* the unsaved edits of the pattern that played go */
	seq_copyPatternToBackupBuffer(1);
	seq_activePattern = 1;
}

TEST(gen_glue_write_stops_when_its_pattern_stops_playing)
{
	/* review of group C: a pattern change in seq_tick() between two masked steps of the write-back
	 * puts the backup over the pattern that played; the write stops there (before the length), so no
	 * half generated track stays in that pattern, and nothing is touched or reported as written */
	reset();
	seq_setMainStep(0, 2, 5, 1);
	seq_patternSet.seq_subStepPattern[0][2][5].volume = 99;
	seq_patternSet.length[0][2] = 12;
	seq_copyPatternToBackupBuffer(0);
	PatternGenTrack saved, got;
	genRead(0, 2, &saved);
	unmasks = 0;
	switchAtUnmask = 10;
	host_irqAtUnmask = patternChangeAtUnmask;
	patTouches = 0;
	const uint8_t f = seq_setGenParam(2, 0, PAR_GEN_TYP, PG_TYPE_HAT);
	host_irqAtUnmask = NULL;
	ASSERT_EQ(f, 0); ASSERT_EQ(seq_activePattern, 1); ASSERT_EQ(host_primask, 0); ASSERT_EQ(patTouches, 0);
	genRead(0, 2, &got);
	ASSERT_TRUE(genSame(&got, &saved));
	/* the next change writes pattern 0, shown but no longer playing, whole */
	ASSERT_EQ(seq_setGenParam(2, 0, PAR_GEN_DEN, 3), PG_WROTE | PG_SOFT);
	genRead(0, 2, &got);
	ASSERT_EQ(got.length, 64); ASSERT_EQ(patTouches, 1);
}

TEST(gen_glue_the_same_value_is_no_change)
{
	/* review of group C: a knob or the encoder at the end of a range writes the stored value again;
	 * for every generator parameter that is no change: no regeneration, no timer, the hand edits stay.
	 * A value past a range that maps to the stored default is the same value too */
	reset();
	ASSERT_EQ(seq_setGenParam(4, 3, PAR_GEN_TYP, PG_TYPE_HAT), PG_WROTE | PG_SOFT);
	ASSERT_EQ(seq_setGenParam(4, 3, PAR_GEN_DEN, PG_DEN_MAX), PG_WROTE | PG_SOFT);
	seq_patternSet.seq_subStepPattern[3][4][1].volume = 50;	/* hand edits on generated steps */
	seq_setMainStep(3, 4, 5, 0);
	PatternGenTrack before, after;
	genRead(3, 4, &before);
	seq_loadGrooveParams(4, 3);
	patTouches = 0;
	static const uint16_t par[9] = { PAR_GEN_TYP, PAR_GEN_STY, PAR_GEN_DEN, PAR_GEN_LEV, PAR_GEN_VAR, PAR_GEN_NOT,
		PAR_GEN_SED, PAR_GEN_SRC, PAR_GEN_SHF };
	for (unsigned i = 0; i < 9; i++)
		ASSERT_EQ(seq_setGenParam(4, 3, par[i], activeParameters[par[i]]), 0);
	ASSERT_EQ(seq_setGenParam(4, 3, PAR_GEN_SED, 100), 0);	/* past 99: the default 0, as stored */
	genRead(3, 4, &after);
	ASSERT_TRUE(genSame(&before, &after)); ASSERT_EQ(patTouches, 0);
	ASSERT_EQ(seq_setGenParam(4, 3, PAR_GEN_DEN, PG_DEN_MAX - 1), PG_WROTE | PG_SOFT);	/* a change regenerates */
	genRead(3, 4, &after);
	ASSERT_FALSE(genSame(&before, &after)); ASSERT_EQ(patTouches, 1);
}

TEST(gen_glue_a_style_past_the_types_is_its_last)
{
	/* quality review of group C: hat has styles 0-4, the menu offers 0-8; sty 5 plays as 4 (spec §8),
	 * so after 4 it is the same value: no regeneration, no timer, and the screen shows 4 */
	reset();
	ASSERT_EQ(seq_setGenParam(4, 3, PAR_GEN_TYP, PG_TYPE_HAT), PG_WROTE | PG_SOFT);
	ASSERT_EQ(seq_setGenParam(4, 3, PAR_GEN_STY, 4), PG_WROTE | PG_SOFT);
	seq_patternSet.seq_subStepPattern[3][4][1].volume = 50;	/* a hand edit */
	PatternGenTrack before, after;
	genRead(3, 4, &before);
	patTouches = 0;
	activeParameters[PAR_GEN_STY] = 5;	/* the menu's value, as the encoder leaves it */
	ASSERT_EQ(seq_setGenParam(4, 3, PAR_GEN_STY, 5), 0);
	ASSERT_EQ(activeParameters[PAR_GEN_STY], 4);
	genRead(3, 4, &after);
	ASSERT_TRUE(genSame(&before, &after)); ASSERT_EQ(patTouches, 0);
	ASSERT_EQ(seq_setGenParam(4, 3, PAR_GEN_STY, 3), PG_WROTE | PG_SOFT);	/* a style of hat's: a change */
	ASSERT_EQ(patTouches, 1);
}

static uint8_t switchToPattern;
/** seq_tick()'s pattern change to switchToPattern as the interrupt at the switchAtUnmask-th unmask */
static void patternChangeToAtUnmask(void)
{
	if (++unmasks != switchAtUnmask)
		return;
	seq_copyBackupBufferToPattern(seq_activePattern);
	seq_copyPatternToBackupBuffer(switchToPattern);
	seq_activePattern = switchToPattern;
}

static void (*duringGenerate)(void);	/* an "interrupt" while the generator runs */
#define NO_MASK UINT64_MAX	/* seamOwnIn when sequencer.c passes none (NULL) */
static uint64_t seamOwnIn, seamOwnOut;	/* spec §11: the mask the glue passed the core last, and got back */
uint8_t seqTest_patternGenGenerate(const PatternGenSettings *s, uint8_t track, const PatternGenSource *src,
	PatternGenTrack *io, uint64_t *own);
/** sequencer.c's patternGen_generate() (stubs/seq_random_test.h): duringGenerate, then the generator;
 * the mask passed in and out in seamOwnIn and seamOwnOut */
uint8_t seqTest_patternGenGenerate(const PatternGenSettings *s, uint8_t track, const PatternGenSource *src,
	PatternGenTrack *io, uint64_t *own)
{
	if (duringGenerate)
		duringGenerate();
	seamOwnIn = own ? *own : NO_MASK;
	const uint8_t f = patternGen_generate(s, track, src, io, own);
	seamOwnOut = own ? *own : NO_MASK;
	return f;
}
static void patternChangeTo1(void)
{
	seq_copyBackupBufferToPattern(seq_activePattern);
	seq_copyPatternToBackupBuffer(1);
	seq_activePattern = 1;
}

TEST(gen_glue_write_stops_after_a_change_while_generating)
{
	/* quality review of group C: whether the pattern plays is taken before its track is read, so a
	 * pattern change while the generator runs stops the write too: nothing generated from a stale
	 * read lands in the pattern that played */
	reset();
	seq_setMainStep(0, 2, 5, 1);
	seq_patternSet.length[0][2] = 12;
	seq_copyPatternToBackupBuffer(0);
	PatternGenTrack saved, got;
	genRead(0, 2, &saved);
	duringGenerate = patternChangeTo1;
	patTouches = 0;
	const uint8_t f = seq_setGenParam(2, 0, PAR_GEN_TYP, PG_TYPE_HAT);
	duringGenerate = NULL;
	ASSERT_EQ(f, 0); ASSERT_EQ(seq_activePattern, 1); ASSERT_EQ(patTouches, 0);
	genRead(0, 2, &got);
	ASSERT_TRUE(genSame(&got, &saved));
}

TEST(gen_glue_write_into_a_pattern_that_starts_to_play_reaches_its_backup)
{
	/* quality review of group C: the shown pattern 2 does not play; a pattern change to it in the middle
	 * of the write-back takes its half written track into the backup; the rest of the write goes into
	 * the backup too, so the backup holds the whole generated track (und, or an unsaved change away) */
	reset();
	unmasks = 0;
	switchAtUnmask = 10;
	switchToPattern = 2;
	host_irqAtUnmask = patternChangeToAtUnmask;
	const uint8_t f = seq_setGenParam(3, 2, PAR_GEN_TYP, PG_TYPE_HAT);
	host_irqAtUnmask = NULL;
	ASSERT_EQ(f, PG_WROTE | PG_SOFT); ASSERT_EQ(seq_activePattern, 2); ASSERT_EQ(host_primask, 0);
	PatternGenTrack got, backup;
	genRead(2, 3, &got);
	ASSERT_EQ(got.length, 64);
	memset(&backup, 0, sizeof backup);
	memcpy(backup.step, patternBackupBuffer.seq_subStepPattern[3], sizeof backup.step);
	memcpy(backup.timing, patternBackupBuffer.seq_stepTiming[3], sizeof backup.timing);
	memcpy(backup.fine, patternBackupBuffer.seq_stepFine[3], sizeof backup.fine);
	for (unsigned b = 0; b < NUM_BARS; b++)
		backup.on[b] = patternBackupBuffer.seq_mainSteps[b][3];
	backup.length = patternBackupBuffer.length[3];
	ASSERT_TRUE(genSame(&got, &backup));
}

TEST(gen_glue_the_same_value_on_another_pattern_generates)
{
	/* quality review of group C: the settings follow the track (G4); on a newly shown pattern the
	 * same value generates there; it is no change only in the pattern last generated into */
	reset();
	ASSERT_EQ(seq_setGenParam(2, 0, PAR_GEN_TYP, PG_TYPE_HAT), PG_WROTE | PG_SOFT);
	PatternGenTrack want, got;
	genRead(1, 2, &want);
	const PatternGenSettings s = { PG_TYPE_HAT, 1, 7, -15, 1, 0, 0, 0, 0 };
	const PatternGenSource src = { seq_patternSet.seq_subStepPattern[1][0], { 0, 0, 0, 0 }, seq_patternSet.length[1][0] };
	ASSERT_EQ(patternGen_generate(&s, 2, &src, &want, NULL), PG_WROTE | PG_SOFT);
	patTouches = 0;
	ASSERT_EQ(seq_setGenParam(2, 1, PAR_GEN_TYP, PG_TYPE_HAT), PG_WROTE | PG_SOFT);	/* pattern 1 shown */
	genRead(1, 2, &got);
	ASSERT_TRUE(genSame(&got, &want)); ASSERT_EQ(patTouches, 1);
	ASSERT_EQ(seq_setGenParam(2, 1, PAR_GEN_TYP, PG_TYPE_HAT), 0);	/* there again: no change */
	ASSERT_EQ(seq_setGenParam(2, 1, PAR_GEN_DEN, 7), 0);
	ASSERT_EQ(patTouches, 1);
	ASSERT_EQ(seq_setGenParam(2, 0, PAR_GEN_DEN, 7), PG_WROTE | PG_SOFT);	/* back on pattern 0 */
	ASSERT_EQ(patTouches, 2);
	ASSERT_EQ(seq_setGenParam(2, 0, PAR_GEN_DEN, 7), 0);
}

static int lengthSeen[NUM_STEPS + 4];	/* the length of pattern 0's track 2 at each unmask */
static void recordLengthAtUnmask(void)
{
	if (unmasks < (int)(sizeof lengthSeen / sizeof lengthSeen[0]))
		lengthSeen[unmasks] = seq_patternSet.length[0][2];
	unmasks++;
}

TEST(gen_glue_the_length_is_written_last)
{
	/* quality review of group C: the write-back puts the length after every step, so seq_tick() never
	 * plays the 64 steps of a half written track: until the last unmask the old length (12) stays */
	reset();
	seq_patternSet.length[0][2] = 12;
	unmasks = 0;
	host_irqAtUnmask = recordLengthAtUnmask;
	ASSERT_EQ(seq_setGenParam(2, 0, PAR_GEN_TYP, PG_TYPE_HAT), PG_WROTE | PG_SOFT);
	host_irqAtUnmask = NULL;
	ASSERT_EQ(unmasks, NUM_STEPS + 1);	/* 64 steps, then the length */
	for (int i = 0; i < unmasks - 1; i++)
		ASSERT_EQ(lengthSeen[i], 12);
	ASSERT_EQ(lengthSeen[unmasks - 1], 64);
}

TEST(gen_glue_keeps_an_outer_mask)
{
	/* quality review of group C: the masked sections give back the mask they found: called with
	 * interrupts masked, the write-back and und leave them masked */
	reset();
	seq_copyPatternToBackupBuffer(0);
	host_primask = 1;
	const uint8_t f = seq_setGenParam(2, 0, PAR_GEN_TYP, PG_TYPE_HAT);
	const uint32_t afterWrite = host_primask;
	const uint8_t u = seq_genUndo(2, 0);
	const uint32_t afterUndo = host_primask;
	host_primask = 0;
	ASSERT_EQ(f, PG_WROTE | PG_SOFT); ASSERT_EQ(u, 1);
	ASSERT_EQ(afterWrite, 1); ASSERT_EQ(afterUndo, 1);
}

/** the steps of track in pattern that are on, bit i step i */
static uint64_t genOn(uint8_t pattern, uint8_t track)
{
	uint64_t m = 0;
	for (unsigned b = 0; b < NUM_BARS; b++)
		m |= (uint64_t)seq_patternSet.seq_mainSteps[b][pattern][track] << (16u * b);
	return m;
}

TEST(gen_glue_mask_of_the_last_write)
{
	/* spec §11: the glue passes the core the steps the track's last completed write wrote, in the
	 * pattern it wrote them in, and keeps the steps it gets back; another pattern gets none, and the
	 * mask is the last pattern's only (one a track); none after seq_init() (boot) */
	reset();
	ASSERT_EQ(seq_setGenParam(2, 0, PAR_GEN_TYP, PG_TYPE_HAT), PG_WROTE | PG_SOFT);
	ASSERT_EQ(seamOwnIn, 0u);
	const uint64_t m0 = genOn(0, 2);	/* hat style 1 writes every step that is on */
	ASSERT_EQ(seamOwnOut, m0);
	ASSERT_EQ(seq_setGenParam(2, 0, PAR_GEN_DEN, 3), PG_WROTE | PG_SOFT);
	ASSERT_EQ(seamOwnIn, m0);
	const uint64_t m1 = genOn(0, 2);
	ASSERT_TRUE(m1 != m0);
	ASSERT_EQ(seq_setGenParam(2, 1, PAR_GEN_DEN, 3), PG_WROTE | PG_SOFT);	/* pattern 1 shown: none */
	ASSERT_EQ(seamOwnIn, 0u);
	ASSERT_EQ(seq_setGenParam(2, 1, PAR_GEN_DEN, 5), PG_WROTE | PG_SOFT);
	ASSERT_EQ(seamOwnIn, m1);	/* pattern 1 has pattern 0's track at den 3 */
	ASSERT_EQ(seq_setGenParam(2, 0, PAR_GEN_DEN, 6), PG_WROTE | PG_SOFT);	/* back on pattern 0 */
	ASSERT_EQ(seamOwnIn, 0u);
	const uint64_t m2 = genOn(0, 2);
	ASSERT_EQ(seq_setGenParam(3, 0, PAR_GEN_TYP, PG_TYPE_PRC), PG_WROTE | PG_SOFT);	/* each track its own */
	ASSERT_EQ(seamOwnIn, 0u);
	ASSERT_EQ(seq_setGenParam(2, 0, PAR_GEN_DEN, 7), PG_WROTE | PG_SOFT);
	ASSERT_EQ(seamOwnIn, m2);
	reset();
	ASSERT_EQ(seq_setGenParam(2, 0, PAR_GEN_TYP, PG_TYPE_HAT), PG_WROTE | PG_SOFT);
	ASSERT_EQ(seamOwnIn, 0u);
}

TEST(gen_glue_style0_sed_there_and_back)
{
	/* spec §11, finding 1 through the glue: prc on the user's accents 7 and 15 starts at style 0 (var +1),
	 * sed 0 -> 5 -> 0: var's hit at 127 is the generator's, no accent, so sed 0 writes the first track
	 * again */
	reset();
	seq_setMainStep(0, 2, 6, 1);
	seq_setMainStep(0, 2, 14, 1);
	ASSERT_EQ(seq_setGenParam(2, 0, PAR_GEN_TYP, PG_TYPE_PRC), PG_WROTE | PG_SOFT);
	ASSERT_EQ(activeParameters[PAR_GEN_STY], 0);
	PatternGenTrack first, got;
	genRead(0, 2, &first);
	ASSERT_EQ(first.on[0] & 0x4040u, 0x4040u); ASSERT_EQ(first.on[3] & 0x4040u, 0x4040u);
	ASSERT_EQ(seq_setGenParam(2, 0, PAR_GEN_SED, 5), PG_WROTE | PG_SOFT);
	ASSERT_EQ(seq_setGenParam(2, 0, PAR_GEN_SED, 0), PG_WROTE | PG_SOFT);
	genRead(0, 2, &got);
	ASSERT_TRUE(genSame(&got, &first));
}

TEST(gen_glue_mask_emptied_by_off_and_undo)
{
	/* spec §11: typ --- empties the mask (the hand edits of accents are made at ---) and so does und */
	reset();
	seq_copyPatternToBackupBuffer(0);
	ASSERT_EQ(seq_setGenParam(2, 0, PAR_GEN_TYP, PG_TYPE_HAT), PG_WROTE | PG_SOFT);
	ASSERT_EQ(seq_setGenParam(2, 0, PAR_GEN_TYP, PG_TYPE_OFF), 0);
	ASSERT_EQ(seq_setGenParam(2, 0, PAR_GEN_TYP, PG_TYPE_HAT), PG_WROTE | PG_SOFT);
	ASSERT_EQ(seamOwnIn, 0u);
	ASSERT_EQ(seq_setGenParam(2, 0, PAR_GEN_TYP, 200), 0);	/* past prp: --- too */
	ASSERT_EQ(seq_setGenParam(2, 0, PAR_GEN_TYP, PG_TYPE_HAT), PG_WROTE | PG_SOFT);
	ASSERT_EQ(seamOwnIn, 0u);
	ASSERT_EQ(seq_setGenParam(2, 0, PAR_GEN_DEN, 3), PG_WROTE | PG_SOFT);
	ASSERT_TRUE(seamOwnIn != 0u);
	ASSERT_EQ(seq_genUndo(2, 0), 1);
	ASSERT_EQ(seq_setGenParam(2, 0, PAR_GEN_DEN, 5), PG_WROTE | PG_SOFT);
	ASSERT_EQ(seamOwnIn, 0u);
}

TEST(gen_glue_mask_of_a_stopped_write_is_not_kept)
{
	/* spec §11: only a completed write keeps its mask; a write that a pattern change stopped leaves the
	 * last completed one's */
	reset();
	seq_setMainStep(0, 2, 5, 1);
	seq_copyPatternToBackupBuffer(0);
	ASSERT_EQ(seq_setGenParam(2, 0, PAR_GEN_TYP, PG_TYPE_HAT), PG_WROTE | PG_SOFT);	/* style 0: step 6 stays */
	const uint64_t m0 = seamOwnOut;
	unmasks = 0;
	switchAtUnmask = 10;
	host_irqAtUnmask = patternChangeAtUnmask;
	const uint8_t f = seq_setGenParam(2, 0, PAR_GEN_DEN, 3);
	host_irqAtUnmask = NULL;
	ASSERT_EQ(f, 0); ASSERT_EQ(seamOwnIn, m0);
	ASSERT_TRUE(seamOwnOut != m0);
	ASSERT_EQ(seq_setGenParam(2, 0, PAR_GEN_DEN, 5), PG_WROTE | PG_SOFT);
	ASSERT_EQ(seamOwnIn, m0);
}

/** a reload of the pattern that plays as the interrupt at the switchAtUnmask-th unmask: its button or a
 * program change for it, which while stopped takes effect at once (seq_setNextPattern(): the backup over
 * the pattern, the pattern into the backup, the same number) */
static void reloadAtUnmask(void)
{
	if (++unmasks != switchAtUnmask)
		return;
	seq_setNextPattern(seq_activePattern);
}
static void reloadNow(void) { seq_setNextPattern(seq_activePattern); }

TEST(gen_glue_write_stops_at_a_reload_of_its_pattern)
{
	/* spec §11, finding 3 of the whole-branch review: a reload of the pattern that plays, between two
	 * masked steps of the write-back or while the generator runs, puts the backup over it as a pattern
	 * change does, and the number stays; the pattern change counter stops the write: the saved track
	 * stays whole, nothing is reported, touched or kept as the generator's */
	for (int during = 0; during < 2; during++)
	{
		reset();
		seq_setMainStep(0, 2, 5, 1);
		seq_patternSet.seq_subStepPattern[0][2][5].volume = 99;
		seq_patternSet.length[0][2] = 12;
		seq_copyPatternToBackupBuffer(0);
		PatternGenTrack saved, got;
		genRead(0, 2, &saved);
		unmasks = 0;
		switchAtUnmask = 10;
		if (during)
			duringGenerate = reloadNow;
		else
			host_irqAtUnmask = reloadAtUnmask;
		patTouches = 0;
		const uint8_t f = seq_setGenParam(2, 0, PAR_GEN_TYP, PG_TYPE_HAT);
		host_irqAtUnmask = NULL;
		duringGenerate = NULL;
		ASSERT_EQ(f, 0); ASSERT_EQ(seq_activePattern, 0); ASSERT_EQ(host_primask, 0); ASSERT_EQ(patTouches, 0);
		genRead(0, 2, &got);
		ASSERT_TRUE(genSame(&got, &saved));
		ASSERT_EQ(seq_setGenParam(2, 0, PAR_GEN_DEN, 3), PG_WROTE | PG_SOFT);	/* the next change writes it whole */
		ASSERT_EQ(seamOwnIn, 0u);
		genRead(0, 2, &got);
		ASSERT_EQ(got.length, 64); ASSERT_EQ(patTouches, 1);
	}
}

TEST(gen_glue_undo_stops_at_a_reload_of_its_pattern)
{
	/* spec §11: und the same: a reload between two of its masked steps stops it, and it reports and
	 * touches nothing (the reload put the saved track back itself) */
	reset();
	seq_setMainStep(0, 5, 3, 1);
	seq_patternSet.length[0][5] = 12;
	seq_copyPatternToBackupBuffer(0);
	PatternGenTrack saved, got;
	genRead(0, 5, &saved);
	ASSERT_EQ(seq_setGenParam(5, 0, PAR_GEN_TYP, PG_TYPE_HAT), PG_WROTE | PG_SOFT);
	unmasks = 0;
	switchAtUnmask = 10;
	host_irqAtUnmask = reloadAtUnmask;
	patTouches = 0;
	const uint8_t u = seq_genUndo(5, 0);
	host_irqAtUnmask = NULL;
	ASSERT_EQ(u, 0); ASSERT_EQ(patTouches, 0); ASSERT_EQ(seq_activePattern, 0);
	genRead(0, 5, &got);
	ASSERT_TRUE(genSame(&got, &saved));
	ASSERT_EQ(seq_genUndo(5, 0), 1);	/* without one it is done */
	ASSERT_EQ(patTouches, 1);
}

TEST(gen_glue_typ_on_drawn_accents_starts_at_style0)
{
	/* spec §11: choosing hat or prc on a track with the user's accents (as it plays, outside the mask)
	 * loads style 0, and the screen shows it: the accents drawn at --- stay, ghosts come in. An empty
	 * track, or one with only the generator's own steps, gets style 1; after --- (no mask) those loud
	 * steps are the user's. sub, rar and prp keep style 1 */
	reset();
	static const uint8_t drawn[4] = { 2, 6, 10, 14 };	/* steps 3 7 11 15 at 127, 16 steps */
	for (unsigned i = 0; i < 4u; i++)
		seq_setMainStep(0, 2, drawn[i], 1);
	seq_patternSet.seq_subStepPattern[0][2][6].param1Nr = 20;
	PatternGenTrack before, got;
	genRead(0, 2, &before);
	ASSERT_EQ(seq_setGenParam(2, 0, PAR_GEN_TYP, PG_TYPE_HAT), PG_WROTE | PG_SOFT);
	ASSERT_EQ(activeParameters[PAR_GEN_STY], 0); ASSERT_EQ(activeParameters[PAR_GEN_DEN], 7);
	genRead(0, 2, &got);
	for (unsigned b = 0; b < NUM_BARS; b++)
	{
		for (unsigned i = 0; i < 4u; i++)
			ASSERT_EQ(memcmp(&got.step[16u * b + drawn[i]], &before.step[drawn[i]], sizeof(Step)), 0);
		ASSERT_EQ(got.on[b] & 0x4444u, 0x4444u); ASSERT_TRUE(got.on[b] != 0x4444u);	/* and ghosts */
	}
	ASSERT_EQ(seq_setGenParam(3, 0, PAR_GEN_TYP, PG_TYPE_HAT), PG_WROTE | PG_SOFT);	/* an empty track */
	ASSERT_EQ(activeParameters[PAR_GEN_STY], 1);
	ASSERT_EQ(seq_setGenParam(3, 0, PAR_GEN_TYP, PG_TYPE_PRC), PG_WROTE | PG_SOFT);	/* the generator's own */
	ASSERT_EQ(activeParameters[PAR_GEN_STY], 1);
	ASSERT_EQ(seq_setGenParam(3, 0, PAR_GEN_TYP, PG_TYPE_OFF), 0);
	ASSERT_EQ(seq_setGenParam(3, 0, PAR_GEN_TYP, PG_TYPE_HAT), PG_WROTE | PG_SOFT);	/* now the user's */
	ASSERT_EQ(activeParameters[PAR_GEN_STY], 0);
	seq_setMainStep(0, 4, 6, 1);
	seq_setMainStep(0, 4, 14, 1);
	ASSERT_EQ(seq_setGenParam(4, 0, PAR_GEN_TYP, PG_TYPE_PRC), PG_WROTE | PG_SOFT);	/* prc on 7 and 15 */
	ASSERT_EQ(activeParameters[PAR_GEN_STY], 0);
	genRead(0, 4, &got);
	ASSERT_EQ(got.on[0] & 0x4040u, 0x4040u); ASSERT_EQ(got.on[3] & 0x4040u, 0x4040u);
	ASSERT_EQ(seq_setGenParam(6, 0, PAR_GEN_TYP, PG_TYPE_HAT), PG_WROTE | PG_SOFT);	/* its offbeats in the mask */
	for (unsigned i = 0; i < 4u; i++)	/* the user's on pattern 1, where pattern 0's mask has them */
		seq_setMainStep(1, 6, drawn[i], 1);
	ASSERT_EQ(seq_setGenParam(6, 1, PAR_GEN_TYP, PG_TYPE_PRC), PG_WROTE | PG_SOFT);	/* that mask is not pattern 1's */
	ASSERT_EQ(activeParameters[PAR_GEN_STY], 0);
	static const uint8_t others[3] = { PG_TYPE_SUB, PG_TYPE_RAR, PG_TYPE_PRP };
	for (unsigned i = 0; i < 3u; i++)
	{
		seq_setGenParam(5, 0, PAR_GEN_TYP, PG_TYPE_OFF);
		for (unsigned k = 0; k < 4u; k++)
			seq_setMainStep(0, 5, drawn[k], 1);
		seq_setGenParam(5, 0, PAR_GEN_TYP, others[i]);
		ASSERT_EQ(activeParameters[PAR_GEN_STY], 1);
	}
}

/** a pattern change to pattern 1 through seq_setNextPattern() (stopped: at once, the backup over the
 * pattern that played) as the interrupt at the switchAtUnmask-th unmask */
static void changeTo1AtUnmask(void)
{
	if (++unmasks != switchAtUnmask)
		return;
	seq_setNextPattern(1);
}

TEST(gen_glue_mask_emptied_when_the_backup_goes_over_its_pattern)
{
	/* spec §11: a pattern change or a reload puts the backup over the pattern that played: the masks of
	 * the tracks last generated into it go (the saved state is back); other patterns keep theirs */
	reset();
	seq_copyPatternToBackupBuffer(0);
	ASSERT_EQ(seq_setGenParam(2, 0, PAR_GEN_TYP, PG_TYPE_HAT), PG_WROTE | PG_SOFT);	/* pattern 0 plays */
	ASSERT_EQ(seq_setGenParam(3, 2, PAR_GEN_TYP, PG_TYPE_HAT), PG_WROTE | PG_SOFT);	/* pattern 2 does not */
	const uint64_t m3 = genOn(2, 3);
	seq_setNextPattern(1);
	ASSERT_EQ(seq_activePattern, 1);
	ASSERT_EQ(seq_setGenParam(2, 0, PAR_GEN_DEN, 3), PG_WROTE | PG_SOFT);
	ASSERT_EQ(seamOwnIn, 0u);
	ASSERT_EQ(seq_setGenParam(3, 2, PAR_GEN_DEN, 3), PG_WROTE | PG_SOFT);
	ASSERT_EQ(seamOwnIn, m3);
	ASSERT_EQ(seq_setGenParam(2, 1, PAR_GEN_DEN, 5), PG_WROTE | PG_SOFT);	/* into pattern 1, which plays */
	const uint64_t m2 = genOn(1, 2);
	ASSERT_EQ(seq_setGenParam(2, 1, PAR_GEN_DEN, 6), PG_WROTE | PG_SOFT);
	ASSERT_EQ(seamOwnIn, m2);
	seq_setNextPattern(1);	/* a reload */
	ASSERT_EQ(seq_setGenParam(2, 1, PAR_GEN_DEN, 7), PG_WROTE | PG_SOFT);
	ASSERT_EQ(seamOwnIn, 0u);
}

TEST(gen_glue_mask_kept_with_the_last_step)
{
	/* spec §11: the write keeps its mask in the masked section of its last step (the length), so a
	 * pattern change right after it, which puts the backup over the pattern, empties it too */
	reset();
	seq_copyPatternToBackupBuffer(0);
	unmasks = 0;
	switchAtUnmask = NUM_STEPS + 1;	/* the length's section */
	host_irqAtUnmask = changeTo1AtUnmask;
	const uint8_t f = seq_setGenParam(2, 0, PAR_GEN_TYP, PG_TYPE_HAT);
	host_irqAtUnmask = NULL;
	ASSERT_EQ(f, PG_WROTE | PG_SOFT); ASSERT_EQ(seq_activePattern, 1);
	ASSERT_EQ(seq_setGenParam(2, 0, PAR_GEN_DEN, 3), PG_WROTE | PG_SOFT);
	ASSERT_EQ(seamOwnIn, 0u);
}

TEST(rhythm_glue_the_page_writes_the_track)
{
	reset();
	for (int b = 0; b < NUM_BARS; b++)
		seq_patternSet.seq_mainSteps[b][2][1] = (b == 0) ? 0x8441 : 0;
	seq_patternSet.length[2][1] = 0;
	seq_loadGrooveParams(1, 2);
	ASSERT_EQ(activeParameters[PAR_RHY_CLAVE], 0);
	ASSERT_EQ(activeParameters[PAR_EUKLID_LENGTH], 16);
	ASSERT_EQ(activeParameters[PAR_EUKLID_STEPS], 4);
	ASSERT_EQ(activeParameters[PAR_RHY_SWING], 0);
	patTouches = 0;
	seq_setRhythm(1, 2, PAR_RHY_CLAVE, 8);			/* tresillo, in all four bars */
	ASSERT_EQ(patTouches, 1);				/* saved by itself */
	for (int b = 0; b < NUM_BARS; b++)
		ASSERT_EQ(seq_patternSet.seq_mainSteps[b][2][1], 0x4949);
	ASSERT_EQ(seq_patternSet.length[2][1], 16);		/* the last step page shows this byte */
	ASSERT_EQ(activeParameters[PAR_RHY_CLAVE], 8);
	ASSERT_EQ(activeParameters[PAR_EUKLID_STEPS], 6);
	seq_setRhythm(1, 2, PAR_EUKLID_LENGTH, 12);
	ASSERT_EQ(seq_patternSet.length[2][1], 12);
	ASSERT_EQ(activeParameters[PAR_RHY_CLAVE], 8);
	seq_setRhythm(1, 2, PAR_EUKLID_STEPS, 3);
	ASSERT_EQ(activeParameters[PAR_RHY_CLAVE], 0);
	ASSERT_EQ(seq_patternSet.seq_mainSteps[0][2][1], 0x0111);
	ASSERT_EQ(seq_patternSet.seq_mainSteps[1][2][1], 0);
	seq_loadGrooveParams(0, 2);				/* another track and back */
	seq_loadGrooveParams(1, 2);
	ASSERT_EQ(activeParameters[PAR_EUKLID_STEPS], 3);
	seq_setRhythm(1, 2, PAR_RHY_CLAVE, 0);
	ASSERT_EQ(seq_patternSet.seq_mainSteps[0][2][1], 0x8441);
	seq_setRhythm(NUM_TRACKS, 2, PAR_RHY_CLAVE, 1);		/* out of range: nothing */
	seq_setRhythm(1, NUM_PATTERN, PAR_RHY_CLAVE, 1);
	/* swg: even swing without a template, the strength of one that is there */
	patTouches = 0;
	seq_setGrooveParam(1, 2, PAR_RHY_SWING, 30);
	ASSERT_EQ(patTouches, 1);
	ASSERT_EQ(seq_patternSet.tmpl[2][1].id, 1);
	ASSERT_EQ(seq_patternSet.tmpl[2][1].amount, -40);
	for (int v = 100; v >= 0; v--) {
		seq_setGrooveParam(1, 2, PAR_RHY_SWING, (uint8_t)v);
		seq_loadGrooveParams(1, 2);
		ASSERT_EQ(activeParameters[PAR_RHY_SWING], v);
	}
	ASSERT_EQ(seq_patternSet.tmpl[2][1].id, 0);
	seq_setGrooveParam(1, 2, PAR_RHY_SWING, 0);		/* once more at 0 */
	seq_setGrooveParam(1, 2, PAR_TRACK_TPL, 4);		/* a template after that is there in full */
	ASSERT_EQ(activeParameters[PAR_RHY_SWING], 50);
	ASSERT_EQ(activeParameters[PAR_TRACK_TPL_AMT], 100);
	seq_setGrooveParam(1, 2, PAR_RHY_SWING, 50);
	ASSERT_EQ(seq_patternSet.tmpl[2][1].id, 4);
	ASSERT_EQ(activeParameters[PAR_TRACK_TPL_AMT], 100);
}

TEST(rhythm_glue_every_hit_of_a_clave_plays)
{
	/* a ghost on step 1 and a hit with a chance on step 4, both on the tresillo; a ghost beside it */
	reset();
	Step *s = seq_patternSet.seq_subStepPattern[0][2];
	for (int i = 0; i < NUM_STEPS; i++) {
		s[i].volume = 100;
		s[i].prob = 100;
	}
	s[0].volume = 20;
	s[3].prob = 101 | STEP_SLIDE_FLAG;
	s[5].volume = 30;
	for (int b = 0; b < NUM_BARS; b++)
		seq_patternSet.seq_mainSteps[b][0][2] = (b == 0) ? 0x0029 : 0;
	seq_loadGrooveParams(2, 0);
	seq_setRhythm(2, 0, PAR_RHY_CLAVE, 8);
	ASSERT_EQ(s[0].volume, 127);
	ASSERT_EQ(s[3].volume, 100);
	ASSERT_EQ(s[3].prob, 100 | STEP_SLIDE_FLAG);
	ASSERT_EQ(s[5].volume, 30);			/* not on the clave */
	seq_setRhythm(2, 0, PAR_RHY_CLAVE, 2);		/* the offbeat: neither of them plays */
	ASSERT_EQ(s[0].volume, 20);
	seq_setRhythm(2, 0, PAR_EUKLID_STEPS, 16);
	ASSERT_EQ(s[5].volume, 127);
	seq_loadGrooveParams(1, 0);
	seq_setRhythm(2, 0, PAR_RHY_CLAVE, 0);		/* your own, as it was */
	ASSERT_EQ(s[0].volume, 20);
	ASSERT_EQ(s[3].prob, 101 | STEP_SLIDE_FLAG);
	ASSERT_EQ(s[5].volume, 30);
	ASSERT_EQ(seq_patternSet.seq_mainSteps[0][0][2], 0x0029);
	seq_setRhythm(2, 0, PAR_EUKLID_LENGTH, 32);	/* the length alone changes no level */
	ASSERT_EQ(s[0].volume, 20);
}

/** track 4 of pattern 0: the 16ths between the 8ths in all bars, a ghost on step 2, a chance on 4 */
static Step *ghostHats(void)
{
	Step *s = seq_patternSet.seq_subStepPattern[0][4];
	reset();
	for (int i = 0; i < NUM_STEPS; i++) {
		s[i].volume = 100;
		s[i].prob = 100;
	}
	s[1].volume = 40;
	s[3].prob = 50;
	for (int b = 0; b < NUM_BARS; b++)
		seq_patternSet.seq_mainSteps[b][0][4] = 0xAAAA;
	seq_patternSet.length[0][4] = 16;
	seq_forgetRhythm(0);
	seq_loadGrooveParams(4, 0);
	return s;
}

TEST(rhythm_glue_accents_stay)
{
	Step *s = ghostHats();
	ASSERT_EQ(activeParameters[PAR_RHY_CLAVE], 4);	/* the page knows it */
	seq_setRhythm(4, 0, PAR_EUKLID_LENGTH, 17);	/* and the length is only the length */
	seq_setRhythm(4, 0, PAR_EUKLID_LENGTH, 16);
	ASSERT_EQ(s[1].volume, 40);
	ASSERT_EQ(s[3].prob, 50);
	seq_setRhythm(4, 0, PAR_RHY_CLAVE, 8);		/* try the tresillo and go back */
	ASSERT_EQ(s[3].prob, 100);
	seq_setRhythm(4, 0, PAR_RHY_CLAVE, 0);
	ASSERT_EQ(seq_patternSet.seq_mainSteps[0][0][4], 0xAAAA);
	ASSERT_EQ(s[1].volume, 40);
	ASSERT_EQ(s[3].prob, 50);
	seq_setRhythm(4, 0, PAR_RHY_CLAVE, 4);		/* chosen: all in full; a ghost made after that stays */
	ASSERT_EQ(s[1].volume, 127);
	s[5].volume = 30;
	seq_setRhythm(4, 0, PAR_EUKLID_LENGTH, 20);
	seq_setRhythm(4, 0, PAR_EUKLID_ROTATION, 2);	/* onto the same steps */
	ASSERT_EQ(s[5].volume, 30);
}

TEST(rhythm_glue_the_end_of_a_knob_changes_nothing)
{
	Step *s = ghostHats();
	seq_setRhythm(4, 0, PAR_RHY_CLAVE, 20);
	seq_setRhythm(4, 0, PAR_EUKLID_ROTATION, 3);
	const uint16_t bar = seq_patternSet.seq_mainSteps[0][0][4];
	s[0].volume = 40;				/* 0x2521: a hit softened by hand */
	ASSERT_TRUE(bar & 1u);
	patTouches = 0;
	seq_setRhythm(4, 0, PAR_RHY_CLAVE, 20);		/* the last clave, one more click */
	ASSERT_EQ(seq_patternSet.seq_mainSteps[0][0][4], bar);
	ASSERT_EQ(activeParameters[PAR_EUKLID_ROTATION], 3);
	ASSERT_EQ(s[0].volume, 40);
	ASSERT_EQ(patTouches, 0);
	seq_setRhythm(4, 0, PAR_EUKLID_STEPS, 16);
	s[7].volume = 40;
	seq_setRhythm(4, 0, PAR_EUKLID_STEPS, 17);
	ASSERT_EQ(s[7].volume, 40);
	ASSERT_EQ(activeParameters[PAR_RHY_CLAVE], 0);	/* dst took the clave out; clv left once: your own */
	seq_setRhythm(4, 0, PAR_RHY_CLAVE, 0);
	ASSERT_EQ(seq_patternSet.seq_mainSteps[0][0][4], 0xAAAA);
	ASSERT_EQ(s[1].volume, 40);
}

TEST(rhythm_glue_a_length_from_the_last_step_page)
{
	Step *s = ghostHats();
	seq_setRhythm(4, 0, PAR_RHY_CLAVE, 6);
	ASSERT_EQ(s[1].volume, 127);
	seq_patternSet.length[0][4] = 12;
	seq_loadGrooveParams(4, 0);
	ASSERT_EQ(activeParameters[PAR_RHY_CLAVE], 6);
	ASSERT_EQ(activeParameters[PAR_EUKLID_LENGTH], 12);
	seq_setRhythm(4, 0, PAR_RHY_CLAVE, 0);
	ASSERT_EQ(seq_patternSet.seq_mainSteps[0][0][4], 0xAAAA);
	ASSERT_EQ(seq_patternSet.length[0][4], 12);
	ASSERT_EQ(s[1].volume, 40);
}

TEST(rhythm_glue_the_generator_knows_its_hits_after_a_clave)
{
	/* prc from a hat of style 3 takes its own style 1; if the hat's hits were the user's, 0 */
	for (int detour = 0; detour < 2; detour++) {
		reset();
		seq_setGenParam(2, 0, PAR_GEN_TYP, PG_TYPE_HAT);
		seq_loadGrooveParams(2, 0);
		seq_setGenParam(2, 0, PAR_GEN_STY, 3);
		if (detour) {
			seq_setRhythm(2, 0, PAR_RHY_CLAVE, 1);
			seq_setRhythm(2, 0, PAR_RHY_CLAVE, 5);
			seq_setRhythm(2, 0, PAR_RHY_CLAVE, 0);
		}
		seq_setGenParam(2, 0, PAR_GEN_TYP, PG_TYPE_PRC);
		ASSERT_EQ(activeParameters[PAR_GEN_STY], 1);
	}
}

TEST(rhythm_glue_another_project_is_not_the_last_one)
{
	Step *s = ghostHats();
	seq_setRhythm(4, 0, PAR_RHY_CLAVE, 6);
	ASSERT_EQ(s[1].volume, 127);
	seq_forgetRhythm(0);				/* loaded: the very same steps and length */
	seq_setRhythm(4, 0, PAR_RHY_CLAVE, 1);
	seq_setRhythm(4, 0, PAR_RHY_CLAVE, 0);
	ASSERT_EQ(seq_patternSet.seq_mainSteps[0][0][4], 0xEEEE);
	ASSERT_EQ(s[1].volume, 127);
	/* a copy over the track: that is its own rhythm now */
	seq_patternSet.seq_mainSteps[0][0][2] = 0x0421;
	seq_copyTrack(2, 4, 0);
	seq_setRhythm(4, 0, PAR_RHY_CLAVE, 1);
	seq_setRhythm(4, 0, PAR_RHY_CLAVE, 0);
	ASSERT_EQ(seq_patternSet.seq_mainSteps[0][0][4], 0x0421);
}

static int rhythmIrqs;
static uint16_t rhythmAtUnmask;
static void rhythmPatternChange(void)			/* the page follows to pattern 3, as at a bar line */
{
	rhythmIrqs++;
	rhythmAtUnmask = seq_patternSet.seq_mainSteps[3][0][4];
	host_irqAtUnmask = NULL;
	seq_loadGrooveParams(4, 3);
}

TEST(rhythm_glue_a_pattern_change_comes_before_or_after)
{
	ghostHats();
	seq_patternSet.seq_mainSteps[0][3][4] = 0x0003;
	rhythmIrqs = 0;
	host_irqAtUnmask = rhythmPatternChange;
	seq_setRhythm(4, 0, PAR_RHY_CLAVE, 8);
	host_irqAtUnmask = NULL;
	ASSERT_EQ(rhythmIrqs, 1);
	ASSERT_EQ(rhythmAtUnmask, 0x4949);		/* not before the last bar is written */
	ASSERT_EQ(seq_patternSet.seq_mainSteps[0][0][4], 0x4949);
	ASSERT_EQ(seq_patternSet.seq_mainSteps[0][3][4], 0x0003);
	ASSERT_EQ(host_primask, 0u);
	const uint32_t locks = host_irqDisables;
	ASSERT_EQ(seq_nextLine(16, 4), seqc_nextLine(16, 4));
	ASSERT_EQ(host_irqDisables - locks, 1u);	/* the landing's line: no step boundary inside */
}

TEST_MAIN()
