/*
 * distortion.h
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


#ifndef DISTORTION_H_
#define DISTORTION_H_
//--------------------------------------------------
#include "stm32f7xx_hal.h"
#include "Soundengine/config.h"
#include "Soundengine/DSPAudio/1PoleLp.h"
//--------------------------------------------------
typedef struct DistStruct
{
	float shape;
	float inv_shape;

#if SMOOTH_MIXER_VOL_PAN_DRIVE
	OnePoleFilter DriveParamFilter;
#endif
}Distortion;
//--------------------------------------------------
void setDistortionShape(Distortion *dist, float shape);
//--------------------------------------------------
/** LICHOMAT v0.12: the end of a drum's block, in fw 1.7's order: the gain ramp from lastGain to gain (over
 *  OUTPUT_DMA_SIZE samples, buf[0] is its sample first), velo, the distortion with its smoothed drive, the smoothed
 *  volume times the smoothed fader. size even or not, at least 1. Returns the last sample's volume times fader */
float calcDistBlockDrum(Distortion *dist, int16_t* buf, const uint8_t size, const uint8_t first,
		const float lastGain, const float gain, const float velo, OnePoleFilter* volFilter, const float volIn, OnePoleFilter* faderFilter, const float faderIn);
//--------------------------------------------------
/** LICHOMAT v0.12: the end of the snare's block (osc: buf * mix + osc + add) or of the cymbal's and the hi-hat's
 *  (osc 0: buf + add, saturated): vol * envelope * velo, the smoothed fader, the distortion. Returns the volume
 *  without the fader */
float calcDistBlockVoice(const Distortion *dist, int16_t* buf, const uint8_t size, const int16_t* osc, const int16_t* add,
		const float mix, const float vol, const float envelope, const float velo, OnePoleFilter* faderFilter, const float faderIn);
//--------------------------------------------------
float distortion_calcSampleFloat(const Distortion *dist, float x);
//--------------------------------------------------
#endif /* DISTORTION_H_ */
