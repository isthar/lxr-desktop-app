/*
 * test_kickout.c
 *
 * LICHOMAT v0.13: the kick out by hand in seq_core (seqc_kickHold(), seqc_kickBack()). KO1 held: out
 * from the next 16th on, back on the next bar's one, every other track as in a run without it, with
 * scatter too; KO2 a tap, also in a bar's last 16th; KO3 early and late hits belong to their 16th;
 * KO4 patterns of 12 and 40 steps; KO5 a pattern change and a song; KO6 stop, start, Continue; KO7 a
 * kick at a tempo of its own; KO8 a roll by hand, the track's mute, recording; KO9 pressed again;
 * KO10 let go in a bar's first 16th: back on its second beat; KO11 held through a stop and a start.
 *
 * Copyright (C) 2026 Tomasz Krzywicki
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * Licensed under the GNU General Public License version 3, with the additional
 * permission and terms in NOTICE.md. See LICENSE and NOTICE.md in the root of
 * the repository.
 */
#include <string.h>
#include "fake_host.h"
#include "seqc_test.h"

#define STEP_MS 125.0	/* the fake host's 120 BPM: 96 ticks */
#define KICK 0
#define HAT 5

static void on(fake_host_t *h, uint8_t pattern, uint8_t track, const char *steps)
{
	for (uint8_t s = 0; steps[s] != 0; s++)
		if (steps[s] == 'x')
			fake_setStep(h, pattern, track, s, true);
}

/* four on the floor with a kick before the one, and something on every other track */
static fake_host_t *groove(void)
{
	static const char *const steps[7] = { "x...x...x...x..x", "..x...x...x...x.", "..xx..xx..xx.x.x",
		"....x.......x...", "x.......x.......", "x.x.x.x.x.x.x.x.", "..x...x...x...x." };
	fake_host_t *h = fake_init();
	h->logMask = FAKE_LOG_BIT(FAKE_TRIGGER);
	for (uint8_t t = 0; t < 7; t++)
		for (uint8_t p = 0; p < 2; p++)
			on(h, p, t, steps[t]);
	return h;
}

static void start(fake_host_t *h)
{
	fake_process(h, 0);
	seqc_start();
	fake_process(h, 0);
}
/* run to the middle of 16th n, counted from the start */
static void run(fake_host_t *h, double n) { fake_runUntil(h, fake_msToCycles((n + 0.5) * STEP_MS), fake_msToCycles(1.0)); }

/* the 16ths, by the hits' ticks, in which track t played: a bit each, the first 64 */
static uint64_t steps(const fake_host_t *h, uint8_t t)
{
	static const fake_rec_t *trig[4096];
	const size_t n = fake_triggers(h, t, trig, 4096);
	uint64_t bits = 0;
	for (size_t i = 0; i < n && i < 4096; i++)
		if (trig[i]->ev.tick < 64 * SEQC_TICKS_PER_STEP)
			bits |= 1ull << (trig[i]->ev.tick / SEQC_TICKS_PER_STEP);
	return bits;
}
static uint64_t from(unsigned a, unsigned b) { return ((b < 64) ? (1ull << b) - 1 : ~0ull) & ~((1ull << a) - 1); }	/* the 16ths a..b-1 */

/* let go at ms; the beat that the display names */
static uint8_t letGo(fake_host_t *h, double ms)
{
	fake_runUntil(h, fake_msToCycles(ms), fake_msToCycles(0.25));
	const uint8_t beat = seqc_kickBeat();
	seqc_kickBack();
	return beat;
}
/* a kick on every 16th of every pattern, to see where it stops and where it goes on */
static fake_host_t *sixteenths(void)
{
	fake_host_t *h = groove();
	for (uint8_t p = 0; p < 2; p++)
		for (uint8_t s = 0; s < 64; s++)
			fake_setStep(h, p, KICK, s, true);
	return h;
}

/* every hit but the kick's, in order, for a comparison */
static uint64_t others(const fake_host_t *h)
{
	uint64_t sum = 14695981039346656037ull;
	size_t pos = 0;
	const fake_rec_t *r;
	while ((r = fake_next(h, FAKE_TRIGGER, &pos)) != NULL)
		if (r->ev.track != KICK)
		{
			const uint64_t v = (uint64_t)r->ev.tick * 1021u + r->ev.track * 131u + r->ev.vel;
			sum = (sum ^ v) * 1099511628211ull;
		}
	return sum;
}

TEST(KO1_held)
{
	static const uint8_t knobs[2][4] = { { 0, 0, 0, 0 }, { 70, 60, 40, 30 } };
	for (int k = 0; k < 2; k++)
	{
		fake_host_t *h = groove();
		seqc_setScatter(knobs[k]);
		start(h);
		run(h, 63);
		const uint64_t dry = steps(h, KICK), rest = others(h);
		h = groove();
		seqc_setScatter(knobs[k]);
		start(h);
		run(h, 17);
		seqc_kickHold();		/* bar 2, after its one */
		run(h, 40);
		seqc_kickBack();		/* bar 3: back in bar 4 */
		run(h, 63);
		ASSERT_EQ(steps(h, KICK), dry & ~from(18, 48));
		ASSERT_EQ((steps(h, KICK) >> 48) & 1, 1);
		ASSERT_EQ(others(h), rest);	/* scatter, too, as if the kick played */
		ASSERT_EQ(h->errors, 0);
	}
}

TEST(KO2_a_tap)
{
	fake_host_t *h = groove();
	start(h);
	run(h, 63);
	const uint64_t dry = steps(h, KICK);
	/* out until the next one, in the first 16th until the second beat */
	for (unsigned at = 16; at < 31; at++)
	{
		h = sixteenths();
		start(h);
		run(h, at);
		seqc_kickHold();
		seqc_kickBack();
		run(h, 63);
		ASSERT_EQ(steps(h, KICK), ~0ull & ~from(at + 1, (at == 16) ? 20 : 32));
	}
	/* in the last 16th the one itself is the next: out for that bar, not for nothing */
	h = groove();
	start(h);
	run(h, 31);
	seqc_kickHold();
	seqc_kickBack();
	run(h, 63);
	ASSERT_EQ(steps(h, KICK), dry & ~from(32, 48));
	/* pressed there and let go after the one: back on the 2; let go there after bars: back on the one */
	h = groove();
	start(h);
	run(h, 15);
	seqc_kickHold();
	run(h, 16);
	seqc_kickBack();
	run(h, 34);
	seqc_kickHold();
	run(h, 47);
	seqc_kickBack();
	run(h, 63);
	ASSERT_EQ(steps(h, KICK), dry & ~from(16, 20) & ~from(35, 48));
}

TEST(KO3_early_and_late_hits)
{
	/* the kicks of the one and of 4 30 ticks early, the one of 15 40 late */
	fake_useMicro(true);
	fake_host_t *h = groove();
	fake_setMicro(h, 0, KICK, 0, -30);
	fake_setMicro(h, 0, KICK, 4, -30);
	fake_setMicro(h, 0, KICK, 15, 40);
	start(h);
	run(h, 19);
	seqc_kickHold();	/* before the early kick of 20, which falls into 19 */
	run(h, 40);
	seqc_kickBack();
	run(h, 63);
	static const fake_rec_t *trig[64];
	const size_t n = fake_triggers(h, KICK, trig, 64);
	uint64_t played = 0;
	for (size_t i = 0; i < n; i++)
	{
		played |= 1ull << trig[i]->ev.absStep;
		if (trig[i]->ev.absStep == 48)
			ASSERT_EQ(trig[i]->ev.tick, 48 * 96 - 30);
	}
	ASSERT_EQ(played & from(16, 64), (1ull << 16) | from(48, 64) & 0x9111111111111111ull);
	fake_useMicro(false);
	/* a hit of the 16th before the one that comes after the line stays out */
	h = groove();
	fake_setGroove(h, 0, KICK, 0, 0, 50);	/* the whole track 50 ms late: 38 ticks */
	fake_setTiming(h, 0, KICK, 15, 0, 7);	/* and that one 84 more */
	start(h);
	run(h, 20);
	seqc_kickHold();
	run(h, 25);
	seqc_kickBack();
	run(h, 63);
	const size_t m = fake_triggers(h, KICK, trig, 64);
	uint64_t late = 0;
	for (size_t i = 0; i < m; i++)
		late |= 1ull << trig[i]->ev.absStep;
	ASSERT_EQ((late >> 31) & 3, 2);		/* 31 out, 32 in */
	ASSERT_EQ((late >> 47) & 1, 1);
	ASSERT_EQ(h->errors, 0);
}

TEST(KO4_patterns_without_whole_bars)
{
	/* 12 steps: the line is the pattern's start */
	fake_host_t *h = groove();
	for (uint8_t t = 0; t < 7; t++)
		h->length[0][t] = 12;
	start(h);
	run(h, 13);
	seqc_kickHold();
	run(h, 17);
	seqc_kickBack();
	run(h, 63);
	uint64_t dry = 0;
	for (unsigned s = 0; s < 64; s++)
		if (s % 12 % 4 == 0)
			dry |= 1ull << s;
	ASSERT_EQ(steps(h, KICK), dry & ~from(14, 24));
	/* 40 steps: its bars at 0, 16 and 32, then its start at 40 */
	static const struct { unsigned hold, back, line; } c[] = { { 2, 5, 16 }, { 17, 30, 32 }, { 33, 34, 40 }, { 41, 42, 56 } };
	for (size_t i = 0; i < sizeof c / sizeof c[0]; i++)
	{
		h = groove();
		h->length[0][KICK] = 40;
		for (uint8_t s = 0; s < 40; s += 2)
			fake_setStep(h, 0, KICK, s, true);
		start(h);
		run(h, 63);
		dry = steps(h, KICK);
		fake_clearLog(h);
		h = groove();
		h->length[0][KICK] = 40;
		for (uint8_t s = 0; s < 40; s += 2)
			fake_setStep(h, 0, KICK, s, true);
		start(h);
		run(h, c[i].hold);
		seqc_kickHold();
		run(h, c[i].back);
		seqc_kickBack();
		run(h, 63);
		ASSERT_EQ(steps(h, KICK), dry & ~from(c[i].hold + 1, c[i].line));
	}
	/* the length changes between the release and the line: the line is the new pattern's */
	h = groove();
	start(h);
	run(h, 18);
	seqc_kickHold();
	seqc_kickBack();
	for (uint8_t t = 0; t < 7; t++)
		h->length[0][t] = 8;		/* wraps at 24 */
	run(h, 40);
	ASSERT_EQ(steps(h, KICK) & from(16, 25), (1ull << 16) | (1ull << 24));
	ASSERT_EQ(h->errors, 0);
}

TEST(KO5_a_pattern_change_and_a_song)
{
	/* held through a change, let go in the new pattern; and a tap that the change ends */
	fake_host_t *h = groove();
	start(h);
	run(h, 63);
	const uint64_t dry = steps(h, KICK);
	h = groove();
	start(h);
	run(h, 10);
	seqc_kickHold();
	fake_setNextPattern(h, 1);
	run(h, 20);
	ASSERT_EQ(h->activePattern, 1);
	seqc_kickBack();
	run(h, 41);
	seqc_kickHold();
	seqc_kickBack();
	fake_setNextPattern(h, 0);
	run(h, 63);
	ASSERT_EQ(h->activePattern, 0);
	ASSERT_EQ(steps(h, KICK), dry & ~from(11, 32) & ~from(42, 48));
	/* a song goes on under it, and its patterns come where they would */
	h = groove();
	h->songMode = true;
	h->song[0] = 0;
	h->song[1] = 1;
	h->song[2] = FAKE_SONG_LOOP;
	start(h);
	run(h, 2);
	seqc_kickHold();
	run(h, 20);
	ASSERT_EQ(h->activePattern, 1);
	run(h, 36);
	ASSERT_EQ(h->activePattern, 0);
	seqc_kickBack();
	run(h, 63);
	ASSERT_EQ(h->activePattern, 1);
	ASSERT_EQ(steps(h, KICK), dry & ~from(3, 48));
	ASSERT_EQ(h->errors, 0);
}

TEST(KO6_stop_start_continue)
{
	static const fake_rec_t *trig[64];
	/* stopped while the kick waits for the line, the one or the 2, and let go while stopped: nothing is
	 * left; before the start, while stopped, a press does nothing */
	for (int how = 0; how < 3; how++)
	{
		fake_host_t *h = groove();
		seqc_kickHold();
		start(h);
		run(h, (how == 1) ? 0 : 3);
		ASSERT_EQ(steps(h, KICK), 1);
		seqc_kickHold();
		if (how < 2)
			seqc_kickBack();
		run(h, (how == 1) ? 2 : 9);
		ASSERT_EQ(steps(h, KICK), 1);
		seqc_stop();
		if (how == 2)
			seqc_kickBack();
		seqc_rewind();
		fake_clearLog(h);
		const seqc_time_t t0 = fake_msToCycles(20 * STEP_MS);
		fake_process(h, t0);
		seqc_start();
		fake_process(h, t0);
		fake_runUntil(h, t0 + fake_msToCycles(15.5 * STEP_MS), fake_msToCycles(1.0));
		ASSERT_EQ(fake_triggers(h, KICK, trig, 64), 5u);
		seqc_kickBack();		/* the late release: nothing */
		fake_runUntil(h, t0 + fake_msToCycles(31.5 * STEP_MS), fake_msToCycles(1.0));
		ASSERT_EQ(fake_triggers(h, KICK, trig, 64), 10u);
		ASSERT_EQ(h->errors, 0);
	}
	/* a slave: let go, Stop, then Continue from the middle of the bar */
	fake_host_t *h = groove();
	seqc_setSyncMode(SEQC_SYNC_MIDI);
	fake_process(h, 0);
	const double clock = fake_clockCycles(120.0);
	seqc_time_t t = fake_msToCycles(10.0);
	fake_sync(h, SEQC_EV_START, t);
	fake_runClocks(h, SEQC_EV_CLOCK, t + 1000, clock, 6 * 6, fake_msToCycles(1.0));
	seqc_kickHold();
	seqc_kickBack();
	fake_sync(h, SEQC_EV_STOP, h->now + 1000);
	fake_clearLog(h);
	fake_sync(h, SEQC_EV_CONTINUE, h->now + 1000);
	fake_runClocks(h, SEQC_EV_CLOCK, h->now + (seqc_time_t)clock, clock, 9 * 6, fake_msToCycles(1.0));
	ASSERT_TRUE(fake_triggers(h, KICK, trig, 64) >= 2u);	/* 8 and 12 */
	ASSERT_EQ(h->errors, 0);
}

TEST(KO7_a_kick_at_its_own_tempo)
{
	static const uint8_t tempo[] = { 2, 4, 6, 8, 10 };	/* 1/2, 3/4, 4/3, x2, x4 */
	static const fake_rec_t *trig[4096];
	static uint32_t tick[4096];
	for (size_t i = 0; i < sizeof tempo; i++)
	{
		size_t n[2];
		for (int out = 0; out < 2; out++)
		{
			fake_host_t *h = groove();
			fake_setTempo(h, 0, KICK, tempo[i]);
			for (uint8_t s = 0; s < 16; s++)
				fake_setStep(h, 0, KICK, s, true);
			start(h);
			run(h, 20);
			if (out)
				seqc_kickHold();
			run(h, 40);
			seqc_kickBack();
			run(h, 63);
			n[out] = fake_triggers(h, KICK, trig, 4096);
			if (!out)
				for (size_t k = 0; k < n[0]; k++)
					tick[k] = (uint32_t)trig[k]->ev.tick;
			ASSERT_EQ(h->errors, 0);
		}
		/* the same hits but those from 16th 21 to before the line at 48 */
		size_t k = 0;
		for (size_t j = 0; j < n[0]; j++)
			if (tick[j] + 23 < 21 * 96 || tick[j] >= 48 * 96)
				ASSERT_TRUE(k < n[1] && (uint32_t)trig[k++]->ev.tick == tick[j]);
		ASSERT_EQ(k, n[1]);
	}
}

TEST(KO8_a_roll_the_mute_and_recording)
{
	/* a roll held on the kick's own button plays, as on a muted track */
	fake_host_t *h = groove();
	start(h);
	run(h, 17);
	seqc_kickHold();
	run(h, 24);
	ASSERT_EQ(steps(h, KICK) & from(18, 25), 0);
	h->rollRate[KICK] = SEQC_ROLL(1, 1);
	run(h, 28);
	h->rollRate[KICK] = 0;
	ASSERT_EQ(steps(h, KICK) & from(25, 29), from(25, 29));
	ASSERT_EQ(h->muted[KICK], false);
	/* what is recorded while it is out is written */
	h->recordActive = true;
	fake_addNote(h, KICK, 100, 60);
	ASSERT_TRUE((h->mainSteps[0][KICK] & ((1ull << 12) | (1ull << 13))) != (1ull << 12)
		|| h->steps[0][KICK][12].volume == (100 | 0x80));
	h->recordActive = false;
	seqc_kickBack();
	run(h, 33);
	ASSERT_EQ((steps(h, KICK) >> 32) & 1, 1);
	/* a muted track stays muted on the one */
	h->muted[KICK] = true;
	seqc_kickHold();
	seqc_kickBack();
	run(h, 63);
	ASSERT_EQ(steps(h, KICK) & from(34, 64), 0);
	ASSERT_EQ(h->errors, 0);
}

TEST(KO9_pressed_again)
{
	fake_host_t *h = groove();
	start(h);
	run(h, 63);
	const uint64_t dry = steps(h, KICK);
	/* again before the line: it goes on; back without a hold, and back twice: nothing */
	h = groove();
	start(h);
	seqc_kickBack();
	run(h, 18);
	seqc_kickHold();
	run(h, 22);
	seqc_kickBack();
	seqc_kickBack();
	run(h, 26);
	seqc_kickHold();
	run(h, 35);
	seqc_kickBack();
	run(h, 63);
	ASSERT_EQ(steps(h, KICK), dry & ~from(19, 48));
	ASSERT_EQ(h->errors, 0);
}

/* bar 2's one is at 4000 ms, its second 16th at 4125 */
TEST(KO10_let_go_on_the_one)
{
	/* a hand that lets go on the one, a little early, a little late, or just before the next 16th: the
	 * kick is back there, or on the bar's second beat; past the 16th it is the next bar's one */
	static const struct { double ms; uint8_t beat; unsigned back; } c[] = {
		{ 3990, 1, 32 }, { 3999, 1, 32 }, { 4001, 2, 36 }, { 4030, 2, 36 }, { 4124, 2, 36 }, { 4126, 1, 48 }, { 4490, 1, 48 },
	};
	for (size_t i = 0; i < sizeof c / sizeof c[0]; i++)
		for (int swing = 0; swing < 2; swing++)
		{
			uint64_t rest[2];
			for (int out = 0; out < 2; out++)
			{
				fake_host_t *h = sixteenths();
				h->shuffle = swing ? 100 : 0;	/* the second 16th sounds late; the line is the grid's */
				start(h);
				run(h, 6);
				if (out)
					seqc_kickHold();
				const uint8_t beat = letGo(h, c[i].ms);
				run(h, 64);
				rest[out] = others(h);
				if (!out)
					continue;
				ASSERT_EQ(beat, c[i].beat);
				ASSERT_EQ(steps(h, KICK), ~0ull & ~from(7, c[i].back));
				ASSERT_EQ(h->errors, 0);
			}
			ASSERT_EQ(rest[0], rest[1]);
		}
	/* the early hit of the 2 is back too, the late one of the 16th before it is not */
	fake_useMicro(true);
	fake_host_t *h = sixteenths();
	fake_setMicro(h, 0, KICK, 4, -30);
	fake_setMicro(h, 0, KICK, 3, 40);
	start(h);
	run(h, 20);
	seqc_kickHold();
	ASSERT_EQ(letGo(h, 4050), 2);
	run(h, 40);
	static const fake_rec_t *trig[4096];
	size_t n = fake_triggers(h, KICK, trig, 4096);
	bool seen = false;
	for (size_t i = 0; i < n; i++)
	{
		ASSERT_TRUE(trig[i]->ev.absStep <= 20 || trig[i]->ev.absStep >= 36);
		if (trig[i]->ev.absStep == 36)
			seen = trig[i]->ev.tick == 36 * 96 - 30;
	}
	ASSERT_TRUE(seen);
	fake_useMicro(false);
	/* a kick at a tempo of its own: the same line, on the master grid */
	static const uint8_t tempo[] = { 2, 4, 6, 8, 10 };
	for (size_t i = 0; i < sizeof tempo; i++)
	{
		h = sixteenths();
		fake_setTempo(h, 0, KICK, tempo[i]);
		start(h);
		run(h, 20);
		seqc_kickHold();
		ASSERT_EQ(letGo(h, 4050), 2);
		run(h, 63);
		n = fake_triggers(h, KICK, trig, 4096);
		unsigned after = 0;
		for (size_t k = 0; k < n; k++)
		{
			ASSERT_TRUE(trig[k]->ev.tick + 23 < 21 * 96 || trig[k]->ev.tick + 23 >= 36 * 96);
			after += trig[k]->ev.tick + 23 >= 36 * 96 && trig[k]->ev.tick < 40 * 96;
		}
		ASSERT_TRUE(after >= 2);
	}
	/* bars of a pattern that has none: 40 steps begin again at 40, 18 have a bar of two steps, 4 have no 2 */
	static const struct { uint8_t len; double ms; uint8_t beat; unsigned back; } l[] = {
		{ 40, 32.5, 2, 36 }, { 40, 40.5, 2, 44 }, { 40, 41.5, 1, 56 }, { 12, 24.5, 2, 28 }, { 12, 25.5, 1, 36 },
		{ 18, 16.5, 1, 18 }, { 18, 18.5, 2, 22 }, { 4, 16.5, 1, 20 }, { 5, 20.5, 2, 24 }, { 5, 21.5, 1, 25 },
	};
	for (size_t i = 0; i < sizeof l / sizeof l[0]; i++)
	{
		h = sixteenths();
		for (uint8_t t = 0; t < 7; t++)
			h->length[0][t] = l[i].len;
		start(h);
		run(h, 6);
		seqc_kickHold();
		ASSERT_EQ(letGo(h, l[i].ms * STEP_MS), l[i].beat);
		run(h, 63);
		ASSERT_EQ(steps(h, KICK), ~0ull & ~from(7, l[i].back));
	}
	/* on the one of a new pattern, of a song, while recording: the same, and nothing else is changed */
	h = sixteenths();
	h->songMode = true;
	h->song[0] = 0;
	h->song[1] = 1;
	h->song[2] = FAKE_SONG_LOOP;
	start(h);
	run(h, 6);
	seqc_kickHold();
	h->recordActive = true;
	run(h, 15);
	ASSERT_EQ(letGo(h, 16.5 * STEP_MS), 2);
	ASSERT_EQ(h->activePattern, 1);
	fake_addNote(h, HAT, 100, 60);
	h->recordActive = false;
	run(h, 63);
	ASSERT_EQ(steps(h, KICK), ~0ull & ~from(7, 20));
	ASSERT_EQ(h->muted[KICK], false);
	ASSERT_EQ(h->mainSteps[1][KICK], ~0ull);
	/* pressed again before the 2: it stays out, and the last release counts */
	h = sixteenths();
	start(h);
	run(h, 6);
	seqc_kickHold();
	ASSERT_EQ(letGo(h, 16.5 * STEP_MS), 2);
	run(h, 17);
	seqc_kickHold();
	run(h, 22);
	ASSERT_EQ(letGo(h, 23.5 * STEP_MS), 1);
	run(h, 63);
	ASSERT_EQ(steps(h, KICK), ~0ull & ~from(7, 32));
	ASSERT_EQ(h->errors, 0);
}

TEST(KO11_held_through_a_stop_and_a_start)
{
	/* the hand is still on it: out from the first step of the next run, back after the release as ever */
	static const struct { double back; unsigned first; } c[] = { { 0.5, 4 }, { 1.5, 16 }, { 9.5, 16 }, { 16.5, 20 } };
	for (size_t i = 0; i < sizeof c / sizeof c[0]; i++)
		for (int twice = 0; twice < 2; twice++)
		{
			fake_host_t *h = sixteenths();
			start(h);
			run(h, 3);
			seqc_kickHold();
			run(h, 9);
			seqc_time_t t0 = 0;
			for (int again = 0; again <= twice; again++)
			{
				seqc_stop();
				seqc_rewind();
				t0 = h->now + fake_msToCycles(10 * STEP_MS);
				fake_process(h, t0);
				fake_clearLog(h);
				seqc_start();
				fake_process(h, t0);
				if (again < twice)
					fake_runUntil(h, t0 + fake_msToCycles(5.5 * STEP_MS), fake_msToCycles(1.0));
				ASSERT_EQ(steps(h, KICK), 0);
			}
			letGo(h, fake_cyclesToMs(t0) + c[i].back * STEP_MS);
			fake_runUntil(h, t0 + fake_msToCycles(63.5 * STEP_MS), fake_msToCycles(1.0));
			ASSERT_EQ(steps(h, KICK), ~0ull & ~from(0, c[i].first));
			ASSERT_EQ(h->errors, 0);
		}
	/* a song that ends under it */
	fake_host_t *h = sixteenths();
	h->songMode = true;
	h->song[0] = 0;
	h->song[1] = FAKE_SONG_END;
	start(h);
	run(h, 3);
	seqc_kickHold();
	run(h, 20);
	fake_clearLog(h);
	seqc_time_t t0 = h->now;
	seqc_start();
	fake_process(h, t0);
	fake_runUntil(h, t0 + fake_msToCycles(5.5 * STEP_MS), fake_msToCycles(1.0));
	ASSERT_EQ(steps(h, KICK), 0);
	ASSERT_TRUE(fake_count(h, FAKE_TRIGGER) > 0);
	/* a slave: Continue in the 16th 6, a song position with Continue, and Start. Let go so many clocks
	 * after it, before the first one (0), or while stopped (-1); in: the kick's first 16th */
	enum { CONTINUE, POSITION, START };
	static const struct { int how, back; unsigned in; } s[] = {
		{ CONTINUE, 7, 16 }, { CONTINUE, 0, 16 }, { CONTINUE, -1, 7 }, { POSITION, 1, 20 }, { POSITION, 7, 32 }, { POSITION, 0, 16 },
		{ POSITION, -1, 16 }, { START, 1, 4 }, { START, 7, 16 }, { START, 0, 0 }, { START, -1, 0 },
	};
	for (size_t i = 0; i < sizeof s / sizeof s[0]; i++)
	{
		h = sixteenths();
		seqc_setSyncMode(SEQC_SYNC_MIDI);
		fake_process(h, 0);
		const double clock = fake_clockCycles(120.0);
		fake_sync(h, SEQC_EV_START, fake_msToCycles(10.0));
		fake_runClocks(h, SEQC_EV_CLOCK, fake_msToCycles(10.0) + 1000, clock, 6 * 6 + 1, fake_msToCycles(1.0));
		seqc_kickHold();		/* in the 16th 6 */
		fake_sync(h, SEQC_EV_STOP, h->now + 1000);
		fake_clearLog(h);
		if (s[i].back < 0)
			seqc_kickBack();
		if (s[i].how == POSITION)
			seqc_songPosition(16);
		fake_sync(h, (s[i].how == START) ? SEQC_EV_START : SEQC_EV_CONTINUE, h->now + 1000);
		if (s[i].back > 0)
			fake_runClocks(h, SEQC_EV_CLOCK, h->now + (seqc_time_t)clock, clock, (uint32_t)s[i].back, fake_msToCycles(1.0));
		if (s[i].back >= 0)
			seqc_kickBack();
		fake_runClocks(h, SEQC_EV_CLOCK, h->now + (seqc_time_t)clock, clock, 40 * 6, fake_msToCycles(1.0));
		ASSERT_EQ(steps(h, KICK) & from(0, 39), from(s[i].in, 39));
		ASSERT_EQ(h->errors, 0);
	}
}

TEST_MAIN()
