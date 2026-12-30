/*
 * test_scatter.c
 *
 * Scatter of LICHOMAT v0.9 in seq_core (plan v0.9 S1): SC1 the step order of each
 * type and level, SC2 the latency and the return to place, SC3 the tracks outside
 * the mask and on their own grid, SC4 a level change anchors on what plays, SC5 early
 * hits (negative microtiming) play once and from the source step, SC6 stop and start.
 *
 * Copyright (C) 2026 Tomasz Krzywicki
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * Licensed under the GNU General Public License version 3, with the additional
 * permission and terms in NOTICE.md. See LICENSE and NOTICE.md in the root of
 * the repository.
 */
#include "fake_host.h"
#include "seqc_test.h"

#define STEP_MS 125.0	/* the fake host's 120 BPM: 96 ticks */
#define TRK(t) ((uint8_t)(1u << (t)))

static const fake_rec_t *trig[256];

static fake_host_t *host(void)
{
	fake_host_t *h = fake_init();
	h->logMask = FAKE_LOG_BIT(FAKE_TRIGGER);
	return h;
}

static void allOn(fake_host_t *h, uint8_t track)
{
	for (uint8_t s = 0; s < FAKE_NUM_STEPS; s++)
		fake_setStep(h, 0, track, s, true);
}

static void start(fake_host_t *h)
{
	fake_process(h, 0);
	seqc_start();
	fake_process(h, 0);
}

/* run to the middle of step n (counted from the start, step 0 at 0 ms) */
static void runToMidStep(fake_host_t *h, double n)
{
	fake_runUntil(h, fake_msToCycles((n + 0.5) * STEP_MS), fake_msToCycles(0.5));
}

/* the steps track t played, in order, into out; returns how many */
static size_t played(const fake_host_t *h, int t, uint8_t *out, size_t max)
{
	const size_t n = fake_triggers(h, t, trig, 256);
	for (size_t i = 0; i < n && i < max; i++)
		out[i] = trig[i]->ev.step;
	return n < max ? n : max;
}

/* scatter set in the middle of step 5: step 6 is generated before it, so step 7 is the
 * first scattered one and anchors at its own step 7 */
static void scatterRun(uint8_t type, uint8_t level, uint8_t *out, size_t max, double untilStep, size_t *count)
{
	fake_host_t *h = host();
	allOn(h, 3);
	start(h);
	runToMidStep(h, 5);
	seqc_setScatter(type, level, TRK(3));
	runToMidStep(h, untilStep);
	*count = played(h, 3, out, max);
	seqc_setScatter(type, 0, 0);
	ASSERT_EQ(h->errors, 0);
}

TEST(SC1_step_order_of_each_type)
{
	static const struct { uint8_t type, level; uint8_t want[16]; } cases[] = {
		/* steps 0..6 as written, then from 7 */
		{ SEQC_SCAT_REP, 1, { 0,1,2,3,4,5,6, 7, 0,1,2,3,4,5,6,7 } },	/* loop of 8: 0..7 */
		{ SEQC_SCAT_REP, 2, { 0,1,2,3,4,5,6, 7, 4,5,6,7, 4,5,6,7 } },	/* loop of 4: 4..7 */
		{ SEQC_SCAT_REP, 3, { 0,1,2,3,4,5,6, 7, 6,7, 6,7, 6,7, 6,7 } },
		{ SEQC_SCAT_REP, 4, { 0,1,2,3,4,5,6, 7,7,7,7,7,7,7,7,7 } },
		{ SEQC_SCAT_REV, 1, { 0,1,2,3,4,5,6, 7,6,5,4,3,2,1,0,15 } },
		{ SEQC_SCAT_REV, 2, { 0,1,2,3,4,5,6, 7,6,5,4,3,2,1,0,7 } },
		{ SEQC_SCAT_REV, 3, { 0,1,2,3,4,5,6, 7,6,5,4, 7,6,5,4, 7 } },
		{ SEQC_SCAT_HLF, 1, { 0,1,2,3,4,5,6, 7,7,8,8,9,9,10,10,11 } },
		{ SEQC_SCAT_HLF, 2, { 0,1,2,3,4,5,6, 7,7,7,8,8,8,9,9,9 } },
		{ SEQC_SCAT_DBL, 1, { 0,1,2,3,4,5,6, 7,9,11,13,15,1,3,5,7 } },
		{ SEQC_SCAT_DBL, 3, { 0,1,2,3,4,5,6, 7,11,15,3,7,11,15,3,7 } },
		{ SEQC_SCAT_RND, 4, { 0,1,2,3,4,5,6, 15,8,3,14,5,12,1,10,7 } },
	};
	for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++)
	{
		uint8_t got[32];
		size_t n = 0;
		scatterRun(cases[i].type, cases[i].level, got, 32, 15, &n);
		ASSERT_EQ(n, 16u);
		for (size_t k = 0; k < 16; k++)
		{
			if (got[k] != cases[i].want[k])
				printf("case %zu: step %zu plays %u, want %u\n", i, k, got[k], cases[i].want[k]);
			ASSERT_EQ(got[k], cases[i].want[k]);
		}
	}
}

TEST(SC1_gate_keeps_the_16ths_of_its_level)
{
	static const uint16_t keep[SEQC_SCAT_LEVELS] = { 0x7777u, 0x5555u, 0x1111u, 0x0101u };
	for (uint8_t level = 1; level <= SEQC_SCAT_LEVELS; level++)
	{
		uint8_t got[64];
		size_t n = 0;
		scatterRun(SEQC_SCAT_GAT, level, got, 64, 31, &n);
		/* steps 0..6 all, then from 7 to 31 only the kept positions, in place */
		size_t want = 7;
		for (uint8_t s = 7; s < 32; s++)
			want += (keep[level - 1] >> (s & 15u)) & 1u;
		ASSERT_EQ(n, want);
		for (size_t k = 0; k < n; k++)
		{
			if (k < 7)
				ASSERT_EQ(got[k], (uint8_t)k);
			else
				ASSERT_EQ((keep[level - 1] >> (got[k] & 15u)) & 1u, 1u);
		}
	}
}

TEST(SC2_off_returns_to_place)
{
	fake_host_t *h = host();
	allOn(h, 3);
	start(h);
	runToMidStep(h, 5);
	seqc_setScatter(SEQC_SCAT_REP, 4, TRK(3));	/* stutter from 7 */
	runToMidStep(h, 9);
	seqc_setScatter(SEQC_SCAT_REP, 0, TRK(3));	/* off: 11 is the first in place */
	runToMidStep(h, 15);
	uint8_t got[32];
	const size_t n = played(h, 3, got, 32);
	static const uint8_t want[] = { 0,1,2,3,4,5,6, 7,7,7,7, 11,12,13,14,15 };
	ASSERT_EQ(n, sizeof want);
	for (size_t k = 0; k < n; k++)
		ASSERT_EQ(got[k], want[k]);
	/* every step on the grid, one hit per step */
	const size_t t = fake_triggers(h, 3, trig, 256);
	for (size_t k = 0; k < t; k++)
		ASSERT_EQ(trig[k]->ev.tick, (int64_t)(k * 96));
	ASSERT_EQ(h->errors, 0);
}

TEST(SC3_mask_and_own_grid)
{
	fake_host_t *h = host();
	allOn(h, 0);
	allOn(h, 3);
	allOn(h, 5);
	fake_setTempo(h, 0, 5, 3);	/* track 5 on its own grid */
	start(h);
	runToMidStep(h, 5);
	seqc_setScatter(SEQC_SCAT_REP, 4, (uint8_t)(TRK(3) | TRK(5)));
	runToMidStep(h, 15);
	uint8_t got[64];
	size_t n = played(h, 0, got, 64);	/* track 0 is not in the mask */
	ASSERT_EQ(n, 16u);
	for (size_t k = 0; k < n; k++)
		ASSERT_EQ(got[k], (uint8_t)k);
	n = played(h, 5, got, 64);		/* track 5 runs its own steps */
	for (size_t k = 1; k < n; k++)
		ASSERT_EQ(got[k], (uint8_t)((got[k - 1] + 1u) % 16u));
	n = played(h, 3, got, 64);
	ASSERT_EQ(n, 16u);
	ASSERT_EQ(got[15], 7);
	ASSERT_EQ(h->errors, 0);
}

TEST(SC4_level_change_anchors_on_what_plays)
{
	fake_host_t *h = host();
	allOn(h, 3);
	start(h);
	runToMidStep(h, 5);
	seqc_setScatter(SEQC_SCAT_REP, 2, TRK(3));	/* 7, 4, 5, 6, 7, 4 ... */
	runToMidStep(h, 9);
	/* generated so far: 7 at 7, 4 at 8, 5 at 9, and at 10 the early part of 6; the
	 * stutter anchors at 11, on the step the loop plays there: 7 */
	seqc_setScatter(SEQC_SCAT_REP, 4, TRK(3));
	runToMidStep(h, 15);
	uint8_t got[32];
	const size_t n = played(h, 3, got, 32);
	static const uint8_t want[] = { 0,1,2,3,4,5,6, 7,4,5,6, 7,7,7,7,7 };
	ASSERT_EQ(n, sizeof want);
	for (size_t k = 0; k < n; k++)
		ASSERT_EQ(got[k], want[k]);
	ASSERT_EQ(h->errors, 0);
}

TEST(SC5_early_hits_play_once_from_the_source)
{
	fake_useMicro(true);
	fake_host_t *h = host();
	allOn(h, 3);
	for (uint8_t s = 0; s < 16; s++)
		fake_setMicro(h, 0, 3, s, (s & 1u) ? -30 : 20);	/* odd steps early, even late */
	start(h);
	runToMidStep(h, 5);
	seqc_setScatter(SEQC_SCAT_REV, 3, TRK(3));	/* 7, 6, 5, 4, 7, 6 ... */
	runToMidStep(h, 13);
	seqc_setScatter(SEQC_SCAT_REV, 0, TRK(3));
	runToMidStep(h, 20);
	const size_t n = fake_triggers(h, 3, trig, 256);
	static const uint8_t want[] = { 0,1,2,3,4,5,6, 7,6,5,4,7,6,5,4, 15,0,1,2,3,4 };
	ASSERT_EQ(n, sizeof want);
	for (size_t k = 0; k < n; k++)
	{
		ASSERT_EQ(trig[k]->ev.step, want[k]);
		/* each occurrence k once, at its grid tick with the source step's offset */
		ASSERT_EQ(trig[k]->ev.absStep, (uint32_t)k);
		const int64_t off = (want[k] & 1u) ? -30 : 20;
		ASSERT_EQ(trig[k]->ev.tick, (int64_t)k * 96 + off);
	}
	ASSERT_EQ(h->errors, 0);
	fake_useMicro(false);
}

TEST(SC6_stop_drops_the_anchors_and_keeps_the_setting)
{
	fake_host_t *h = host();
	allOn(h, 3);
	start(h);
	runToMidStep(h, 5);
	seqc_setScatter(SEQC_SCAT_REP, 2, TRK(3));
	runToMidStep(h, 9);
	seqc_stop();
	seqc_rewind();
	const seqc_time_t t0 = fake_msToCycles(12 * STEP_MS);
	fake_process(h, t0);
	const size_t before = fake_triggers(h, 3, trig, 256);
	seqc_start();
	fake_process(h, t0);
	fake_runUntil(h, t0 + fake_msToCycles(7.5 * STEP_MS), fake_msToCycles(0.5));
	const size_t n = fake_triggers(h, 3, trig, 256);
	/* the setting is still on: from the start the track loops the block of 4 it starts in */
	static const uint8_t want[] = { 0,1,2,3,0,1,2,3 };
	ASSERT_EQ(n - before, sizeof want);
	for (size_t k = 0; k < sizeof want; k++)
		ASSERT_EQ(trig[before + k]->ev.step, want[k]);
	seqc_setScatter(SEQC_SCAT_REP, 0, 0);
	ASSERT_EQ(h->errors, 0);
}

TEST_MAIN()
