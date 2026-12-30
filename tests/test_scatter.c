/*
 * test_scatter.c
 *
 * Scatter of LICHOMAT v0.11 in seq_core: four written parts, one knob each, and the landing.
 * SC1 a knob at 0 leaves the pattern as it is; SC2 every step of a knob moves the hits by a
 * little, the same knob plays the same and the way back is the way there; SC3 what each part
 * plays; SC4 the parts add up, tracks on their own grid stay out; SC5 early hits play once;
 * SC6 the landing; SC7 its lines, stop and start; SC8 the held roll's ramp; SC9 the cost;
 * SC10 to SC13 the landing with empty voices, other tempos, 12 steps, called off.
 *
 * Copyright (C) 2026 Tomasz Krzywicki
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * Licensed under the GNU General Public License version 3, with the additional
 * permission and terms in NOTICE.md. See LICENSE and NOTICE.md in the root of
 * the repository.
 */
#include <stdlib.h>
#include <string.h>
#include "fake_host.h"
#include "seqc_test.h"

#define STEP_MS 125.0	/* the fake host's 120 BPM: 96 ticks */
#define BARS 8
#define KICK 0
#define BASS 1
#define PERC 2
#define SNARE 3
#define HAT 5
#define OPEN 6

/* what played: per track and 16th the first hit's velocity, the second's, how many */
typedef struct { uint8_t vel[7][16 * BARS], rat[7][16 * BARS], n[7][16 * BARS]; } grid_t;

static void on(fake_host_t *h, uint8_t track, const char *steps)
{
	for (uint8_t s = 0; s < 16; s++)
		if (steps[s] == 'x')
			fake_setStep(h, 0, track, s, true);
}

/* a plain groove: four on the floor, a bass off the beat, a percussion, the backbeat, the hats */
static fake_host_t *groove(void)
{
	fake_host_t *h = fake_init();
	h->logMask = FAKE_LOG_BIT(FAKE_TRIGGER) | FAKE_LOG_BIT(FAKE_STEP_BOUNDARY);
	on(h, KICK,  "x...x...x...x...");
	on(h, BASS,  "..x...x...x...x.");
	on(h, PERC,  "..xx..xx..xx.x.x");
	on(h, SNARE, "....x.......x...");
	on(h, HAT,   "x...x...x...x...");
	on(h, OPEN,  "..x...x...x...x.");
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

static void read(const fake_host_t *h, grid_t *g)
{
	static const fake_rec_t *trig[2048];
	memset(g, 0, sizeof *g);
	for (uint8_t t = 0; t < 7; t++)
	{
		const size_t n = fake_triggers(h, t, trig, 2048);
		for (size_t i = 0; i < n && i < 2048; i++)
		{
			const uint32_t a = trig[i]->ev.absStep;
			if (a >= 16u * BARS)
				continue;
			if (g->n[t][a]++ == 0)
				g->vel[t][a] = trig[i]->ev.vel;
			else
				g->rat[t][a] = trig[i]->ev.vel;
		}
	}
}

/* four bars with the knobs from the start */
static void play(const uint8_t amount[4], grid_t *g)
{
	fake_host_t *h = groove();
	seqc_setScatter(amount);
	start(h);
	run(h, 63);
	read(h, g);
	ASSERT_EQ(h->errors, 0);
}

static grid_t dry, a, b;

/* the groove as written: each test runs alone */
static void readDry(void)
{
	fake_host_t *h = groove();
	start(h);
	run(h, 63);
	read(h, &dry);
	ASSERT_EQ(h->errors, 0);
}

TEST(SC1_zero_leaves_the_pattern_as_it_is)
{
	static const uint8_t none[4] = { 0, 0, 0, 0 }, all[4] = { 127, 127, 127, 127 };
	readDry();
	ASSERT_EQ(dry.vel[KICK][0], 127);
	play(none, &a);
	ASSERT_EQ(memcmp(&a, &dry, sizeof a), 0);
	/* up and down again: from the next 16th on nothing is left */
	fake_host_t *h = groove();
	seqc_setScatter(all);
	start(h);
	run(h, 40);
	seqc_setScatter(none);
	run(h, 63);
	read(h, &a);
	for (uint8_t t = 0; t < 7; t++)
		for (uint32_t s = 42; s < 64; s++)
			ASSERT_EQ(a.n[t][s] == dry.n[t][s] && a.vel[t][s] == dry.vel[t][s], 1);
}

TEST(SC2_every_step_of_a_knob_is_small_and_comes_back)
{
	static grid_t at[128];
	readDry();
	for (uint8_t k = 0; k < 4; k++)
	{
		uint32_t first = 0;
		for (uint32_t v = 0; v < 128; v++)
		{
			uint8_t amount[4] = { 0, 0, 0, 0 };
			amount[k] = (uint8_t)v;
			play(amount, &at[v]);
			if (v == 0)
				continue;
			int changed = 0;
			for (uint8_t t = 0; t < 7; t++)
				for (uint32_t s = 0; s < 64; s++)
				{
					const int d = abs((int)at[v].vel[t][s] - (int)at[v - 1].vel[t][s]);
					ASSERT_TRUE(d <= 9);		/* 7 % of full scale: no hit jumps in */
					changed += (d != 0) ? 1 : 0;
					if (s % 16 == 0)		/* the one is never touched */
						ASSERT_EQ(at[v].vel[t][s], dry.vel[t][s]);
					if (k != SEQC_SCAT_GAP && k != SEQC_SCAT_TRI)
						ASSERT_TRUE(at[v].vel[t][s] >= at[v - 1].vel[t][s]);	/* these two only add */
				}
			if (changed && !first)
				first = v;
		}
		ASSERT_EQ(first, 1u);		/* the knob's first step is there already */
		/* the same knob plays the same, whatever came before */
		const uint8_t probe[3] = { 20, 64, 110 };
		for (int i = 0; i < 3; i++)
		{
			uint8_t amount[4] = { 0, 0, 0, 0 };
			amount[k] = probe[i];
			play(amount, &a);
			ASSERT_EQ(memcmp(&a, &at[probe[i]], sizeof a), 0);
		}
	}
}

TEST(SC3_what_each_part_plays)
{
	readDry();
	/* ghosts: around the backbeat, softer than it; bar 4 first */
	play((const uint8_t[4]){ 12, 0, 0, 0 }, &a);
	ASSERT_TRUE(a.vel[SNARE][48 + 9] > 0 && a.vel[SNARE][48 + 9] < 40);
	ASSERT_EQ(a.vel[SNARE][0 + 9], 0);
	play((const uint8_t[4]){ 96, 0, 0, 0 }, &a);
	for (uint32_t bar = 0; bar < 4; bar++)
	{
		ASSERT_TRUE(a.vel[SNARE][16 * bar + 3] > 0 && a.vel[SNARE][16 * bar + 6] > 0 && a.vel[SNARE][16 * bar + 9] > 0);
		ASSERT_TRUE(a.vel[SNARE][16 * bar + 9] < 64);
		ASSERT_EQ(a.vel[SNARE][16 * bar + 4], 127);
		ASSERT_EQ(a.vel[KICK][16 * bar + 1], 0);
	}
	/* the pickup: three rising hits of the snare into the phrase's one, bars 1 and 3 stay */
	play((const uint8_t[4]){ 0, 45, 0, 0 }, &a);
	ASSERT_TRUE(a.vel[SNARE][61] > 0 && a.vel[SNARE][61] < a.vel[SNARE][62] && a.vel[SNARE][62] < a.vel[SNARE][63]);
	ASSERT_EQ(memcmp(a.vel[SNARE], dry.vel[SNARE], 16), 0);
	ASSERT_EQ(memcmp(a.vel[SNARE] + 32, dry.vel[SNARE] + 32, 16), 0);
	play((const uint8_t[4]){ 0, 127, 0, 0 }, &a);
	ASSERT_EQ(a.n[SNARE][63], 2);
	/* three against four: at the end only every third 16th of the percussion in bars 1 to 3 */
	play((const uint8_t[4]){ 0, 0, 127, 0 }, &a);
	for (uint32_t s = 1; s < 48; s++)
		if (s % 16 != 0)
			ASSERT_EQ(a.n[PERC][s], (s % 3 == 0) ? 1 : 0);
	ASSERT_EQ(memcmp(a.vel[PERC] + 48, dry.vel[PERC] + 48, 16), 0);
	ASSERT_EQ(memcmp(a.vel[KICK], dry.vel[KICK], 64), 0);
	/* the holes: the second half of bar 4, the hats before the snare before the kick */
	play((const uint8_t[4]){ 0, 0, 0, 40 }, &a);
	ASSERT_EQ(a.n[OPEN][58] + a.n[OPEN][62] + a.n[HAT][56], 0);
	ASSERT_EQ(a.vel[KICK][56], 127);
	ASSERT_EQ(a.vel[SNARE][60], 127);
	play((const uint8_t[4]){ 0, 0, 0, 127 }, &a);
	for (uint32_t s = 56; s < 64; s++)
		for (uint8_t t = 0; t < 7; t++)
			ASSERT_EQ(a.n[t][s], 0);
	for (uint8_t t = 0; t < 7; t++)
	{
		ASSERT_EQ(memcmp(a.vel[t], dry.vel[t], 24), 0);
		ASSERT_EQ(memcmp(a.vel[t] + 32, dry.vel[t] + 32, 24), 0);
	}
}

TEST(SC4_the_parts_add_up_and_leave_free_tracks_alone)
{
	/* the pickup plays through the holes as loud as without them */
	play((const uint8_t[4]){ 0, 90, 0, 0 }, &a);
	play((const uint8_t[4]){ 0, 90, 0, 127 }, &b);
	for (uint32_t s = 61; s < 64; s++)
		ASSERT_EQ(b.vel[SNARE][s], a.vel[SNARE][s]);
	/* a percussion on its own grid plays what is written */
	fake_host_t *h = groove();
	fake_setTempo(h, 0, PERC, 3);
	start(h);
	run(h, 63);
	read(h, &a);
	h = groove();
	fake_setTempo(h, 0, PERC, 3);
	seqc_setScatter((const uint8_t[4]){ 127, 127, 127, 127 });
	start(h);
	run(h, 63);
	read(h, &b);
	ASSERT_EQ(memcmp(a.vel[PERC], b.vel[PERC], sizeof a.vel[PERC]), 0);
	ASSERT_EQ(memcmp(a.n[PERC], b.n[PERC], sizeof a.n[PERC]), 0);
	/* an empty pattern stays empty */
	h = fake_init();
	seqc_setScatter((const uint8_t[4]){ 127, 127, 127, 127 });
	start(h);
	run(h, 63);
	ASSERT_EQ(fake_count(h, FAKE_TRIGGER), 0);
	ASSERT_EQ(h->errors, 0);
}

TEST(SC5_early_hits_play_once_while_the_knobs_move)
{
	fake_useMicro(true);
	fake_host_t *h = groove();
	for (uint8_t t = 0; t < 7; t++)
		for (uint8_t s = 0; s < 16; s++)
			fake_setMicro(h, 0, t, s, (s & 1u) ? -30 : 20);
	start(h);
	for (uint32_t s = 0; s < 126; s++)	/* every knob moves with every 16th */
	{
		const uint8_t v = (uint8_t)((s * 37u) % 128u);
		seqc_setScatter((const uint8_t[4]){ v, (uint8_t)(127u - v), (uint8_t)((v + 40u) % 128u), (uint8_t)(v / 2u) });
		run(h, s);
	}
	read(h, &a);
	for (uint8_t t = 0; t < 7; t++)
		for (uint32_t s = 0; s < 126; s++)
		{
			ASSERT_TRUE(a.n[t][s] <= 2);
			if (a.n[t][s] == 2)
				ASSERT_TRUE(t == SNARE || t == HAT);	/* the rolls' */
			if (s % 16 == 0)
				ASSERT_EQ(a.n[t][s], (t == KICK || t == HAT) ? 1 : 0);
		}
	ASSERT_EQ(h->errors, 0);
	fake_useMicro(false);
}

/* the boundary at which seqc_landings() went up, seen by the host */
static uint8_t seen;
static uint32_t landedAt;
static void watch(fake_host_t *h, uint32_t absStep)
{
	(void)h;
	if (seqc_landings() != seen)
	{
		seen = seqc_landings();
		landedAt = absStep;
	}
}

TEST(SC6_the_landing_is_the_pattern_as_it_is)
{
	readDry();
	fake_host_t *h = groove();
	h->onStepBoundary = watch;
	seen = 0;
	landedAt = 0;
	start(h);
	run(h, 17);
	seqc_landHold();			/* from the next beat, 16th 20 */
	run(h, 69);
	const uint32_t to = seqc_nextLine(16, 4);
	ASSERT_EQ(to, 80u);
	seqc_landAt(to, 4);
	run(h, 111);
	read(h, &a);
	ASSERT_EQ(seen, 1);
	ASSERT_EQ(landedAt, 80u);
	for (uint32_t s = 0; s < 20; s++)
		for (uint8_t t = 0; t < 7; t++)
			ASSERT_EQ(a.vel[t][s], dry.vel[t][s]);
	uint32_t hats = 0;
	for (uint32_t s = 20; s < 80; s++)
	{
		ASSERT_EQ(a.n[KICK][s], 0);
		if (s >= 20 + 48)
			hats += a.n[HAT][s] + a.n[OPEN][s];
	}
	ASSERT_EQ(hats, 0u);
	for (uint32_t s = 20 + 48; s < 76; s++)		/* shared out: one hit at least in every 16th */
		ASSERT_TRUE(a.n[BASS][s] + a.n[PERC][s] + a.n[SNARE][s] > 0);
	for (uint32_t s = 76; s < 80; s++)
		for (uint8_t t = 0; t < 7; t++)
			ASSERT_EQ(a.n[t][s], (s == 79 && t == SNARE) ? 1 : 0);
	for (uint32_t s = 80; s < 111; s++)
		for (uint8_t t = 0; t < 7; t++)
			ASSERT_EQ(a.vel[t][s], dry.vel[t][s % 64]);

	/* without a hold only the hole is left out, and no hole is no change at all */
	for (uint8_t hole = 0; hole <= 4; hole += 2)
	{
		h = groove();
		start(h);
		run(h, 20);
		seqc_landAt(seqc_nextLine(16, 4), hole);
		run(h, 63);
		read(h, &a);
		for (uint32_t s = 0; s < 63; s++)
			for (uint8_t t = 0; t < 7; t++)
			{
				const bool in = s >= 32u - hole && s < 32;
				const uint8_t want = !in ? dry.vel[t][s] : (hole == 4 && s == 31 && t == SNARE) ? 127 : 0;
				ASSERT_EQ(a.vel[t][s], want);
			}
	}
}

TEST(SC7_lines_and_stop)
{
	fake_host_t *h = groove();
	start(h);
	run(h, 5);
	ASSERT_EQ(seqc_nextLine(16, 4), 16u);
	ASSERT_EQ(seqc_nextLine(64, 32), 64u);
	run(h, 13);
	ASSERT_EQ(seqc_nextLine(16, 4), 32u);	/* under a beat: the bar after */
	run(h, 40);
	ASSERT_EQ(seqc_nextLine(64, 32), 128u);	/* under two bars: the phrase after */
	/* a stop drops the landing and keeps the knobs */
	seqc_setScatter((const uint8_t[4]){ 96, 0, 0, 0 });
	seqc_landHold();
	run(h, 50);
	seqc_stop();
	seqc_rewind();
	const seqc_time_t t0 = fake_msToCycles(60 * STEP_MS);
	fake_process(h, t0);
	static const fake_rec_t *trig[256];
	const size_t kicks = fake_triggers(h, KICK, trig, 256), snares = fake_triggers(h, SNARE, trig, 256);
	seqc_start();
	fake_process(h, t0);
	fake_runUntil(h, t0 + fake_msToCycles(15.5 * STEP_MS), fake_msToCycles(2.0));
	ASSERT_EQ(fake_triggers(h, KICK, trig, 256) - kicks, 4u);
	ASSERT_EQ(fake_triggers(h, SNARE, trig, 256) - snares, 5u);	/* two and three ghosts */
	ASSERT_EQ(h->errors, 0);
}

TEST(SC9_long_and_empty_tracks_cost_no_scans)
{
	/* 64 steps, three voices empty, every knob on: a boundary asks for whole tracks, not for steps */
	fake_host_t *h = fake_init();
	h->logMask = FAKE_LOG_BIT(FAKE_TRIGGER);
	for (uint8_t t = 0; t < 7; t++)
		h->length[0][t] = 64;
	fake_setStep(h, 0, KICK, 0, true);
	fake_setStep(h, 0, HAT, 60, true);
	seqc_setScatter((const uint8_t[4]){ 90, 90, 90, 90 });
	start(h);
	run(h, 63);
	const uint32_t steps = h->reads[FAKE_READ_STEP_ON], tracks = h->reads[FAKE_READ_TRACK_STEPS];
	run(h, 127);
	ASSERT_TRUE(h->reads[FAKE_READ_STEP_ON] - steps <= 64u * 14u);
	ASSERT_TRUE(h->reads[FAKE_READ_TRACK_STEPS] - tracks <= 64u * 14u * 16u);
	/* and a host without trackSteps() plays the same */
	play((const uint8_t[4]){ 90, 80, 70, 60 }, &a);
	h = groove();
	seqc_host_t bare = h->host;
	bare.trackSteps = NULL;
	seqc_init(&bare, SEQC_CPU_HZ);
	seqc_setScatter((const uint8_t[4]){ 90, 80, 70, 60 });
	start(h);
	run(h, 63);
	read(h, &b);
	ASSERT_EQ(memcmp(&a, &b, sizeof a), 0);
}

TEST(SC10_the_hold_never_falls_silent)
{
	/* only a kick and hats: from the fourth bar on the hats play on */
	fake_host_t *h = fake_init();
	h->logMask = FAKE_LOG_BIT(FAKE_TRIGGER);
	on(h, KICK, "x...x...x...x...");
	on(h, HAT,  "..x...x...x...x.");
	start(h);
	run(h, 1);
	seqc_landHold();
	run(h, 90);
	read(h, &a);
	for (uint32_t bar = 1; bar < 5; bar++)
		ASSERT_EQ(a.n[HAT][16 * bar + 2] + a.n[HAT][16 * bar + 10], 2);
	/* one voice of the three: it carries every 16th */
	h = fake_init();
	h->logMask = FAKE_LOG_BIT(FAKE_TRIGGER);
	on(h, KICK, "x...x...x...x...");
	on(h, BASS, "..x...x...x...x.");
	start(h);
	run(h, 1);
	seqc_landHold();
	run(h, 90);
	read(h, &a);
	for (uint32_t s = 4 + 48; s < 90; s++)
		ASSERT_EQ(a.n[BASS][s], 1);
	ASSERT_EQ(h->errors, 0);
}

TEST(SC11_a_track_that_ran_at_another_tempo_keeps_the_masters_place)
{
	/* the kick at half time for a while, then at x1 again: its own count of steps is behind */
	readDry();
	fake_host_t *h = groove();
	fake_setTempo(h, 0, KICK, 2);
	fake_setTempo(h, 0, SNARE, 8);
	start(h);
	run(h, 28);
	fake_setTempo(h, 0, KICK, GROOVE_TEMPO_X1);
	fake_setTempo(h, 0, SNARE, GROOVE_TEMPO_X1);
	run(h, 34);
	seqc_landHold();
	run(h, 70);
	const uint32_t to = seqc_nextLine(16, 4);
	seqc_landAt(to, 4);
	run(h, 90);
	const fake_rec_t *k[256];
	const size_t n = fake_triggers(h, KICK, k, 256);
	ASSERT_TRUE(n < 256);
	for (size_t i = 0; i < n; i++)
	{
		const double at = k[i]->ev.tick / 96.0;
		ASSERT_TRUE(at < 36.5 || at >= (double)to - 0.01);
	}
	const fake_rec_t *s[256];
	const size_t m = fake_triggers(h, SNARE, s, 256);
	int inHole = 0;
	for (size_t i = 0; i < m; i++)
	{
		const double left = (double)to - s[i]->ev.tick / 96.0;
		if (left > 0.01 && left < 4.01)
		{
			ASSERT_TRUE(left < 1.01);
			inHole++;
		}
	}
	ASSERT_EQ(inHole, 1);
}

TEST(SC12_a_pattern_of_12_lands_on_its_own_start)
{
	fake_host_t *h = groove();
	h->onStepBoundary = watch;
	for (uint8_t t = 0; t < 7; t++)
		h->length[0][t] = 12;
	seen = 0;
	start(h);
	run(h, 14);
	const uint32_t to = seqc_nextLine(16, 4);
	ASSERT_EQ(to, 24u);
	ASSERT_EQ(seqc_nextLine(64, 32), 48u);
	seqc_landAt(to, 4);
	run(h, 40);
	read(h, &a);
	ASSERT_EQ(landedAt, 24u);
	ASSERT_EQ(a.n[KICK][24], 1);
	ASSERT_EQ(a.n[KICK][20], 0);
	/* the knobs leave every pattern start alone */
	h = groove();
	for (uint8_t t = 0; t < 7; t++)
		h->length[0][t] = 12;
	seqc_setScatter((const uint8_t[4]){ 127, 127, 127, 127 });
	start(h);
	run(h, 120);
	read(h, &a);
	for (uint32_t s = 0; s < 120; s += 12)
	{
		ASSERT_EQ(a.vel[KICK][s], 127);
		ASSERT_EQ(a.n[SNARE][s] + a.n[PERC][s] + a.n[BASS][s], 0);
	}
	ASSERT_EQ(h->errors, 0);
}

TEST(SC13_landing_called_off)
{
	readDry();
	fake_host_t *h = groove();
	start(h);
	run(h, 4);
	seqc_landHold();
	run(h, 9);
	seqc_landOff();
	run(h, 20);
	seqc_landAt(32, 4);
	seqc_landOff();
	run(h, 63);
	read(h, &a);
	for (uint32_t s = 11; s < 63; s++)
		for (uint8_t t = 0; t < 7; t++)
			ASSERT_EQ(a.vel[t][s], dry.vel[t][s]);
	ASSERT_EQ(seqc_landings(), 0);
}

TEST(SC8_a_held_roll_comes_up)
{
	static const fake_rec_t *trig[64];
	for (int ramp = 0; ramp < 2; ramp++)
	{
		fake_host_t *h = fake_init();
		h->logMask = FAKE_LOG_BIT(FAKE_TRIGGER);
		seqc_setRollRamp(ramp != 0);
		start(h);
		run(h, 3);
		h->rollRate[2] = SEQC_ROLL(1, 1);
		run(h, 11);
		h->rollRate[2] = 0;
		run(h, 13);
		h->rollRate[2] = SEQC_ROLL(1, 1);
		run(h, 15);
		const size_t n = fake_triggers(h, 2, trig, 64);
		ASSERT_TRUE(n >= 10 && n < 64);
		ASSERT_EQ(trig[0]->ev.vel, ramp ? 45 : SEQC_ROLL_VELOCITY);
		ASSERT_EQ(trig[4]->ev.vel, SEQC_ROLL_VELOCITY);
		ASSERT_EQ(trig[7]->ev.vel, SEQC_ROLL_VELOCITY);
		for (size_t i = 1; i < 5; i++)
			ASSERT_TRUE(trig[i]->ev.vel >= trig[i - 1]->ev.vel);
		ASSERT_EQ(trig[n - 2]->ev.vel, ramp ? 45 : SEQC_ROLL_VELOCITY);	/* let go: it starts again */
	}
}

TEST_MAIN()
