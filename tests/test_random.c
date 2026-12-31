/*
 * test_random.c
 *
 * LICHOMAT v0.13: the random words that the main loop keeps ready (random.c, rng_fill()).
 * The emulator has a source that nobody waits for, so only this test runs that code on the
 * host. The source here has a clock: a word takes 180 cycles, and each look at its flag takes
 * as long as the bus does.
 *
 * Copyright (C) 2026 Tomasz Krzywicki
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * Licensed under the GNU General Public License version 3, with the additional
 * permission and terms in NOTICE.md. See LICENSE and NOTICE.md in the root of
 * the repository.
 */
#include "seqc_test.h"
#include "stm32f7xx_hal.h"
#include "Soundengine/DSPAudio/random.h"

#define WORD_CYCLES 180u	/* 40 periods of 48 MHz at 216 MHz */
#define STORE 64u		/* random.c: RNG_WORDS */

RNG_HandleTypeDef hrng;

static uint64_t now, readyAt;
static uint32_t busCycles, made, polls, waits, early;
static int dead;
static void (*interrupt)(void);

uint32_t RNG_READY(void);
uint32_t RNG_WORD(void);

/* a word is its number, so that one that is lost, doubled or out of its place shows */
static uint32_t take(void)
{
	readyAt = now + WORD_CYCLES;
	return ++made;
}

uint32_t RNG_READY(void)
{
	now += busCycles;
	polls++;
	const uint32_t ready = !dead && now >= readyAt;
	if (!host_primask && interrupt)
		interrupt();		/* and it may take the word that was seen here */
	return ready;
}

uint32_t RNG_WORD(void)
{
	early += now < readyAt;		/* the register has no new word yet */
	return take();
}

uint32_t HAL_RNG_GetRandomNumber(RNG_HandleTypeDef *h)
{
	(void)h;
	waits++;
	if (now < readyAt)
		now = readyAt;
	return take();
}

static void start(uint32_t cycles)
{
	/* the words that the test before left */
	const uint32_t before = waits;
	while (waits == before)
		(void)GetRngValue();
	now = 1000;
	readyAt = polls = waits = early = made = 0;
	dead = 0;
	interrupt = NULL;
	host_primask = 0;
	busCycles = cycles;
}

static uint32_t rnd = 7, last;
static uint32_t rn(uint32_t n)
{
	rnd = rnd * 1664525u + 1013904223u;
	return (rnd >> 8) % n;
}

/* seq_tick() and the render from TIM2, at any place of rng_fill() that is not masked */
static void tim2(void)
{
	if (rn(12))
		return;
	for (uint32_t n = rn(80); n != 0; n--)
	{
		const uint32_t w = GetRngValue();
		ASSERT_EQ(w, last + 1u);
		last = w;
	}
}

/* every word once, in the order they were made, whoever takes it and when */
TEST(RN1_words_in_their_order)
{
	start(7);
	interrupt = tim2;
	last = 0;
	for (int pass = 0; pass < 20000 && !seqc_test_failed_; pass++)
	{
		rng_fill();
		ASSERT_EQ(host_primask, 0);
		for (uint32_t n = rn(4) ? rn(30) : rn(100); n != 0; n--)
		{
			const uint32_t w = GetRngValue();
			ASSERT_EQ(w, last + 1u);
			last = w;
		}
		now += rn(50000);
	}
	ASSERT_EQ(early, 0);
	ASSERT_TRUE(last > 200000u);
}

/* some visits before a block, and its noise waits for no word that they could have fetched, on a slow
 * bus and on a fast one */
TEST(RN2_the_render_does_not_wait)
{
	for (uint32_t cycles = 4; cycles <= 40; cycles++)
	{
		start(cycles);
		for (int visit = 0; visit < 3; visit++)
			rng_fill();
		ASSERT_EQ(made, STORE);
		for (uint32_t n = 0; n < STORE; n++)
			(void)GetRngValue();
		ASSERT_EQ(waits, 0);
		(void)GetRngValue();		/* the store is empty: as before v0.13 */
		ASSERT_EQ(waits, 1);
	}
}

/* a source that stands still holds up neither the main loop nor its words that are ready */
TEST(RN3_a_dead_source)
{
	start(30);
	rng_fill();
	const uint32_t ready = made;
	ASSERT_TRUE(ready > 0);
	dead = 1;
	polls = 0;
	rng_fill();
	ASSERT_TRUE(polls <= 100u);
	for (uint32_t n = 0; n < ready; n++)
		ASSERT_EQ(GetRngValue(), n + 1u);
	ASSERT_EQ(waits, 0);
}

TEST_MAIN()
