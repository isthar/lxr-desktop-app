/*
 * test_lines.c
 *
 * LICHOMAT v0.11: seqc_nextLine(), where the bar and phrase lines of the pattern are that a glide home
 * arrives on (perfHome.c). LN1 the next bar and the next phrase, and how near is too near; LN2 a
 * track that ran at another tempo keeps the master's place; LN3 a pattern without whole bars counts
 * from its own start; LN4 before the first step and after a stop; LN5 a song of two patterns.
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

static fake_host_t *groove(void)
{
	fake_host_t *h = fake_init();
	h->logMask = FAKE_LOG_BIT(FAKE_TRIGGER);
	for (uint8_t s = 0; s < 16; s += 4)
		fake_setStep(h, 0, 0, s, true);
	fake_setStep(h, 0, 3, 4, true);
	return h;
}
static void start(fake_host_t *h)
{
	fake_process(h, 0);
	seqc_start();
	fake_process(h, 0);
}
/* run to the middle of 16th n, counted from the start */
static void run(fake_host_t *h, double n) { fake_runUntil(h, fake_msToCycles((n + 0.5) * STEP_MS), fake_msToCycles(2.0)); }

TEST(LN1_the_next_bar_and_the_next_phrase)
{
	fake_host_t *h = groove();
	start(h);
	run(h, 5);
	ASSERT_EQ(seqc_nextLine(16, 4), 16u);
	ASSERT_EQ(seqc_nextLine(64, 32), 64u);
	run(h, 12);
	ASSERT_EQ(seqc_nextLine(16, 4), 16u);
	run(h, 13);
	ASSERT_EQ(seqc_nextLine(16, 4), 32u);	/* under a beat: the bar after */
	run(h, 40);
	ASSERT_EQ(seqc_nextLine(64, 32), 128u);	/* under two bars: the phrase after */
	run(h, 48);
	ASSERT_EQ(seqc_nextLine(16, 0), 64u);	/* never the 16th that plays */
	ASSERT_EQ(h->errors, 0);
}

TEST(LN2_a_track_that_ran_at_another_tempo_keeps_the_masters_place)
{
	fake_host_t *h = groove();
	fake_setTempo(h, 0, 0, 2);
	fake_setTempo(h, 0, 3, 8);
	start(h);
	run(h, 28);
	fake_setTempo(h, 0, 0, GROOVE_TEMPO_X1);
	fake_setTempo(h, 0, 3, GROOVE_TEMPO_X1);
	run(h, 70);
	ASSERT_EQ(seqc_nextLine(16, 4), 80u);
	ASSERT_EQ(seqc_nextLine(64, 32), 128u);
	ASSERT_EQ(h->errors, 0);
}

TEST(LN3_a_pattern_of_12_counts_from_its_own_start)
{
	fake_host_t *h = groove();
	for (uint8_t t = 0; t < 7; t++)
		h->length[0][t] = 12;
	start(h);
	run(h, 14);
	ASSERT_EQ(seqc_nextLine(16, 4), 24u);
	ASSERT_EQ(seqc_nextLine(64, 32), 48u);
	run(h, 21);
	ASSERT_EQ(seqc_nextLine(16, 4), 36u);
	ASSERT_EQ(h->errors, 0);
}

TEST(LN4_before_the_first_step_and_after_a_stop)
{
	fake_host_t *h = groove();
	fake_process(h, 0);
	const uint32_t first = seqc_nextLine(16, 4);
	ASSERT_TRUE(first >= 4u);
	start(h);
	run(h, 21);
	seqc_stop();
	seqc_rewind();
	const seqc_time_t t0 = fake_msToCycles(60 * STEP_MS);
	fake_process(h, t0);
	seqc_start();
	fake_process(h, t0);
	fake_runUntil(h, t0 + fake_msToCycles(3.5 * STEP_MS), fake_msToCycles(2.0));
	ASSERT_EQ(seqc_absStep(), 3u);
	ASSERT_EQ(seqc_nextLine(16, 4), 16u);
	ASSERT_EQ(h->errors, 0);
}

TEST(LN5_a_song_of_two_patterns)
{
	/* the first pattern has 12 steps: the second one's bars begin at 12 */
	fake_host_t *h = groove();
	for (uint8_t t = 0; t < 7; t++)
		h->length[0][t] = 12;
	h->songMode = true;
	h->song[0] = 0;
	h->song[1] = 1;
	h->song[2] = 1;
	h->song[3] = FAKE_SONG_LOOP;
	start(h);
	run(h, 13);
	ASSERT_EQ(h->activePattern, 1);
	ASSERT_EQ(seqc_nextLine(16, 4), 28u);
	run(h, 25);
	ASSERT_EQ(seqc_nextLine(16, 4), 44u);
	ASSERT_EQ(h->errors, 0);
}

TEST_MAIN()
