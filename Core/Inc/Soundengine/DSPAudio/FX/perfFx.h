/*
 * perfFx.h
 *
 * LICHOMAT v0.10: the four macro effects of the PLAY screen, on the whole mix.
 *
 *  dub   a tape echo of the mix above the kick: dotted 1/8 on the left, 1/8 on the right, dirt,
 *        a closing band and wow inside the loop; past 3/4 of the knob it feeds itself
 *  warp  a frequency shifter: around the centre off, a little is an endless phaser, a lot is
 *        metal; inside the echo loop every repeat drifts further (left down, right up)
 *  void  the mix falls into the reverb: the send opens, the dry thins out and goes
 *  dirt  the mix through a driven stage, the low end kept apart
 *
 * With all four off and the tails gone the module does not touch the samples.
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
/** the throw: the echo's send open while on, whatever the dub knob says */
void perfFx_throw(uint8_t on);
/** every knob off and the tails cut within a block: the drop */
void perfFx_drop(void);
/** both stereo outputs in place, after the DJ filter (v0.11), so the echo and the space ring on while
 * it closes; frames is at most OUTPUT_DMA_SIZE */
void perfFx_process(int16_t *out1, int16_t *out2, uint32_t frames);

/* the void's side of the reverb stage (atmo.c), all in the audio interrupt */
/** whether the void needs the reverb in this block */
uint8_t perfFx_voidActive(void);
/** LICHOMAT v0.11: and this is its first block: the kit's reverb leaves the bus in it */
uint8_t perfFx_voidStarts(void);
/** the mono send of the last block, OUTPUT_DMA_SIZE samples, full scale 32768 */
const float *perfFx_voidSend(void);
/** what is left of the FX bus's own way into the reverb: the send carries it with the rest of the mix */
float perfFx_voidBusGain(void);
/** the reverb's output for perfFx_process() of the same block, and the gain the kit gives it */
void perfFx_voidReturn(const float *wetL, const float *wetR, uint32_t frames, float kitGain);

#endif /* PERFFX_H_ */
