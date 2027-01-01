/*
 * sequencer.h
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


#ifndef SEQUENCER_H_
#define SEQUENCER_H_



#include "stm32f7xx_hal.h"
#include "Soundengine/globals.h"
#include "Preset/SeqStep.h"
#include "Parameters.h"

 /**<
  * we have 6 voices
  * 3 drums
  * 1 snare/claps
  * 1 cymbal/snare
  * 1 hiHat
  * track 7 is the open hh... it triggers the hihat voice but with longer decay. it chokes the closed hihat*/
#define NUM_TRACKS 7
#define NUM_PATTERN 16*4 //8
#define NUM_STEPS 64
#define NUM_BARS 4	//since we access main steps as 64 bit union, other values than 4 will break the union approach
#define MAX_PATTERN 64

#define MAX_SONG_LENGTH 64
#define SONG_END MAX_PATTERN
#define SONG_LOOP SONG_END+1

#define SEQ_DEFAULT_NOTE 60

#define STEP_ACTIVE_MASK 0x80
#define STEP_VOLUME_MASK 0x7f

// **PATROT these are not used anymore
//#define PATTERN_END_MASK 0x7f
//#define PATTERN_END 0x80

//#define SEQ_NEXT_RANDOM 		64
//#define SEQ_NEXT_RANDOM_PREV 	65

#define ROLL_VOLUME 100

enum Seq_QuantisationEnum
{
	NO_QUANTISATION,
	QUANT_8,
	QUANT_16,
	QUANT_32,
	QUANT_64,
};
/*
typedef struct StepStruct
{
	uint8_t 	volume;		// 0-127 volume -> 0x7f => lower 7 bit, upper bit => active
	uint8_t  	prob;		//step probability (todo we have one free bit here)
	uint8_t		note;		//midi note value 0-127 -> 0x7f, todo upper bit is now free for other usages

	//parameter automation
	uint8_t 	param1Nr;
	uint8_t 	param1Val;

	uint8_t 	param2Nr;
	uint8_t 	param2Val;

}Step;
*/

typedef union
{
	uint16_t word[NUM_BARS];
	uint64_t quadword;
}ActiveSteps;

/*
typedef struct PatternSettingsStruct
{
	uint8_t 	changeBar;		// change on every Nth bar to the next pattern
	uint8_t  	nextPattern;	// [0:65] (0-63) are the 64 patterns, (64) is random previous, (65) is random all
}PatternSetting;
*/



typedef struct PatternSetStruct
{
	Step seq_subStepPattern[NUM_PATTERN][NUM_TRACKS][NUM_STEPS];	//contains step data
	StepTiming seq_stepTiming[NUM_PATTERN][NUM_TRACKS][NUM_STEPS];
	uint16_t seq_mainSteps[NUM_BARS][NUM_PATTERN][NUM_TRACKS];		//bits represent if step is active
	//PatternSetting seq_patternSettings[NUM_PATTERN];				//pattern chaining info
	uint8_t length[NUM_PATTERN][NUM_TRACKS];	//only used in euklid generator?
	uint8_t shuffle[NUM_PATTERN];
	uint8_t kitNr[NUM_PATTERN];
	TrackGroove groove[NUM_PATTERN][NUM_TRACKS];	//LICHOMAT v0.2: tempo, humanize, delay (file extension block)
	uint8_t seq_stepFine[NUM_PATTERN][NUM_TRACKS][STEP_FINE_BYTES];	//LICHOMAT v0.6: the steps' fine microtiming, a nibble each (SeqStepTypes.h, block 2)
	TrackTemplate tmpl[NUM_PATTERN][NUM_TRACKS];	//LICHOMAT v0.6: groove template and amount (block 2)
	TrackTemplate vtpl[NUM_PATTERN][NUM_TRACKS];	//LICHOMAT v0.7: velocity template and depth (block 3, plan v0.7 V7-2)
}PatternSet;

typedef struct PatternBackupBufferStruct
{
	Step seq_subStepPattern[NUM_TRACKS][NUM_STEPS];	//contains step data
	uint8_t seq_stepTiming[NUM_TRACKS][NUM_STEPS];
	uint16_t seq_mainSteps[NUM_BARS][NUM_TRACKS];		//bits represent if step is active
	//PatternSetting seq_patternSettings[NUM_PATTERN];				//pattern chaining info
	uint8_t length[NUM_TRACKS];	//only used in euklid generator?
	uint8_t shuffle;
	uint8_t kitNr;
	TrackGroove groove[NUM_TRACKS];
	uint8_t seq_stepFine[NUM_TRACKS][STEP_FINE_BYTES];	//LICHOMAT v0.6
	TrackTemplate tmpl[NUM_TRACKS];
	TrackTemplate vtpl[NUM_TRACKS];	//LICHOMAT v0.7
}PatternBackupBuffer;

/*
typedef struct TempPatternStruct
{
	Step seq_subStepPattern[NUM_TRACKS][NUM_STEPS];
	uint16_t seq_mainSteps[NUM_BARS][NUM_TRACKS];
	//PatternSetting seq_patternSettings;
	uint8_t length[NUM_TRACKS]; // only used for length
}TempPattern;
*/
extern uint8_t seq_activePattern;
extern uint8_t seq_pendingPattern;

//extern PatternSet* seq_activePatternSetPtr;

//I think this is a doomed approach and not fully implemented
//leave it to 0 and remove me in the future!!!
#define USE_PATTERN_EDIT_BUFFER 0


#if USE_PATTERN_EDIT_BUFFER
	extern PatternSet seq_patterns;
#else
	extern PatternSet seq_patternSet;
#endif

//used as a Pattern Backup Buffer
//keeps a copy of the pattern state when it was loaded
//when current pattern is saved to a new slot or changed without being saved, buffer is used to restore original state
extern PatternBackupBuffer patternBackupBuffer;
//extern TempPattern seq_tmpPattern;



/* array holding the song data
 * just a list of pattern numbers that are played one after another
 */
//#define NO_PRELOAD_PENDING 0xFF
extern uint8_t seq_songData[NUM_KIT_SLOTS][MAX_SONG_LENGTH];
extern uint8_t *seq_activeSong;
extern uint8_t seq_songPositionPointer;
//extern uint8_t seq_bankPreloadPendingFlag;			//pattern bank can't be switched in Audio/Seq IRQ
												//so the IRQ sets this flag to let the mainloop do the pre loading

extern uint8_t seq_selectedStep;

extern uint8_t seq_resetBarOnPatternChange;
//------------------------------------------------------------------------------
uint8_t seq_isAutomationStepArmed();
//------------------------------------------------------------------------------
void seq_triggerVoice(uint8_t voiceNr, uint8_t vol, uint8_t note);
//------------------------------------------------------------------------------
void seq_setShuffle(float shuffle);
//------------------------------------------------------------------------------
void seq_setTrackLength(uint8_t trackNr, uint8_t length);
//------------------------------------------------------------------------------
uint8_t seq_getTrackLength(uint8_t trackNr);
//------------------------------------------------------------------------------
//void seq_setTrackRotation(uint8_t trackNr, const uint8_t rot);
//------------------------------------------------------------------------------
//uint8_t seq_getTrackRotation(uint8_t trackNr);
//------------------------------------------------------------------------------
//void seq_activateTmpPattern();
//------------------------------------------------------------------------------
void seq_init();
//------------------------------------------------------------------------------
void seq_loadGrooveParams(uint8_t trackNr, uint8_t pattern);	//LICHOMAT v0.2: the track page's second screen
void seq_setGrooveParam(uint8_t trackNr, uint8_t pattern, uint16_t paramNr, uint8_t value);
/** LICHOMAT v0.11: a knob of the rhythm page: PAR_RHY_CLAVE, PAR_EUKLID_LENGTH, _STEPS (hits) or
 * _ROTATION as the menu's value; the track plays it at once and the other three follow */
void seq_setRhythm(uint8_t trackNr, uint8_t pattern, uint16_t paramNr, uint8_t value);
/** LICHOMAT v0.11: pattern was loaded: what the rhythm page kept of its tracks is another pattern's */
void seq_forgetRhythm(uint8_t pattern);
void seq_forgetTrackRhythm(uint8_t trackNr, uint8_t pattern);
void seq_rotateTrack(uint8_t trackNr, uint8_t pattern, int8_t dir);	//LICHOMAT v0.2: SHIFT + step 1/2
void seq_loadStepMicro(uint8_t pattern, uint8_t track, uint8_t step);	//LICHOMAT v0.6: the step page's mic (spec v0.6 6.1)
void seq_setStepMicro(uint8_t pattern, uint8_t track, uint8_t step, uint8_t value);
void seq_setStepShift(uint8_t pattern, uint8_t track, uint8_t step, uint8_t shift);
void seq_setStepFlam(uint8_t pattern, uint8_t track, uint8_t step, uint8_t flam);	//LICHOMAT v0.6: the step page's flm, masked against recording
int32_t seq_stepMicroTenthsMs(uint8_t track, uint8_t pattern, uint8_t value);
//LICHOMAT v0.7: the project's own templates us1..us4 (plan v0.7 V7-6, V7-12); the core reads them in place
extern UserTemplate seq_userTemplates[USER_TEMPLATES];
void seq_setUserTemplate(uint8_t slot, const UserTemplate *t);
void seq_setUserTemplates(const UserTemplate *t);
void seq_clearUserTemplates(void);
uint8_t seq_captureUserTemplate(uint8_t trackNr, uint8_t pattern, uint8_t slot);
void seq_clearTrackMicro(uint8_t trackNr, uint8_t pattern);	//LICHOMAT v0.7: the clear page's micro (V7-14)
//LICHOMAT v0.8: the pattern generator (plan v0.8 Task 4, G4, G12, G13): a track page parameter of the
//generator, with typ set the track regenerated (PG_WROTE | PG_SOFT, PatternGen.h); und from the backup
uint8_t seq_setGenParam(uint8_t trackNr, uint8_t pattern, uint16_t paramNr, uint8_t value);
uint8_t seq_generateTrack(uint8_t trackNr, uint8_t pattern);
uint8_t seq_genUndo(uint8_t trackNr, uint8_t pattern);
/** LICHOMAT v0.9 (plan v0.9 S4): every track of the playing pattern back to its last save or load
 * (seq_genUndo()); the number of tracks it set */
uint8_t seq_undoAll(void);
/** LICHOMAT v0.11: seqc_nextLine() for the main loop */
uint32_t seq_nextLine(uint8_t unit, uint8_t least);
/** LICHOMAT v0.14: the steps' own voi, snd and dub, which are heard with the knob at 0 too: from now on those of targets
 * (PLAY_TARGET_BIT(), playTarget.h) are silent, or heard again; START and another pattern let all of them be heard. For
 * the main loop */
void seq_silenceMixSteps(uint8_t targets, uint8_t silent);
/** 1: one is heard: a step with one of its own played in the last turn of its track, and they are not silent */
uint8_t seq_mixSteps(void);
/** for how many blocks a hit of a voice counts for what its velocity does to the whole mix */
uint32_t seq_voiceTurn(uint8_t voice);
/** the note of the first hit that the playing pattern has for a track, or, if there is none, of its first step */
uint8_t seq_firstNote(uint8_t track);
//LICHOMAT v0.3: the step page's slide flag and probability, each keeping the other (plan D23, D26)
void seq_setStepSlide(uint8_t pattern, uint8_t track, uint8_t step, uint8_t on);
void seq_setStepProbKeepSlide(uint8_t pattern, uint8_t track, uint8_t step, uint8_t prob);
//------------------------------------------------------------------------------
/** call periodically to check if the next step has to be processed */
void seq_tick();
//------------------------------------------------------------------------------
void seq_armAutomationStep(uint8_t stepNr, uint8_t track,uint8_t isArmed);
//------------------------------------------------------------------------------
void seq_setBpm(uint16_t bpm);
//------------------------------------------------------------------------------
uint16_t seq_getBpm();
//------------------------------------------------------------------------------
uint8_t seq_getExtSync();
//------------------------------------------------------------------------------
void seq_setQuantisation(uint8_t value);
//------------------------------------------------------------------------------
void seq_setExtSync(uint8_t isExt);
//------------------------------------------------------------------------------
/** set the PPQ of the clock in jack, 4 or 24; applied by the next seq_tick() */
void seq_setClockInPpq(uint8_t ppq);
//------------------------------------------------------------------------------
/** switch to pattern patNr after the current pattern has finished*/
void seq_setNextPattern(const uint8_t patNr);
//------------------------------------------------------------------------------
void seq_toggleStep(uint8_t voice, uint8_t stepNr, uint8_t patternNr);
//------------------------------------------------------------------------------
void seq_toggleMainStep(uint8_t voice, uint8_t stepNr, uint8_t patternNr);
//------------------------------------------------------------------------------
void seq_setMainStep(uint8_t patternNr, uint8_t voice, uint8_t stepNr, uint8_t onOff);
//------------------------------------------------------------------------------
//void seq_setStep(uint8_t voice, uint8_t stepNr, uint8_t onOff);
//------------------------------------------------------------------------------
void seq_resetPosition();
//------------------------------------------------------------------------------
void seq_setRunning(uint8_t isRunning);
//------------------------------------------------------------------------------
void seq_setSongModeEnabled(uint8_t onOff);
//------------------------------------------------------------------------------
void seq_addPatternToSong(uint8_t patternNr);
//------------------------------------------------------------------------------
void seq_deleteRow();
//------------------------------------------------------------------------------
void seq_insertRow();
//------------------------------------------------------------------------------
uint8_t seq_isRunning();
//------------------------------------------------------------------------------
uint8_t seq_isStepActive(uint8_t voice, uint8_t stepNr, uint8_t patternNr);
//------------------------------------------------------------------------------
uint8_t seq_isMainStepActive(uint8_t voice, uint8_t mainStepNr, uint8_t pattern);
//------------------------------------------------------------------------------
/** mutes and unmutes a track [0..maxTrack]*/
void seq_setMute(uint8_t trackNr, uint8_t isMuted);
//------------------------------------------------------------------------------
uint8_t seq_isTrackMuted(uint8_t trackNr);
//------------------------------------------------------------------------------
//LICHOMAT v0.3: mute scenes (plan D17-D20)
#define MUTE_SCENES		8
#define MUTE_SCENE_STORED	0x80	/**< bit 7 of a scene: stored */
#define MUTE_SCENE_TRACKS	0x7F	/**< bits 0..6: the muted tracks */
extern uint8_t seq_muteScenes[MUTE_SCENES];
/** all scenes empty, no recall waits */
void seq_clearMuteScenes(void);
/** the current mutes as scene 0..7 (stored); other numbers are ignored */
void seq_storeMuteScene(uint8_t scene);
/** recall a stored scene: while running at the next master boundary at the bar (seqc_barStep()
 * a multiple of 16) or at the step (seq_setMuteSceneQuant()), stopped at once. The latest recall
 * wins. Returns 0 for an empty scene (nothing happens), else 1 */
uint8_t seq_recallMuteSceneAt(uint8_t scene, uint8_t running);
/** seq_recallMuteSceneAt() with the sequencer's run state */
uint8_t seq_recallMuteScene(uint8_t scene);
/** at each master boundary with seqc_barStep(): applies a waiting recall */
void seq_muteSceneBoundary(uint8_t barStep);
/** the count of applied scenes (it wraps) and, in mutes, the latest's mutes */
uint8_t seq_appliedMuteScene(uint8_t *mutes);
/** 0: recalls apply at the bar, 1: at the step (PAR_SCENE_QUANT) */
void seq_setMuteSceneQuant(uint8_t step);
//------------------------------------------------------------------------------
/** send step data to front panel. the whole step struct for one step is transmitted*/
void seq_sendStepInfoToFront(uint16_t stepNr);
//------------------------------------------------------------------------------
//void seq_sendMainStepInfoToFront(uint16_t stepNr);
//------------------------------------------------------------------------------
void seq_setRoll(uint8_t voice, uint8_t onOff);
//------------------------------------------------------------------------------
void seq_setRollRate(uint8_t rate);
//------------------------------------------------------------------------------
/** LICHOMAT v0.3: fill mode for the trig conditions FILL and !FILL, while step 8 is held in the
 * performance mode (plan D16); it applies to the steps generated from now, one step ahead */
void seq_setFill(uint8_t on);
//------------------------------------------------------------------------------
/** add a note to the current pattern position. LICHOMAT v0.6: seq_addNote() and seq_addNoteAt()
 * record only inside seq_tick() (seq_isInTick()), where both callers run: the MIDI parser and the
 * one-shot roll. Anywhere else they record nothing: seqc_recordPlace() reads the core directly */
void seq_addNote(uint8_t trackNr,uint8_t vel, uint8_t note);
void seq_addNoteAt(uint8_t trackNr, uint8_t vel, uint8_t note, uint64_t t);	//LICHOMAT v0.6: at the note's time t, a seqc_time_t (spec v0.6 7.1)
uint64_t seq_noteTime(uint32_t stamp);	//LICHOMAT v0.6: a MIDI stamp on the core's time base (seqc_time_t)
//------------------------------------------------------------------------------
/** write a recorded note into a step: note, velocity, probability 100, main step on (N11) */
void seq_recordNoteAtStep(uint8_t targetPattern, uint8_t trackNr, uint8_t step, uint8_t vel, uint8_t note);
//------------------------------------------------------------------------------
void seq_setRecordingMode(uint8_t active);
//------------------------------------------------------------------------------
void seq_setErasingMode(uint8_t active);
//------------------------------------------------------------------------------
void seq_clearTrack(uint8_t trackNr, uint8_t pattern);
//------------------------------------------------------------------------------
void seq_clearAutomation(uint8_t trackNr, uint8_t pattern, uint8_t automTrack);
//------------------------------------------------------------------------------
void seq_clearPattern(uint8_t pattern);
//------------------------------------------------------------------------------
void seq_copyTrack(uint8_t srcNr, uint8_t dstNr, uint8_t pattern);
//------------------------------------------------------------------------------
void seq_copyPattern(uint8_t src, uint8_t dst);
//------------------------------------------------------------------------------
//selects the automation track (0:1) that is recorded to
void seq_setActiveAutomationTrack(uint8_t trackNr);
//------------------------------------------------------------------------------
void seq_recordAutomation(uint8_t voice, uint8_t dest, uint8_t value);
//------------------------------------------------------------------------------
void seq_copyPatternToBackupBuffer(uint8_t patternNr);
//------------------------------------------------------------------------------
void seq_copyBackupBufferToPattern(uint8_t patternNr);
//------------------------------------------------------------------------------
//void seq_copyEditBufferToRam(uint8_t patternNr);
//------------------------------------------------------------------------------
// send a note off for a channel if there is a note playing on that channel
// if 0xff is specified, send a note off on all channels that have a note playing
void seq_midiNoteOff(uint8_t chan);
//------------------------------------------------------------------------------
void seq_sendMidiNoteOn(const uint8_t channel, const uint8_t note, const uint8_t veloc);
//------------------------------------------------------------------------------
// MIDI Note On and Note Off of a voice (track) on its channel; the Note Off always
// matches the voice's last Note On, also when voices share a channel
void seq_sendVoiceNoteOn(const uint8_t voice, const uint8_t note, const uint8_t veloc);
void seq_sendVoiceNoteOff(const uint8_t voice);
// its Note Off one pulse later, for a Note On the core does not schedule (the one-shot
// roll, the echo of an incoming note); only in the seq_tick() context
void seq_sendVoiceNoteOffLater(const uint8_t voice);
//------------------------------------------------------------------------------
uint8_t seq_getStepIndex(uint8_t trackNr);
//------------------------------------------------------------------------------
PatternSet* get_seq_patternSet_p(void);
uint8_t seq_getActiveAutomationTrack(void);

#endif /* SEQUENCER_H_ */
