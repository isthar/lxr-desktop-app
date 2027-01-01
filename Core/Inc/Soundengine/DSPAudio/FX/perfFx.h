/*
 * perfFx.h
 *
 * LICHOMAT v0.10: the macro effects of the PLAY screen, on the whole mix.
 *
 *  dub   a tape echo of the mix above the kick: dotted 1/8 on the left, 1/8 on the right, dirt,
 *        a closing band and wow inside the loop; past 3/4 of the knob it feeds itself
 *  void  LICHOMAT v0.12: a dark, slowly moving space behind the mix, which the kick pushes down and
 *        which swells up into the next one; the mix itself stays as it is, whole and in front.
 *        LICHOMAT v0.14: its colour, its movement and its sounds are in bed.h
 *  dirt  the mix through a driven stage, the low end kept apart
 *
 * With all of them off and the tails gone the module does not touch the samples. LICHOMAT v0.12: and when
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

typedef enum { PERFFX_DUB, PERFFX_VOID, PERFFX_DIRT, PERFFX_KNOBS } perfFx_knob_t;

/** a knob, 0..127 (main loop), off at 0 */
void perfFx_set(perfFx_knob_t knob, uint8_t value);
/** every knob off, the bed's sounds too, and the tails cut within a block: the drop */
void perfFx_drop(void);
/** v0.14: the echo rings on though its knob is at 0 */
uint8_t perfFx_rings(void);
/** v0.14: what the echo's loudness goes by, a call a block before perfFx_process(): the volume of the loudest fader of what
 * plays, 0..1, or less than 0 if nothing does; whether something was struck in the block; and whether the DJ filter has some
 * of the mix */
void perfFx_mix(float fader, uint8_t struck, uint8_t filtered);
/** both stereo outputs in place, after the DJ filter (v0.11), so the echo and the space ring on while
 * it closes; frames is at most OUTPUT_DMA_SIZE */
void perfFx_process(int16_t *out1, int16_t *out2, uint32_t frames);
/** LICHOMAT v0.12: the effects the guard has taken away, a bit for each perfFx_knob_t */
uint8_t perfFx_guarded(void);

/* the void's side of the reverb stage (atmo.c), before perfFx_process() in the same block */
/** whether the void or the bed's sounds need the reverb in this block */
uint8_t perfFx_voidActive(void);
/** LICHOMAT v0.12: the reverb's input in[2 * frames]: the voices on both outputs and in the FX bus above the
 * bass, beside the bus as the kit has it there when its own reverb is on; kit is that one's gain, 0 off */
void perfFx_voidIn(int16_t *in, const int16_t *bus, const int16_t *out1, const int16_t *out2, uint32_t frames, float kit);
/** the reverb's output, which perfFx_process() adds; kit is the kit's own gain for it. LICHOMAT v0.14: returns
 * how much of that the void has taken over, and adds to the output what of the bed's sounds goes past the room */
float perfFx_voidReturn(float *wetL, float *wetR, uint32_t frames, float kit);
/** LICHOMAT v0.14: what the bed knows of the groove, a call a block before atmo_process(): the kick's own pitch in
 * Hz, which its sounds are tuned to; whether the kick, voice 1, was struck, or cannot be heard at all, for it is muted
 * or its fader is down: without it the bed opens; whether the sequencer plays: without that the sounds go; where it
 * is, 96 a sixteenth from its start; which kit is loaded, for each has its own sounds, and which pattern plays, of which project:
 * when one of them changes, a bed that has been up for two bars stays as it is (LICHOMAT v0.15) */
enum { PERFFX_STRUCK = 1, PERFFX_KICK_OFF = 2 };
void perfFx_groove(float kick, uint8_t struck, uint8_t running, double at, uint8_t kit, uint16_t pattern);
/** LICHOMAT v0.14: how much of what comes out of the reverb is the void's, 0..1, the block before */
float perfFx_voidPart(void);
/** LICHOMAT v0.14: how far the reverb's loop is to be held, 0..1: what the groove leaves in the room stays there as
 * loud when the groove gets thinner, or goes */
float perfFx_voidHold(void);
/** the reverb's loop gain and whether it is frozen (main loop): how much louder a longer room is */
void perfFx_voidRoom(float feedback, uint8_t frozen);

#endif /* PERFFX_H_ */
