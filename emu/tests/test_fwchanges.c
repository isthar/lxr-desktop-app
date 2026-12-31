/*
 * test_fwchanges.c
 *
 * M15 (stage 1b spec 7, 12.1): the firmware changes F1, F2, F3, F9, F11 and F12
 * in the emulator, each test a boot without a card (F11's also one with a card).
 * - F1: CC 1 on all 16 channels, with every modulation node at destination 0.
 * - F2: the morph target is kit 0 after a boot without a card, and a morph runs.
 * - F3: the two clear-automation pages show the base build's rows. The base is
 *   95adb57, the commit before F3, built with -D_FORTIFY_SOURCE=0 (see baseRows);
 *   with PRINT_ROWS defined the test prints its rows instead of comparing them.
 * - F9: voice 1 in band 10 reads no sample past its table row. UBSan's bounds
 *   check is on in calcWavetableOscBlock() and calcFmBlock() and fires on any
 *   table[row][1024]; CI runs the same test under ASan. With U8's pitch
 *   modulation, the attack also passes 2^32 in freq2PhaseIncr1024() (F6b).
 * - F11: a power-on with the knobs off 0 degrees, with and without a card: the
 *   boot's first adc_checkPots() edited, and the edit read the morph target.
 * - F12: a pattern select by the step buttons fills the Euclid parameters from
 *   the active voice, not from track 16 past the generator's arrays.
 *
 * Copyright (C) 2026 Tomasz Krzywicki
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * Licensed under the GNU General Public License version 3, with the additional
 * permission and terms in NOTICE.md. See LICENSE and NOTICE.md in the root of
 * the repository.
 */
#include <math.h>
#include <sys/wait.h>

#include "stm32f7xx_hal.h"
#include "Parameters.h"
#include "menu/menu.h"
#include "menu/copyClearTools.h"
#include "Preset/PresetManager.h"
#include "Soundengine/Sequencer/sequencer.h"
#include "Soundengine/Sequencer/EuklidGenerator.h"
#include "Soundengine/MIDI/MidiParser.h"
#include "Soundengine/DSPAudio/DrumVoice.h"
#include "Soundengine/DSPAudio/Oscillator.h"
#include "Soundengine/DSPAudio/CymbalVoice.h"
#include "Soundengine/DSPAudio/transientGenerator.h"
#include "Soundengine/DSPAudio/transientTables.h"
#include "Soundengine/FxBus.h"
#include "Soundengine/DSPAudio/HiHat.h"
#include "Soundengine/DSPAudio/Snare.h"
#include "Soundengine/DSPAudio/mixer.h"
#include "Soundengine/DSPAudio/modulationNode.h"
#include "Soundengine/MIDI/ParameterArray.h"
#include "frontPanelParser_ui.h"
#include "emu_internal.h"	/* emu_randomReset() */
#include "emu_test.h"

#define MS EMU_CYCLES_PER_MS

/* the audio sink: the energy of out 1 (L1 and R1) since the last reset */
static double energy;
static uint64_t frames;

static void audioSink(void *ctx, uint64_t t, const int16_t *out1, const int16_t *out2)
{
	(void)ctx;
	(void)t;
	(void)out2;
	for (unsigned i = 0; i < 2u * EMU_BLOCK_FRAMES; i++)
		energy += (double)out1[i] * out1[i];
	frames += EMU_BLOCK_FRAMES;
}

/* the highest band (table row) of voice 1's oscillator at any block request */
static unsigned maxBand;

static void bandHook(void *ctx, uint64_t now, emu_hookReason_t why)
{
	(void)ctx;
	(void)now;
	if (why == EMU_HOOK_BLOCK && voiceArray[0].osc.tableOffset > maxBand)
		maxBand = voiceArray[0].osc.tableOffset;
}

static void bootNoCard(void)
{
	emu_config_t cfg;
	emu_configDefaults(&cfg);
	cfg.cardIn = 0;
	cfg.sinks.audio = audioSink;
	cfg.hook = bandHook;
	emu_testBoot(&cfg);
	emu_testRunMs(100);
}

static uint64_t passes(void)
{
	emu_counters_t c;
	emu_getCounters(&c);
	return c.passes;
}

/* the modulation nodes that CC 1 walks (modNode_originalValueChanged()): the six
 * velocity modulators, then the LFO targets of the six voices */
static const ModulationNode *node(unsigned i)
{
	const ModulationNode *const lfoTargets[6] = {
		&voiceArray[0].lfo.modTarget, &voiceArray[1].lfo.modTarget, &voiceArray[2].lfo.modTarget,
		&snareVoice.lfo.modTarget, &cymbalVoice.lfo.modTarget, &hatVoice.lfo.modTarget,
	};
	return i < 6u ? &velocityModulators[i] : lfoTargets[i - 6u];
}

TEST(M15_f1_cc1)
{
	bootNoCard();
	/* F1's case: every node at destination 0, PAR_NONE, which has no pointer */
	ASSERT_TRUE(parameterArray[PAR_NONE].ptr == NULL);
	for (unsigned i = 0; i < 12u; i++)
		ASSERT_EQ(node(i)->destination, PAR_NONE);
	uint8_t cc1[16 * 3];
	for (unsigned ch = 0; ch < 16u; ch++)
	{
		cc1[3 * ch] = (uint8_t)(0xB0u | ch);
		cc1[3 * ch + 1] = 0x01;
		cc1[3 * ch + 2] = 0x7F;
	}
	const uint64_t before = passes();
	emu_inDin(emu_now(), cc1, sizeof cc1);
	emu_testRunMs(200);
	emu_counters_t c;
	emu_getCounters(&c);
	ASSERT_EQ(c.dinIn, 48);
	ASSERT_TRUE(c.passes - before > 600u);
}

static uint8_t morphTo;

static void morph(void *arg)
{
	(void)arg;
	preset_morph(morphTo);
}

TEST(M15_f2_morph)
{
	bootNoCard();
	ASSERT_TRUE(morphParameters == mainParameters[0]);
	uint64_t before = passes();
	morphTo = 127;
	emu_directCall(morph, NULL);
	emu_testRunMs(200);
	ASSERT_TRUE(passes() - before > 600u);
	before = passes();
	morphTo = 0;
	emu_directCall(morph, NULL);
	emu_testRunMs(200);
	ASSERT_TRUE(passes() - before > 600u);
}

/* --- F3 --------------------------------------------------------------------------- */

static uint8_t clearTarget;

static void clearPage(void *arg)
{
	(void)arg;
	copyClear_armClearMenu(1);
	copyClear_setClearTarget(clearTarget);
	menu_repaintAll();
}

#ifndef PRINT_ROWS
/* The base build's rows: 95adb57 with -D_FORTIFY_SOURCE=0 and without sanitizers
 * (-DLICHOMAT_EMU_SANITIZE=), because UBSan's alignment check stops it in
 * mixer.c before F7 (eb08240) aligns the DMA buffers. */
static const char baseRows[2][2][17] = {
	{ "clear [autom. 1]", "                " },
	{ "clear [autom. 2]", "                " },
};
#else
static void printRow(const uint8_t *row)
{
	putchar('"');
	for (unsigned i = 0; i < 16u; i++)
	{
		if (row[i] >= 0x20u && row[i] < 0x7Fu && row[i] != '"' && row[i] != '\\')
			putchar(row[i]);
		else
			printf("\\x%02x", row[i]);
	}
	printf("\"\n");
}
#endif

TEST(M15_f3_clear_pages)
{
	bootNoCard();
	static const uint8_t targets[2] = { CLEAR_AUTOMATION1, CLEAR_AUTOMATION2 };
	for (unsigned p = 0; p < 2u; p++)
	{
		clearTarget = targets[p];
		emu_directCall(clearPage, NULL);
		emu_testRunMs(20);
		emu_lcdSnapshot_t s;
		emu_lcdSnapshot(&s);
#ifdef PRINT_ROWS
		printRow(s.chars[0]);
		printRow(s.chars[1]);
#else
		ASSERT_EQ(memcmp(s.chars[0], baseRows[p][0], 16), 0);
		ASSERT_EQ(memcmp(s.chars[1], baseRows[p][1], 16), 0);
#endif
	}
}

/* --- F9 --------------------------------------------------------------------------- */

/* the frontPanel_sendData() of a menu edit, for any parameter number */
static void param(uint16_t nr, uint8_t value)
{
	if (nr < 128u)
		frontPanel_sendData(MIDI_CC, (uint8_t)nr, value);
	else
		frontPanel_sendData(CC_2, (uint8_t)(nr - 128u), value);
}

static uint8_t wave, fmMode;

/* U8's recipe: coarse 127 (12,543.85 Hz), pitch modulation 127, pitch EG decay
 * 64 and slope 64. The envelope's peak factor is 1 + 32 x (127/127)^2 = 33
 * (MidiParser.c:94-98, DrumVoice.c:188-190), so the attack starts at 414 kHz and
 * sweeps band 10 down to 14,080 Hz. From REAL_FS (44,140 Hz) up,
 * freq2PhaseIncr1024() (Oscillator.c:47-50) converts a float of 2^32 or more to
 * uint32_t, which UBSan's float-cast check reported before F6b gave it
 * f2u32_sat(). Then the oscillator waveform, and FM (PAR_MIX_MOD_1 0) or the mix
 * of both oscillators (1). */
#define PITCH_MOD_AMOUNT 127u

static void band10Voice(void *arg)
{
	(void)arg;
	for (uint8_t track = 1; track < 7u; track++)
		seq_setMute(track, 1);
	param(PAR_OSC_WAVE_DRUM1, wave);
	param(PAR_COARSE1, 127);
	param(PAR_MODAMNT1, PITCH_MOD_AMOUNT);
	param(PAR_MOD_EG1, 64);
	param(PAR_PITCH_SLOPE1, 64);
	param(PAR_MIX_MOD_1, fmMode ? 0 : 1);
}

/* voice 1 16 times, 100 ms apart, on its channel; the note is its note filter (48
 * in the default globals), which plays the default note */
static void trigger16(void)
{
	const uint8_t note = activeParameters[PAR_MIDI_NOTE1] ? activeParameters[PAR_MIDI_NOTE1] : SEQ_DEFAULT_NOTE;
	const uint8_t on[3] = { (uint8_t)(0x90u | midi_MidiChannels[0]), note, 127 };
	const uint64_t t = emu_now();
	for (unsigned k = 0; k < 16u; k++)
		emu_inDin(t + k * 100u * MS, on, 3);
	emu_runUntil(t + 1600u * MS);
}

TEST(M15_f9_band10)
{
	bootNoCard();
	/* calcWavetableOscBlock() for saw, triangle and rect, then calcFmBlock() */
	static const struct { uint8_t wave, fm; } runs[] = {
		{ SAW, 0 }, { TRI, 0 }, { REC, 0 }, { SAW, 1 }, { TRI, 1 }, { REC, 1 },
	};
	for (unsigned r = 0; r < sizeof runs / sizeof runs[0]; r++)
	{
		wave = runs[r].wave;
		fmMode = runs[r].fm;
		emu_directCall(band10Voice, NULL);
		ASSERT_EQ(voiceArray[0].osc.waveform, wave);
		ASSERT_EQ(voiceArray[0].mixOscs, !fmMode);
		energy = 0.0;
		frames = 0;
		maxBand = 0;
		trigger16();
		ASSERT_EQ(maxBand, 10);		/* above 14,080 Hz (Oscillator.c:34-42) */
		ASSERT_TRUE(frames > 0u);
		const double rms = sqrt(energy / (2.0 * (double)frames)) / 32768.0;
		ASSERT_TRUE(20.0 * log10(rms) > -60.0);
	}
}

/* --- F11 -------------------------------------------------------------------------- */

/* The boot's first adc_checkPots() (appMain.c) compared with positions that start at
 * 0 (spec 4.6), so a knob at 40 degrees was an edit of +1 (LICHOMAT v0.14: no more,
 * M8; the order below stays). The edit runs preset_getMorphValue() (menu.c), which
 * reads morphParameters[index]. fw 1.7 set the morph target only later in the boot
 * (appMain.c:356 with a card, F2's line without), and UBSan stopped at the NULL
 * pointer. One boot per process, so a child boots without a card and the parent
 * with one; all four knobs at 40 degrees. */
static void bootKnobs(const char *cardDir)
{
	emu_config_t cfg;
	emu_configDefaults(&cfg);
	cfg.cardDir = cardDir;
	cfg.cardIn = cardDir != NULL;
	for (unsigned k = 0; k < 4u; k++)
		cfg.knobs[k] = 40;
	emu_testBoot(&cfg);
	emu_testRunMs(100);
}

TEST(M15_f11_knobs_at_boot)
{
	const pid_t child = fork();
	ASSERT_TRUE(child >= 0);
	if (child == 0)
	{
		bootKnobs(NULL);
		_exit(emu_booted() && morphParameters == mainParameters[0] ? 0 : 1);
	}
	char dir[512];
	emu_testCard(dir, sizeof dir, 120);
	bootKnobs(dir);
	ASSERT_TRUE(emu_booted());
	ASSERT_TRUE(morphParameters == mainParameters[0]);
	int status = 0;
	ASSERT_EQ(waitpid(child, &status, 0), child);
	ASSERT_TRUE(WIFEXITED(status) && WEXITSTATUS(status) == 0);
}

/* --- F12 -------------------------------------------------------------------------- */

/* a press of button b at *t for 50 ms; the next one 100 ms later */
static void press(uint64_t *t, unsigned b)
{
	emu_inButton(*t, b, 1);
	emu_inButton(*t + 50u * MS, b, 0);
	*t += 100u * MS;
}

/* button b with SHIFT held, as the renderer's reload does */
static void shiftPress(uint64_t *t, unsigned b)
{
	emu_inButton(*t, 32, 1);
	emu_inButton(*t + 20u * MS, b, 1);
	emu_inButton(*t + 70u * MS, b, 0);
	emu_inButton(*t + 100u * MS, 32, 0);
	*t += 150u * MS;
}

/* every track's own rhythm in pattern 20 (length 9 + t, 1 + t hits by dst, rotation 3 + t),
 * and a stale mark in the three parameters that the request fills (v0.11: from the pattern) */
static void setEuklid(void *arg)
{
	(void)arg;
	for (uint8_t t = 0; t < 7u; t++)
	{
		seq_setRhythm(t, 20, PAR_EUKLID_LENGTH, (uint8_t)(9u + t));
		seq_setRhythm(t, 20, PAR_EUKLID_STEPS, (uint8_t)(1u + t));
		seq_setRhythm(t, 20, PAR_EUKLID_ROTATION, (uint8_t)(3u + t));
	}
	activeParameters[PAR_EUKLID_LENGTH] = 0xEE;
	activeParameters[PAR_EUKLID_STEPS] = 0xEE;
	activeParameters[PAR_EUKLID_ROTATION] = 0xEE;
}

TEST(M15_f12_euklid)
{
	bootNoCard();
	uint64_t t = emu_now() + MS;
	press(&t, 3);					/* voice 3: the active voice is 2 */
	emu_runUntil(t);
	ASSERT_EQ(menu_getActiveVoice(), 2);
	emu_directCall(setEuklid, NULL);
	/* pattern 20 by the step buttons (the walk of --pattern): SHIFT + step 16
	 * opens the pattern page, bar- three times sets bank 0, bar+ bank 1, then
	 * step 5. The select sends SEQ_REQUEST_EUKLID_PARAMS (buttonHandler.c,
	 * SELECT_MODE_PATTERN), which fw 1.7 sent with menu_activePage (16) as the
	 * track, and UBSan stopped at euklid_getLength()'s index 16 */
	t = emu_now() + MS;
	shiftPress(&t, 12);
	for (unsigned k = 0; k < 3u; k++)
		press(&t, 40);
	press(&t, 0);
	press(&t, 31);
	emu_runUntil(t + 100u * MS);
	char row[17];
	emu_testLcdRow(1, row);
	ASSERT_EQ(strcmp(row, "Current:  21    "), 0);
	ASSERT_EQ(seq_activePattern, 20);
	ASSERT_EQ(menu_getActiveVoice(), 2);
	/* the active voice's values; the unfixed code without UBSan (Release, the host's layout) read
	 * 5, 0, 0 here: euklid_rotation[2] and two bytes after the arrays */
	ASSERT_EQ(activeParameters[PAR_EUKLID_LENGTH], 11);
	ASSERT_EQ(activeParameters[PAR_EUKLID_STEPS], 3);
	ASSERT_EQ(activeParameters[PAR_EUKLID_ROTATION], 5);
	/* the Euclid page (SHIFT + mode 2, SELECT_MODE_PAT_GEN) requests them again
	 * for the active voice (buttonHandler.c:493), so it shows them with and
	 * without the fix */
	t = emu_now() + MS;
	shiftPress(&t, 25);
	emu_runUntil(t + 100u * MS);
	emu_testLcdRow(0, row);
	ASSERT_EQ(strcmp(row, "CLV len dst swg>"), 0);
	emu_testLcdRow(1, row);
	ASSERT_EQ(strcmp(row, "---  11   3   0 "), 0);
}

/* --- v0.14 ------------------------------------------------------------------------ */

/* Pattern 1 saved as pattern 5 with the sequencer stopped: 5 is played and shown from then on, and what a knob
 * writes into a step goes there. Up to v0.13, as in fw 1.7, it went to pattern 1: a pattern that changed while a
 * pattern page was open moved menu_shownPattern only, and the steps are written by frontParser_shownPattern */
extern uint8_t frontParser_shownPattern;

TEST(M15_v14_edit_after_save)
{
	static uint8_t was[2][sizeof seq_patternSet.seq_subStepPattern[0]];
	char dir[512];
	emu_testCard(dir, sizeof dir, 120);
	bootKnobs(dir);
	uint64_t t = emu_now() + MS;
	emu_inButton(t, 27, 1);				/* SAVE + step 16, then step 5 */
	emu_inButton(t + 20u * MS, 12, 1);
	emu_inButton(t + 70u * MS, 12, 0);
	emu_inButton(t + 100u * MS, 27, 0);
	t += 200u * MS;
	press(&t, 31);
	emu_runUntil(t + 2500u * MS);
	ASSERT_EQ(seq_activePattern, 4);
	ASSERT_EQ(menu_getViewedPattern(), 4);
	ASSERT_EQ(frontParser_shownPattern, 4);

	t = emu_now() + MS;
	shiftPress(&t, 24);				/* the step page, step 1 */
	press(&t, 39);
	emu_runUntil(t + 50u * MS);
	memcpy(was[0], seq_patternSet.seq_subStepPattern[0], sizeof was[0]);
	memcpy(was[1], seq_patternSet.seq_subStepPattern[4], sizeof was[1]);
	t = emu_now() + MS;
	for (unsigned k = 0; k < 4u; k++)
	{
		emu_inKnob(t, k, 200);
		emu_inKnob(t + 60u * MS, k, 90);
		t += 120u * MS;
	}
	emu_runUntil(t + 100u * MS);
	ASSERT_TRUE(memcmp(was[0], seq_patternSet.seq_subStepPattern[0], sizeof was[0]) == 0);
	ASSERT_TRUE(memcmp(was[1], seq_patternSet.seq_subStepPattern[4], sizeof was[1]) != 0);
}

/* --- F13 -------------------------------------------------------------------------- */

/* diode() (Distortion.c), the clp distortion's diode curve, clamps its input to +-1
 * and interpolates table_1n914[itg] and [itg + 1]. At +1 the index is 256, the
 * table's last entry, and fw 1.7 read [257], one float past the end (UBSan: index
 * 257 out of bounds; the FX card with clp and fx_p1-fx_p4 at 64 reaches it). F13
 * returns the last entry there, which is what fw 1.7 gave whenever the float past
 * the table was finite. */
extern const float table_1n914[257];
float diode(float in);

TEST(M15_f13_diode_table)
{
	ASSERT_TRUE(diode(1.0f) == table_1n914[256]);
	ASSERT_TRUE(diode(4.0f) == table_1n914[256]);
	ASSERT_TRUE(diode(-1.0f) == table_1n914[0]);
	ASSERT_TRUE(diode(-4.0f) == table_1n914[0]);
	ASSERT_TRUE(diode(0.0f) == table_1n914[128]);
	ASSERT_TRUE(diode(0.5f) == table_1n914[192]);	/* below +1 as in fw 1.7 */
	const float below = diode(0.999f);		/* index 255.87; the table ends flat */
	ASSERT_TRUE(below >= table_1n914[255] && below <= table_1n914[256]);
}

/* --- F14 -------------------------------------------------------------------------- */

/* transient_calcBlock() and transient_calc() (transientGenerator.c) scaled the signed
 * 8-bit transient samples with << 8, undefined in C for a negative sample (UBSan: left
 * shift of negative value -64). Every kit with a sampled transient reaches it: all 16
 * demo patterns of a third-party kit pack stopped there. GCC defines the shift as a
 * multiplication by 256, so the device's output stays the same; F14 writes * 256. */
TEST(M15_f14_transient_shift)
{
	int neg = -1;
	for (int k = 0; k < TRANSIENT_SAMPLE_LENGTH && neg < 0; k++)
		if (transientData[0][k] < 0)
			neg = k;
	ASSERT_TRUE(neg >= 0);
	TransientGenerator tr;
	memset(&tr, 0, sizeof tr);
	tr.waveform = 2;			/* calcBlock: table waveform - 2 */
	tr.volume = 1.0f;
	tr.pitch = 1.0f;
	tr.phase = (uint32_t)neg << 20;
	int16_t buf[2];
	transient_calcBlock(&tr, buf, 2);
	ASSERT_EQ(buf[0], transientData[0][neg] * 256);
	memset(&tr, 0, sizeof tr);
	tr.waveform = 1;			/* calc: table waveform - 1 */
	tr.volume = 1.0f;
	tr.phase = (uint32_t)neg << 20;		/* pitch 0: the phase stays */
	transient_calc(&tr);
	ASSERT_EQ(tr.output, (int16_t)(transientData[0][neg] * 256 * transientVolumeTable[neg >> 5]));
}

/* --- F16 -------------------------------------------------------------------------- */

/* The LFO phase offsets (CC2_OFFSET_LFO1-6 in midiParser_ccHandler()) and the Drum
 * voices' start phase (drum_setPhase()) scale 0..1 with * 0xffffffff, which is 2^32 as
 * a float: at 127 the conversion to uint32 is out of range (UBSan; a random sweep of
 * sound parameters found it). The M7 saturates at UINT32_MAX, which F16's f2u32_sat()
 * gives in C. */
static void fullPhase(void *arg)
{
	(void)arg;
	MidiMsg m;
	memset(&m, 0, sizeof m);
	m.status = MIDI_CC2;
	m.data1 = CC2_OFFSET_LFO1;
	m.data2 = 127;
	midiParser_ccHandler(m, 0, 0, 0.f);
	drum_setPhase(127, 0);
}

TEST(M15_f16_full_phase)
{
	bootNoCard();
	emu_directCall(fullPhase, NULL);
	ASSERT_EQ(voiceArray[0].lfo.phaseOffset, UINT32_MAX);
	ASSERT_EQ(voiceArray[0].osc.startPhase, UINT32_MAX);
	ASSERT_EQ(voiceArray[0].modOsc.startPhase, UINT32_MAX);
}

/* --- F17 -------------------------------------------------------------------------- */

/* osc_calcWavetableFreq() picks the band-limited table with freqToMidiNote(), which
 * converts f / 440 to uint32. With a pitch modulation below zero the frequency is
 * negative and the conversion is out of range (UBSan; the random sweep found it). The
 * M7 gives 0 there, and so does F17's f2u32_sat(): log2 of 0 is then 255 as on the
 * device (CLZ(0) is 32), which selects table 4, the one every frequency below 440 Hz
 * gets. */
void osc_calcWavetableFreq(OscInfo *osc);	/* Oscillator.c, in no header */

TEST(M15_f17_negative_frequency)
{
	OscInfo osc;
	memset(&osc, 0, sizeof osc);
	osc.freq = 440.f;
	osc.pitchMod = -1.72f;
	osc.modNodeValue = 1.f;
	osc_calcWavetableFreq(&osc);
	ASSERT_EQ(osc.phaseInc, 0u);
	ASSERT_EQ(osc.tableOffset, 4);
	osc.pitchMod = 0.5f;			/* 220 Hz: the same table */
	osc_calcWavetableFreq(&osc);
	ASSERT_EQ(osc.tableOffset, 4);
}

/* --- F18 -------------------------------------------------------------------------- */

/* With the FX bus routed to one output (mono), FxBus_process() hands the delay the
 * right-hand sample of a stereo pair, &output[pos + 1], 2 bytes off a 4-byte boundary.
 * Delay_process() and Delay_processPingPong() read it as an int32 (misaligned: UBSan)
 * and store only its low half. The M7 loads unaligned words in hardware; F18 reads them
 * with memcpy(), which the device compiles to the same LDR. */
static int16_t f18Fx[16], f18Out[18], f18Out2[18];

static void monoDelays(void *arg)
{
	(void)arg;
	Delay_process(&fxBus.delay, f18Fx, &f18Out[1], &f18Out2[1], 8, 1, 0.5f);
	Delay_processPingPong(&fxBus.delay, f18Fx, &f18Out[1], &f18Out2[1], 8, 1, 0.5f);
}

TEST(M15_f18_mono_delay)
{
	bootNoCard();
	for (int k = 0; k < 16; k++)
		f18Fx[k] = (int16_t)(1000 * (k + 1));
	for (int k = 0; k < 18; k++)
		f18Out[k] = f18Out2[k] = (int16_t)(-k);
	emu_directCall(monoDelays, NULL);
	for (int k = 0; k < 18; k += 2)		/* the left-hand samples stay */
		ASSERT_EQ(f18Out[k], -k);
}

/* --- v0.13: the modulation nodes at the start of a block ------------------------------ */

/* LICHOMAT v0.13: a block resets only the targets that the nodes themselves read (modNode_beginBlock());
 * fw 1.7 reset all twelve. After all the nodes have written, the sound's state is the same one, for any
 * set of targets, pairs on one target and LFOs on each other included */
static struct { void *at; size_t size; } modState[] = {
	{ voiceArray, sizeof voiceArray }, { &snareVoice, sizeof snareVoice }, { &cymbalVoice, sizeof cymbalVoice },
	{ &hatVoice, sizeof hatVoice }, { velocityModulators, sizeof velocityModulators },
	{ mixer_decimation_rate, sizeof mixer_decimation_rate }, { mixer_audioRouting, sizeof mixer_audioRouting },
	{ &fxBus, sizeof fxBus },
};
#define MOD_STATES (sizeof modState / sizeof modState[0])

static size_t modSave(uint8_t *to)
{
	size_t n = 0;
	for (unsigned i = 0; i < MOD_STATES; i++)
	{
		memcpy(to + n, modState[i].at, modState[i].size);
		n += modState[i].size;
	}
	return n;
}

static void modRestore(const uint8_t *from)
{
	for (unsigned i = 0; i < MOD_STATES; i++)
	{
		memcpy(modState[i].at, from, modState[i].size);
		from += modState[i].size;
	}
}

static uint32_t modRnd = 5;
static uint32_t rn(void)
{
	modRnd = modRnd * 1664525u + 1013904223u;
	return modRnd >> 8;
}

static void modNodesWrite(void)
{
	modNode_reassignVeloMod();
	for (unsigned v = 0; v < 3u; v++)
		lfo_dispatchNextValue(&voiceArray[v].lfo);
	lfo_dispatchNextValue(&snareVoice.lfo);
	lfo_dispatchNextValue(&cymbalVoice.lfo);
	lfo_dispatchNextValue(&hatVoice.lfo);
}

static uint16_t nodeTargets[END_OF_SOUND_PARAMETERS], nodeRead[END_OF_SOUND_PARAMETERS];
static unsigned nodeTargetCount, nodeReadCount, modMoved, modDiffer;

static void modCompare(void *arg)
{
	(void)arg;
	static uint8_t start[65536], all[65536], few[65536];
	const size_t total = modSave(start);
	emu_config_t cfg;
	emu_configDefaults(&cfg);
	for (unsigned n = 0; n < 4000u; n++)
	{
		for (unsigned i = 0; i < 12u; i++)
		{
			ModulationNode *const vm = (ModulationNode *)node(i);
			const uint32_t kind = rn() % 8u;
			modNode_setDestination(vm, kind == 0u ? PAR_NONE : kind < 4u ? nodeRead[rn() % nodeReadCount]
				: (i && kind == 4u) ? node(rn() % i)->destination : nodeTargets[rn() % nodeTargetCount]);
			vm->amount = (rn() % 4u) ? (float)(rn() % 1001u) / 1000.f : 0.f;
			vm->lastVal = (float)(rn() % 1001u) / 1000.f;
			activeParameters[vm->destination] = (uint8_t)(rn() % 128u);
		}
		modNode_resetTargets();		/* the knobs' values, as a CC or a kit sets them */
		modNodesWrite();
		/* both ways from the same state, six blocks each */
		modSave(start);
		emu_randomReset(&cfg);		/* an LFO's noise */
		for (int b = 0; b < 6; b++)
		{
			modNode_resetTargets();
			modNodesWrite();
		}
		modSave(all);
		modRestore(start);
		emu_randomReset(&cfg);
		for (int b = 0; b < 6; b++)
		{
			modNode_beginBlock();
			modNodesWrite();
		}
		modSave(few);
		modDiffer += memcmp(all, few, total) != 0;
		modMoved += memcmp(all, start, total) != 0;
	}
}

TEST(M15_v13_modnodes)
{
	bootNoCard();
	size_t total = 0;
	for (unsigned i = 0; i < MOD_STATES; i++)
		total += modState[i].size;
	ASSERT_TRUE(total <= 65536u);
	/* the parameters that can be a target, and those of them that a node reads */
	for (uint16_t p = 0; p < END_OF_SOUND_PARAMETERS; p++)
	{
		const uint8_t *const at = parameterArray[p].ptr;
		if (!at)
			continue;
		nodeTargets[nodeTargetCount++] = p;
		int isRead = at >= (const uint8_t *)velocityModulators && at < (const uint8_t *)(velocityModulators + 6);
		for (unsigned i = 6; i < 12u; i++)
		{
			const uint8_t *const lfo = (const uint8_t *)node(i) - offsetof(Lfo, modTarget);
			isRead |= at >= lfo && at < lfo + sizeof(Lfo);
		}
		if (isRead)
			nodeRead[nodeReadCount++] = p;
	}
	ASSERT_TRUE(nodeTargetCount > 100u && nodeReadCount >= 18u);
	emu_directCall(modCompare, NULL);
	ASSERT_EQ(modDiffer, 0);
	ASSERT_TRUE(modMoved > 3900u);	/* the nodes did something */
}

TEST_MAIN()
