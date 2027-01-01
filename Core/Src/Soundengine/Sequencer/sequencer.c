/*
 * sequencer.c
 *
 *  Created on: 11.04.2012
 *
 * Copyright (C) 2012-2026 Erica Synths
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * This file is part of the LXR firmware. It is licensed under the GNU General
 * Public License version 3, with the additional permission and terms in
 * NOTICE.md. See LICENSE and NOTICE.md in the root of the repository.
 */


#include "stm32f7xx_hal.h"
#include "Soundengine/globals.h"
#include "Soundengine/DSPAudio/DrumVoice.h"
#include "Soundengine/DSPAudio/Snare.h"
#include "Soundengine/DSPAudio/HiHat.h"
#include "Soundengine/DSPAudio/random.h"
#include "Soundengine/MIDI/Uart.h"
#include "Soundengine/MIDI/MidiMessages.h"
#include "Soundengine/MIDI/MidiVoiceControl.h"
#include "Soundengine/DSPAudio/CymbalVoice.h"
#include "Soundengine/Sequencer/rhythm.h"
#include "Soundengine/Sequencer/sequencer.h"
#include "perfHome.h"	//LICHOMAT v0.11
#include "Soundengine/Sequencer/seq_core.h"
#include "Soundengine/Sequencer/seq_platform.h"
#include <string.h>
#include <Soundengine/MIDI/CortexParser.h>
#include "Soundengine/USB/usb_manager.h"
#include "Soundengine/MIDI/MidiParser.h"
#include "Soundengine/DSPAudio/automationNode.h"
#include "Soundengine/MIDI/playTarget.h"	//LICHOMAT v0.14
//#include "SomGenerator.h"
#include "Soundengine/TriggerOut.h"
#include "Soundengine/FxBus.h"

#include "menu/menu.h"
#include "ledHandler.h"
#include "buttonHandler.h"
#include "Preset/PresetManager.h"
#include "Soundengine/vsched.h"	//LICHOMAT v0.5: sample-accurate triggering (plan v0.5)
#include "Soundengine/Sequencer/PatternGen.h"	//LICHOMAT v0.8: the pattern generator
#include "IO/adcPots.h"	//LICHOMAT v0.12: the faders

void seq_setPendingPatternActive();



uint8_t seq_rollRate = 1;				//start with roll rate = 1/16
uint8_t seq_rollState = 0;					/**< each bit represents a voice. if bit is set, roll is active*/

static uint16_t seq_tempo = 120;			/**< seq speed in bpm*/

uint8_t seq_activeAutomTrack=0;

uint8_t seq_isSyncExternal = 0;


float seq_shuffle = 0;



static int8_t seq_armedArmedAutomationStep = -1;
static int8_t seq_armedArmedAutomationTrack = -1;

static uint8_t seq_mutedTracks=0;			/**< indicate which tracks are muted */
uint8_t seq_songModeEnabled=0;
uint8_t seq_running = 0;					/**<  1 running, 0 if stopped*/

uint8_t seq_activePattern = 0;				/**< the currently playing pattern*/
uint8_t seq_pendingPattern = 0;				/**< next pattern to play*/



uint8_t seq_selectedStep = 0;

uint8_t seq_recordActive = 0;				/**< set to 1 to activate the reording mode*/

uint8_t seq_eraseActive=0;					/**RECORD will be 1 if live erasing the active voice  */

uint8_t seq_quantisation = QUANT_16;


//uint8_t seq_barCounter;						/**< counts the absolute position in bars since the seq was started */

static uint8_t seq_loadPendigFlag = 0;

// Allow it to be configured whether it keeps track of bar position in the song for
// the purpose of pattern changes
uint8_t seq_resetBarOnPatternChange=0;

//LICHOMAT: the MIDI note of each voice, so that its Note Off matches its Note On also
//when several voices share a MIDI channel (D4, spec 12)
static uint8_t midi_voiceChan[NUM_TRACKS];	/**< channel of the voice's last Note On */
static uint8_t midi_voiceNote[NUM_TRACKS];	/**< note of the voice's last Note On */
static uint8_t midi_voicesOn=0;			/**< voices with a MIDI note on, one bit each */
//the Note Offs of the Note Ons that the core does not schedule (the one-shot roll, the
//echo of an incoming note): one pulse later, sent by seq_tick() (spec 12, review F22)
static seqc_time_t seq_voiceOffAt[NUM_TRACKS];	/**< seqp_now() time of the voice's timed Note Off */
static uint8_t seq_voiceOffPending=0;		/**< voices with a timed Note Off, one bit each */
/** SEQC_NOTE_OFF_TICKS in cycles at 1 BPM: divided by the tempo, one pulse */
#define SEQ_NOTE_OFF_CYCLES_AT_1_BPM ((uint32_t)((uint64_t)SEQC_NOTE_OFF_TICKS * 60u * SEQC_CPU_HZ / SEQC_TICKS_PER_BEAT))

// keep track of which midi notes are playing
static uint8_t midi_chan_notes[16];		    /**< what note is playing on each channel */
static uint16_t midi_notes_on=0;		    /**< which channels have a note currently playing */

#if USE_PATTERN_EDIT_BUFFER
	PatternSet seq_patterns;
#else
	PatternSet seq_patternSet;
#endif

PatternBackupBuffer patternBackupBuffer;
static PatternGenSettings seq_gen[NUM_TRACKS];	//LICHOMAT v0.8: the generator's settings per track, RAM only (plan v0.8 G4)
static uint8_t seq_grooveTrack, seq_groovePattern;	//LICHOMAT v0.8: the track page's last load (seq_loadGrooveParams())
static uint8_t seq_genPattern[NUM_TRACKS];	//LICHOMAT v0.8: the pattern each track was last generated into (quality review of group C)
static uint64_t seq_genOwn[NUM_TRACKS];	//LICHOMAT v0.8 (spec §11): the steps each track's last completed write wrote, in seq_genPattern[track]
static volatile uint8_t seq_patternChanges;	//LICHOMAT v0.8 (spec §11): counts the pattern changes and reloads, the backup put over the active pattern
_Static_assert((NUM_STEPS == PG_STEPS) && (NUM_BARS == PG_BARS) && (NUM_TRACKS == PG_TRACKS),
	"LICHOMAT v0.8: a PatternGenTrack is one track of a pattern");

//LICHOMAT v0.7: the project's own templates (plan v0.7 V7-3, V7-6), read by the core in place
//(seqc_host_t.userTemplates) from seq_tick(); written with interrupts masked
UserTemplate seq_userTemplates[USER_TEMPLATES];

//TempPattern seq_tmpPattern;

//uint8_t seq_newPatternAvailable = 0; 	//indicate that a new pattern has loaded in the background and we should switch
uint8_t seq_songData[NUM_KIT_SLOTS][MAX_SONG_LENGTH];
uint8_t *seq_activeSong;
uint8_t seq_songPositionPointer = 0;	//for song playback, current song position
//uint8_t seq_bankPreloadPendingFlag = NO_PRELOAD_PENDING;

//for the automation tracks each track needs 2 modNodes
static AutomationNode seq_automationNodes[NUM_TRACKS][2];

static void seq_sendMidi(MidiMsg msg);
static void seq_sendRealtime(const uint8_t status);
static void seq_sendProgChg(const uint8_t ptn);
//static void seq_eraseStepAndSubSteps(const uint8_t voice, const uint8_t mainStep);
//static void seq_activateTmpPattern();



static uint8_t seq_intIsStepActive(uint8_t voice, uint8_t stepNr, uint8_t patternNr);
static uint8_t seq_intIsMainStepActive(uint8_t voice, uint8_t mainStepNr, uint8_t pattern);
static void seq_resetNote(Step *step);
static void seq_initCore(void);

//------------------------------------------------------------------------------
// LICHOMAT: glue around the timing core seq_core (spec 4.3, N7).
// Only seq_tick() calls the core; the callbacks, which run inside it, read the
// core's state with its queries. Everything else that changes the transport or
// the core's settings (buttons and menu in the main loop, MIDI parsing, interrupt
// handlers) posts a request to the mailbox below, and seq_tick() applies the posts
// first thing. The copies below serve the readers of the core's state outside
// seq_tick().
//------------------------------------------------------------------------------
#define SEQ_MB_STOP     0x01    /**< seqc_stop() */
#define SEQ_MB_REWIND   0x02    /**< seqc_rewind() */
#define SEQ_MB_START    0x04    /**< seqc_start() */

/** one slot per kind of request; a newer post of a kind replaces the older one */
typedef struct
{
	uint8_t transport;              /**< SEQ_MB_* bits, applied as stop, rewind, start */
	uint8_t syncValid;              /**< syncMode holds a post */
	uint8_t syncMode;               /**< seqc_sync_t, as seq_setExtSync() */
	uint8_t ppqValid;               /**< ppq holds a post */
	uint8_t ppq;                    /**< clock in jack PPQ, 4 or 24 */
	uint8_t tempoValid;             /**< tempo holds a post */
	uint16_t tempo;                 /**< master tempo in BPM */
	uint8_t rollMask;               /**< one-shot roll triggers, one bit per voice */
	uint8_t fillValid;              /**< LICHOMAT v0.3: fill holds a post */
	uint8_t fill;                   /**< LICHOMAT v0.3: fill mode on or off (seq_setFill()) */
	uint8_t skipMask;               /**< skip-once markers (D6), one bit per track */
	uint8_t skipStep[NUM_TRACKS];   /**< the step of each skip-once marker */
} SeqMailbox;

static SeqMailbox seq_mailbox;
static volatile uint8_t seq_mailboxPosted;          /**< a post waits; seq_tick() reads this without masking */

static volatile uint8_t seq_stepCopy[NUM_TRACKS];   /**< seqc_trackStep(); SEQC_NO_STEP before the first step */
static volatile uint8_t seq_inTick;                 /**< seq_tick() is running */
static volatile uint8_t seq_coreReady;              /**< seq_init() has set up the core */
static uint8_t seq_coreSyncMode = SEQC_SYNC_INTERNAL; /**< the sync mode applied to the core; seq_isSyncExternal changes one seq_tick() earlier */

//------------------------------------------------------------------------------
/** mask interrupts for a mailbox access; any context */
static uint32_t seq_mailboxLock(void)
{
	const uint32_t primask = __get_PRIMASK();
	__disable_irq();
	return primask;
}
//------------------------------------------------------------------------------
static void seq_mailboxUnlock(uint32_t primask)
{
	__set_PRIMASK(primask);
}
//------------------------------------------------------------------------------
/** start, stop or rewind; a stop cancels a start posted before it */
static void seq_postTransport(uint8_t request)
{
	const uint32_t primask = seq_mailboxLock();
	if(request == SEQ_MB_STOP)
		seq_mailbox.transport &= (uint8_t)~SEQ_MB_START;
	seq_mailbox.transport |= request;
	seq_mailboxPosted = 1;
	seq_mailboxUnlock(primask);
}
//------------------------------------------------------------------------------
static void seq_postSyncMode(uint8_t mode)
{
	const uint32_t primask = seq_mailboxLock();
	seq_mailbox.syncMode = mode;
	seq_mailbox.syncValid = 1;
	seq_mailboxPosted = 1;
	seq_mailboxUnlock(primask);
}
//------------------------------------------------------------------------------
static void seq_postTempo(uint16_t bpm)
{
	const uint32_t primask = seq_mailboxLock();
	seq_mailbox.tempo = bpm;
	seq_mailbox.tempoValid = 1;
	seq_mailboxPosted = 1;
	seq_mailboxUnlock(primask);
}
//------------------------------------------------------------------------------
static void seq_postOneShotRoll(uint8_t voice)
{
	const uint32_t primask = seq_mailboxLock();
	seq_mailbox.rollMask |= (uint8_t)(1 << voice);
	seq_mailboxPosted = 1;
	seq_mailboxUnlock(primask);
}
//------------------------------------------------------------------------------
/** D6: the next occurrence of step on track must not play. Inside seq_tick() (the
 * one-shot roll of seq_applyMailbox(), and from E2.4 on MIDI recording) the core
 * is in reach, so the marker goes in at once, before seqc_process() reaches the
 * step; from any other context it is posted. */
static void seq_postSkipOnce(uint8_t track, uint8_t step)
{
	if(seq_inTick)
	{
		seqc_skipOnce(track, step);
		return;
	}
	const uint32_t primask = seq_mailboxLock();
	seq_mailbox.skipMask |= (uint8_t)(1 << track);
	seq_mailbox.skipStep[track] = step;
	seq_mailboxPosted = 1;
	seq_mailboxUnlock(primask);
}
//------------------------------------------------------------------------------
/** The clock in jack's PPQ, posted only when it changes: the globals of every
 * project load send it again, and in analog sync each post restarts the core's
 * clock count and clears its tempo estimate. */
void seq_setClockInPpq(uint8_t ppq)
{
	static uint8_t posted = 0;      //nothing posted yet; the core starts at 4
	const uint32_t primask = seq_mailboxLock();
	if(ppq != posted)
	{
		posted = ppq;
		seq_mailbox.ppq = ppq;
		seq_mailbox.ppqValid = 1;
		seq_mailboxPosted = 1;
	}
	seq_mailboxUnlock(primask);
}
//------------------------------------------------------------------------------
void seq_init()
{
	int i;

	//give active song pointer a proper value
	seq_activeSong = seq_songData[0];

	memset(seq_songData, SONG_END, sizeof(uint8_t) * MAX_SONG_LENGTH * NUM_KIT_SLOTS);
	seq_songData[0][0] = 0;

	for(i=0;i<NUM_TRACKS;i++) {
		autoNode_init(&seq_automationNodes[i][0]);
		autoNode_init(&seq_automationNodes[i][1]);
	}


	for(i=0;i<NUM_PATTERN;i++)
	{
		//seq_patternSet.seq_patternSettings[i].changeBar 	= 0;	//default setting: zero repeats (play once then change)
		//seq_patternSet.seq_patternSettings[i].nextPattern 	= i;	//default setting: repeat same pattern
		seq_clearPattern(i); // will clear all tracks in the pattern
	}

	memset(seq_gen, 0, sizeof seq_gen);	//LICHOMAT v0.8: the generator off on every track
	seq_grooveTrack = seq_groovePattern = 0xFF;	//LICHOMAT v0.8: no track page loaded yet
	memset(seq_genPattern, 0xFF, sizeof seq_genPattern);	//LICHOMAT v0.8: and nothing generated
	memset(seq_genOwn, 0, sizeof seq_genOwn);	//LICHOMAT v0.8 (spec §11): no step the generator's

	//the timing core, its time base and the sync input queues
	seq_initCore();
}
//------------------------------------------------------------------------------
/*
static void seq_activateTmpPattern()
{
	memcpy(&seq_patternSet.seq_subStepPattern[seq_activePattern],&seq_tmpPattern.seq_subStepPattern,sizeof(Step)*NUM_TRACKS*NUM_STEPS);
	for(uint8_t i=0; i<NUM_BARS; i++)
	{
		memcpy(&seq_patternSet.seq_mainSteps[i][seq_activePattern],&seq_tmpPattern.seq_mainSteps[i],sizeof(uint16_t)*NUM_TRACKS);
	}
	//memcpy(&seq_patternSet.seq_patternSettings[seq_activePattern],&seq_tmpPattern.seq_patternSettings,sizeof(PatternSetting));
	memcpy(&seq_patternSet.length[seq_activePattern],&seq_tmpPattern.length,sizeof(uint8_t)*NUM_TRACKS);
}
*/
//------------------------------------------------------------------------------

void seq_copyPatternToBackupBuffer(uint8_t patternNr)
{
	memcpy(&patternBackupBuffer.seq_subStepPattern, &seq_patternSet.seq_subStepPattern[patternNr],  sizeof(Step)*NUM_TRACKS*NUM_STEPS);
	memcpy(&patternBackupBuffer.seq_stepTiming, &seq_patternSet.seq_stepTiming[patternNr],  sizeof(uint8_t)*NUM_TRACKS*NUM_STEPS);
	for(uint8_t i=0; i<NUM_BARS; i++)
	{
		memcpy(&patternBackupBuffer.seq_mainSteps[i], &seq_patternSet.seq_mainSteps[i][patternNr],  sizeof(uint16_t)*NUM_TRACKS);
	}
	memcpy(&patternBackupBuffer.length, &seq_patternSet.length[patternNr],  sizeof(uint8_t)*NUM_TRACKS);



	patternBackupBuffer.shuffle = seq_patternSet.shuffle[patternNr];;
	patternBackupBuffer.kitNr = seq_patternSet.kitNr[patternNr];
	memcpy(patternBackupBuffer.groove, seq_patternSet.groove[patternNr], sizeof patternBackupBuffer.groove); //LICHOMAT v0.2: the per-track settings
	memcpy(patternBackupBuffer.seq_stepFine, seq_patternSet.seq_stepFine[patternNr], sizeof patternBackupBuffer.seq_stepFine); //LICHOMAT v0.6: fine microtiming, templates (M13)
	memcpy(patternBackupBuffer.tmpl, seq_patternSet.tmpl[patternNr], sizeof patternBackupBuffer.tmpl);
	memcpy(patternBackupBuffer.vtpl, seq_patternSet.vtpl[patternNr], sizeof patternBackupBuffer.vtpl); //LICHOMAT v0.7: the velocity templates

}
//------------------------------------------------------------------------------
void seq_copyBackupBufferToPattern(uint8_t patternNr)
{
	memcpy(&seq_patternSet.seq_subStepPattern[patternNr], &patternBackupBuffer.seq_subStepPattern,  sizeof(Step)*NUM_TRACKS*NUM_STEPS);
	memcpy(&seq_patternSet.seq_stepTiming[patternNr]    , &patternBackupBuffer.seq_stepTiming,      sizeof(uint8_t)*NUM_TRACKS*NUM_STEPS);
	for(uint8_t i=0; i<NUM_BARS; i++)
	{
		memcpy(&seq_patternSet.seq_mainSteps[i][patternNr], &patternBackupBuffer.seq_mainSteps[i],  sizeof(uint16_t)*NUM_TRACKS);
	}
	memcpy(&seq_patternSet.length[patternNr], &patternBackupBuffer.length,  sizeof(uint8_t)*NUM_TRACKS);

	seq_patternSet.shuffle[patternNr] = patternBackupBuffer.shuffle;
	seq_patternSet.kitNr[patternNr] = patternBackupBuffer.kitNr;
	memcpy(seq_patternSet.groove[patternNr], patternBackupBuffer.groove, sizeof patternBackupBuffer.groove); //LICHOMAT v0.2: the per-track settings
	memcpy(seq_patternSet.seq_stepFine[patternNr], patternBackupBuffer.seq_stepFine, sizeof patternBackupBuffer.seq_stepFine); //LICHOMAT v0.6: fine microtiming, templates (M13)
	memcpy(seq_patternSet.tmpl[patternNr], patternBackupBuffer.tmpl, sizeof patternBackupBuffer.tmpl);
	memcpy(seq_patternSet.vtpl[patternNr], patternBackupBuffer.vtpl, sizeof patternBackupBuffer.vtpl); //LICHOMAT v0.7
}
/*
//------------------------------------------------------------------------------
void seq_copyEditBufferToRam(uint8_t patternNr)
{
	memcpy(&seq_patternSet.seq_subStepPattern[patternNr],&seq_tmpPattern.seq_subStepPattern, sizeof(Step)*NUM_TRACKS*NUM_STEPS);
	for(uint8_t i=0; i<NUM_BARS; i++)
	{
		memcpy(&seq_patternSet.seq_mainSteps[i][patternNr],&seq_tmpPattern.seq_mainSteps[i],sizeof(uint16_t)*NUM_TRACKS);
	}
	//memcpy(&seq_patternSet.seq_patternSettings[seq_activePattern],&seq_tmpPattern.seq_patternSettings,sizeof(PatternSetting));
	memcpy(&seq_patternSet.length[patternNr],&seq_tmpPattern.length,sizeof(uint8_t)*NUM_TRACKS);
}
*/
//------------------------------------------------------------------------------
void seq_setShuffle(float shuffle)
{
	seq_shuffle = shuffle;
}
//------------------------------------------------------------------------------
void seq_setTrackLength(uint8_t trackNr, uint8_t length)
{
	//set new end marker
	/*
	if(length == 16)
		length=0;
	*/
	// **PATROT this was changed from setting length on seq_activePattern to shown (or edited) pattern

#if USE_PATTERN_EDIT_BUFFER

	patternBackupBuffer.length[trackNr]=length;

#else
	seq_patternSet.length[frontParser_shownPattern][trackNr]=length;
#endif
}

//------------------------------------------------------------------------------
uint8_t seq_getTrackLength(uint8_t trackNr)
{
	// **PATROT this was changed from getting seq_activePattern to shown (or edited) pattern
#if USE_PATTERN_EDIT_BUFFER
	uint8_t r=patternBackupBuffer.length[trackNr];
#else
	uint8_t r=seq_patternSet.length[frontParser_shownPattern][trackNr];
#endif
	/*
	if(r==0)
		return 16;
	*/
	return r;
}
//------------------------------------------------------------------------------
void seq_setBpm(uint16_t bpm)
{
	seq_tempo 	= bpm;
	//the core takes the new master tempo at the next seq_tick()
	seq_postTempo(bpm);
	lfo_recalcSync();
}
//------------------------------------------------------------------------------
uint16_t seq_getBpm()
{
	return seq_tempo;
}
//------------------------------------------------------------------------------
void seq_setNextPattern(const uint8_t patNr)
{
	if(patNr >= MAX_PATTERN) return;
	seq_pendingPattern = patNr;
	seq_loadPendigFlag = 1;

	if(!seq_running)
	{
		//immediately change pattern, and restart it from step 0 (fw 1.7: seq_setStepIndexToStart())
		seq_setPendingPatternActive();
		seq_postTransport(SEQ_MB_REWIND);
	}
}
//------------------------------------------------------------------------------
static void seq_sendMidi(MidiMsg msg)
{
	//send to usb midi
	usb_sendMidi(msg);

	//send to hardware midi out jack
	uart_sendMidi(msg);

}


//------------------------------------------------------------------------------
/** LICHOMAT v0.14: what steps do to the whole mix: to a PLAY knob or the DJ filter. A step's value stays until its track
 * plays again. On the mix it goes back to the knob's when that does not come: the track has not played for a whole turn
 * and a step (the step was taken out, was one for the fill, another pattern goes without it), it is muted, or the
 * sequencer has stopped. Times are the master's 16ths since START */
static INDTCMZ struct
{
	uint32_t step;			/**< the 16th that plays */
	uint32_t hit[NUM_TRACKS];	/**< when a step of the track last played, */
	uint32_t own[NUM_TRACKS];	/**< and one with a voi, snd or dub over 0 */
	uint8_t ofs[NUM_TRACKS];	/**< which of them, for a turn: PLAY_TARGET_BIT() */
	uint8_t on;			/**< a bit for each track: a value of its is in the sound */
	uint8_t fresh;			/**< another pattern begins with the next 16th */
	uint8_t early;			/**< a bit for each track: its first step has played already, before it */
	volatile uint8_t silent;	/**< the targets whose steps are silent, */
	volatile uint8_t silence;	/**< since now */
} seq_mix;
//------------------------------------------------------------------------------
/** what a step does: param1Nr..param2Val, all of it at once */
static void seq_parseAutomationNodes(uint8_t track, const Step* stepData)
{
	const uint8_t bit = (uint8_t)(1u << track), val[2] = { stepData->param1Val, stepData->param2Val };
	uint8_t nr[2] = { stepData->param1Nr, stepData->param2Nr }, own = 0, on = 0;
	for(uint8_t k=0;k<2;k++)
	{
		if(!playTarget_onMix(nr[k]))
			continue;
		const uint8_t target = playTarget_heard(nr[k]);
		if(val[k])
			own |= target;
		if(target & seq_mix.silent)
			nr[k] = NO_AUTOMATION;
		else
			on = bit;
	}
	//set new destination
	autoNode_setDestination(&seq_automationNodes[track][0], nr[0]);
	autoNode_setDestination(&seq_automationNodes[track][1], nr[1]);
	//set new mod value
	autoNode_updateValue(&seq_automationNodes[track][0], val[0]);
	autoNode_updateValue(&seq_automationNodes[track][1], val[1]);
	seq_mix.hit[track] = seq_mix.step;
	seq_mix.on = (uint8_t)((seq_mix.on & ~bit) | on);
	if(own)
	{
		seq_mix.own[track] = seq_mix.step;
		seq_mix.ofs[track] |= own;
	}
}
//------------------------------------------------------------------------------
/** LICHOMAT v0.14: a track's values on the mix go back to the knobs; all of them, or those of targets */
static void seq_mixBack(uint8_t track, uint8_t targets)
{
	uint8_t left = 0;
	for(uint8_t k=0;k<2;k++)
	{
		AutomationNode *const node = &seq_automationNodes[track][k];
		if(!playTarget_onMix(node->destination))
			continue;
		if((targets == 0) || ((node->destination >= PLAY_TARGET_FIRST) && (PLAY_TARGET_BIT(node->destination) & targets)))
			autoNode_setDestination(node, NO_AUTOMATION);
		else
			left = 1;
	}
	if(!left)
		seq_mix.on &= (uint8_t)~(1u << track);
}
//------------------------------------------------------------------------------
/** the tracks that do not play: without a clock from outside none does, as after STOP */
static uint8_t seq_silentTracks(void) { return (seq_running && !seqc_clockLost()) ? seq_mutedTracks : 0xffu; }
//------------------------------------------------------------------------------
/** from every seq_tick() with a value on the mix */
static void seq_dropMixLocks(void)
{
	const uint8_t gone = seq_silentTracks(), silence = seq_mix.silence ? seq_mix.silent : 0;
	seq_mix.silence = 0;
	if(!(seq_mix.on & gone) && !silence)
		return;
	for(uint8_t track=0;track<NUM_TRACKS;track++)
		if(seq_mix.on & (1u << track))
		{
			if(gone & (1u << track))
				seq_mixBack(track, 0);
			else if(silence)
				seq_mixBack(track, silence);
		}
}
//------------------------------------------------------------------------------
/** LICHOMAT v0.6: how long a step of track is in pattern at the track's own tempo, in the core's ticks: 96 are a 16th */
static uint16_t seq_stepTicks(uint8_t track, uint8_t pattern)
{
	static const uint16_t ticks[GROOVE_TEMPO_COUNT] = { 384, 288, 192, 144, 128, 96, 72, 64, 48, 32, 24 };
	return ticks[trackGroove_checked(seq_patternSet.groove[pattern][track]).tempo + GROOVE_TEMPO_X1];
}
//------------------------------------------------------------------------------
/** the 16ths that a turn of a track takes, and one more */
static uint32_t seq_trackTurn(uint8_t track)
{
	const uint8_t len = seq_patternSet.length[seq_activePattern][track];
	return (((len == 0) ? 16u : len) * (uint32_t)seq_stepTicks(track, seq_activePattern) + 95u) / 96u + 1u;
}
//------------------------------------------------------------------------------
/** at each master boundary: what is over. After START, or a jump, what was before is: the difference wraps */
static void seq_mixBoundary(uint32_t absStep)
{
	seq_mix.step = absStep;
	for(uint8_t track=0;track<NUM_TRACKS;track++)
	{
		const uint8_t on = (seq_mix.on >> track) & 1u;
		if(!on && !seq_mix.ofs[track])
			continue;
		const uint32_t turn = seq_trackTurn(track);
		if((absStep - seq_mix.own[track]) > turn)
			seq_mix.ofs[track] = 0;
		if(on && ((absStep - seq_mix.hit[track]) > turn))
			seq_mixBack(track, 0);
	}
}
//------------------------------------------------------------------------------
void seq_silenceMixSteps(uint8_t targets, uint8_t silent)
{
	const uint32_t primask = seq_mailboxLock();
	if(silent)
	{
		seq_mix.silent |= (uint8_t)(targets & PLAY_TARGETS_HEARD);
		seq_mix.silence = 1;
	}
	else
		seq_mix.silent &= (uint8_t)~targets;
	seq_mailboxUnlock(primask);
}
//------------------------------------------------------------------------------
uint8_t seq_mixSteps(void)
{
	const uint8_t gone = seq_silentTracks();
	uint8_t ofs = 0;
	for(uint8_t track=0;track<NUM_TRACKS;track++)
		if(!(gone & (1u << track)))
			ofs |= seq_mix.ofs[track];
	return (ofs & ~seq_mix.silent) != 0;
}
//------------------------------------------------------------------------------
/** until its track comes round again; one that is muted plays from outside if at all: a beat; two seconds with the
 * sequencer stopped, for the same reason */
uint32_t seq_voiceTurn(uint8_t voice)
{
	uint32_t steps = 0;
	if(!seq_running || (seq_tempo == 0))
		return 1380u;
	for(uint8_t track=voice;track<((voice < 5u) ? voice + 1u : (uint32_t)NUM_TRACKS);track++)	//voice 6 has the two hats
	{
		const uint32_t turn = (seq_mutedTracks & (1u << track)) ? 4u : seq_trackTurn(track);
		if(turn > steps)
			steps = turn;
	}
	return steps * 10346u / seq_tempo;	//a 16th is 15 / tempo seconds, a block 64 / 44140
}
//------------------------------------------------------------------------------
uint8_t seq_firstNote(uint8_t track)
{
	uint8_t step = 0;
	for(uint8_t bar=0;bar<NUM_BARS;bar++)
	{
		const uint16_t hits = seq_patternSet.seq_mainSteps[bar][seq_activePattern][track];
		if(hits)
		{
			step = (uint8_t)(16u*bar + (uint8_t)__builtin_ctz(hits));
			break;
		}
	}
	return seq_patternSet.seq_subStepPattern[seq_activePattern][track][step].note;
}
//------------------------------------------------------------------------------
/** LICHOMAT v0.5: a record's own p-locks, applied by vsched.c at the record's sample (S8) */
void seq_applyPlocks(uint8_t track, uint8_t p1Nr, uint8_t p1Val, uint8_t p2Nr, uint8_t p2Val)
{
	if(track >= NUM_TRACKS) return;
	//LICHOMAT v0.13: no p-lock, and none to take back
	if((p1Nr == NO_AUTOMATION) && (p2Nr == NO_AUTOMATION) && (seq_automationNodes[track][0].destination == NO_AUTOMATION)
			&& (seq_automationNodes[track][1].destination == NO_AUTOMATION))
		return;
	const Step plocks = { .param1Nr = p1Nr, .param1Val = p1Val, .param2Nr = p2Nr, .param2Val = p2Val };
	seq_parseAutomationNodes(track, &plocks);
}
//------------------------------------------------------------------------------
/** LICHOMAT v0.5: 1 while seq_tick() runs; vsched_post() takes records only then (S17) */
uint8_t seq_isInTick(void)
{
	return seq_inTick;
}
//------------------------------------------------------------------------------
/** LICHOMAT v0.5: trg (PAR_TRIG_TIMING, S18): 1 is blk, v0.4's path; any other value smp */
static uint8_t seq_blockTiming(void)
{
	return activeParameters[PAR_TRIG_TIMING] == 1;
}
//------------------------------------------------------------------------------
void seq_triggerVoice(uint8_t voiceNr, uint8_t vol, uint8_t note)
{
	uint8_t midiNote; // which midi note to send

	if(voiceNr > 6) return;


	//the p-locks and the MIDI velocity of the track's current step; none before the
	//first step (fw 1.7 read step -1 there)
	const uint8_t step = seq_stepCopy[voiceNr];
	const Step *stepData = (step < NUM_STEPS) ? &seq_patternSet.seq_subStepPattern[seq_activePattern][voiceNr][step] : NULL;
	//LICHOMAT v0.5: in smp the p-locks go with the voice's record (S10)
	const uint8_t blk = seq_blockTiming();
	if(stepData && blk)
		seq_parseAutomationNodes(voiceNr, stepData);

	//turn the trigger off before sending the next one
	/*
	if(voiceNr>=5)
	{
		//hihat channels choke each other
		trigger_triggerVoice(5, TRIGGER_OFF);
		trigger_triggerVoice(6, TRIGGER_OFF);
	} else {
		trigger_triggerVoice(voiceNr, TRIGGER_OFF);
	}
	*/

	// if a note is on for that channel send note-off first
	voiceControl_noteOff(voiceNr);

	//Trigger internal synth voice; LICHOMAT v0.5: in smp an untimed record, at offset 0 of the
	//next block as in v0.4 (S10), and the LED at once
	if(blk)
		voiceControl_noteOn(voiceNr, note, vol);
	else
	{
		vsched_rec_t r = { .time = 0, .track = voiceNr, .note = note, .vel = vol, .flags = VS_SRC_ONESHOT };
		if(stepData)
		{
			r.flags |= VS_PLOCKS;
			r.p1Nr = stepData->param1Nr;
			r.p1Val = stepData->param1Val;
			r.p2Nr = stepData->param2Nr;
			r.p2Val = stepData->param2Val;
		}
		voiceControl_noteOnEvent(voiceNr);
		vsched_post(&r);
	}

	// the note that is played will be whatever is received unless we have a note override set
	// A note override is any non-zero value for this parameter
	//if(midi_NoteOverride[voiceNr] == 0)
	if(activeParameters[PAR_MIDI_NOTE1 + voiceNr] == 0)
		midiNote = note;
	else
		//midiNote = midi_NoteOverride[voiceNr];
		midiNote = activeParameters[PAR_MIDI_NOTE1 + voiceNr];

	//send the new note to midi/usb out: the only Note On (D4), with the current step's volume
	//as in fw 1.7 (N18.3), or the voice's velocity before the first step
	seq_sendVoiceNoteOn(voiceNr, midiNote, stepData ? (stepData->volume&STEP_VOLUME_MASK) : vol);
	//the core does not schedule this note: its Note Off one pulse later, as a core event's
	seq_sendVoiceNoteOffLater(voiceNr);
}
//------------------------------------------------------------------------------
//has to be called AFTER the last pattern switch is finished, so the playing pattern is properly put into the temp buffer
#if 0
static void seq_CheckIfNextPatternNeedsBankSwitch()
{
	if(seq_songPositionPointer+1 < MAX_SONG_LENGTH)
	{
		//determine next bank to load
		const uint8_t nextPattern = seq_activeSong[seq_songPositionPointer+1];
		if(nextPattern==SONG_END || nextPattern == SONG_LOOP) return;
		const uint8_t nextBank = nextPattern/16;

		/*
		const uint8_t lowestPatternInMemory = menu_activePatternBank * 16;
		const uint8_t highestPatternInMemory = lowestPatternInMemory + 15;

		if( (nextPattern > lowestPatternInMemory) && (nextPattern  < highestPatternInMemory) )
		*/
		menu_activePatternBank = nextBank ;
	}
}
#endif
//------------------------------------------------------------------------------
static uint8_t seq_determineNextPattern(uint8_t autoIncrement)
{

	/*
	  extern uint8_t seq_songData[MAX_SONG_LENGTH];
	  extern uint8_t seq_songPositionPointer;
	 */
	if(seq_songModeEnabled)
	{
		if(autoIncrement)
		{
			seq_songPositionPointer++;
			//TODO: this will loop when all 64 pattern slots are used... maybe a stop would be better?
			if(seq_songPositionPointer == MAX_SONG_LENGTH) seq_songPositionPointer = 0;
			return seq_activeSong[seq_songPositionPointer];
		}
		else
		{
			uint8_t pos = seq_songPositionPointer +1;
			if(pos == MAX_SONG_LENGTH) pos = 0;
			return seq_activeSong[pos];
		}
	}
	else
		return seq_activePattern;

	/*
	const PatternSetting * const p=&seq_patternSet.seq_patternSettings[seq_activePattern];
	if(seq_barCounter % (p->changeBar+1) == 0)
		return p->nextPattern;
	else
		*/

}

void seq_setPendingPatternActive()
{
	if((seq_activePattern != seq_pendingPattern) || seq_loadPendigFlag)
	{
		// if this setting is active and the user has manually changed patterns,
		// reset the bar counter. uncommenting the below will cause it to only reset
		// when a manual pattern change is invoked. to me the whole auto pattern change modulo stuff
		// above is a bit broken.

		/*
		if( seq_resetBarOnPatternChange)
			seq_barCounter=0;
			*/

		// TODO we need to also reset barCounter to 0 when the end of a repetition set of a pattern plays
		// EVEN IF the pattern is set to play itself again, this will facilitate having the bits that play
		// certain steps only on certain intervals of bar counter

		seq_loadPendigFlag = 0;

		/*//background loading removed
		//first check if 2 new pattern is available
		if(seq_newPatternAvailable)
		{
			seq_newPatternAvailable = 0;
			seq_activateTmpPattern();
		}
		*/
		//copy current backup to current slot (discarding unsaved changes)
		seq_copyBackupBufferToPattern(seq_activePattern);
		seq_forgetRhythm(seq_activePattern);	//LICHOMAT v0.11
		//LICHOMAT v0.8 (spec §11): the tracks last generated into it are its saved state again: no mask
		for(uint8_t t = 0; t < NUM_TRACKS; t++)
			if(seq_genPattern[t] == seq_activePattern)
				seq_genOwn[t] = 0;
		//copy pending pattern to backup buffer
		seq_copyPatternToBackupBuffer(seq_pendingPattern);

		if(seq_activePattern != seq_pendingPattern)
		{	//LICHOMAT v0.14: as at START, the one that comes plays as it is written; what was silent of the last is not heard
			for(uint8_t t = 0; t < NUM_TRACKS; t++)
				seq_mix.ofs[t] &= (uint8_t)~seq_mix.silent;
			seq_mix.silent = 0;
			seq_mix.fresh = 1;
		}
		seq_activePattern = seq_pendingPattern;
		//LICHOMAT v0.8 (spec §11): also a reload, the same number, stops the generator's write-back and und
		seq_patternChanges++;

		activeParameters[PAR_SHUFFLE] = seq_patternSet.shuffle[seq_activePattern];
		seq_setShuffle(activeParameters[PAR_SHUFFLE]/127.f);

		//A new pattern is activated here -> Load corresponding drumkit
		if(activeParameters[PAR_PATTERN_MODE] == SKIP_NEXT_KIT_AUTOLOAD)
		{
			activeParameters[PAR_PATTERN_MODE] = 1;
		}
		else if(activeParameters[PAR_PATTERN_MODE] == 1)
		{
			//turn FX off to save cycles
			fxBus.fxType = FX_OFF;
			preset_loadDrumsetRam(seq_patternSet.kitNr[seq_activePattern], 0, 1);
			menu_selectedPresetNr[SAVE_TYPE_KIT] = seq_patternSet.kitNr[seq_activePattern];
			menu_loadedPresetNr[CURRENT_KIT] = seq_patternSet.kitNr[seq_activePattern];
			preset_touchTimer(PRESET_KIT_TIMER);
		}

		//use shuffle value from pattern
		//activeParameters[PAR_SHUFFLE] = seq_patternSet.shuffle[seq_activePattern];
		//seq_setShuffle(activeParameters[PAR_SHUFFLE]/127.f);

		//send the ack message to tell the front that a new pattern starts playing
		/*
		uart_sendFrontpanelByte(FRONT_SEQ_CC);
		uart_sendFrontpanelByte(FRONT_SEQ_CHANGE_PAT);
		uart_sendFrontpanelByte(seq_activePattern);
		*/

		//if(frontParser_midiMsg.data2 > 7) return;
		//ack message that the sequencer changed to the requested pattern

		//stop blinking pattern led
		led_setBlinkLed((uint8_t)(led_idx2StepLed(seq_activePattern)),0);
		//clear last pattern led



		menu_playedPattern = seq_activePattern;

		/*
		//step display follows pattern changes
		//if(parameter_values[PAR_FOLLOW] & FOLLOW_PATTERN ) {
		//Playing pattern is always the shown pattern. Makes more sense!
		if(1) {

			//update for song screen to follow patterns
			menu_songMenuPosition = seq_songPositionPointer;

			if( menu_activePage < PATTERN_LOAD_PAGE || menu_activePage > SONG_MODE_PAGE)
			{

				menu_setShownPattern(seq_activePattern);
				led_clearSequencerLeds();
				//query current sequencer step states and light up the corresponding leds
				const uint8_t trackNr = menu_getActiveVoice(); //max 6 => 0x6 = 0b110
				//uint8_t patternNr = menu_getViewedPattern(); //max 7 => 0x07 = 0b111
				//uint8_t value = (uint8_t)((trackNr<<4) | (patternNr&0x7));


				//frontPanel_sendData(LED_CC,LED_QUERY_SEQ_TRACK,value); muss gemacht werden
				//frontParser_updateTrackLeds(trackNr, patternNr);
				led_updateSeqLeds();
				activeParameters[PAR_TRACK_LENGTH] = seq_getTrackLength(trackNr);
				//parameter_values[PAR_TRACK_ROTATION] = seq_getTrackRotation(trackNr);

				//frontPanel_sendData(SEQ_CC,SEQ_REQUEST_PATTERN_PARAMS,frontParser_midiMsg.data2); muss auch gem,acht werdne!
				//parameter_values[PAR_PATTERN_BEAT] = seq_patternSet.seq_patternSettings[frontParser_shownPattern].changeBar;
				//parameter_values[PAR_STEP_SLIDE] = seq_patternSet.seq_patternSettings[frontParser_shownPattern].nextPattern;
				menu_repaint();


			} else {
				//LICHOMAT v0.14: the steps are edited in the pattern shown. After a pattern was saved to another
				//slot, the values of its steps went to the one it was saved from
				menu_setShownPattern(seq_activePattern);


			}
		}




		//if( (buttonHandler_getMode() == SELECT_MODE_PERF) || (buttonHandler_getMode() == SELECT_MODE_PAT_GEN) )
		if( (buttonHandler_getMode() == SELECT_MODE_PATTERN))
		{
			//only show pattern changes when in select pattern  mode

			led_clearSequencerLeds();
			//led_clearSelectLeds();
			led_clearAllBlinkLeds();
			// re init the LEDs showing active/viewed pattern
			led_initPatternSelectLeds();
			//led_setValue(1,LED_PART_SELECT1+frontParser_midiMsg.data2);
			menu_repaint();

		}
		else if(( (buttonHandler_getMode() == SELECT_MODE_SONG)))
		{
			//update song mode screen
			menu_repaintAll();
		}
		*/


		// send a pattern change message to midi/usb out
		seq_sendProgChg(seq_activePattern);


		// all notes off here since we are switching patterns
		voiceControl_noteOff(0xFF);

		//song mode - check for preload pattern bank
		/*
		if(seq_songModeEnabled)
		{
			seq_CheckIfNextPatternNeedsBankSwitch();
		}
		*/

	}
	else if(activeParameters[PAR_PATTERN_MODE] == SKIP_NEXT_KIT_AUTOLOAD)
	{
		activeParameters[PAR_PATTERN_MODE] = 1;
	}
	//moved song list display here to prevent skipping list on same consecutive patterns
	if(1) {

				//update for song screen to follow patterns. Before entry 0 (0xff after a
				//rewind or song mode on) the cursor goes to entry 0, where the first pattern
				//end moves the pointer; the song page writes at the cursor (fw 1.7 wrote
				//song[255], E4.6)
				menu_songMenuPosition = (seq_songPositionPointer < MAX_SONG_LENGTH) ? seq_songPositionPointer : 0;

				if( menu_activePage < PATTERN_LOAD_PAGE || menu_activePage > SONG_MODE_PAGE)
				{

					menu_setShownPattern(seq_activePattern);
					led_clearSequencerLeds();
					//query current sequencer step states and light up the corresponding leds
					const uint8_t trackNr = menu_getActiveVoice(); //max 6 => 0x6 = 0b110
					//uint8_t patternNr = menu_getViewedPattern(); //max 7 => 0x07 = 0b111
					//uint8_t value = (uint8_t)((trackNr<<4) | (patternNr&0x7));


					//frontPanel_sendData(LED_CC,LED_QUERY_SEQ_TRACK,value); muss gemacht werden
					//frontParser_updateTrackLeds(trackNr, patternNr);
					led_updateSeqLeds();
					activeParameters[PAR_TRACK_LENGTH] = seq_getTrackLength(trackNr);
					//parameter_values[PAR_TRACK_ROTATION] = seq_getTrackRotation(trackNr);

					//frontPanel_sendData(SEQ_CC,SEQ_REQUEST_PATTERN_PARAMS,frontParser_midiMsg.data2); muss auch gem,acht werdne!
					//parameter_values[PAR_PATTERN_BEAT] = seq_patternSet.seq_patternSettings[frontParser_shownPattern].changeBar;
					//parameter_values[PAR_STEP_SLIDE] = seq_patternSet.seq_patternSettings[frontParser_shownPattern].nextPattern;
					menu_repaint();


				} else {
					//LICHOMAT v0.14: the steps are edited in the pattern shown. After a pattern was saved to another
					//slot, the values of its steps went to the one it was saved from
					menu_setShownPattern(seq_activePattern);


				}
			}




			//if( (buttonHandler_getMode() == SELECT_MODE_PERF) || (buttonHandler_getMode() == SELECT_MODE_PAT_GEN) )
			if( (buttonHandler_getMode() == SELECT_MODE_PATTERN))
			{
				//only show pattern changes when in select pattern  mode

				led_clearSequencerLeds();
				//led_clearSelectLeds();
				led_clearAllBlinkLeds();
				// re init the LEDs showing active/viewed pattern
				led_initPatternSelectLeds();
				//led_setValue(1,LED_PART_SELECT1+frontParser_midiMsg.data2);
				menu_repaint();

			}
			else if(( (buttonHandler_getMode() == SELECT_MODE_SONG)))
			{
				//update song mode screen
				menu_repaintAll();
			}

}
//------------------------------------------------------------------------------
uint8_t seq_getExtSync()
{
	return seq_isSyncExternal;
}
//------------------------------------------------------------------------------
void seq_setExtSync(uint8_t isExt)
{
	//the interrupt handlers and the MIDI parser gate with the new mode at once;
	//the core switches at the next seq_tick()
	seq_isSyncExternal = isExt;
	seq_postSyncMode(isExt);
}
//------------------------------------------------------------------------------
void seq_armAutomationStep(uint8_t stepNr, uint8_t track,uint8_t isArmed)
{
	//a step or track out of range disarms: seq_recordAutomation() writes the armed
	//step, and fw 1.7 armed steps up to 127 from SHIFT + a select button (E4.6)
	if(isArmed && (stepNr < NUM_STEPS) && (track < NUM_TRACKS)) {
		seq_armedArmedAutomationStep 	= stepNr;
		seq_armedArmedAutomationTrack 	= track;
	} else {
		seq_armedArmedAutomationStep 	= -1;
		seq_armedArmedAutomationTrack 	= -1;
	}
}

//------------------------------------------------------------------------------
void seq_setQuantisation(uint8_t value)
{
	seq_quantisation = value;
}
//------------------------------------------------------------------------------
void seq_toggleStep(uint8_t voice, uint8_t stepNr, uint8_t patternNr)
{
	if((seq_patternSet.seq_subStepPattern[patternNr][voice][stepNr].volume&STEP_ACTIVE_MASK)==0)
	{
		seq_patternSet.seq_subStepPattern[patternNr][voice][stepNr].volume |= STEP_ACTIVE_MASK;
	} else {
		seq_patternSet.seq_subStepPattern[patternNr][voice][stepNr].volume &= ~STEP_ACTIVE_MASK;
	}
}
//------------------------------------------------------------------------------
void seq_toggleMainStep(uint8_t voice, uint8_t stepNr, uint8_t patternNr)
{
	const uint8_t bar 	= stepNr / 16;
	const uint8_t shift = stepNr - bar*16;
	seq_patternSet.seq_mainSteps[bar][patternNr][voice] ^= (1<<shift);
}
//------------------------------------------------------------------------------
void seq_setMainStep(uint8_t patternNr, uint8_t voice, uint8_t stepNr, uint8_t onOff)
{
	const uint8_t bar 	= stepNr / 16;
	const uint8_t shift = stepNr - bar*16;

	if(onOff)
	{
		seq_patternSet.seq_mainSteps[bar][patternNr][voice] |= (1<<shift);
	}
	else
	{
		seq_patternSet.seq_mainSteps[bar][patternNr][voice] &= ~(1<<shift);
	}
}
//------------------------------------------------------------------------------
// this appears unused
//void seq_setStep(uint8_t voice, uint8_t stepNr, uint8_t onOff)
//{
//	if(onOff)
//	{
//		seq_patternSet.seq_subStepPattern[seq_activePattern][voice][stepNr].volume |= STEP_ACTIVE_MASK;
//	}
//	else
//	{
//		seq_patternSet.seq_subStepPattern[seq_activePattern][voice][stepNr].volume &= ~STEP_ACTIVE_MASK;
//	}
//}
//------------------------------------------------------------------------------
uint8_t seq_isRunning() {
	return seq_running;
}
//------------------------------------------------------------------------------
void seq_resetPosition()
{
	//back to the start at the next seq_tick(); the core reports it with the REWIND
	//transport, and seq_cbTransport() does the fw 1.7 side effects
	seq_postTransport(SEQ_MB_REWIND);
}
//------------------------------------------------------------------------------
void seq_setRunning(uint8_t isRunning)
{
	//N7: seq_isRunning() follows the request at once, armed counts as running.
	//The core starts or stops at the next seq_tick(); the side effects (MIDI Start
	//and Stop, clock out reset, save timers) are in seq_cbTransport().
	seq_running = isRunning ? 1 : 0;
	seq_postTransport(isRunning ? SEQ_MB_START : SEQ_MB_STOP);
}
//------------------------------------------------------------------------------
void seq_setSongModeEnabled(uint8_t onOff)
{
	seq_songModeEnabled = onOff;
	if(onOff)
	{
		seq_songPositionPointer = -1; //because nextStep() will first increase it
	}
}
//------------------------------------------------------------------------------
void seq_addPatternToSong(uint8_t patternNr)
{
	seq_activeSong[menu_songMenuPosition] = patternNr;
	if(menu_songMenuPosition < (MAX_SONG_LENGTH-1))
	{
		menu_songMenuPosition++;
	}
}
//------------------------------------------------------------------------------
void seq_deleteRow()
{
	 //seq_songData[NUM_KIT_SLOTS][MAX_SONG_LENGTH];
	for(int i=menu_songMenuPosition; i < MAX_SONG_LENGTH-1 ;i++)
	{
		seq_activeSong[i] = seq_activeSong[i+1];
	}

}
//------------------------------------------------------------------------------
void seq_insertRow()
{
	//for(int i=menu_songMenuPosition; i < MAX_SONG_LENGTH-1 ;i++)
	for(int i=MAX_SONG_LENGTH-1; i > menu_songMenuPosition ;i--)
	{
		seq_activeSong[i] = seq_activeSong[i-1];
	}
}
//------------------------------------------------------------------------------
static uint8_t seq_intIsStepActive(uint8_t voice, uint8_t stepNr, uint8_t patternNr)
{
	//return ((seq_patternSet.seq_subStepPattern[patternNr][voice][stepNr].volume & STEP_ACTIVE_MASK) > 0);

	//TODO since we don't have substeps anymore, we can probably ditch the whole active flag/mask thing
	return 1;
}
// above will be inlined, below is for ext linkage
uint8_t seq_isStepActive(uint8_t voice, uint8_t stepNr, uint8_t patternNr)
{
	return seq_intIsStepActive(voice,stepNr,patternNr);
}

//------------------------------------------------------------------------------
static uint8_t seq_intIsMainStepActive(uint8_t voice, uint8_t mainStepNr, uint8_t pattern)
{
	const uint8_t bar = mainStepNr / 16;
	const uint8_t shift = mainStepNr - bar*16;
	return (seq_patternSet.seq_mainSteps[bar][pattern][voice] & (1<<shift)) > 0;
}
// above is inlined below for ext linkage
uint8_t seq_isMainStepActive(uint8_t voice, uint8_t mainStepNr, uint8_t pattern)
{
	return seq_intIsMainStepActive(voice, mainStepNr, pattern);
}

//------------------------------------------------------------------------------
void seq_setMute(uint8_t trackNr, uint8_t isMuted)
{
	if(trackNr==7)
	{
		//unmute all
		seq_mutedTracks = 0;
	} else {
		//mute/unmute tracks
		//LICHOMAT v0.3: masked, so that a mute scene applied by seq_tick() in between is not lost
		const uint32_t primask = seq_mailboxLock();
		if(isMuted) {
			//mute track
			seq_mutedTracks |= (1<<trackNr);
		} else {
			//unmute track
			seq_mutedTracks &= ~(1<<trackNr);
		}
		seq_mailboxUnlock(primask);
		// turn off the midi note that may be playing on that track
		// (fw 1.7 passed the MIDI channel here, which turned off another voice)
		if(isMuted)
			voiceControl_noteOff(trackNr);
	}
};
//------------------------------------------------------------------------------
uint8_t seq_isTrackMuted(uint8_t trackNr)
{
	if(seq_mutedTracks & (1<<trackNr) )
	{
		return 1;
	}
	return 0;
}
//------------------------------------------------------------------------------
// LICHOMAT v0.3: mute scenes (plan D17-D20). The panel stores and recalls; the sequencer applies
// a recall at its master boundary and counts the applied scenes for the panel's LEDs
uint8_t seq_muteScenes[MUTE_SCENES];
static uint8_t seq_sceneWanted;			/**< bit 7: a recall waits; bits 0..6: its mutes */
static uint8_t seq_sceneQuant;			/**< 0: at the bar, 1: at the step (PAR_SCENE_QUANT) */
static volatile uint8_t seq_sceneSerial;	/**< counts the applied scenes */
static volatile uint8_t seq_sceneMutes;		/**< the mutes of the latest */

static void seq_applyMutes(uint8_t mutes);

/** no scenes (a new or loaded project); a waiting recall is dropped and counts as applied with
 * the mutes as they are, so that the panel stops its LED */
void seq_clearMuteScenes(void)
{
	memset(seq_muteScenes, 0, sizeof seq_muteScenes);
	const uint32_t primask = seq_mailboxLock();
	if(seq_sceneWanted & MUTE_SCENE_STORED)
	{
		seq_sceneWanted = 0;
		seq_applyMutes(seq_mutedTracks);
	}
	seq_mailboxUnlock(primask);
}

void seq_storeMuteScene(uint8_t scene)
{
	if(scene >= MUTE_SCENES) return;
	seq_muteScenes[scene] = (uint8_t)(MUTE_SCENE_STORED | (seq_mutedTracks & MUTE_SCENE_TRACKS));
}

/** the mutes in one store, the notes of newly muted tracks off (as seq_setMute()) */
static void seq_applyMutes(uint8_t mutes)
{
	const uint8_t newly = (uint8_t)(mutes & ~seq_mutedTracks);
	seq_mutedTracks = mutes;
	for(uint8_t t = 0; t < NUM_TRACKS; t++)
		if(newly & (1u << t))
			voiceControl_noteOff(t);
	seq_sceneMutes = mutes;
	seq_sceneSerial = (uint8_t)(seq_sceneSerial + 1u);
}

uint8_t seq_recallMuteSceneAt(uint8_t scene, uint8_t running)
{
	if((scene >= MUTE_SCENES) || !(seq_muteScenes[scene] & MUTE_SCENE_STORED)) return 0;
	const uint8_t mutes = (uint8_t)(seq_muteScenes[scene] & MUTE_SCENE_TRACKS);
	if(running)
		seq_sceneWanted = (uint8_t)(MUTE_SCENE_STORED | mutes);
	else
	{
		seq_sceneWanted = 0;
		seq_applyMutes(mutes);
	}
	return 1;
}

uint8_t seq_recallMuteScene(uint8_t scene)
{
	return seq_recallMuteSceneAt(scene, seq_isRunning());
}

/** at each master boundary (seq_cbStepBoundary()) with seqc_barStep() */
void seq_muteSceneBoundary(uint8_t barStep)
{
	if(!(seq_sceneWanted & MUTE_SCENE_STORED)) return;
	if(!seq_sceneQuant && (barStep % 16u) != 0) return;
	const uint8_t mutes = (uint8_t)(seq_sceneWanted & MUTE_SCENE_TRACKS);
	seq_sceneWanted = 0;
	seq_applyMutes(mutes);
}

/** the count of applied scenes and, in mutes, the latest's mutes; the panel compares counts */
uint8_t seq_appliedMuteScene(uint8_t *mutes)
{
	const uint8_t serial = seq_sceneSerial;
	*mutes = seq_sceneMutes;
	return serial;
}

void seq_setMuteSceneQuant(uint8_t step)
{
	seq_sceneQuant = step ? 1 : 0;
}
//------------------------------------------------------------------------------
// given a pattern and a track:
// this sends the main step info (which main steps are on/off) in addition
// to the length of the track
/*
void seq_sendMainStepInfoToFront(uint16_t stepNr)
{
	//the absolute number of patterns
	const uint8_t currentPattern	= stepNr / 7;
	const uint8_t currentTrack  	= stepNr - currentPattern*7;

	uint16_t dataToSend = seq_patternSet.seq_mainSteps[currentPattern][currentTrack];

	uart_sendFrontpanelSysExByte(  dataToSend	  & 0x7f); //1st 7 bit
	uart_sendFrontpanelSysExByte( (dataToSend>>7) & 0x7f); //2nd 7 bit
	uart_sendFrontpanelSysExByte( (dataToSend>>14)& 0x7f); //last 2 bit

	// send the track length
	uart_sendFrontpanelSysExByte( seq_patternSet.seq_patternLengthRotate[currentPattern][currentTrack].length);

}
*/
//--------------------------------------------------------------------
/** this one is more complicated than the 14 bit upper/lower nibble when transmitting the requested step number via SysEx.
 * because we have to transmit seven 8-bit values that make up the StepStruct we have to pack the data clever into the 7-bit
 * SysEx packets.
 *
 * first we send the lower 7-bit of all 7 values
 * then we transmit an additional 7-bit value containing all the MSBs from the previous seven values.
 *
 * 1st - (value1 & 0x7f)
 * 2nd - (value2 & 0x7f)
 * 3rd - (value3 & 0x7f)
 * 4th - (value4 & 0x7f)
 * 5th - (value5 & 0x7f)
 * 6th - (value6 & 0x7f)
 * 7th - (value7 & 0x7f)
 *
 * 8th - (0 MSB7 MSB6 MSB5 MSB4 MSB3 MSB2 MSB1)
 */
void seq_sendStepInfoToFront(uint16_t stepNr)
{

	//decode the step number
	//the step number is between 0 and NUMBER_STEPS*NUM_TRACKS*NUM_PATTERN = 64*7*8 = 7168 steps
	// stepNr / 64 = absolute number of patterns (each track has 8 patterns * 7 tracks)
	// numPatterns / 8 = the current track

	//the absolute number of patterns
	const uint8_t absPat 			= stepNr/NUM_STEPS;
	const uint8_t currentTrack 		= absPat / 8;
	const uint8_t currentPattern 	= absPat - currentTrack*8;
	const uint8_t currentStep		= stepNr - absPat*NUM_STEPS;

	//encode the data and send it back
	Step *dataToSend = &seq_patternSet.seq_subStepPattern[currentPattern][currentTrack][currentStep];

	uart_sendFrontpanelSysExByte(dataToSend->volume	& 0x7f);
	uart_sendFrontpanelSysExByte(dataToSend->prob	& 0x7f);
	uart_sendFrontpanelSysExByte(dataToSend->note	& 0x7f);

	uart_sendFrontpanelSysExByte(dataToSend->param1Nr	& 0x7f);
	uart_sendFrontpanelSysExByte(dataToSend->param1Val	& 0x7f);

	uart_sendFrontpanelSysExByte(dataToSend->param2Nr	& 0x7f);
	uart_sendFrontpanelSysExByte(dataToSend->param2Val	& 0x7f);

	//now the MSBs from all 7 values
	uart_sendFrontpanelSysExByte( 	(((dataToSend->volume 	& 0x80)>>7) |
									((dataToSend->prob	 	& 0x80)>>6) |
									((dataToSend->note	 	& 0x80)>>5) |
									((dataToSend->param1Nr	& 0x80)>>4) |
									((dataToSend->param1Val	& 0x80)>>3) |
									((dataToSend->param2Nr	& 0x80)>>2) |
									((dataToSend->param2Val	& 0x80)>>1))&0x7f
									);
}
//-------------------------------------------------------------------------------
void seq_setRoll(uint8_t voice, uint8_t onOff)
{
	if(voice >= 7) return;

	if(onOff) {
		seq_rollState |= (1<<voice);
		//if seq is stopped, always use oneshot mode
		if((seq_rollRate == 0xff) || (seq_isRunning() == 0) ) {
			//trigger one shot and record it, in seq_tick() (seq_applyMailbox())
			seq_postOneShotRoll(voice);
		}
	} else {
		seq_rollState &= ~(1<<voice);
	}
};
//--------------------------------------------------------------------------------
//LICHOMAT v0.3: the performance page's roll rates in the order of rollRateNames (MenuText.h),
//as seq_core's SEQC_ROLL(span in track steps, hits); 0xFF is the one-shot roll (plan D21, D22)
static const uint8_t seq_rollRates[] = {
	0xFF,			// One
	SEQC_ROLL(16, 1),	// 1/1
	SEQC_ROLL(8, 1),	// 1/2
	SEQC_ROLL(16, 3),	// 1/3: half-note triplets
	SEQC_ROLL(4, 1),	// 1/4
	SEQC_ROLL(8, 3),	// 1/6: quarter triplets
	SEQC_ROLL(2, 1),	// 1/8
	SEQC_ROLL(4, 3),	// 1/12: eighth triplets
	SEQC_ROLL(1, 1),	// 1/16
	SEQC_ROLL(2, 3),	// 1/24: sixteenth triplets
	SEQC_ROLL(1, 2),	// 1/32
};
void seq_setRollRate(uint8_t rate)
{
	seq_rollRate = (rate < sizeof seq_rollRates) ? seq_rollRates[rate] : SEQC_ROLL(1, 1);
}
//------------------------------------------------------------------------------
/** LICHOMAT v0.3: fill mode for the trig conditions FILL and !FILL, while step 8 is held in the
 * performance mode (plan D16); posted, so the next seq_tick() applies it, for the steps
 * generated from then on */
void seq_setFill(uint8_t on)
{
	const uint32_t primask = seq_mailboxLock();
	seq_mailbox.fill = on ? 1 : 0;
	seq_mailbox.fillValid = 1;
	seq_mailboxPosted = 1;
	seq_mailboxUnlock(primask);
}
//------------------------------------------------------------------------------
//------------------------------------------------------------------------
/** quantize a step to the seq_quantisation value*/
/*
#define QUANT(x) (NUM_STEPS/x)
static int8_t seq_quantize(int8_t step)
{
	uint8_t quantisationMultiplier=1;
	switch(seq_quantisation)
	{
	case QUANT_8:
		quantisationMultiplier = QUANT(8);
		break;

	case QUANT_16:
		quantisationMultiplier = QUANT(16);
		break;

	case QUANT_32:
		quantisationMultiplier = QUANT(32);
		break;

	case QUANT_64:
		quantisationMultiplier = QUANT(64);
		break;

	case NO_QUANTISATION:
	default:
		return step;
		break;
	}

	//now calc the quantisation
	float frac = step/(float)quantisationMultiplier;
	int8_t itg = (int8_t)frac;
	frac = frac - itg;

	if(frac>=0.5f)
	{
		return ((itg + 1)*quantisationMultiplier)&0x7f;
	}
	return itg*quantisationMultiplier;
}
*/

//------------------------------------------------------------------------
uint8_t seq_isAutomationStepArmed()
{
	if(seq_armedArmedAutomationStep	!= -1) return 1;
	return 0;
}
//------------------------------------------------------------------------
void seq_recordAutomation(uint8_t voice, uint8_t dest, uint8_t value)
{
	//one read of the copy: a seq_tick() between two reads could make it 255
	const uint8_t step = (voice < NUM_TRACKS) ? seq_stepCopy[voice] : SEQC_NO_STEP;
	if(seq_recordActive && (step < NUM_STEPS))
	{

		//only record to active steps
		/*

		if( seq_intIsMainStepActive(voice,quantizedStep/8,seq_activePattern) &&
				seq_intIsStepActive(voice,quantizedStep,seq_activePattern))
			*/
		if( seq_intIsMainStepActive(voice,step,seq_activePattern) )
		{
      if(seq_activeAutomTrack == 0) {
        seq_patternSet.seq_subStepPattern[seq_activePattern][voice][step].param1Nr = dest;
        seq_patternSet.seq_subStepPattern[seq_activePattern][voice][step].param1Val = value;
      } else {
        seq_patternSet.seq_subStepPattern[seq_activePattern][voice][step].param2Nr = dest;
        seq_patternSet.seq_subStepPattern[seq_activePattern][voice][step].param2Val = value;
      }
      
      // seq_patternSet.seq_subStepPattern[seq_activePattern][voice][step].paramNr[seq_activeAutomTrack] = dest;
      // seq_patternSet.seq_subStepPattern[seq_activePattern][voice][step].paramVal[seq_activeAutomTrack] = value;
      
		}
	}

	if( (seq_armedArmedAutomationStep	!= -1) && (seq_armedArmedAutomationTrack != -1) )
	{
		//step button is held down
		//-> set step automation parameters
		if(seq_activeAutomTrack == 0) {
			seq_patternSet.seq_subStepPattern[seq_activePattern]
			                                  [seq_armedArmedAutomationTrack]
			                                   [seq_armedArmedAutomationStep].param1Nr = dest;
			seq_patternSet.seq_subStepPattern[seq_activePattern]
			                                  [seq_armedArmedAutomationTrack]
			                                   [seq_armedArmedAutomationStep].param1Val = value;
		} else {
			seq_patternSet.seq_subStepPattern[seq_activePattern]
			                                  [seq_armedArmedAutomationTrack]
			                                   [seq_armedArmedAutomationStep].param2Nr = dest;
			seq_patternSet.seq_subStepPattern[seq_activePattern]
			                                  [seq_armedArmedAutomationTrack]
			                                   [seq_armedArmedAutomationStep].param2Val = value;
		}
	}
}

PatternSet* get_seq_patternSet_p(void)
{
  return &seq_patternSet;
}

//------------------------------------------------------------------------
/** LICHOMAT v0.6: a MIDI note's arrival time from its 32-bit DWT stamp (vsched_stampTime()),
 * on the core's 64-bit time base: the stamp within 2^31 cycles (9.9 s) of the core's time */
seqc_time_t seq_noteTime(uint32_t stamp)
{
	const seqc_time_t now = seqc_itemTime();
	return now + (seqc_time_t)(int64_t)(int32_t)(stamp - (uint32_t)now);
}
//------------------------------------------------------------------------
/** LICHOMAT v0.6 (spec v0.6 7.1, 7.2): record a note played at time t on the nearer of its
 * track's current and next step (seqc_recordPlace()); a note for the next step sets that
 * step's skip-once marker (D6). With rqn off (PAR_REC_QUANT not 1) the step also takes the
 * played offset as its microtiming, its flam, p-locks and other bits kept (M19, M22).
 * seq_tick() context, as both callers: the MIDI parser and the one-shot roll */
void seq_addNoteAt(uint8_t trackNr, uint8_t vel, uint8_t note, seqc_time_t t)
{
	//only record notes when seq is running and recording; LICHOMAT v0.6: and inside seq_tick()
	//only, where seqc_recordPlace() may read the core and the skip-once marker goes in at once
	if(!seq_inTick || !(seq_running && seq_recordActive) || (trackNr >= NUM_TRACKS))
		return;

	//nothing is recorded while stopped or before the first step (fw 1.7 wrote step 255)
	seqc_recPlace_t place;
	if(!seqc_recordPlace(trackNr, t, &place))
		return;

	//the sequencer must not play the next step again when it gets there (D6)
	if(place.ahead)
		seq_postSkipOnce(trackNr, place.step);

	seq_recordNoteAtStep(seq_activePattern, trackNr, place.step, vel, note);
	if(activeParameters[PAR_REC_QUANT] != 1)
	{
		StepTiming *st = &seq_patternSet.seq_stepTiming[seq_activePattern][trackNr][place.step];
		stepFine_set(seq_patternSet.seq_stepFine[seq_activePattern][trackNr], place.step,
				stepMicro_split(place.micro, st));
	}
}
//------------------------------------------------------------------------
void seq_addNote(uint8_t trackNr,uint8_t vel, uint8_t note)
{
	//LICHOMAT v0.6: a note without a stamp (the one-shot roll) at the time seq_tick() applies
	//it: outside a callback, the core's time (spec v0.6 M21)
	seq_addNoteAt(trackNr, vel, note, seqc_itemTime());
}
//------------------------------------------------------------------------
void seq_recordNoteAtStep(uint8_t targetPattern, uint8_t trackNr, uint8_t step, uint8_t vel, uint8_t note)
{
	Step *stepPtr;
	if((targetPattern < NUM_PATTERN) && (trackNr < NUM_TRACKS) && (step < NUM_STEPS))
	{
		//set the current step in the requested track active
		stepPtr=&seq_patternSet.seq_subStepPattern[targetPattern][trackNr][step];
		stepPtr->note 		= note;				// note (was SEQ_DEFAULT_NOTE)
		stepPtr->volume		= vel;				// new velocity
		stepPtr->prob		= 100;				// 100% probability
		stepPtr->volume 	|= STEP_ACTIVE_MASK;

		//activate corresponding main step
		seq_setMainStep(targetPattern, trackNr, step,1);

		if( (frontParser_shownPattern == targetPattern) && ( frontParser_activeTrack == trackNr) && (menu_activeBar == (step/16)) )
		{

			if(menu_activePage != PERF_PAGE) //do not show active steps on perf. page
			{
				//limit to 16 steps
				uint8_t stepNr = (uint8_t)(step%16);
				uint8_t led = 0;
				switch(stepNr)
				{
					case 0:
						led = LED_STEP1;
						break;
					case 1:
						led = LED_STEP2;
						break;
					case 2:
						led = LED_STEP3;
						break;
					case 3:
						led = LED_STEP4;
						break;
					case 4:
						led = LED_STEP5;
						break;
					case 5:
						led = LED_STEP6;
						break;
					case 6:
						led = LED_STEP7;
						break;
					case 7:
						led = LED_STEP8;
						break;
					case 8:
						led = LED_STEP9;
						break;
					case 9:
						led = LED_STEP10;
						break;
					case 10:
						led = LED_STEP11;
						break;
					case 11:
						led = LED_STEP12;
						break;
					case 12:
						led = LED_STEP13;
						break;
					case 13:
						led = LED_STEP14;
						break;
					case 14:
						led = LED_STEP15;
						break;
					case 15:
						led = LED_STEP16;
						break;


				}
				led_setValue(1,led);
			}
		}
	}
}

//------------------------------------------------------------------------
// **RECORD erase a main step and all it's sub steps on the active pattern
// for the specified voice
/*
static void seq_eraseStepAndSubSteps(const uint8_t voice, const uint8_t mainStep)
{
	uint8_t i;
	// turn off the main step
	seq_setMainStep(seq_activePattern, voice, mainStep,0);

	// turn off all substeps
	for(i=(uint8_t)(mainStep*8);i<(uint8_t)((mainStep+1)*8);i++) {
		seq_resetNote(&seq_patternSet.seq_subStepPattern[seq_activePattern][voice][i]);
	}

	// first substep needs to be made active
	seq_patternSet.seq_subStepPattern[seq_activePattern][voice][(uint8_t)(mainStep*8)].volume |= STEP_ACTIVE_MASK;

	//if( (frontParser_shownPattern == seq_activePattern) && ( frontParser_activeTrack == voice) )
	//{
		// todo if the pattern is shown on the front, update the leds
		// 		figure out. Right now it clears the LED's after shift is released... which is fine for now.
	//}

}
*/

//------------------------------------------------------------------------
void seq_setRecordingMode(uint8_t active)
{
	seq_recordActive = active;
}

void seq_setErasingMode(uint8_t active)
{
	seq_eraseActive = active;
}

//------------------------------------------------------------------------------
// reset a step to it's default state
static void seq_resetNote(Step *step)
{
	step->note 		= SEQ_DEFAULT_NOTE;
	step->param1Nr 	= NO_AUTOMATION;
	step->param1Val = 0;
	step->param2Nr	= NO_AUTOMATION;
	step->param2Val	= 0;
	step->prob		= 100;
	step->volume	= 127; // clears active bit as well
}
//------------------------------------------------------------------------------
void seq_clearTrack(uint8_t trackNr, uint8_t pattern)
{
	int k;
	for(k=0;k<NUM_STEPS;k++)
	{
		seq_resetNote(&seq_patternSet.seq_subStepPattern[pattern][trackNr][k]);

		seq_patternSet.seq_stepTiming[pattern][trackNr][k].flam = 0;
		seq_patternSet.seq_stepTiming[pattern][trackNr][k].shift = 7;   // 7 = no shift

		//every 1st step in a substep pattern active
		if( (k%8) == 0)
			seq_patternSet.seq_subStepPattern[pattern][trackNr][k].volume |= STEP_ACTIVE_MASK ;
	}

	// all main steps off for this track
	for(uint8_t i=0;i<NUM_BARS;i++)	seq_patternSet.seq_mainSteps[i][pattern][trackNr] = 0;

	//**PATROT all pattern rotations off and all patterns set to length 16
	seq_patternSet.length[pattern][trackNr]=16;
	memset(&seq_patternSet.groove[pattern][trackNr], 0, sizeof(TrackGroove)); //LICHOMAT v0.2: the defaults
	memset(seq_patternSet.seq_stepFine[pattern][trackNr], 0, STEP_FINE_BYTES); //LICHOMAT v0.6: fine 0, template off (M13)
	memset(&seq_patternSet.tmpl[pattern][trackNr], 0, sizeof(TrackTemplate));
	memset(&seq_patternSet.vtpl[pattern][trackNr], 0, sizeof(TrackTemplate)); //LICHOMAT v0.7: velocity template off
	seq_forgetTrackRhythm(trackNr, pattern);	//LICHOMAT v0.11

}
//------------------------------------------------------------------------------
void seq_clearPattern(uint8_t pattern)
{
	int i;
	for(i=0;i<NUM_TRACKS;i++)
		seq_clearTrack(i, pattern);
}

//------------------------------------------------------------------------------
void seq_clearAutomation(uint8_t trackNr, uint8_t pattern, uint8_t automTrack)
{
	int k;

	if(automTrack==0)
	{
		for(k=0;k<NUM_STEPS;k++)
		{
			seq_patternSet.seq_subStepPattern[pattern][trackNr][k].param1Nr 	= NO_AUTOMATION;
			seq_patternSet.seq_subStepPattern[pattern][trackNr][k].param1Val 	= 0;
		}
	} else {
		for(k=0;k<NUM_STEPS;k++)
		{
			seq_patternSet.seq_subStepPattern[pattern][trackNr][k].param2Nr		= NO_AUTOMATION;
			seq_patternSet.seq_subStepPattern[pattern][trackNr][k].param2Val	= 0;
		}
	}
}
//------------------------------------------------------------------------------
void seq_copyTrack(uint8_t srcNr, uint8_t dstNr, uint8_t pattern)
{
	// todo this fn and the next are very similar. Add a new fn that takes src, dest track and src, dest pat
	// and then have these two fn's call it instead.
	int k;
	Step *src, *dst;
	for(k=0;k<NUM_STEPS;k++)
	{
		dst=&seq_patternSet.seq_subStepPattern[pattern][dstNr][k];
		src=&seq_patternSet.seq_subStepPattern[pattern][srcNr][k];
		dst->note		= src->note;
		dst->param1Nr 	= src->param1Nr;
		dst->param1Val 	= src->param1Val;
		dst->param2Nr	= src->param2Nr;
		dst->param2Val	= src->param2Val;
		dst->prob		= src->prob;
		dst->volume		= src->volume;

		seq_patternSet.seq_stepTiming[pattern][dstNr][k] = seq_patternSet.seq_stepTiming[pattern][srcNr][k];
	}

	// copy which main steps are on/off
	for(uint8_t i=0;i<NUM_BARS;i++)	seq_patternSet.seq_mainSteps[i][pattern][dstNr] = seq_patternSet.seq_mainSteps[i][pattern][srcNr];

	// copy length and rotation offset from source track
	seq_patternSet.length[pattern][dstNr] = seq_patternSet.length[pattern][srcNr];
	seq_patternSet.groove[pattern][dstNr] = seq_patternSet.groove[pattern][srcNr]; //LICHOMAT v0.2: the per-track settings
	memmove(seq_patternSet.seq_stepFine[pattern][dstNr], seq_patternSet.seq_stepFine[pattern][srcNr], STEP_FINE_BYTES); //LICHOMAT v0.6 (M13)
	seq_patternSet.tmpl[pattern][dstNr] = seq_patternSet.tmpl[pattern][srcNr];
	seq_patternSet.vtpl[pattern][dstNr] = seq_patternSet.vtpl[pattern][srcNr]; //LICHOMAT v0.7
	seq_forgetTrackRhythm(dstNr, pattern);	//LICHOMAT v0.11


}
//------------------------------------------------------------------------------
void seq_copyPattern(uint8_t src, uint8_t dst)
{
	int k,j;
	Step *psrc, *pdst;
	for(j=0;j<NUM_TRACKS;j++)
	{
		for(k=0;k<NUM_STEPS;k++)
		{
			pdst=&seq_patternSet.seq_subStepPattern[dst][j][k];
			psrc=&seq_patternSet.seq_subStepPattern[src][j][k];
			pdst->note			= psrc->note;
			pdst->param1Nr 		= psrc->param1Nr;
			pdst->param1Val 	= psrc->param1Val;
			pdst->param2Nr		= psrc->param2Nr;
			pdst->param2Val		= psrc->param2Val;
			pdst->prob			= psrc->prob;
			pdst->volume		= psrc->volume;

			seq_patternSet.seq_stepTiming[dst][j][k] = seq_patternSet.seq_stepTiming[src][j][k];
		}

		for( uint8_t i=0;i<NUM_BARS;i++)
		{
			seq_patternSet.seq_mainSteps[i][dst][j] = seq_patternSet.seq_mainSteps[i][src][j];
		}

		// copy length and rotation offset from source pattern for the track
		seq_patternSet.length[dst][j] = seq_patternSet.length[src][j];
		seq_patternSet.groove[dst][j] = seq_patternSet.groove[src][j]; //LICHOMAT v0.2: the per-track settings
		memmove(seq_patternSet.seq_stepFine[dst][j], seq_patternSet.seq_stepFine[src][j], STEP_FINE_BYTES); //LICHOMAT v0.6 (M13)
		seq_patternSet.tmpl[dst][j] = seq_patternSet.tmpl[src][j];
		seq_patternSet.vtpl[dst][j] = seq_patternSet.vtpl[src][j]; //LICHOMAT v0.7

		seq_patternSet.shuffle[dst] = seq_patternSet.shuffle[src];
		seq_patternSet.kitNr[dst] = seq_patternSet.kitNr[src];
	}
	seq_forgetRhythm(dst);	//LICHOMAT v0.11
}
//------------------------------------------------------------------------------
void seq_setActiveAutomationTrack(uint8_t trackNr)
{
	seq_activeAutomTrack = trackNr;
}

uint8_t seq_getActiveAutomationTrack(void)
{
  return seq_activeAutomTrack;
}
//------------------------------------------------------------------------------

void seq_midiNoteOff(uint8_t chan)
{
	uint8_t i;
	MidiMsg msg;

	// we are not filtering according to tx filter because they might have turned that
	// setting on while a note was sustaining

	msg.bits.length=2;
	msg.data2=0;

	if(chan==0xff) { // all notes off
		for(i=0; i<16; i++)
			if((1<<i) & midi_notes_on) {
				msg.status=	NOTE_OFF | i;
				msg.data1=midi_chan_notes[i];
				seq_sendMidi(msg);
			}
		// reset all
		midi_notes_on=0;
		return;
	}
	// The proper way to do a note off is with 0x80. 0x90 with velocity 0 is also used, however I think there is still
	// synth gear out there that doesn't recognize that properly.
	if((1<<chan) & midi_notes_on) {
		msg.status=	NOTE_OFF | chan;
		msg.data1=midi_chan_notes[chan];
		seq_sendMidi(msg);
		// turn off our knowledge of that note playing
		midi_notes_on &= (~(1<<chan));
	}
}

static void seq_sendRealtime(const uint8_t status)
{
	static MidiMsg msg = {0};
	// FILT filter out realtime msgs if appropriate
	if((midiParser_txRxFilter & (MIDI_FILTER_SYSTEM<<4))==0)
		return;
	msg.status=status;
	seq_sendMidi(msg);

}

/* Send a note on message. This will filter out these messages if appropriate
 */
void seq_sendMidiNoteOn(const uint8_t channel, const uint8_t note, const uint8_t veloc)
{
	static MidiMsg msg = { .bits = { .length = 2 } };  // status + 2 data bytes
	// FILT filter out note msgs if appropriate
	if((midiParser_txRxFilter & (MIDI_FILTER_NOTES<<4))==0)
		return;

	msg.status=NOTE_ON | channel;
	msg.data1=note;
	msg.data2=veloc;
	seq_sendMidi(msg);


	// keep track of which notes are on so we can turn them off later
	midi_chan_notes[channel]=note;
	midi_notes_on |= (1 << channel);

}
//------------------------------------------------------------------------------
/* LICHOMAT: send the MIDI Note On of a voice on its channel and remember the channel
 * and the note. A note of the voice that is still on gets its Note Off first, so a
 * voice has at most one MIDI note on. Filtered like seq_sendMidiNoteOn(). */
//LICHOMAT v0.5: not inlined, so that seq_cbTrigger() calls it once (tools/fw_checks.sh E2.3; plan v0.5 P7)
__attribute__((noinline)) void seq_sendVoiceNoteOn(const uint8_t voice, const uint8_t note, const uint8_t veloc)
{
	MidiMsg msg = {0};

	if(voice >= NUM_TRACKS)
		return;
	seq_sendVoiceNoteOff(voice);

	// FILT filter out note msgs if appropriate
	if((midiParser_txRxFilter & (MIDI_FILTER_NOTES<<4))==0)
		return;

	const uint8_t channel = midi_MidiChannels[voice];
	msg.status = NOTE_ON | channel;
	msg.data1 = note;
	msg.data2 = veloc;
	msg.bits.length = 2;
	seq_sendMidi(msg);

	midi_voiceChan[voice] = channel;
	midi_voiceNote[voice] = note;
	midi_voicesOn |= (uint8_t)(1 << voice);
}
//------------------------------------------------------------------------------
/* LICHOMAT: the Note Off of the voice's last Note On, on the channel and with the note
 * it was sent with, if it is still on. Not filtered, like seq_midiNoteOff(): the
 * filter may have been switched on while the note sounds. It cancels the voice's
 * timed Note Off, and so does the next Note On, which sends this first. */
void seq_sendVoiceNoteOff(const uint8_t voice)
{
	MidiMsg msg = {0};

	if(voice >= NUM_TRACKS)
		return;
	seq_voiceOffPending &= (uint8_t)~(1 << voice);
	if(!(midi_voicesOn & (1 << voice)))
		return;
	midi_voicesOn &= (uint8_t)~(1 << voice);

	msg.status = NOTE_OFF | midi_voiceChan[voice];
	msg.data1 = midi_voiceNote[voice];
	msg.data2 = 0;
	msg.bits.length = 2;
	seq_sendMidi(msg);
}
//------------------------------------------------------------------------------
/* LICHOMAT: the Note Off of the voice's MIDI note one pulse later (SEQC_NOTE_OFF_TICKS
 * at the current tempo), for a Note On that the core does not schedule: the one-shot
 * roll and the echo of an incoming note (spec 12: no hanging notes, also while
 * stopped). Only in the seq_tick() context, where both are sent and where
 * seq_tick() sends the Note Off; a call from elsewhere does nothing. */
void seq_sendVoiceNoteOffLater(const uint8_t voice)
{
	if(!seq_inTick || (voice >= NUM_TRACKS) || !(midi_voicesOn & (1 << voice)))
		return;
	const uint32_t bpm = seq_tempo ? seq_tempo : 1u;
	seq_voiceOffAt[voice] = seqp_now() + SEQ_NOTE_OFF_CYCLES_AT_1_BPM / bpm;
	seq_voiceOffPending |= (uint8_t)(1 << voice);
}
//------------------------------------------------------------------------------
/** the timed Note Offs that are due at now (seq_sendVoiceNoteOffLater()) */
static void seq_sendDueNoteOffs(seqc_time_t now)
{
	for(uint8_t i=0;i<NUM_TRACKS;i++)
	{
		if((seq_voiceOffPending & (1 << i)) && (now >= seq_voiceOffAt[i]))
			voiceControl_noteOff(i);     //as the core's noteOff(); it clears the bit
	}
}


uint8_t seq_getStepIndex(uint8_t trackNr)
{
	//255 before the first step, as fw 1.7 (buttonHandler.c tests for it)
	return (trackNr < NUM_TRACKS) ? seq_stepCopy[trackNr] : SEQC_NO_STEP;
}

/* This will send a prog change on the global channel and will filter
 * out the message if appropriate
 */
static void seq_sendProgChg(const uint8_t ptn)
{
	static MidiMsg msg = { .bits = { .length = 1 } };  // status + 1 data byte

	// FILT filter out PC msgs if appropriate
	if((midiParser_txRxFilter & (MIDI_FILTER_PROG_C<<4))==0)
		return;

	msg.status = PROG_CHANGE | midi_MidiChannels[7];
	msg.data1=ptn;
	msg.bits.length=1;
	seq_sendMidi(msg);
}

//------------------------------------------------------------------------------
// LICHOMAT: host callbacks of seq_core (seq_core.h, N5). The core calls them from
// inside its own functions, so they run in the seq_tick() context.
//------------------------------------------------------------------------------
static bool seq_cbStepOn(void *ctx, uint8_t pattern, uint8_t track, uint8_t step)
{
	(void)ctx;
	return seq_intIsMainStepActive(track, step, pattern) != 0;
}
//------------------------------------------------------------------------------
static const Step *seq_cbStep(void *ctx, uint8_t pattern, uint8_t track, uint8_t step)
{
	(void)ctx;
	return &seq_patternSet.seq_subStepPattern[pattern][track][step];
}
//------------------------------------------------------------------------------
static StepTiming seq_cbTiming(void *ctx, uint8_t pattern, uint8_t track, uint8_t step)
{
	(void)ctx;
	return seq_patternSet.seq_stepTiming[pattern][track][step];
}
//------------------------------------------------------------------------------
static uint8_t seq_cbTrackLength(void *ctx, uint8_t pattern, uint8_t track)
{
	(void)ctx;
	return seq_patternSet.length[pattern][track];
}
//------------------------------------------------------------------------------
/** PAR_SHUFFLE 0..127: seq_setShuffle() stores it divided by 127 */
static uint8_t seq_cbShuffle(void *ctx)
{
	(void)ctx;
	const float shuffle = seq_shuffle * 127.f + 0.5f;
	if(shuffle <= 0.f)
		return 0;
	return shuffle >= 127.f ? 127 : (uint8_t)shuffle;
}
//------------------------------------------------------------------------------
static bool seq_cbMuted(void *ctx, uint8_t track)
{
	(void)ctx;
	return (seq_mutedTracks & (1 << track)) != 0;
}
//------------------------------------------------------------------------------
//------------------------------------------------------------------------------
/** the periodic roll rate in steps; 0 when the track's roll is off or in one-shot mode */
static uint8_t seq_cbRollRate(void *ctx, uint8_t track)
{
	(void)ctx;
	if((seq_rollRate == 0xff) || !(seq_rollState & (1 << track)))
		return 0;
	return seq_rollRate;
}
//------------------------------------------------------------------------------
static uint8_t seq_cbActivePattern(void *ctx)
{
	(void)ctx;
	return seq_activePattern;
}
//------------------------------------------------------------------------------
/** The pattern-end block of fw 1.7 seq_nextStep(): pick the next pattern (song mode
 * or a pending pattern) and switch to it with seq_setPendingPatternActive(). That
 * also runs when the same pattern continues: UI refresh, SKIP_NEXT_KIT_AUTOLOAD. */
static seqc_pat_t seq_cbPatternEnd(void *ctx)
{
	(void)ctx;
	//the song advances only when no other pattern is pending
	if(seq_activePattern == seq_pendingPattern)
	{
		uint8_t next = seq_determineNextPattern(1);
		if((next >= MAX_PATTERN) && (next != SONG_LOOP))
		{
			//SONG_END: the core stops and rewinds, and the REWIND transport puts the song
			//pointer before entry 0, so the next start plays the song from entry 0 once.
			//fw 1.7 set pending = song[0] and the pointer to 0 here, which played entry 0
			//twice after the usual stop press.
			seq_pendingPattern = seq_activePattern;
			return SEQC_PAT_STOP;
		}
		if(next == SONG_LOOP)
		{
			//reset to song start; a marker in entry 0 plays pattern 0 (fw 1.7 did not check it)
			next = seq_activeSong[0] < MAX_PATTERN ? seq_activeSong[0] : 0;
			seq_songPositionPointer = 0;
		}
		seq_pendingPattern = next;
	}
	const uint8_t changed = (seq_activePattern != seq_pendingPattern) || seq_loadPendigFlag;
	seq_setPendingPatternActive();
	return changed ? SEQC_PAT_CHANGED : SEQC_PAT_SAME;
}
//------------------------------------------------------------------------------
/** what seq_cbPatternEnd() will do at the next pattern end, without side effects */
static bool seq_cbPeekNextPattern(void *ctx, uint8_t *pattern)
{
	(void)ctx;
	uint8_t next = seq_pendingPattern;
	if(seq_activePattern == seq_pendingPattern)
	{
		next = seq_determineNextPattern(0);
		if(next == SONG_LOOP)
			next = seq_activeSong[0] < MAX_PATTERN ? seq_activeSong[0] : 0;
	}
	if(next >= MAX_PATTERN)
	{
		*pattern = SEQC_NO_PATTERN;     //the song ends at the next pattern end
		return false;
	}
	*pattern = next;
	return (next != seq_activePattern) || seq_loadPendigFlag;
}
//------------------------------------------------------------------------------
/** the effective length of the longest track of a pattern (fw 1.7 seq_getLongestTrack()) */
static uint8_t seq_masterLength(uint8_t pattern)
{
	uint8_t master = 0;
	for(uint8_t i=1;i<NUM_TRACKS;i++)
	{
		if(seq_patternSet.length[pattern][i] > seq_patternSet.length[pattern][master])
			master = i;
	}
	const uint8_t len = seq_patternSet.length[pattern][master];
	if(len == 0)
		return 16;
	return len > NUM_STEPS ? NUM_STEPS : len;
}
//------------------------------------------------------------------------------
/** N6: a Song Position Pointer while stopped or armed. In song mode, walk the song to
 * absStep and activate that entry; returns the steps since its run of identical
 * entries began. In pattern mode the pattern has looped since step 0. */
static uint32_t seq_cbSeekPosition(void *ctx, uint32_t absStep)
{
	(void)ctx;
	if(!seq_songModeEnabled || (seq_activeSong[0] >= MAX_PATTERN))
		return absStep;

	//E4.1 F33: a looping song repeats every period, one pass through it. A position two
	//periods or more into it is walked from one period before its own, so that a run that
	//crosses the wrap still finds its start: at most about three passes through the song
	//(192 entries) in seq_tick() instead of up to 16384. A loop of one pattern is a single
	//run, so its steps are those since step 0.
	uint32_t period = 0;        //steps of one pass through a looping song, 0 if it ends
	uint8_t uniform = 1;        //every entry of the loop is the same pattern
	for(uint8_t i=0;i<MAX_SONG_LENGTH;i++)
	{
		const uint8_t entry = seq_activeSong[i];
		if(entry == SONG_LOOP)
			break;
		if(entry >= MAX_PATTERN)
		{
			period = 0;         //SONG_END
			break;
		}
		period += seq_masterLength(entry);
		uniform = uniform && (entry == seq_activeSong[0]);
	}
	const uint32_t skipped = (period && (absStep >= 2 * period)) ? (absStep / period - 1) * period : 0;
	const uint32_t walkStep = absStep - skipped;

	uint32_t entryStart = 0;    //absolute step where entry idx begins
	uint32_t runStart = 0;      //absolute step where the run of identical entries began
	uint32_t lastEnd = 0;       //end of the last entry walked through completely
	uint32_t lastRunStart = 0;
	uint32_t steps = 0;
	uint8_t idx = 0;
	uint8_t lastIdx = 0;
	uint8_t prev = SONG_END;    //pattern of the entry before idx
	uint8_t found = 0;

	//every pass adds an entry of at least one step, or wraps at SONG_LOOP to entry 0,
	//which is a pattern, so the walk ends
	for(;;)
	{
		const uint8_t entry = seq_activeSong[idx];
		if(entry == SONG_LOOP)
		{
			idx = 0;
			continue;
		}
		if(entry >= MAX_PATTERN)
			break;      //SONG_END
		if(entry != prev)
			runStart = entryStart;
		const uint32_t len = seq_masterLength(entry);
		if(walkStep < entryStart + len)
		{
			steps = walkStep - runStart + (uniform ? skipped : 0);
			found = 1;
			break;
		}
		prev = entry;
		lastIdx = idx;
		lastRunStart = runStart;
		entryStart += len;
		lastEnd = entryStart;
		idx = (uint8_t)((idx + 1) % MAX_SONG_LENGTH);
	}
	if(!found)
	{
		//past SONG_END: the last step of the last entry
		idx = lastIdx;
		steps = lastEnd - 1 - lastRunStart;
	}

	//activate the entry with the normal pattern-change side effects. Inside the run of
	//the active pattern nothing changes and nothing reloads, as at a pattern end of the
	//song walk: a locate in the DAW loses no unsaved edit and loads no kit again. The
	//call still refreshes the song screen and the LEDs.
	seq_songPositionPointer = idx;
	seq_pendingPattern = seq_activeSong[idx];
	seq_setPendingPatternActive();
	return steps;
}
//------------------------------------------------------------------------------
/** An event fires (spec 6.4): note off the voice's last note, apply the event's own
 * p-locks (D5), trigger the voice, send the MIDI Note On with the event's velocity
 * and the note override. A roll hit is recorded at its own step (N11). */
//LICHOMAT v0.3: per Drum voice 1-3, the occurrence (absStep) of its last slide step while its bit
//in seq_slideSteps is set; the rewind clears them
static uint32_t seq_slideStep[3];
static uint8_t seq_slideSteps;
/** the glide of a trigger of voice v (< 3): a slide step's hit 0 starts it, the later hits of
 * that step (ratchets, rolls) keep it, any other trigger ends it */
static uint8_t seq_slideMode(const uint8_t v, const seqc_event_t *ev)
{
	const uint8_t bit = (uint8_t)(1u << v);
	if(ev->flags & SEQC_EVF_SLIDE)
	{
		seq_slideStep[v] = ev->absStep;
		seq_slideSteps |= bit;
		return DRUM_SLIDE_ON;
	}
	if((seq_slideSteps & bit) && (ev->absStep == seq_slideStep[v]))
		return DRUM_SLIDE_KEEP;
	seq_slideSteps &= (uint8_t)~bit;
	return DRUM_SLIDE_OFF;
}
//------------------------------------------------------------------------------
/** LICHOMAT v0.5: the voice side of an event (S8), after its MIDI Note Off. The slide mode is
 * decided here at fire time (v0.3), from the event alone. blk is v0.4's path: the p-locks, the
 * slide mode and the trigger at once. smp: the LED at once, and a record with the event's time
 * (seqc_itemTime()) that vsched.c applies at the event's sample. Not inlined, so that
 * seq_cbTrigger() keeps its one call of seq_sendVoiceNoteOn() (P7). */
__attribute__((noinline)) static void seq_voiceSide(const seqc_event_t *ev)
{
	const uint8_t voiceNr = ev->track;
	//LICHOMAT v0.3: hit 0 of a slide step of Drum 1-3 glides from the voice's last note, through
	//the step's later hits
	const uint8_t slide = (voiceNr < 3) ? seq_slideMode(voiceNr, ev) : DRUM_SLIDE_OFF;
	if(seq_blockTiming())
	{
		const Step plocks = { .param1Nr = ev->p1Nr, .param1Val = ev->p1Val, .param2Nr = ev->p2Nr, .param2Val = ev->p2Val };
		seq_parseAutomationNodes(voiceNr, &plocks);
		if(voiceNr < 3)
			Drum_setSlide(voiceNr, slide);
		voiceControl_noteOn(voiceNr, ev->note, ev->vel);
		return;
	}
	const vsched_rec_t r = {
		.time = (uint32_t)seqc_itemTime(), .track = voiceNr, .note = ev->note, .vel = ev->vel,
		.flags = (uint8_t)(VS_TIMED | VS_PLOCKS | VS_SRC_SEQ | (slide << VS_SLIDE_SHIFT)),
		.p1Nr = ev->p1Nr, .p1Val = ev->p1Val, .p2Nr = ev->p2Nr, .p2Val = ev->p2Val };
	voiceControl_noteOnEvent(voiceNr);
	vsched_post(&r);
}
//------------------------------------------------------------------------------
static void seq_cbTrigger(void *ctx, const seqc_event_t *ev)
{
	(void)ctx;
	const uint8_t voiceNr = ev->track;

	if(ev->pattern != seq_activePattern)
		seq_mix.early |= (uint8_t)(1u << voiceNr);	//LICHOMAT v0.15: of the pattern to come

	// if a note is on for that voice send note-off first
	voiceControl_noteOff(voiceNr);

	//Trigger internal synth voice; LICHOMAT v0.5: at once (blk) or at its sample (smp)
	seq_voiceSide(ev);

	// the note that is played will be whatever is received unless we have a note override set
	// A note override is any non-zero value for this parameter
	const uint8_t midiNote = activeParameters[PAR_MIDI_NOTE1 + voiceNr] == 0 ? ev->note : activeParameters[PAR_MIDI_NOTE1 + voiceNr];
	seq_sendVoiceNoteOn(voiceNr, midiNote, ev->vel);

	//record roll notes at their own step
	if((ev->flags & SEQC_EVF_ROLL) && seq_recordActive)
		seq_recordNoteAtStep(ev->pattern, voiceNr, ev->step, ev->vel, ev->note);
}
//------------------------------------------------------------------------------
/** MIDI Note Off one pulse after the trigger (fw 1.7 seq_processFlam()) */
static void seq_cbNoteOff(void *ctx, uint8_t track)
{
	(void)ctx;
	voiceControl_noteOff(track);
}
//------------------------------------------------------------------------------
/** LICHOMAT v0.2: the part of a step boundary that follows the active track: erase,
 * follow-bar, chase light. At the master boundary for a track on the master grid, at its
 * own boundary (trackStep()) for a track at another tempo */
static void seq_activeTrackStep(void)
{
	// **RECORD if we are in erase mode (shift clear while record and playing)
	// and this is the active track on the front, we erase the note value
	const uint8_t eraseTrack = frontParser_activeTrack;
	if(seq_eraseActive && (eraseTrack < NUM_TRACKS) && !(seq_mutedTracks & (1<<eraseTrack)))
	{
		const uint8_t eraseStep = seqc_trackStep(eraseTrack);
		if((eraseStep < NUM_STEPS) && seq_intIsMainStepActive(eraseTrack,eraseStep,seq_activePattern))
		{
			//sub steps are ditched, so only remove main step
			seq_setMainStep(seq_activePattern, eraseTrack, eraseStep,0);
			//if steps are shown, (active bar) turn off LED
			if( (eraseStep >= (menu_activeBar*16)) && (eraseStep < (menu_activeBar+1)*16))
			{
				led_setValue(0,led_idx2StepLed(eraseStep%16));
			}
		}
	}

	//step display follows bars
	if(activeParameters[PAR_FOLLOW] & FOLLOW_BAR ) {

		//only update if bar changed
		if(menu_activeBar != seqc_trackStep(menu_getActiveVoice())/16)
		{
			if( menu_activePage < PATTERN_LOAD_PAGE || menu_activePage > SONG_MODE_PAGE)
			{
				menu_setShownPattern(seq_activePattern);
				led_clearSequencerLeds();
				//query current sequencer step states and light up the corresponding leds
				const uint8_t trackNr = menu_getActiveVoice(); //max 6 => 0x6 = 0b110

				//update menu_activeBar and Bar LEDs
				menu_activeBar = seqc_trackStep(trackNr)/16;

				led_updateSeqLeds();
			}
		}
	}

	//chase light on the step LEDs
	const uint8_t shownPattern = menu_getViewedPattern();
	const uint8_t playedPattern = menu_playedPattern;

	const uint8_t stepIdx = seqc_trackStep(frontParser_activeTrack);

	const uint8_t isOnActivePage = (stepIdx >= menu_activeBar*16) && (stepIdx < (menu_activeBar*16+16));

	if( (shownPattern == playedPattern) && (isOnActivePage)) {
		//only update chaselight LED when in step edit mode
		if( (menu_activePage < MENU_MIDI_PAGE) || menu_activePage == PERF_PAGE ||menu_activePage == SEQ_PAGE || menu_activePage == EUKLID_PAGE) {
			led_setActive_step(stepIdx%16);
		}
	} else {
		led_clearActive_step();
	}
}
//------------------------------------------------------------------------------
/** Step boundary, the rest of fw 1.7 seq_nextStep(): beat LED, erase on the active
 * track, follow-bar, chase light and the MTC check. The erase runs before the core
 * generates the step's late part, so an erased step does not play, unless its early
 * part already played hits before n * 96; its late hits then follow it (N3). */
static void seq_cbStepBoundary(void *ctx, uint32_t absStep)
{
	(void)ctx;
	(void)absStep;

	//---------- now check if the master track is at a full beat position to flash the start/stop button --------
	const uint8_t masterStepPos = seqc_barStep();   //LICHOMAT v0.2: the master bar
	seq_mixBoundary(absStep);	//LICHOMAT v0.14
	if(perfHome_boundary(absStep, seq_mix.fresh))	//LICHOMAT v0.11: the knobs arrive at home at its very step,
		for(uint8_t t = 0; t < NUM_TRACKS; t++)	//v0.15: and what the pattern before still has in the sound
		{
			const uint8_t on = seq_mix.on & (uint8_t)(1u << t);
			if(on & seq_mix.early)
				continue;	//it is the new one's first step that has it
			if(on)
				seq_mixBack(t, PLAY_TARGETS_HEARD);
			seq_mix.ofs[t] = 0;
		}
	seq_mix.early = 0;
	seq_mix.fresh = 0;
	seq_muteSceneBoundary(masterStepPos);   //LICHOMAT v0.3: a recalled mute scene (plan D18)
	if((masterStepPos&3) == 0)
	{
		//a quarter beat occured (multiple of 4 steps in the 16 step pattern)
		//turn on the start/stop led (beat indicator)
		led_setValue(1,LED_START_STOP);
	}
	else if ((masterStepPos&3) == 1)
	{
		//turn it of again on the next step
		led_setValue(0,LED_START_STOP);
	}

	if(seqc_trackOnMasterGrid(frontParser_activeTrack))
		seq_activeTrackStep();

	// check mtc, which might stop the sequencer if we haven't seen one in a while
	midiParser_checkMtc();
}
//------------------------------------------------------------------------------
/** LICHOMAT v0.2: a track at another tempo began its next step */
static void seq_cbTrackStep(void *ctx, uint8_t track)
{
	(void)ctx;
	if(track == frontParser_activeTrack)
		seq_activeTrackStep();
}
//------------------------------------------------------------------------------
/** every step of the tempo, also while stopped (N8) */
static void seq_cbTempoStep(void *ctx)
{
	(void)ctx;
	led_blinkHandler(); //blink leds in sync to tempo/seq
}
//------------------------------------------------------------------------------
/** internal sync only: one MIDI clock */
static void seq_cbMidiClockOut(void *ctx)
{
	(void)ctx;
	seq_sendRealtime(MIDI_CLOCK);
}
//------------------------------------------------------------------------------
/** while running, every 4 ticks: one pulse of the clock out jack. The output PPQ
 * prescaler counts the pulses itself (N8). Its count is set from the position
 * first, so that a Continue from inside a step or after a song position stays on
 * the step grid: trigger_reset(1) only puts it at 0, which is right for a start
 * at step 0. The count runs over four steps, so 2 PPQ stays on every second step
 * counted from the start of the song. */
static void seq_cbClockOutPulse(void *ctx, uint8_t pulseInStep)
{
	(void)ctx;
	trigger_setClockPhase((uint8_t)(((uint32_t)seqc_absStep() % 4u) * SEQC_PULSES_PER_STEP + pulseInStep));
	trigger_clockTick(0, 0);
}
//------------------------------------------------------------------------------
/** N18.2: MIDI Start, Stop and Continue go out only when the LXR is the master. As
 * a slave it sends none; MIDI thru, when on, forwards what arrives, so downstream
 * gear gets no duplicates. seq_coreSyncMode is the mode the core runs in. */
static void seq_sendTransport(const uint8_t status)
{
	if(seq_coreSyncMode == SEQC_SYNC_INTERNAL)
		seq_sendRealtime(status);
}
//------------------------------------------------------------------------------
/** A transport change: the side effects of fw 1.7 seq_setRunning() and
 * seq_resetPosition(), the run state of seq_isRunning(), and the start/stop
 * button and LED, which now follow every change (fw 1.7 only told them about MTC) */
static void seq_cbTransport(void *ctx, seqc_transport_t change)
{
	(void)ctx;
	switch(change)
	{
	case SEQC_TRANSPORT_STOP:
		seq_running = 0;
		preset_touchTimer(PRESET_PAT_TIMER);
		seq_sendTransport(MIDI_STOP);
		trigger_reset(0);
		// if mtc was doing it's thing, tell it to stop it.
		midiParser_checkMtc();
		break;

	case SEQC_TRANSPORT_REWIND:
		led_resetBlinkTimer();
		seq_slideSteps = 0;		//LICHOMAT v0.3: the step count starts again
		seq_songPositionPointer = 0xff;     //before entry 0: the first pattern end moves it to 0
		// send notes off on all channels that have notes playing and reset our bitmap to reflect that
		voiceControl_noteOff(0xFF);
		break;

	case SEQC_TRANSPORT_ARM:
		seq_running = 1;
		//abort pattern save timer, since seq is running again...
		preset_touchTimer(PRESET_STOP_PAT_TIMER);
		break;

	case SEQC_TRANSPORT_START:
		seq_mix.silent = 0;		//LICHOMAT v0.14: the pattern plays as it is written
		//fall through
	case SEQC_TRANSPORT_CONTINUE:
		seq_running = 1;
		//abort pattern save timer, since seq is running again...
		preset_touchTimer(PRESET_STOP_PAT_TIMER);
		seq_sendTransport(change == SEQC_TRANSPORT_START ? MIDI_START : MIDI_CONTINUE);
		trigger_reset(1);
		break;
	}

	uart_sendFrontpanelByte(FRONT_SEQ_CC);
	uart_sendFrontpanelByte(FRONT_SEQ_RUN_STOP);
	uart_sendFrontpanelByte(seq_running);
}
//------------------------------------------------------------------------------
/* LICHOMAT: the source of the probability draw. A host build defines
 * SEQ_RANDOM() before this point, to a random stream of its own (stage 1b F5,
 * emulator spec 4.9); the firmware takes the hardware RNG. */
#ifndef SEQ_RANDOM
#define SEQ_RANDOM() GetRngValue()
#endif
/** the probability draw: the core uses 1 + random() % 100 */
static uint32_t seq_cbRandom(void *ctx)
{
	(void)ctx;
	return SEQ_RANDOM();
}
//------------------------------------------------------------------------------
/** LICHOMAT v0.2: the track's settings in the pattern (tempo, humanize, delay) */
static TrackGroove seq_cbGroove(void *ctx, uint8_t pattern, uint8_t track)
{
	(void)ctx;
	return seq_patternSet.groove[pattern][track];
}
//------------------------------------------------------------------------------
/** LICHOMAT v0.6: the step's fine microtiming (spec v0.6 M1, M28) */
static int8_t seq_cbFine(void *ctx, uint8_t pattern, uint8_t track, uint8_t step)
{
	(void)ctx;
	return stepFine_get(seq_patternSet.seq_stepFine[pattern][track], step);
}
//------------------------------------------------------------------------------
/** LICHOMAT v0.6: the track's groove template in the pattern (M5, M28) */
static TrackTemplate seq_cbTmpl(void *ctx, uint8_t pattern, uint8_t track)
{
	(void)ctx;
	return seq_patternSet.tmpl[pattern][track];
}
//------------------------------------------------------------------------------
/** LICHOMAT v0.7: the track's velocity template in the pattern (plan v0.7 V7-2, V7-3) */
static TrackTemplate seq_cbVtmpl(void *ctx, uint8_t pattern, uint8_t track)
{
	(void)ctx;
	return seq_patternSet.vtpl[pattern][track];
}
//------------------------------------------------------------------------------
/** LICHOMAT v0.13: the pattern data that the callbacks above read, in place (seqc_view_t) */
static void seq_cbPatternView(void *ctx, uint8_t pattern, seqc_view_t *view)
{
	(void)ctx;
	for(uint32_t bar = 0; bar < NUM_BARS; bar++)
		view->on[bar] = seq_patternSet.seq_mainSteps[bar][pattern];
	view->step = seq_patternSet.seq_subStepPattern[pattern][0];
	view->timing = seq_patternSet.seq_stepTiming[pattern][0];
	view->length = seq_patternSet.length[pattern];
	view->groove = seq_patternSet.groove[pattern];
	view->fine = seq_patternSet.seq_stepFine[pattern][0];
	view->tmpl = seq_patternSet.tmpl[pattern];
	view->vtmpl = seq_patternSet.vtpl[pattern];
}
_Static_assert((NUM_BARS == 4) && (NUM_TRACKS == SEQC_NUM_TRACKS) && (NUM_STEPS == SEQC_NUM_STEPS), "seqc_view_t lies over seq_patternSet");
//------------------------------------------------------------------------------
static const seqc_host_t seq_host =
{
	.ctx = NULL,
	.stepOn = seq_cbStepOn,
	.step = seq_cbStep,
	.timing = seq_cbTiming,
	.trackLength = seq_cbTrackLength,
	.shuffle = seq_cbShuffle,
	.muted = seq_cbMuted,
	.rollRate = seq_cbRollRate,
	.activePattern = seq_cbActivePattern,
	.patternEnd = seq_cbPatternEnd,
	.peekNextPattern = seq_cbPeekNextPattern,
	.seekPosition = seq_cbSeekPosition,
	.trigger = seq_cbTrigger,
	.noteOff = seq_cbNoteOff,
	.stepBoundary = seq_cbStepBoundary,
	.tempoStep = seq_cbTempoStep,
	.midiClockOut = seq_cbMidiClockOut,
	.clockOutPulse = seq_cbClockOutPulse,
	.transport = seq_cbTransport,
	.random = seq_cbRandom,
	.groove = seq_cbGroove,
	.trackStep = seq_cbTrackStep,
	.fine = seq_cbFine,
	.tmpl = seq_cbTmpl,
	.vtmpl = seq_cbVtmpl,	//LICHOMAT v0.7
	.userTemplates = seq_userTemplates,
	.patternView = seq_cbPatternView,	//LICHOMAT v0.13
};
//------------------------------------------------------------------------------
/** LICHOMAT v0.13: a master boundary leaves the early hits of the next 16th for two and a half audio
 * blocks later (seqc_setSpread()): the block that starts the voices of a 16th is the one that needs
 * the most time. A track at another tempo may have hits due before that: the core then makes all of
 * them when the first is (seqc_ahead) */
#define SEQ_SPREAD_CYCLES	((uint32_t)((uint64_t)SEQC_CPU_HZ * 160u / 44140u))
//------------------------------------------------------------------------------
static void seq_initCore(void)
{
	for(uint8_t i=0;i<NUM_TRACKS;i++)
	{
		seq_stepCopy[i] = SEQC_NO_STEP;
	}

	seqp_init();
	seqc_init(&seq_host, SEQC_CPU_HZ);
	seqc_setSpread(SEQ_SPREAD_CYCLES);	//LICHOMAT v0.13
	seq_coreReady = 1;
}
//------------------------------------------------------------------------------
/** apply the posts of the other contexts, in the order sync mode, clock in PPQ,
 * tempo, stop, rewind, start, one-shot rolls, skip-once markers */
static void seq_applyMailbox(void)
{
	SeqMailbox mb;
	const uint32_t primask = seq_mailboxLock();
	mb = seq_mailbox;
	memset(&seq_mailbox, 0, sizeof seq_mailbox);
	seq_mailboxPosted = 0;
	seq_mailboxUnlock(primask);

	if(mb.syncValid)
	{
		//the copy first: a transport change that the switch causes (an armed start in
		//internal sync) goes out as the new mode wants (N18.2)
		if(mb.syncMode <= SEQC_SYNC_MIDI)
			seq_coreSyncMode = mb.syncMode;
		seqc_setSyncMode((seqc_sync_t)mb.syncMode);
	}
	if(mb.ppqValid)
		seqc_setAnalogPpq(mb.ppq);
	if(mb.tempoValid)
		seqc_setTempo((float)mb.tempo);
	if(mb.fillValid)
		seqc_setFill(mb.fill != 0);

	if(mb.transport & SEQ_MB_STOP)
		seqc_stop();
	if(mb.transport & SEQ_MB_REWIND)
	{
		seqc_rewind();
		//fw 1.7 seq_resetPosition() sent all notes off on every stop press, also when stopped already
		voiceControl_noteOff(0xFF);
	}
	if(mb.transport & SEQ_MB_START)
		seqc_start();

	for(uint8_t i=0;i<NUM_TRACKS;i++)
	{
		if(mb.rollMask & (1 << i))
		{
			//one-shot roll (seq_setRoll()): trigger, and record while running. A note
			//recorded on the next step sets its skip-once marker in the core at once
			//(seq_postSkipOnce() inside seq_tick()), before seqc_process() reaches it
			seq_triggerVoice(i,ROLL_VOLUME,SEQ_DEFAULT_NOTE);
			seq_addNote(i,ROLL_VOLUME,SEQ_DEFAULT_NOTE);
		}
	}
	for(uint8_t i=0;i<NUM_TRACKS;i++)
	{
		if(mb.skipMask & (1 << i))
			seqc_skipOnce(i, mb.skipStep[i]);
	}
}
//------------------------------------------------------------------------------
/** feed the queued sync events to the core, oldest first, until none is left;
 * returns 1 if there was one, and in *now the time of the last pop, for seqc_process().
 * The time is read again before every pop. The handling of an entry can call out of
 * the sequencer for long: a kit load takes tens of ms, and the pattern switch of an
 * accepted Program Change, the seek of a Song Position Pointer in song mode and a
 * slave clock that reaches a pattern end (patternEnd(), the kit autoload) all
 * load one. An entry stamped during that is later than the time read before it, and
 * popped against that time it would reach the core early, at that time instead of its
 * stamp, which skews the slave tempo and the position between clocks. */
static uint8_t seq_drainSyncQueues(seqc_time_t *now)
{
	seqp_src_t source;
	seqq_entry_t entry;
	seqc_time_t stamp;
	uint8_t drained = 0;

	for(;;)
	{
		*now = seqp_now();
		if(!seqp_syncPop(*now, &source, &entry, &stamp))
			break;
		drained = 1;
		if(entry.type == SEQQ_PROGRAM_CHANGE)
		{
			//a Program Change switches the pattern here, in its place among Start,
			//Continue and Stop (fw 1.7 parsed them in arrival order), with the
			//filter and the channel test of the fw 1.7 parser
			if((midiParser_txRxFilter & MIDI_FILTER_PROG_C) && ((entry.value >> 8) == midi_MidiChannels[7]))
			{
				seq_setNextPattern((uint8_t)entry.value);
				//a switch while stopped loaded the pattern (and the kit) and rewinds
				//through the mailbox: the rewind before the next event
				if(seq_mailboxPosted)
					seq_applyMailbox();
			}
			continue;
		}
		//the RX filter for MIDI system messages; the core checks the sync mode
		if((source != SEQP_SRC_JACK) && !(midiParser_txRxFilter & MIDI_FILTER_SYSTEM))
			continue;
		if(entry.type == SEQQ_SONG_POSITION)
		{
			seqc_songPosition(entry.value);
			continue;
		}
		seqc_syncEvent((seqc_sync_ev_t)entry.type, stamp);
		//fw 1.7 seq_resetPosition() sent all notes off on every active reset gate edge, also
		//when stopped at the start already, where the core reports no rewind
		if((source == SEQP_SRC_JACK) && (entry.type == SEQC_EV_RESET_ON) && (seq_coreSyncMode == SEQC_SYNC_ANALOG))
			voiceControl_noteOff(0xFF);
	}
	return drained;
}
//------------------------------------------------------------------------------
/** Copy the core state that other contexts read (N7), only what can have changed:
 * - the step indices change at a step boundary or through a post or a sync event (a
 *   rewind, a song position); LICHOMAT v0.2: each of them changes seqc_stepSerial(),
 *   also a boundary of a track at another tempo;
 * - in the slave modes seq_getBpm() shows the incoming tempo, rounded, and the
 *   LFOs follow it (N9); it changes only with a clock. */
static void seq_refreshCopies(uint8_t changed)
{
	static uint8_t copied = 0;          //nothing copied yet: the first call copies
	static uint32_t lastSerial;
	const uint32_t serial = seqc_stepSerial();
	if(changed || !copied || (serial != lastSerial))
	{
		copied = 1;
		lastSerial = serial;
		for(uint8_t i=0;i<NUM_TRACKS;i++)
			seq_stepCopy[i] = seqc_trackStep(i);
	}

	if(changed && seq_isSyncExternal)
	{
		const uint16_t bpm = (uint16_t)(seqc_currentBpm() + 0.5f);
		if(bpm != seq_tempo)
		{
			seq_tempo = bpm;
			lfo_recalcSync();
		}
	}
}
//------------------------------------------------------------------------------
#define SEQ_DIN_BYTES_PER_TICK      32  /**< MIDI DIN bytes parsed per seq_tick() (spec 7.2) */
#define SEQ_USB_MESSAGES_PER_TICK   8   /**< USB MIDI messages parsed per seq_tick() */

/** MIDI input (D8): DIN and USB are parsed only here, in the seq_tick() context,
 * with a budget per call. The message handlers reach the core through the mailbox,
 * except seq_postSkipOnce(), which sets the skip-once marker of a recorded note in
 * the core at once. Program Changes act in seq_drainSyncQueues(). */
static void seq_parseMidiInput(void)
{
	MidiMsg msg;

	uart_processMidi(SEQ_DIN_BYTES_PER_TICK);
	for(uint8_t i=0;(i<SEQ_USB_MESSAGES_PER_TICK) && usb_getMidi(&msg);i++)
		midiParser_parseMidiMessage(msg);
}
//------------------------------------------------------------------------------
/** call periodically to check if the next step has to be processed (spec 4.3, N7).
 * Called from soundengine_process() with the TIM2 interrupt disabled, and from the
 * TIM2 interrupt; the two never overlap. Most calls find nothing to do: they read
 * the post flag, the queue indices and the core's next due time (N10), and end there.
 * LICHOMAT v0.13: before the queues are drained, the copies refreshed and the MIDI input
 * parsed for nothing, some ten times in every block. What comes in just after its place
 * was read waits for the next call, as it did when it came after the drain's read */
void seq_tick()
{
	//a kit autoload inside a core callback runs soundengine_process() and so seq_tick()
	//again: the nested call must not touch the mailbox, the queues or the core
	if(seq_inTick || !seq_coreReady)
		return;
	if(seq_mix.on)
		seq_dropMixLocks();
	if(!seq_mailboxPosted && !seq_voiceOffPending && !seqp_syncWaiting() && !uart_midiWaiting() && !usb_midiWaiting()
			&& seqc_idle(seqp_now()))
		return;
	seq_inTick = 1;

	uint8_t changed = 0;
	if(seq_mailboxPosted)
	{
		seq_applyMailbox();
		changed = 1;
	}

	seqc_time_t now;
	if(seq_drainSyncQueues(&now))
		changed = 1;
	seqc_process(now);
	//the Note Offs one pulse after a one-shot roll or a note echo
	if(seq_voiceOffPending)
		seq_sendDueNoteOffs(now);

	seq_refreshCopies(changed);

	//last, so that recording sees the state of this call. A note recorded here sets
	//its skip-once marker in the core at once (seq_postSkipOnce() inside seq_tick())
	seq_parseMidiInput();

	seq_inTick = 0;
}
//------------------------------------------------------------------------------
/** LICHOMAT v0.8 (G2): the generator's parameters of track as menu values (und: seq_loadGrooveParams()) */
static void seq_loadGenParams(uint8_t trackNr)
{
	const PatternGenSettings s = patternGen_checked(seq_gen[trackNr]);
	activeParameters[PAR_GEN_TYP] = s.typ;
	activeParameters[PAR_GEN_STY] = s.sty;
	activeParameters[PAR_GEN_DEN] = s.den;
	activeParameters[PAR_GEN_LEV] = (uint8_t)(s.lev - PG_LEV_MIN);
	activeParameters[PAR_GEN_VAR] = (uint8_t)(s.var + PG_VAR_MAX);
	activeParameters[PAR_GEN_NOT] = (uint8_t)(s.note + PG_NOTE_MAX);
	activeParameters[PAR_GEN_SED] = s.sed;
	activeParameters[PAR_GEN_SRC] = s.src;
	activeParameters[PAR_GEN_SHF] = (uint8_t)(s.shf + PG_SHF_MAX);
}
//------------------------------------------------------------------------------
/** LICHOMAT v0.11: the rhythm page's view of each track (rhythm.h) */
static INDTCMZ RhythmTrack seq_rhythm[NUM_TRACKS];
/** LICHOMAT v0.11: a clave's hit plays whatever the step was before: soft steps and steps with a chance
 * play in full on it. This is what they were, for the way back to the track's own rhythm */
static INDTCMZ struct { uint64_t steps, gen; uint8_t volume[NUM_STEPS], prob[NUM_STEPS]; } seq_rhythmWas[NUM_TRACKS];	//gen: seq_genOwn of that rhythm
//------------------------------------------------------------------------------
/** LICHOMAT v0.11: a track's four bars at once, bit s step s */
static uint64_t seq_trackSteps(uint8_t pattern, uint8_t track)
{
	uint64_t w = 0;
	for(uint32_t bar = 0; bar < NUM_BARS; bar++)
		w |= (uint64_t)seq_patternSet.seq_mainSteps[bar][pattern][track] << (16u * bar);
	return w;
}
//------------------------------------------------------------------------------
/** LICHOMAT v0.11: the rhythm page's parameters from what trackNr plays in pattern. Masked: a pattern
 * change comes here too, from seq_tick() (TIM2) */
static void seq_loadRhythm(uint8_t trackNr, uint8_t pattern)
{
	const uint32_t primask = seq_mailboxLock();
	RhythmTrack *r = &seq_rhythm[trackNr];
	const uint8_t len = seq_patternSet.length[pattern][trackNr];
	if(rhythm_look(r, pattern, seq_trackSteps(pattern, trackNr), (len == 0) ? 16 : (len > NUM_STEPS) ? NUM_STEPS : len))
		seq_rhythmWas[trackNr].steps = seq_rhythmWas[trackNr].gen = 0;
	activeParameters[PAR_RHY_CLAVE] = r->clave;
	activeParameters[PAR_EUKLID_LENGTH] = r->len;
	activeParameters[PAR_EUKLID_STEPS] = r->hits;
	activeParameters[PAR_EUKLID_ROTATION] = r->rot;
	seq_mailboxUnlock(primask);
}
//------------------------------------------------------------------------------
/** LICHOMAT v0.11: trackNr's steps in pattern came from elsewhere (a file, a copy, an undo): whatever
 * they are, they are its own rhythm now */
void seq_forgetTrackRhythm(uint8_t trackNr, uint8_t pattern)
{
	const uint32_t primask = seq_mailboxLock();
	if(seq_rhythm[trackNr].pattern == pattern)
	{
		seq_rhythm[trackNr].len = 0;
		seq_rhythmWas[trackNr].steps = seq_rhythmWas[trackNr].gen = 0;
	}
	seq_mailboxUnlock(primask);
}
void seq_forgetRhythm(uint8_t pattern)
{
	for(uint8_t t = 0; t < NUM_TRACKS; t++)
		seq_forgetTrackRhythm(t, pattern);
}
//------------------------------------------------------------------------------
/** LICHOMAT v0.11: a knob of the rhythm page */
void seq_setRhythm(uint8_t trackNr, uint8_t pattern, uint16_t paramNr, uint8_t value)
{
	if((trackNr >= NUM_TRACKS) || (pattern >= NUM_PATTERN)) return;
	//all of it between two ticks: seq_tick() (TIM2) plays from these steps and loads the page
	const uint32_t primask = seq_mailboxLock();
	seq_loadRhythm(trackNr, pattern);
	RhythmTrack *r = &seq_rhythm[trackNr];
	//a knob turned on past its end sends the same value again: nothing is new. But after dst clv is at ---
	//already, and one more click to the left brings the track's own rhythm back
	if(value == ((paramNr == PAR_RHY_CLAVE) ? ((r->kind == RHYTHM_SPREAD) ? 0xFF : r->clave) : (paramNr == PAR_EUKLID_LENGTH) ? r->len
		: (paramNr == PAR_EUKLID_ROTATION) ? r->rot : r->hits))
	{
		seq_mailboxUnlock(primask);
		return;
	}
	const uint64_t before = r->steps;
	uint8_t fresh = 0;	// a new rhythm: every hit of it plays in full; len and rot only do that for new hits
	switch(paramNr)
	{
	case PAR_RHY_CLAVE:		rhythm_setClave(r, value); fresh = 1; break;
	case PAR_EUKLID_LENGTH:		rhythm_setLen(r, value); break;
	case PAR_EUKLID_STEPS:		rhythm_setHits(r, value); fresh = (r->steps != before); break;
	case PAR_EUKLID_ROTATION:	rhythm_setRot(r, value & 15u); break;
	default:			seq_mailboxUnlock(primask); return;
	}
	for(uint8_t bar = 0; bar < NUM_BARS; bar++)
		seq_patternSet.seq_mainSteps[bar][pattern][trackNr] = (uint16_t)(r->steps >> (16u * bar));
	seq_patternSet.length[pattern][trackNr] = r->len;
	for(uint8_t s = 0; s < NUM_STEPS; s++)
	{
		const uint64_t bit = (uint64_t)1 << s;
		Step *st = &seq_patternSet.seq_subStepPattern[pattern][trackNr][s];
		const uint8_t hit = (r->kind != RHYTHM_OWN) && ((r->steps & bit) != 0);
		const uint8_t soft = (st->volume & STEP_VOLUME_MASK) < 64, chance = (st->prob & STEP_PROB_MASK) != 100;
		if(hit && (soft || chance) && (fresh || !(before & bit)))
		{
			if(!(seq_rhythmWas[trackNr].steps & bit))
			{
				seq_rhythmWas[trackNr].steps |= bit;
				seq_rhythmWas[trackNr].volume[s] = st->volume;
				seq_rhythmWas[trackNr].prob[s] = st->prob;
			}
			if(soft)
				st->volume |= STEP_VOLUME_MASK;
			st->prob = (uint8_t)((st->prob & STEP_SLIDE_FLAG) | 100);
		}
		else if(!hit && (seq_rhythmWas[trackNr].steps & bit))
		{
			seq_rhythmWas[trackNr].steps &= ~bit;
			st->volume = seq_rhythmWas[trackNr].volume[s];
			st->prob = seq_rhythmWas[trackNr].prob[s];
		}
	}
	if(pattern == seq_genPattern[trackNr])	// a clave's hits are the user's; the track's own rhythm still has the generator's
	{
		if((r->kind != RHYTHM_OWN) && (seq_genOwn[trackNr] != 0))
		{
			seq_rhythmWas[trackNr].gen = seq_genOwn[trackNr];
			seq_genOwn[trackNr] = 0;
		}
		else if((r->kind == RHYTHM_OWN) && (seq_rhythmWas[trackNr].gen != 0))
		{
			seq_genOwn[trackNr] = seq_rhythmWas[trackNr].gen;
			seq_rhythmWas[trackNr].gen = 0;
		}
	}
	seq_loadRhythm(trackNr, pattern);
	seq_mailboxUnlock(primask);
	preset_touchTimer(PRESET_PAT_TIMER);	// autosave, as a step toggled on the panel
}
//------------------------------------------------------------------------------
/** LICHOMAT v0.2: the track page's four parameters (Euklid page, second screen) from the
 * track's settings in pattern */
void seq_loadGrooveParams(uint8_t trackNr, uint8_t pattern)
{
	if((trackNr >= NUM_TRACKS) || (pattern >= NUM_PATTERN)) return;
	const TrackGroove g = trackGroove_checked(seq_patternSet.groove[pattern][trackNr]);
	activeParameters[PAR_TRACK_TEMPO] = (uint8_t)(g.tempo + GROOVE_TEMPO_X1);
	activeParameters[PAR_HUMAN_TIME] = g.humTime;
	activeParameters[PAR_HUMAN_VOL] = g.humVol;
	activeParameters[PAR_TRACK_DELAY] = (uint8_t)(g.delay - GROOVE_DELAY_MIN);
	//LICHOMAT v0.6: the third screen, the template and its amount in percent (spec v0.6 6.2)
	const TrackTemplate tp = trackTemplate_checked(seq_patternSet.tmpl[pattern][trackNr]);
	activeParameters[PAR_TRACK_TPL] = tp.id;
	activeParameters[PAR_TRACK_TPL_AMT] = (uint8_t)(tp.amount + 100);
	activeParameters[PAR_RHY_SWING] = (tp.id != 0) ? (uint8_t)((tp.amount + 101) / 2) : 0;	//LICHOMAT v0.11
	seq_loadRhythm(trackNr, pattern);
	//LICHOMAT v0.7: the fourth screen: the velocity template and its depth, sav at --- (plan v0.7 V7-11)
	const TrackTemplate vt = velTemplate_checked(seq_patternSet.vtpl[pattern][trackNr]);
	activeParameters[PAR_TRACK_VTP] = vt.id;
	activeParameters[PAR_TRACK_VDP] = (uint8_t)(vt.amount + 100);
	//LICHOMAT v0.8 (review of group C): sav and und at --- for another track or pattern only; a
	//reload of the same (led_updateSeqLeds() at each bar change while the steps follow the play
	//position) keeps them armed, so their click still acts
	if((trackNr != seq_grooveTrack) || (pattern != seq_groovePattern))
	{
		seq_grooveTrack = trackNr;
		seq_groovePattern = pattern;
		activeParameters[PAR_TRACK_TPL_SAVE] = 0;
		activeParameters[PAR_GEN_UND] = 0;
	}
	seq_loadGenParams(trackNr);	//LICHOMAT v0.8: the generator's sub-pages
}
//------------------------------------------------------------------------------
/** LICHOMAT v0.2: a track page parameter edited, as its menu value */
void seq_setGrooveParam(uint8_t trackNr, uint8_t pattern, uint16_t paramNr, uint8_t value)
{
	if((trackNr >= NUM_TRACKS) || (pattern >= NUM_PATTERN)) return;
	TrackGroove *g = &seq_patternSet.groove[pattern][trackNr];
	switch(paramNr)
	{
	case PAR_TRACK_TEMPO:	g->tempo = (int8_t)(value < GROOVE_TEMPO_COUNT ? value - GROOVE_TEMPO_X1 : 0); break;
	case PAR_HUMAN_TIME:	g->humTime = value <= GROOVE_HUM_TIME_MAX ? value : 0; break;
	case PAR_HUMAN_VOL:	g->humVol = value <= GROOVE_HUM_VOL_MAX ? value : 0; break;
	case PAR_TRACK_DELAY:	g->delay = (int8_t)(value <= GROOVE_DELAY_MAX - GROOVE_DELAY_MIN ? value + GROOVE_DELAY_MIN : 0); break;
	//LICHOMAT v0.6: direct calls, the values pass 127 (M17)
	case PAR_TRACK_TPL:	seq_patternSet.tmpl[pattern][trackNr].id = (value < TEMPLATE_COUNT) ? value : 0; break;
	case PAR_TRACK_TPL_AMT:	seq_patternSet.tmpl[pattern][trackNr].amount = (int8_t)((value <= TEMPLATE_AMOUNT_MAX - TEMPLATE_AMOUNT_MIN) ? (int)value - 100 : 0); break;
	//LICHOMAT v0.11: swg, half the template's amount, 100 the triplet; without a template even swing,
	//and 0 takes that out again
	case PAR_RHY_SWING:
	{
		TrackTemplate *t = &seq_patternSet.tmpl[pattern][trackNr];
		const uint8_t v = (value <= 100) ? value : 0;
		const uint8_t id = trackTemplate_checked(*t).id;
		const uint8_t off = (v == 0) && (id <= 1);	//and the next template starts at 100 % again
		t->amount = (int8_t)(off ? 0 : 2 * (int)v - 100);
		t->id = off ? 0 : (id == 0) ? 1 : id;
		break;
	}
	//LICHOMAT v0.7: the fourth screen (V7-15)
	case PAR_TRACK_VTP:	seq_patternSet.vtpl[pattern][trackNr].id = (value < VEL_TEMPLATE_COUNT) ? value : 0; break;
	case PAR_TRACK_VDP:	seq_patternSet.vtpl[pattern][trackNr].amount = (int8_t)((value <= TEMPLATE_AMOUNT_MAX - TEMPLATE_AMOUNT_MIN) ? (int)value - 100 : 0); break;
	default: break;
	}
	preset_touchTimer(PRESET_PAT_TIMER);	//LICHOMAT v0.11: autosave, as a step toggled on the panel
	//LICHOMAT v0.11: swg, tpl and amt are the same two bytes
	const TrackTemplate tp = trackTemplate_checked(seq_patternSet.tmpl[pattern][trackNr]);
	activeParameters[PAR_TRACK_TPL] = tp.id;
	activeParameters[PAR_TRACK_TPL_AMT] = (uint8_t)(tp.amount + 100);
	activeParameters[PAR_RHY_SWING] = (tp.id != 0) ? (uint8_t)((tp.amount + 101) / 2) : 0;
}
//------------------------------------------------------------------------------
/** LICHOMAT v0.3: the slide flag of a step (bit 7 of Step.prob, plan D23), probability kept */
void seq_setStepSlide(uint8_t pattern, uint8_t track, uint8_t step, uint8_t on)
{
	if((pattern >= NUM_PATTERN) || (track >= NUM_TRACKS)
			|| (step >= sizeof seq_patternSet.seq_subStepPattern[0][0] / sizeof(Step))) return;
	Step *s = &seq_patternSet.seq_subStepPattern[pattern][track][step];
	s->prob = (uint8_t)(on ? (s->prob | STEP_SLIDE_FLAG) : (s->prob & STEP_PROB_MASK));
}
//------------------------------------------------------------------------------
/** LICHOMAT v0.3: the step page's probability or condition (7 bits), slide flag kept */
void seq_setStepProbKeepSlide(uint8_t pattern, uint8_t track, uint8_t step, uint8_t prob)
{
	if((pattern >= NUM_PATTERN) || (track >= NUM_TRACKS)
			|| (step >= sizeof seq_patternSet.seq_subStepPattern[0][0] / sizeof(Step))) return;
	Step *s = &seq_patternSet.seq_subStepPattern[pattern][track][step];
	s->prob = (uint8_t)((s->prob & STEP_SLIDE_FLAG) | (prob & STEP_PROB_MASK));
}
//------------------------------------------------------------------------------
/** LICHOMAT v0.6: the step page's mic (PAR_STEP_MICRO = T + 84) from the step's microtiming
 * (spec v0.6 6.1); called with the step's other values when a step is selected */
void seq_loadStepMicro(uint8_t pattern, uint8_t track, uint8_t step)
{
	if((pattern >= NUM_PATTERN) || (track >= NUM_TRACKS) || (step >= NUM_STEPS)) return;
	const int micro = stepMicro(seq_patternSet.seq_stepTiming[pattern][track][step],
			stepFine_get(seq_patternSet.seq_stepFine[pattern][track], step));
	activeParameters[PAR_STEP_MICRO] = (uint8_t)(micro + STEP_MICRO_MAX);
}
//------------------------------------------------------------------------------
/** LICHOMAT v0.6: mic edited, its menu value T + 84 (M14, M17): the canonical split, the
 * flam kept, and shf shows the new coarse part */
void seq_setStepMicro(uint8_t pattern, uint8_t track, uint8_t step, uint8_t value)
{
	if((pattern >= NUM_PATTERN) || (track >= NUM_TRACKS) || (step >= NUM_STEPS)) return;
	StepTiming *t = &seq_patternSet.seq_stepTiming[pattern][track][step];
	const int micro = (value <= 2 * STEP_MICRO_MAX) ? (int)value - STEP_MICRO_MAX : 0;
	//recording writes the same bytes from seq_tick() (TIM2): the shift shares its byte with the
	//flam, the fine part with the neighbouring step
	const uint32_t primask = seq_mailboxLock();
	stepFine_set(seq_patternSet.seq_stepFine[pattern][track], step, stepMicro_split(micro, t));
	const uint8_t shift = t->shift;
	seq_mailboxUnlock(primask);
	activeParameters[PAR_STEP_MICRO] = (uint8_t)(micro + STEP_MICRO_MAX);
	activeParameters[PAR_STEP_SHIFT] = shift;
}
//------------------------------------------------------------------------------
/** LICHOMAT v0.6: shf edited (the menu's message, CortexParser.c): coarse part shift - 7, the
 * fine part kept, T clamped to +-84 and split again (M14); a shift past 14 counts as 0, as
 * the core plays it */
void seq_setStepShift(uint8_t pattern, uint8_t track, uint8_t step, uint8_t shift)
{
	if((pattern >= NUM_PATTERN) || (track >= NUM_TRACKS) || (step >= NUM_STEPS)) return;
	StepTiming *t = &seq_patternSet.seq_stepTiming[pattern][track][step];
	uint8_t *fine = seq_patternSet.seq_stepFine[pattern][track];
	const int coarse = (shift > 14) ? 0 : (int)shift - 7;
	const uint32_t primask = seq_mailboxLock();	//as seq_setStepMicro(): recording writes these bytes
	stepFine_set(fine, step, stepMicro_split(STEP_SHIFT_UNIT * coarse + stepFine_get(fine, step), t));
	seq_mailboxUnlock(primask);
}
//------------------------------------------------------------------------------
/** LICHOMAT v0.6: flm edited (the menu's message, CortexParser.c): the flam's 4 bits of the
 * step's StepTiming byte, whose shift recording writes from seq_tick() (TIM2) */
void seq_setStepFlam(uint8_t pattern, uint8_t track, uint8_t step, uint8_t flam)
{
	if((pattern >= NUM_PATTERN) || (track >= NUM_TRACKS) || (step >= NUM_STEPS)) return;
	const uint32_t primask = seq_mailboxLock();
	seq_patternSet.seq_stepTiming[pattern][track][step].flam = flam & 0x0Fu;
	seq_mailboxUnlock(primask);
}
//------------------------------------------------------------------------------
/** LICHOMAT v0.6: mic's value (T + 84) of a step of track in pattern as tenths of a ms at the
 * tempo seq_getBpm() and the track's tempo, rounded half away from zero (spec v0.6 M16) */
int32_t seq_stepMicroTenthsMs(uint8_t track, uint8_t pattern, uint8_t value)
{
	const uint16_t bpm = seq_getBpm();
	if((track >= NUM_TRACKS) || (pattern >= NUM_PATTERN) || (bpm == 0)) return 0;
	//T/96 of a step of L/96 sixteenths of 15,000/bpm ms: T L 15625 / (bpm 960) tenths
	const int32_t num = ((int32_t)value - STEP_MICRO_MAX) * (int32_t)seq_stepTicks(track, pattern) * 15625;
	const int32_t den = (int32_t)bpm * 960;
	return num >= 0 ? (2 * num + den) / (2 * den) : -((-2 * num + den) / (2 * den));
}
//------------------------------------------------------------------------------
/** LICHOMAT v0.7 (plan v0.7 V7-3): own template slot from t, with interrupts masked: the core
 * reads seq_userTemplates in place from seq_tick() (TIM2) */
void seq_setUserTemplate(uint8_t slot, const UserTemplate *t)
{
	if((slot >= USER_TEMPLATES) || (t == NULL)) return;
	const uint32_t primask = seq_mailboxLock();
	seq_userTemplates[slot] = *t;
	seq_mailboxUnlock(primask);
}
//------------------------------------------------------------------------------
/** LICHOMAT v0.7: all own templates from t (USER_TEMPLATES of them), as seq_setUserTemplate() */
void seq_setUserTemplates(const UserTemplate *t)
{
	if(t == NULL) return;
	const uint32_t primask = seq_mailboxLock();
	memcpy(seq_userTemplates, t, sizeof seq_userTemplates);
	seq_mailboxUnlock(primask);
}
//------------------------------------------------------------------------------
/** LICHOMAT v0.7: every own template empty: a new project, a project without USERTPL.LCH */
void seq_clearUserTemplates(void)
{
	const uint32_t primask = seq_mailboxLock();
	memset(seq_userTemplates, 0, sizeof seq_userTemplates);
	seq_mailboxUnlock(primask);
}
//------------------------------------------------------------------------------
/** LICHOMAT v0.7 (V7-6..V7-10, Q36): own template slot from steps 1-16 of track in pattern, as
 * they play: the timing part is each step's microtiming T plus the track's timing template at
 * that position (x1), clamped to +-84; the velocity part its volume through the track's velocity
 * template, in dB below the loudest of those steps (seqc_velDb()). A step that is off, or past
 * the track's length, gives 0 and 0 dB. With no step on the slot is empty. Returns the number of
 * steps taken */
uint8_t seq_captureUserTemplate(uint8_t trackNr, uint8_t pattern, uint8_t slot)
{
	if((trackNr >= NUM_TRACKS) || (pattern >= NUM_PATTERN) || (slot >= USER_TEMPLATES)) return 0;
	uint8_t len = seq_patternSet.length[pattern][trackNr];
	if(len == 0) len = 16;
	else if(len > NUM_STEPS) len = NUM_STEPS;
	UserTemplate u;
	memset(&u, 0, sizeof u);
	const TrackTemplate tp = seq_patternSet.tmpl[pattern][trackNr];	//Q36: what plays
	const TrackTemplate vt = seq_patternSet.vtpl[pattern][trackNr];
	uint8_t on[TEMPLATE_STEPS], heard[TEMPLATE_STEPS];
	uint8_t loudest = 0, n = 0;
	for(uint8_t s = 0; s < TEMPLATE_STEPS; s++)
	{
		on[s] = (uint8_t)((s < len) && seq_intIsMainStepActive(trackNr, s, pattern));
		if(!on[s]) continue;
		n++;
		//LICHOMAT v0.7: the shift and the fine part are read unmasked, as seq_loadStepMicro() reads
		//them; recording writes them from seq_tick() (TIM2), so a capture while the same step is
		//being recorded can mix its old and new parts (quality review of group B)
		int micro = stepMicro(seq_patternSet.seq_stepTiming[pattern][trackNr][s],
				stepFine_get(seq_patternSet.seq_stepFine[pattern][trackNr], s)) + seqc_templateTicksAt(tp, s);
		if(micro > STEP_MICRO_MAX) micro = STEP_MICRO_MAX;
		if(micro < -STEP_MICRO_MAX) micro = -STEP_MICRO_MAX;
		u.timing[s] = (int8_t)micro;
		heard[s] = seqc_templateVelAt(seq_patternSet.seq_subStepPattern[pattern][trackNr][s].volume & 0x7F, vt, s);
		if(heard[s] > loudest) loudest = heard[s];
	}
	for(uint8_t s = 0; s < TEMPLATE_STEPS; s++)
		if(on[s])
			u.vel[s] = seqc_velDb(heard[s], loudest);
	seq_setUserTemplate(slot, &u);
	return n;
}
//------------------------------------------------------------------------------
/** LICHOMAT v0.7 (V7-14): the clear page's micro: every step of track in pattern to T 0, shift
 * 7 and fine 0, its flam kept; the track's templates stay. Each step with interrupts masked, as
 * seq_setStepShift(): recording writes these bytes from seq_tick() */
void seq_clearTrackMicro(uint8_t trackNr, uint8_t pattern)
{
	if((trackNr >= NUM_TRACKS) || (pattern >= NUM_PATTERN)) return;
	StepTiming *tm = seq_patternSet.seq_stepTiming[pattern][trackNr];
	uint8_t *fine = seq_patternSet.seq_stepFine[pattern][trackNr];
	for(uint8_t s = 0; s < NUM_STEPS; s++)
	{
		const uint32_t primask = seq_mailboxLock();
		tm[s].shift = SEQC_SHIFT_CENTER;
		stepFine_set(fine, s, 0);
		seq_mailboxUnlock(primask);
	}
}
//------------------------------------------------------------------------------
/** LICHOMAT v0.8: step s's fine nibble as stored, for a copy byte for byte: stepFine_get() reads
 * -8, -7, +6 and +7 as 0, and the generator's style 0 keeps them (PatternGen.c pg_fine()) */
static int8_t seq_rawFine(const uint8_t *fine, uint8_t s)
{
	return (int8_t)((fine[(s >> 1) & 31u] >> ((s & 1u) * 4u)) & 0x0Fu);
}
//------------------------------------------------------------------------------
/** LICHOMAT v0.8: step s of t into track trackNr of pattern: its step, timing, fine nibble as stored
 * and main-step bit; the caller masks interrupts */
static void seq_putStep(uint8_t trackNr, uint8_t pattern, const PatternGenTrack *t, uint8_t s)
{
	seq_patternSet.seq_subStepPattern[pattern][trackNr][s] = t->step[s];
	seq_patternSet.seq_stepTiming[pattern][trackNr][s] = t->timing[s];
	stepFine_set(seq_patternSet.seq_stepFine[pattern][trackNr], s, seq_rawFine(t->fine, s));
	seq_setMainStep(pattern, trackNr, s, (uint8_t)((t->on[s >> 4] >> (s & 15u)) & 1u));
}
//------------------------------------------------------------------------------
/** LICHOMAT v0.8 (quality review of group C): the same into patternBackupBuffer's track trackNr */
static void seq_putBackupStep(uint8_t trackNr, const PatternGenTrack *t, uint8_t s)
{
	patternBackupBuffer.seq_subStepPattern[trackNr][s] = t->step[s];
	memcpy(&patternBackupBuffer.seq_stepTiming[trackNr][s], &t->timing[s], sizeof t->timing[s]);
	stepFine_set(patternBackupBuffer.seq_stepFine[trackNr], s, seq_rawFine(t->fine, s));
	uint16_t *bar = &patternBackupBuffer.seq_mainSteps[s >> 4][trackNr];
	*bar = (uint16_t)((*bar & ~(1u << (s & 15u))) | (((t->on[s >> 4] >> (s & 15u)) & 1u) << (s & 15u)));
}
//------------------------------------------------------------------------------
/** LICHOMAT v0.8 (G12, G13, review and quality review of group C): track t into pattern, step by
 * step and then its length, each with interrupts masked as seq_clearTrackMicro(): seq_tick() reads
 * the steps, and recording writes them. played: pattern played when t was read; changes:
 * seq_patternChanges then. A pattern change in seq_tick() puts the backup over the pattern that
 * played and the next pattern into the backup: when pattern played and no longer does, or (spec
 * §11) it was reloaded, the same number, the write stops (0), so no half written track stays in it;
 * when it did not play and now does, the backup takes the rest too, so it holds the whole track. 1
 * when written. The generator's write-back (own: the steps it wrote, kept with pattern as the track's
 * mask) and und (own NULL: the mask emptied); spec §11: in the length's masked section, so a pattern
 * change after it empties the mask in seq_setPendingPatternActive() */
static uint8_t seq_putTrack(uint8_t trackNr, uint8_t pattern, const PatternGenTrack *t, uint8_t played, uint8_t changes,
	const uint64_t *own)
{
	for(uint8_t s = 0; s <= NUM_STEPS; s++)
	{
		const uint32_t primask = seq_mailboxLock();
		const uint8_t plays = (pattern == seq_activePattern);
		if(played && (!plays || (seq_patternChanges != changes)))	//LICHOMAT v0.8 (spec §11): a reload too
		{
			seq_mailboxUnlock(primask);
			return 0;
		}
		if(s < NUM_STEPS)
			seq_putStep(trackNr, pattern, t, s);
		else
		{
			seq_patternSet.length[pattern][trackNr] = t->length;	// the length last
			seq_forgetTrackRhythm(trackNr, pattern);	//LICHOMAT v0.11
			if(own)	//LICHOMAT v0.8 (spec §11): with it, the steps the generator wrote, in this pattern
			{
				seq_genPattern[trackNr] = pattern;
				seq_genOwn[trackNr] = *own;
			}
			else	// und, also when the mask is another pattern's (spec §11 as written)
				seq_genOwn[trackNr] = 0;
		}
		if(!played && plays)	// it started to play during the write
		{
			if(s < NUM_STEPS)
				seq_putBackupStep(trackNr, t, s);
			else
				patternBackupBuffer.length[trackNr] = t->length;
		}
		seq_mailboxUnlock(primask);
	}
	return 1;
}
//------------------------------------------------------------------------------
/** LICHOMAT v0.8 (G4, G12): track in pattern regenerated from its settings; the source is the
 * same pattern's track src (as patternGen_checked() reads it), read in place (the core reads none
 * when src is the track); the current track a copy on the stack. Spec §11: the core gets the steps
 * the track's last completed write wrote when that was into pattern (else none), and a completed
 * write keeps the steps it wrote */
uint8_t seq_generateTrack(uint8_t trackNr, uint8_t pattern)
{
	if((trackNr >= NUM_TRACKS) || (pattern >= NUM_PATTERN)) return 0;
	//quality review of group C: whether pattern plays, before the track is read: a pattern change
	//from here on, also while the generator runs, makes the write stop (seq_putTrack()); spec §11:
	//a reload too, by the count of pattern changes
	const uint8_t played = (pattern == seq_activePattern);
	const uint8_t changes = seq_patternChanges;
	const uint8_t srcNr = patternGen_checked(seq_gen[trackNr]).src;
	PatternGenTrack t;
	PatternGenSource src;
	memcpy(t.step, seq_patternSet.seq_subStepPattern[pattern][trackNr], sizeof t.step);
	memcpy(t.timing, seq_patternSet.seq_stepTiming[pattern][trackNr], sizeof t.timing);
	memcpy(t.fine, seq_patternSet.seq_stepFine[pattern][trackNr], sizeof t.fine);
	t.length = seq_patternSet.length[pattern][trackNr];
	src.step = seq_patternSet.seq_subStepPattern[pattern][srcNr];
	src.length = seq_patternSet.length[pattern][srcNr];
	for(uint8_t b = 0; b < NUM_BARS; b++)
	{
		t.on[b] = seq_patternSet.seq_mainSteps[b][pattern][trackNr];
		src.on[b] = seq_patternSet.seq_mainSteps[b][pattern][srcNr];
	}
	uint64_t own = (pattern == seq_genPattern[trackNr]) ? seq_genOwn[trackNr] : 0u;	//LICHOMAT v0.8 (spec §11)
	const uint8_t f = patternGen_generate(&seq_gen[trackNr], trackNr, &src, &t, &own);
	if(f & PG_WROTE)
	{
		if(!seq_putTrack(trackNr, pattern, &t, played, changes, &own))	// keeps the pattern and the mask
			return 0;	// the pattern stopped playing or was reloaded: it is its backup again
		preset_touchTimer(PRESET_PAT_TIMER);	// autosave, as a step toggled on the panel
	}
	return f;
}
//------------------------------------------------------------------------------
/** LICHOMAT v0.8 (spec §11): typ's defaults into track trackNr's settings, read on its track in pattern as
 * it is: hat or prc on the user's accents (as it plays, outside the track's mask) start at style 0. A
 * frame of its own, gone before seq_generateTrack() runs */
__attribute__((noinline)) static void seq_genTypeDefaults(uint8_t trackNr, uint8_t pattern, uint8_t typ)
{
	PatternGenSource cur = { seq_patternSet.seq_subStepPattern[pattern][trackNr], { 0, 0, 0, 0 },
		seq_patternSet.length[pattern][trackNr] };
	for(uint8_t b = 0; b < NUM_BARS; b++)
		cur.on[b] = seq_patternSet.seq_mainSteps[b][pattern][trackNr];
	patternGen_typeDefaults(typ, &seq_gen[trackNr], &cur, (pattern == seq_genPattern[trackNr]) ? seq_genOwn[trackNr] : 0u);
}
//------------------------------------------------------------------------------
/** LICHOMAT v0.8 (G2, G4): a generator parameter of the track page as its menu value, a value
 * past its range the default; another typ loads its type's values (spec §3), a typ past prp is ---
 * (spec §9). With typ set a changed value regenerates the track in pattern; the stored value again
 * changes nothing (und is the click's: menu.c) */
uint8_t seq_setGenParam(uint8_t trackNr, uint8_t pattern, uint16_t paramNr, uint8_t value)
{
	if((trackNr >= NUM_TRACKS) || (pattern >= NUM_PATTERN)) return 0;
	PatternGenSettings *g = &seq_gen[trackNr];
	const PatternGenSettings was = *g;
	switch(paramNr)
	{
	case PAR_GEN_TYP:
	{
		const uint8_t typ = (value < PG_TYPES) ? value : PG_TYPE_OFF;
		if(typ == g->typ)	// the same typ: no type values loaded (below: no change)
			break;
		seq_genTypeDefaults(trackNr, pattern, typ);	//LICHOMAT v0.8 (spec §11): style 0 on the user's accents
		seq_loadGenParams(trackNr);	// the screens show the type's values, the style loaded too
		if(typ == PG_TYPE_OFF)
			seq_genOwn[trackNr] = 0;	//LICHOMAT v0.8 (spec §11): accents edited at --- are the user's
		break;
	}
	case PAR_GEN_STY: g->sty = (value <= PG_STY_MAX) ? value : 0; break;
	case PAR_GEN_DEN: g->den = (value <= PG_DEN_MAX) ? value : 0; break;
	case PAR_GEN_LEV: g->lev = (int8_t)((value <= -PG_LEV_MIN) ? (int)value + PG_LEV_MIN : 0); break;
	case PAR_GEN_VAR: g->var = (int8_t)((value <= 2 * PG_VAR_MAX) ? (int)value - PG_VAR_MAX : 0); break;
	case PAR_GEN_NOT: g->note = (int8_t)((value <= 2 * PG_NOTE_MAX) ? (int)value - PG_NOTE_MAX : 0); break;
	case PAR_GEN_SED: g->sed = (value <= PG_SED_MAX) ? value : 0; break;
	case PAR_GEN_SRC: g->src = (value < NUM_TRACKS) ? value : 0; break;
	case PAR_GEN_SHF: g->shf = (int8_t)((value <= 2 * PG_SHF_MAX) ? (int)value - PG_SHF_MAX : 0); break;
	default: return 0;
	}
	//quality review of group C: stored as they play (patternGen_checked(): sty within the type's
	//styles), and the screens show that when the check moved the value
	const PatternGenSettings set = *g;
	*g = patternGen_checked(set);
	if(memcmp(&set, g, sizeof set))
		seq_loadGenParams(trackNr);
	//review of group C: a knob or the encoder at the end of a range writes the stored value again:
	//no change, so no regeneration and no autosave, and the hand edits stay; but the settings follow
	//the track, so on another pattern than the one last generated into it generates there
	if(!memcmp(&was, g, sizeof was) && (pattern == seq_genPattern[trackNr]))
		return 0;
	return (g->typ != PG_TYPE_OFF) ? seq_generateTrack(trackNr, pattern) : 0;
}
//------------------------------------------------------------------------------
/** LICHOMAT v0.8 (G13): und: track in pattern back to the backup, the last saved or loaded state,
 * only while pattern plays: each step checks it with interrupts masked, since a pattern change in
 * seq_tick() swaps the backup. The fine nibbles as stored; the settings (typ) stay; spec §11: no
 * step is the generator's any more. 1 when done */
uint8_t seq_genUndo(uint8_t trackNr, uint8_t pattern)
{
	if((trackNr >= NUM_TRACKS) || (pattern >= NUM_PATTERN)) return 0;
	PatternGenTrack t;	// the backup's track; a pattern change meanwhile stops the write below
	const uint8_t changes = seq_patternChanges;	//LICHOMAT v0.8 (spec §11): and a reload
	memcpy(t.step, patternBackupBuffer.seq_subStepPattern[trackNr], sizeof t.step);
	memcpy(t.timing, patternBackupBuffer.seq_stepTiming[trackNr], sizeof t.timing);
	memcpy(t.fine, patternBackupBuffer.seq_stepFine[trackNr], sizeof t.fine);
	for(uint8_t b = 0; b < NUM_BARS; b++)
		t.on[b] = patternBackupBuffer.seq_mainSteps[b][trackNr];
	t.length = patternBackupBuffer.length[trackNr];
	if(!seq_putTrack(trackNr, pattern, &t, 1, changes, NULL))	// only while pattern plays, not reloaded; no mask
		return 0;
	preset_touchTimer(PRESET_PAT_TIMER);
	return 1;
}
//------------------------------------------------------------------------------
/** LICHOMAT v0.11: seqc_nextLine() for the main loop: no step boundary falls inside it */
uint32_t seq_nextLine(uint8_t unit, uint8_t least)
{
	const uint32_t primask = seq_mailboxLock();
	const uint32_t line = seqc_nextLine(unit, least);
	seq_mailboxUnlock(primask);
	return line;
}
//------------------------------------------------------------------------------
uint8_t seq_undoAll(void)
{
	uint8_t n = 0;
	const uint8_t pattern = seq_activePattern;
	for(uint8_t t = 0; t < NUM_TRACKS; t++)
		n = (uint8_t)(n + seq_genUndo(t, pattern));
	return n;
}
//------------------------------------------------------------------------------
/** LICHOMAT v0.2: move every step of the track in pattern one step later (dir +1) or
 * earlier (-1) within the track length: the step data (volume, probability or condition,
 * note, p-locks), the step timing (flam, shift) and, v0.6, the fine part and the main-step
 * bit move together, the step at one end wraps to the other, and the steps past the length
 * stay */
void seq_rotateTrack(uint8_t trackNr, uint8_t pattern, int8_t dir)
{
	if((trackNr >= NUM_TRACKS) || (pattern >= NUM_PATTERN) || ((dir != 1) && (dir != -1))) return;
	uint8_t len = seq_patternSet.length[pattern][trackNr];
	if(len == 0) len = 16;
	else if(len > NUM_STEPS) len = NUM_STEPS;
	if(len < 2) return;
	seq_forgetTrackRhythm(trackNr, pattern);	//LICHOMAT v0.11: the steps move with their levels
	Step *s = seq_patternSet.seq_subStepPattern[pattern][trackNr];
	StepTiming *tm = seq_patternSet.seq_stepTiming[pattern][trackNr];
	uint8_t *fine = seq_patternSet.seq_stepFine[pattern][trackNr];	//LICHOMAT v0.6: the fine part moves with its step (M13)
	const uint8_t wrap = (dir > 0) ? (uint8_t)(len - 1) : 0;
	const Step keep = s[wrap];
	const StepTiming keepTiming = tm[wrap];
	const int8_t keepFine = stepFine_get(fine, wrap);
	const uint8_t keepOn = seq_intIsMainStepActive(trackNr, wrap, pattern);
	if(dir > 0)
	{
		for(uint8_t i = (uint8_t)(len - 1); i > 0; i--)
		{
			s[i] = s[i-1];
			tm[i] = tm[i-1];
			stepFine_set(fine, i, stepFine_get(fine, (uint8_t)(i-1)));
			seq_setMainStep(pattern, trackNr, i, seq_intIsMainStepActive(trackNr, (uint8_t)(i-1), pattern));
		}
		s[0] = keep;
		tm[0] = keepTiming;
		stepFine_set(fine, 0, keepFine);
		seq_setMainStep(pattern, trackNr, 0, keepOn);
	}
	else
	{
		for(uint8_t i = 0; i + 1 < len; i++)
		{
			s[i] = s[i+1];
			tm[i] = tm[i+1];
			stepFine_set(fine, i, stepFine_get(fine, (uint8_t)(i+1)));
			seq_setMainStep(pattern, trackNr, i, seq_intIsMainStepActive(trackNr, (uint8_t)(i+1), pattern));
		}
		s[len-1] = keep;
		tm[len-1] = keepTiming;
		stepFine_set(fine, (uint8_t)(len - 1), keepFine);
		seq_setMainStep(pattern, trackNr, (uint8_t)(len - 1), keepOn);
	}
}
