/*
 * VerbModDelay.c
 *
 *  Created on: 31.08.2020
 *      Author: julian
 *
 * Copyright (C) 2012-2026 Erica Synths
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * This file is part of the LXR firmware. It is licensed under the GNU General
 * Public License version 3, with the additional permission and terms in
 * NOTICE.md. See LICENSE and NOTICE.md in the root of the repository.
 */

#include "Soundengine/DSPAudio/FX/VerbTools/VerbModDelay.h"
#include "Soundengine/DSPAudio/FX/Reverb.h"
#include <math.h>

void VerbModDelay_init(VerbModDelay *d)
{
	d->readPtr=0;
	d->length = 256;
	d->writePtr=d->length;

	initOnePole(&d->lp);
	setOnePoleFreq(&d->lp, 0.0001308911269084528);
	d->roomSz = 1;
	d->frac = 0;
	d->depth=0;
	d->modVal=0;
}

inline uint32_t VerbModDelay_getMaxSize(VerbModDelay *d)
 {
   return MAX_DELAY_SIZE;
 }

 inline uint32_t VerbModDelay_getLength(VerbModDelay *d)
 {
   return d->length;
 }

 void VerbModDelay_setLength(VerbModDelay *d, uint32_t l)
 {
	 d->length = l;
 }

 inline void VerbModDelay_setRoomSize(VerbModDelay *d, float sz)
 {
	 d->roomSz = sz;
	 VerbModDelay_calcLength(d);
 }

 inline void VerbModDelay_setModDepth(VerbModDelay *d, float dep)
 {
	 d->depth = dep;

 }

 inline void VerbModDelay_setModValue(VerbModDelay *d, float v)
 {
	 d->modVal = v;
	 VerbModDelay_calcLength(d);
 }

 inline void VerbModDelay_calcLength(VerbModDelay *d)
 {
   float scaledSize = d->length*d->roomSz;
   float filteredPos = calcOnePole(&d->lp, scaledSize + d->depth*(d->modVal));

   float pos = d->writePtr-filteredPos;
   if(pos<0)pos+=MAX_DELAY_SIZE;
   uint32_t itg = pos;
   d->frac = pos-itg;
   d->readPtr  = itg & (MAX_DELAY_SIZE - 1);
 }

 inline void VerbModDelay_setBuffer(VerbModDelay *d,volatile __fp16 *buffer)
 {
	  d->ramBuffer = buffer;
 }
