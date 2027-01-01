/*
 * VelocityModulation.c
 *
 *  Created on: 06.01.2013
 *
 * Copyright (C) 2012-2026 Erica Synths
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * This file is part of the LXR firmware. It is licensed under the GNU General
 * Public License version 3, with the additional permission and terms in
 * NOTICE.md. See LICENSE and NOTICE.md in the root of the repository.
 */



#include "Soundengine/DSPAudio/modulationNode.h"
#include "Soundengine/DSPAudio/DrumVoice.h"
#include "Soundengine/DSPAudio/CymbalVoice.h"
#include "Soundengine/DSPAudio/HiHat.h"
#include "Soundengine/DSPAudio/Snare.h"
#include "Soundengine/Sequencer/sequencer.h"
#include "menu/menu.h"
#include "Soundengine/MIDI/MidiMessages.h"
#include "Soundengine/MIDI/MidiParser.h"
#include "frontPanelParser_ui.h"

INDTCMZ ModulationNode velocityModulators[6];
//LICHOMAT v0.13: a bit for each node, in modNode_resetTargets()'s order, with a target that the nodes
//themselves read: something of an LFO, or a velocity amount. modNode_beginBlock() resets only these
static uint16_t modNode_readByNodes;
//LICHOMAT v0.14: how many blocks ago each velocity modulator had a hit
static INDTCMZ uint32_t modNode_since[6];
#define MODNODE_ALL	0xfffu
//-----------------------------------------------------------------------
static Lfo* modNode_lfo(uint8_t v)
{
	return v < 3 ? &voiceArray[v].lfo : v == 3 ? &snareVoice.lfo : v == 4 ? &cymbalVoice.lfo : &hatVoice.lfo;
}
//-----------------------------------------------------------------------
static uint8_t modNode_isRead(uint16_t dest)
{
	const uintptr_t p = (uintptr_t)parameterArray[dest].ptr;
	if((p >= (uintptr_t)velocityModulators) && (p < (uintptr_t)(velocityModulators + 6)))
		return 1;
	for(uint8_t v=0;v<6;v++)
		if((p >= (uintptr_t)modNode_lfo(v)) && (p < (uintptr_t)(modNode_lfo(v) + 1)))
			return 1;
	return 0;
}

 //-----------------------------------------------------------------------
void modNode_init(ModulationNode* vm)
{
	vm->lastVal = 0;
	vm->amount = 0.f;
	modNode_setDestination(vm,0);
}
//-----------------------------------------------------------------------
static void modNode_setOriginalValueChanged(ModulationNode* vm, uint16_t idx)
{
	// TODO this code is repeated (approximately. not exactly) inside modNode_setDestination. can we combine?


	if(vm->destination == idx) { //parameter is active in this modulator
		const Parameter *p=&parameterArray[idx];

		//LICHOMAT: PAR_NONE, where every node starts, has no pointer: keep the original value (F1)
		if(!p->ptr) {
			return;
		}

			//update orig value
			switch(p->type)
			{
				case TYPE_UINT8:
					vm->originalValue.itg = *((uint8_t*)p->ptr);
					break;

				case TYPE_SPECIAL_F:
					break;

				case TYPE_SPECIAL_P:
				case TYPE_SPECIAL_FILTER_F:
				case TYPE_FLT:
					vm->originalValue.flt = *((float*)p->ptr);
					break;

				case TYPE_UINT32:
					vm->originalValue.itg = *((uint32_t*)p->ptr);
					break;

				default:
					break;
			}
		}
}
//-----------------------------------------------------------------------
// This is called when a user changes a parameter value on the front. It saves
// the new value as originalValue. Since the value changes as modulation happens,
// we need to restore to the original value from time to time
void modNode_originalValueChanged(uint16_t idx)
{
	uint8_t i;
	for(i=0;i<6;i++)
	{
		modNode_setOriginalValueChanged(&velocityModulators[i],idx);
	}

	modNode_setOriginalValueChanged(&voiceArray[0].lfo.modTarget,idx);
	modNode_setOriginalValueChanged(&voiceArray[1].lfo.modTarget,idx);
	modNode_setOriginalValueChanged(&voiceArray[2].lfo.modTarget,idx);
	modNode_setOriginalValueChanged(&snareVoice.lfo.modTarget,idx);
	modNode_setOriginalValueChanged(&cymbalVoice.lfo.modTarget,idx);
	modNode_setOriginalValueChanged(&hatVoice.lfo.modTarget,idx);
}
//-----------------------------------------------------------------------
void modNode_resetTargets()
{
	uint8_t i;
	for(i=0;i<6;i++)
	{
		paramArray_setParameter(velocityModulators[i].destination,velocityModulators[i].originalValue);
	}

	paramArray_setParameter(voiceArray[0].lfo.modTarget.destination,voiceArray[0].lfo.modTarget.originalValue);
	paramArray_setParameter(voiceArray[1].lfo.modTarget.destination,voiceArray[1].lfo.modTarget.originalValue);
	paramArray_setParameter(voiceArray[2].lfo.modTarget.destination,voiceArray[2].lfo.modTarget.originalValue);
	paramArray_setParameter(snareVoice.lfo.modTarget.destination,snareVoice.lfo.modTarget.originalValue);
	paramArray_setParameter(cymbalVoice.lfo.modTarget.destination,cymbalVoice.lfo.modTarget.originalValue);
	paramArray_setParameter(hatVoice.lfo.modTarget.destination,hatVoice.lfo.modTarget.originalValue);


}
//-----------------------------------------------------------------------
//LICHOMAT v0.13: fw 1.7 set every target back to its parameter at the start of a block, and then all twelve
//nodes wrote theirs: work that nothing heard, 1 % of the block. It counts only for a target that the nodes
//read on their way, e.g. the rate of LFO 1 with LFO 2 on it: LFO 1 runs on at the rate of its knob
IN_ITCM_RAM void modNode_beginBlock(void)
{
	const uint16_t reset = modNode_readByNodes;
	if(reset == 0)
		return;
	for(uint8_t i=0;i<12;i++)
		if(reset & (1u << i))
		{
			const ModulationNode* const vm = i < 6 ? &velocityModulators[i] : &modNode_lfo(i - 6)->modTarget;
			paramArray_setParameter(vm->destination, vm->originalValue);
		}
}
//-----------------------------------------------------------------------
IN_ITCM_RAM void modNode_reassignVeloMod()
{
	uint8_t i;
	for(i=0;i<6;i++)
	{
		ModulationNode* const vm = &velocityModulators[i];
		//LICHOMAT v0.14: a voice that is silent does not hear what its last hit has turned, but the whole mix
		//does: a PLAY knob or the DJ filter goes back to where it stands when no hit comes any more
		const uint32_t since = modNode_since[i];
		if(playTarget_onMix(vm->destination) && (since > seq_voiceTurn(i)))
		{
			if(vm->lastVal == 0.5f)
				continue;		//it has gone back; what a step does there stays
			vm->lastVal = 0.5f;
		}
		modNode_updateValue(vm, vm->lastVal);
		modNode_since[i] = since + (since < UINT32_MAX);	//the call began it anew, as a hit does
	}
}
//-----------------------------------------------------------------------
// set a modulation destination to one of the sound parameters.
// This is called when the mod target changes or is initialized.
// The target's actual value needs to be preserved because it will be modulated.
void modNode_setDestination(ModulationNode* vm, uint16_t dest)
{
	//TODO check if this interrupts other modulations too much
	//is needed to really get the original value
	modNode_resetTargets();

	//restore old value to original TODO isn't this already being done above for all nodes?
	//paramArray_setParameter(vm->destination,vm->originalValue);

	//update dest param
	modNode_readByNodes = MODNODE_ALL;	//LICHOMAT v0.13: a block in between (TIM2) resets them all
	if(playTarget_onMix(dest))
		vm->lastVal = 0.5f;	//LICHOMAT v0.14: it stands where the knob does until the first hit, or the LFO's next step
	vm->destination = dest;
	uint16_t read = 0;
	for(uint8_t i=0;i<6;i++)
	{
		if(modNode_isRead(velocityModulators[i].destination))
			read |= (uint16_t)(1u << i);
		if(modNode_isRead(modNode_lfo(i)->modTarget.destination))
			read |= (uint16_t)(64u << i);
	}
	modNode_readByNodes = read;

	const Parameter *p = &parameterArray[vm->destination];

	// **PATROT we want to avoid reading from invalid memory
	if(!p->ptr)
		return;

	//get new original parameter value
	switch(p->type)
	{
		case TYPE_UINT8:
			vm->originalValue.itg = *((uint8_t*)p->ptr);
			break;
		case TYPE_SPECIAL_F: // TODO whats up with this???
			vm->originalValue.flt = 1;//*((float*)parameterArray[vm->destination].ptr);
			break;

		case TYPE_SPECIAL_FILTER_F:
		case TYPE_FLT:
			vm->originalValue.flt = *((float*)p->ptr);
			break;

		case TYPE_UINT32:
			vm->originalValue.itg = *((uint32_t*)p->ptr);
			break;

		case TYPE_SPECIAL_P:
		default:
			break;
	}
}
//-----------------------------------------------------------------------
// This is called to actually modulate the value for a modulation node
void modNode_updateValue(ModulationNode* vm, float val)
{
	Parameter const *p = &parameterArray[vm->destination];

	vm->lastVal = val;
	if((vm >= velocityModulators) && (vm < velocityModulators + 6))
		modNode_since[vm - velocityModulators] = 0;	//LICHOMAT v0.14

	// **PATROT avoid setting this if it's not set to something good
	if(!p->ptr)
		return;

#if 1

	MidiMsg msg;
	const uint8_t knob = activeParameters[playTarget_par(vm->destination)];	//LICHOMAT v0.14: a PLAY target's is elsewhere
	float originalValue = knob/127.f;
	//val is [0:1] make [-1:1] for bipolar modulation around original value
	float newValue = originalValue + vm->amount * (val*2.f-1.f);
	newValue = newValue < 0.f ? 0 : newValue > 1.f ? 1.f : newValue;
	if(vm->destination >= PLAY_TARGET_FIRST)
	{
		if((knob == 0) && (PLAY_TARGET_BIT(vm->destination) & PLAY_TARGETS_HEARD))
			return;		//nothing to turn, and what a step does there stays
		//the knob itself: with originalValue the compiler splits the sum above in two, and a voice's whole numbers land one beside 1.7's
		newValue = playTarget_mod(vm->destination, knob, vm->amount * (val*2.f-1.f));
	}
	if(vm->destination < 128)
	{
		/* comes from cortex midi handler
		 * stupid offset!
		 * TODO fix this stupid offset			 *
		 * 		frontParser_midiMsg.data1 += 1;

				//because hh slope on front is 127 and on cortex is 0 wrap data1 at 127
				frontParser_midiMsg.data1 &= 0x7f;
		 *
		 */
		msg.status = MIDI_CC;
		msg.data1 = vm->destination;

		msg.data1 += 1;
		msg.data1 &= 0x7f;
		midiParser_ccHandler(msg,0, 1, newValue);


	}
	else
	{
		msg.status = CC_2;
		msg.data1 = vm->destination-128; //stupid offset only in CC not CC2

		msg.data1 &= 0x7f;
		midiParser_ccHandler(msg,0, 1, newValue);

	}

#else
	//old scheme with unipolar hack modulation :-p
	switch(p->type)
	{
	case TYPE_UINT8:
		(*((uint8_t*)p->ptr)) = (*((uint8_t*)p->ptr)) * vm->amount * val + (1.f-vm->amount) * (*((uint8_t*)p->ptr));
		break;

	case TYPE_UINT32:
		(*((uint32_t*)p->ptr)) = (*((uint32_t*)p->ptr)) * vm->amount * val + (1.f-vm->amount) * (*((uint32_t*)p->ptr));
		break;

	case TYPE_FLT:
		(*((float*)p->ptr)) = (*((float*)p->ptr)) * vm->amount * val + (1.f-vm->amount) * (*((float*)p->ptr));
		break;

	case TYPE_SPECIAL_F:
		(*((float*)p->ptr)) = (*((float*)p->ptr)) * vm->amount * val + (1.f-vm->amount) * (*((float*)p->ptr));
		break;

	case TYPE_SPECIAL_P:
	case TYPE_SPECIAL_FILTER_F:
	default:
		break;

	}
#endif
}

