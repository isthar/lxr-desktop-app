/*
 * ReverbAlgo.h
 *
 *  Created on: 30.07.2014
 *      Author: julian
 *
 * Copyright (C) 2012-2026 Erica Synths
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * This file is part of the LXR firmware. It is licensed under the GNU General
 * Public License version 3, with the additional permission and terms in
 * NOTICE.md. See LICENSE and NOTICE.md in the root of the repository.
 */

#ifndef REVERBALGO_H_
#define REVERBALGO_H_
#include "Soundengine/globals.h"
#include "Soundengine/config.h"
#include "Soundengine/DSPAudio/FX/FxRamBuffer.h"


#include "Delay.h"
#include "Soundengine/DSPAudio/TiltEq.h"
#include "Soundengine/DSPAudio/FX/VerbTools/AllpassDelay.h"
#include "Soundengine/DSPAudio/1PoleLp.h"
#include "Soundengine/DSPAudio/FX/VerbTools/sinCos.h"
#include "Soundengine/DSPAudio/FX/VerbTools/VerbModDelay.h"
#include "Soundengine/DSPAudio/TiltEq.h"
//#include "shaper.h"

//LICHOMAT v0.4: the reverb's own buffer, 14 units in RAM, so the delay keeps FX_BUFFER (plan D31)
#define REVERB_UNITS 14
extern __fp16 REVERB_RAM[REVERB_UNITS * MAX_ALLPASS_SIZE];


#define MAX_DELAY_SIZE MAX_ALLPASS_SIZE//(0x800)
#define REVERB_HELD 0.99998f	//LICHOMAT v0.15: what a held loop keeps of itself with every round: in ten minutes it loses 1 dB
#define EARLY_TAPS 4
//LICHOMAT v0.14: the longest of the four allpasses at the input, samples: what lies further back in their
//rings the bed uses (atmo_spare())
#define REVERB_INPUT_MOST 379

#define SPIN_SEMI 0


typedef struct ReverbStruct
{
#if SPIN_SEMI
	AllpassDelay apDelay[4][2];
#else
	AllpassDelay apDelay[2];
	AllpassModDelay apModDelay[2];
#endif
	AllpassDelay inputAllpass[4];

#if SPIN_SEMI
	VerbDelay delay[2];
	VerbModDelay modDelay[2];
#else
	VerbDelay delay[4];
#endif
	VerbDelay earlyReflectionDelay;
	VerbDelay preDelay;

	SineCosine lfo;

	float feedback;
	float delayTime;
	float earlyVolume;

	OnePoleFilter lpFeedback;
	OnePoleFilter lpImpulse;

	volatile __fp16 *reverbBufferSram;

	float lastOut;
	float lastOut2;

	TiltEq eq;
	TiltEq eqFb;

	//LICHOMAT v0.4: the right output, the rate and the knobs (plan D36, D42)
	TiltEq eqFbR;		/* the mirrored taps' tilt EQ */
	float inGain;		/* 1, or 0 when frozen */
	float size;			/* s = 0.4..1 on the eight loop units */
	float decay;		/* 0..1, RT60 = 0.3 s * 2^(6 decay) */
	float mod;			/* 0..1 */
	float lastWetL;		/* the last core output, which the half rate interpolates from */
	float lastWetR;
	uint8_t decim;		/* 1 full rate, 2 half rate */
	//LICHOMAT v0.4: freeze (plan D36, A8)
	uint8_t frozen;		/* 1: input 0, feedback -0.3 dB a minute, no loop damping, slow LFO */
	float damp;			/* the loop damping's coefficient of the tone, restored on unfreezing */
	float modDepth;		/* the LFO's depth: mod, frozen max(mod, 0.3) */
	uint8_t tone;		/* tracker Q31: the tone 0..127 of Reverb_setTone(), 255 before it */
	uint8_t fine;		/* LICHOMAT v0.14: 1: the modulated allpasses read between two samples */
	float hold;		/* LICHOMAT v0.14: 0: the loop is as it is set; to 1: it lets nothing go, but for REVERB_HELD */

} Reverb;

void Reverb_init(Reverb *r);
void Reverb_process(Reverb *r, int16_t *fxBuffer,int16_t* outL, int16_t* outR, uint16_t size,  uint8_t channels, float dryWet);
void Reverb_setDelayTime(Reverb *r, float t);
void Reverb_setFeedback(Reverb *r, float fb);
void Reverb_setVariation(Reverb *r, float v);
void Reverb_setComposition(Reverb *r, float c);

//LICHOMAT v0.4: the stereo wet signal of a stereo block in[2*frames], and the knobs of plan D36, D42
void Reverb_processWet(Reverb *r, const int16_t *in, float *wetL, float *wetR, uint16_t frames);
void Reverb_setDecim(Reverb *r, uint8_t decim);
void Reverb_setSize(Reverb *r, float s01);
void Reverb_setDecay(Reverb *r, float d01);
void Reverb_setMod(Reverb *r, float m01);
void Reverb_clearState(Reverb *r);
void Reverb_setFreeze(Reverb *r, uint8_t on);	//LICHOMAT v0.4: plan D36, A8
void Reverb_setTone(Reverb *r, float t01);	//LICHOMAT v0.4: tracker Q31


/*
 * feedback = decay
 * time = pre delay
 * dry/wet = dry/wet
 *
 * size = room size
 * variation = diffusion
 * composition = damping
 */
/*
class AllpassLoopVerb : public Delay
{
public:
	AllpassLoopVerb();
	virtual ~AllpassLoopVerb(){};

private:
	  AllpassDelay<revItg> apDelay[4][2];
	  AllpassDelay<revItg> inputAllpass[4];

	  VerbDelay<revItg,MAX_DELAY_SIZE> delay[2];
	  VerbModDelay<revItg,MAX_DELAY_SIZE> modDelay[2];
	  VerbDelay<revItg,MAX_DELAY_SIZE> earlyReflectionDelay;
	  SineCosine lfo;
	  OnePoleLp lpFeedback;
	  OnePoleLp lpImpulse;

	  float lastOut;

	  Shaper feedbackShaper;

	  volatile revItg *reverbBufferSram;

	  inline revItg add(revItg a, revItg b)
	  {
		  return __QADD(a,b);
	  }

	  inline revItg sub(revItg a, revItg b)
	  {
		  return __QSUB(a,b);
	  }

public:
	void process(int16_t* input1, int16_t* input2);
	void setDelayTime(float t);
	void setComposition(float c);
	void setFeedback(float fb);
	void setVariation(float v);

};

*/

#endif /* REVERBALGO_H_ */
