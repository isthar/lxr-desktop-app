/*
 * perfFx.h
 *
 * LICHOMAT v0.10: the four macro effects of the PLAY screen, on the whole mix.
 *
 *  dub   a tape echo of the mix above the kick: dotted 1/8 on the left, 1/8 on the right, dirt,
 *        a closing band and wow inside the loop; past 3/4 of the knob it feeds itself
 *  warp  a frequency shifter: around the centre off, a little is an endless phaser, a lot is
 *        metal; inside the echo loop every repeat drifts further (left down, right up)
 *  void  LICHOMAT v0.12: a dark, slowly moving space behind the mix, which the kick pushes down and
 *        which swells up into the next one; the mix itself stays as it is, whole and in front
 *  dirt  the mix through a driven stage, the low end kept apart
 *
 * With all four off and the tails gone the module does not touch the samples. LICHOMAT v0.12: and when
 * blocks come late, or nearly, a guard takes the effects away one after another until the rest fits, so
 * that an overload is a missing effect and never a broken sound; they come back when there is room.
 *
 * Copyright (C) 2026 Tomasz Krzywicki
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * Licensed under the GNU General Public License version 3, with the additional
 * permission and terms in NOTICE.md. See LICENSE and NOTICE.md in the root of
 * the repository.
 */
#ifndef PERFFX_H_
#define PERFFX_H_

#include <stdint.h>

typedef enum { PERFFX_DUB, PERFFX_WARP, PERFFX_VOID, PERFFX_DIRT, PERFFX_KNOBS } perfFx_knob_t;
#define PERFFX_WARP_OFF 64

/** a knob, 0..127 (main loop); warp is off at PERFFX_WARP_OFF, the others at 0 */
void perfFx_set(perfFx_knob_t knob, uint8_t value);
/** LICHOMAT v0.13: what the void's space is made of. Changed while it sounds it crosses over without a
 * click; every kind is as loud as the room at the same knob, and the mix itself stays as it is in all */
typedef enum
{
	PERFFX_VOID_ROOM,		/**< v0.12's dark room */
	PERFFX_VOID_SCREECH,	/**< the room rings into a howling, moving resonance */
	PERFFX_VOID_METAL,		/**< the room bent into metal, inharmonic */
	PERFFX_VOID_ROAR,		/**< the room torn at the speed of a growl */
	PERFFX_VOID_KINDS
} perfFx_void_t;
void perfFx_setVoidKind(uint8_t kind);
uint8_t perfFx_voidKind(void);
/** the throw: the echo's send open while on, whatever the dub knob says */
void perfFx_throw(uint8_t on);
/** every knob off and the tails cut within a block: the drop */
void perfFx_drop(void);
/** both stereo outputs in place, after the DJ filter (v0.11), so the echo and the space ring on while
 * it closes; frames is at most OUTPUT_DMA_SIZE */
void perfFx_process(int16_t *out1, int16_t *out2, uint32_t frames);
/** LICHOMAT v0.12: the effects the guard has taken away, a bit for each perfFx_knob_t */
uint8_t perfFx_guarded(void);

/* the void's side of the reverb stage (atmo.c), before perfFx_process() in the same block */
/** whether the void needs the reverb in this block */
uint8_t perfFx_voidActive(void);
/** LICHOMAT v0.12: the reverb's input in[2 * frames]: the voices on both outputs and in the FX bus above the
 * bass, beside the bus as the kit has it there when its own reverb is on; kit is that one's gain, 0 off */
void perfFx_voidIn(int16_t *in, const int16_t *bus, const int16_t *out1, const int16_t *out2, uint32_t frames, float kit);
/** the reverb's output, which perfFx_process() adds; kit is how much of it the FX bus takes */
void perfFx_voidReturn(const float *wetL, const float *wetR, uint32_t frames, float kit);
/** the reverb's loop gain and whether it is frozen (main loop): how much louder a longer room is */
void perfFx_voidRoom(float feedback, uint8_t frozen);

#endif /* PERFFX_H_ */
