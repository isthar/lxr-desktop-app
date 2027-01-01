/*
 * Soundengine.c
 *
 *  Created on: Mar 24, 2020
 *      Author: julian
 *
 * Copyright (C) 2012-2026 Erica Synths
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * This file is part of the LXR firmware. It is licensed under the GNU General
 * Public License version 3, with the additional permission and terms in
 * NOTICE.md. See LICENSE and NOTICE.md in the root of the repository.
 */
#include "Soundengine/Soundengine.h"
#include "Soundengine/AudioCodecManager.h"
#include "Preset/PresetManager.h"
#include <string.h>
#include "Soundengine/USB/usb_manager.h"
#include "Soundengine/MIDI/Uart.h"
#include "Soundengine/cpuMeter.h"
#include "Soundengine/Sequencer/seq_core.h"
#include "Soundengine/DSPAudio/random.h"

uint8_t soundengine_calcNextSampleBlock()
{
	//LICHOMAT v0.12: the request is taken before the render, not cleared after it: the one the DMA posts while a
	//render runs late was lost, and that half of the buffer then played the same 1.45 ms over and over
	const uint32_t primask = __get_PRIMASK();
	__disable_irq();
	const uint8_t half = bCurrentSampleValid;
	bCurrentSampleValid = SAMPLE_VALID;
	__set_PRIMASK(primask);
	if(half != SAMPLE_VALID)
	{
	#if USE_DAC2
		mixer_calcNextSampleBlock((int16_t*)&dma_buffer[half*(OUTPUT_DMA_SIZE*2)],(int16_t*)&dma_buffer2[half*(OUTPUT_DMA_SIZE*2)]);
	#else
		mixer_calcNextSampleBlock(&dma_buffer[half*(OUTPUT_DMA_SIZE*2)],&dma_buffer2[(1-half)*(OUTPUT_DMA_SIZE*2)]);
	#endif
		if(bCurrentSampleValid != SAMPLE_VALID)
			cpuMeter_noteLate();	//the DMA already plays this half

		return 1;
	}

	return 0;
}

//LICHOMAT v0.5 (plan v0.5, S6)
uint8_t soundengine_blockPending(void)
{
	return bCurrentSampleValid != SAMPLE_VALID;
}

void soundengine_init()
{
	mixer_init();



	// start the audio codec
//#ifndef DEBUG
	CodecInit(SYNTH_FS);
//#endif

	parameterArray_init();

	euklid_init();

	int i;
	for(i=0;i<6;i++)
	{
		modNode_init(&velocityModulators[i]);
	}

	//init the seq speed
	seq_init();
	seq_setBpm(120);

	memset(midi_MidiChannels,0,8);
//	memset(midi_NoteOverride,0,7);

	initDrumVoice();
	Snare_init();
	HiHat_init();
	Cymbal_init();

	//precalc the first dma buffer block
	soundengine_calcNextSampleBlock();

	FPU->FPDSCR |= FPU_FPDSCR_FZ_Msk ; //enable flush to zero
}

void soundengine_process()
{
#if CALC_SAMPLES_IN_INTERRUPT
	//LICHOMAT v0.5: a nested call (a kit autoload inside a core callback runs preset_loadDrumsetRam(),
	//which calls this again) leaves TIM2's interrupt as it found it, masked by the outer call: during a
	//card operation TIM2 would otherwise preempt the outer seq_tick() and render while it posts a
	//record (review of plan v0.5 Task 7, S17)
	const uint8_t tim2Unmasked = (htim2.Instance->DIER & TIM_IT_UPDATE) != 0u;
	__HAL_TIM_DISABLE_IT(&htim2, TIM_IT_UPDATE);
	//LICHOMAT v0.15: before seq_tick(), where fw 1.7 has it after the render: a block that is asked for meanwhile sets the
	//counter itself and keeps it. With a card operation next, which only TIM2 renders in, that block played twice
	__HAL_TIM_SetCounter(&htim2, 1950);
	//HAL_TIM_Base_Stop_IT(&htim2);
	soundengine_cpuBegin();
	//LICHOMAT v0.5: the block pending before seq_tick() is rendered after it; one that comes
	//during seq_tick() waits for the next call, so that every event of its window has fired
	//before its render (plan v0.5, S6)
	const uint8_t pending = soundengine_blockPending();
	seq_tick();
	soundengine_cpuEnd(pending ? soundengine_calcNextSampleBlock() : 0);
	//HAL_TIM_Base_Start_IT(&htim2);
	if(tim2Unmasked)
		__HAL_TIM_ENABLE_IT(&htim2, TIM_IT_UPDATE);
	rng_fill();	//LICHOMAT v0.13: words for the noise of the next block
#endif
	//generate next sample if no valid sample is present
#if !CALC_SAMPLES_IN_INTERRUPT
#if 1//#ifndef DEBUG
		seq_tick();
		soundengine_calcNextSampleBlock();



#endif
#endif
		//MIDI input is parsed in seq_tick() (D8)

		//process the sequencer
	//	seq_tick(); //moved to tim 14?
	usb_tick();
	//process incoming frontpanel data
		//	uart_processFront();






	preset_morph_tick();
	//preset_morph_tick();
	//preset_morph_tick();

}
//------------------------------------------------------------------------------
// LICHOMAT: CPU meter (spec 9.3), see cpuMeter.h. Both run in the seq_tick()
// context, around the audio work.
void soundengine_cpuBegin(void)
{
	cpuMeter_begin(DWT->CYCCNT);
}
//------------------------------------------------------------------------------
void soundengine_cpuEnd(uint8_t blockRendered)
{
	if(cpuMeter_end(DWT->CYCCNT, blockRendered))
	{
		//a new reading, once a second: add the event queue counters. The core
		//may be queried here, this is its context.
		seqc_stats_t stats;
		seqc_stats(&stats);
		cpuMeter_setQueueStats(stats.queueMax, stats.queueOverflow);
	}
}
