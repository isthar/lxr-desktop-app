/*
 * rnd.c
 *
 *  Created on: 07.04.2012
 *
 * Copyright (C) 2012-2026 Erica Synths
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * This file is part of the LXR firmware. It is licensed under the GNU General
 * Public License version 3, with the additional permission and terms in
 * NOTICE.md. See LICENSE and NOTICE.md in the root of the repository.
 */


#include "Soundengine/DSPAudio/random.h"
#include "stm32f7xx_hal.h"
#include "Soundengine/config.h"	//INDTCMZ
//-------------------------------------------------------------
void initRng()
{
	/* Enable RNG clock source */
	//RCC_AHB2PeriphClockCmd(RCC_AHB2Periph_RNG, ENABLE);

	/* RNG Peripheral enable */
	//RNG_Cmd(ENABLE);
}
//-------------------------------------------------------------
#if defined(__arm__) || defined(RNG_TEST)
#ifdef RNG_TEST	//tests/test_random.c has a source of its own
uint32_t RNG_READY(void);
uint32_t RNG_WORD(void);
#else
#define RNG_READY()	((hrng.Instance->SR & RNG_SR_DRDY) != 0u)
#define RNG_WORD()	(hrng.Instance->DR)
#endif
/* LICHOMAT v0.13: the RNG makes a word in some 180 cycles and holds one, and the noise of a block takes
 * up to 70 in a row: the render waited for nearly all of them. The main loop now keeps words ready
 * (rng_fill()); they go out in the order they were made, and with none left the render waits as before.
 * The seq_tick() context takes them and may interrupt the main loop at any place of rng_fill() */
#define RNG_WORDS	64u	//a power of two
//a visit asks so often for the next word before it gives up: its 180 cycles are 45 reads of the register at
//4 cycles each, which is faster than the bus. With 16 reads the store stayed empty at less than 11 cycles
#define RNG_POLLS	64u
static INDTCMZ uint32_t rng_word[RNG_WORDS];
static volatile uint8_t rng_in, rng_out;	//counted on, the word at the count % RNG_WORDS

void rng_fill(void)
{
	//a visit fetches what a pass of the main loop needs, and does not wait for a source that stands still
	for(uint32_t n = 0; n < 24u && (uint8_t)(rng_in - rng_out) < RNG_WORDS; n++)
	{
		uint32_t tries = RNG_POLLS;
		while(!RNG_READY())
			if(--tries == 0)
				return;
		//the reader takes a word itself when it finds none here: it must not come between
		const uint32_t primask = __get_PRIMASK();
		__disable_irq();
		if(RNG_READY() && (uint8_t)(rng_in - rng_out) < RNG_WORDS)
		{
			rng_word[rng_in % RNG_WORDS] = RNG_WORD();
			rng_in++;
		}
		__set_PRIMASK(primask);
	}
}
//-------------------------------------------------------------
uint32_t GetRngValue()
{
	const uint8_t out = rng_out;
	if(out == rng_in)
		return HAL_RNG_GetRandomNumber(&hrng);
	const uint32_t v = rng_word[out % RNG_WORDS];
	rng_out = (uint8_t)(out + 1u);
	return v;
}
#else
//the emulator's own source, which nobody waits for
void rng_fill(void)
{
}
//-------------------------------------------------------------
uint32_t GetRngValue()
{
	return HAL_RNG_GetRandomNumber(&hrng);
}
#endif
//-------------------------------------------------------------

