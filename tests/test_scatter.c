/*
 * test_scatter.c
 *
 * Scatter of LICHOMAT v0.11 in seq_core, with the rules of v0.12: four parts, one knob each, and
 * the landing. SC1 a knob at 0 leaves the pattern as it is; SC2 a knob is heard from its first step
 * on, in every bar, no hit comes in from nothing, more knob never does less, the same knob plays the
 * same; SC3 what each part plays; SC4 the parts add up, tracks on their own grid stay out; SC5 early
 * hits play once; SC6 the landing; SC7 its lines, stop and start; SC8 the held roll's ramp; SC9 the
 * cost; SC10 to SC13 the landing with empty voices, other tempos, 12 steps, called off; SC14 every
 * knob on the patterns that starve it; SC15 the open hat rings; SC16 mutes and faders; SC17 steps
 * with a chance; SC18 a turn in the middle of a bar; SC19 who wins where; SC20 the added hit itself;
 * SC21 a song; SC22 the knobs' whole travel; SC23 the pickups; SC24 the snare's places.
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

/* four bars of any pattern: the tracks' 16 steps, NULL for none */
typedef const char *pat_t[7];
static fake_host_t *host(const pat_t steps)
{
	fake_host_t *h = fake_init();
	h->logMask = FAKE_LOG_BIT(FAKE_TRIGGER) | FAKE_LOG_BIT(FAKE_STEP_BOUNDARY);
	for (uint8_t t = 0; t < 7; t++)
		if (steps[t] != NULL)
			on(h, t, steps[t]);
	return h;
}
static void playHost(fake_host_t *h, const uint8_t amount[4], grid_t *g)
{
	seqc_setScatter(amount);
	start(h);
	run(h, 63);
	read(h, g);
	ASSERT_EQ(h->errors, 0);
}
/* the cells of a bar that a listener notices against the dry grid: a hit that came in at 60 % or
 * more, one that went, one 6 dB away, a second stroke at 60 % or more */
static int noticed(const grid_t *wet, const grid_t *plain, uint32_t bar)
{
	int n = 0;
	for (uint8_t t = 0; t < 7; t++)
		for (uint32_t s = 16 * bar; s < 16 * bar + 16; s++)
		{
			const int w = wet->vel[t][s], d = plain->vel[t][s];
			n += (d == 0 && w >= 76) || (d != 0 && 2 * w <= d) || (wet->n[t][s] > plain->n[t][s] && wet->rat[t][s] >= 76);
		}
	return n;
}

TEST(SC2_a_knob_is_there_from_the_first_step_and_only_grows)
{
	static grid_t at[128];
	readDry();
	for (uint8_t k = 0; k < 4; k++)
	{
		for (uint32_t v = 0; v < 128; v++)
		{
			uint8_t amount[4] = { 0, 0, 0, 0 };
			amount[k] = (uint8_t)v;
			play(amount, &at[v]);
			if (v == 0)
			{
				ASSERT_EQ(memcmp(&at[0], &dry, sizeof dry), 0);
				continue;
			}
			for (uint32_t bar = 0; bar < 4; bar++)	/* one change a beat, in every bar of the phrase */
				ASSERT_TRUE(noticed(&at[v], &dry, bar) >= 3);
			for (uint8_t t = 0; t < 7; t++)
				for (uint32_t s = 0; s < 64; s++)
				{
					const int w = at[v].vel[t][s], before = at[v - 1].vel[t][s], d = dry.vel[t][s];
					if (d == 0 && w != 0)
						ASSERT_TRUE(w >= 76);		/* 60 % of the track's 127: never from nothing */
					if (s % 16 == 0 || (t == KICK && (k != SEQC_SCAT_GAP || v < 85)))
						ASSERT_TRUE(w == d && at[v].n[t][s] == dry.n[t][s]);	/* the one, the kick */
					if (k == SEQC_SCAT_GAP)
						ASSERT_TRUE(w <= before && at[v].n[t][s] <= at[v - 1].n[t][s]);
					else if (k == SEQC_SCAT_TRI && s % 3 != 0)
						ASSERT_TRUE(w <= before);
					else
						ASSERT_TRUE(w >= before && w >= d && at[v].n[t][s] >= at[v - 1].n[t][s]
								&& (at[v - 1].n[t][s] < 2 || at[v].rat[t][s] >= at[v - 1].rat[t][s]));
				}
		}
		/* further is more: the changes grow over every third of the travel */
		int sum[4] = { 0, 0, 0, 0 };
		static const uint8_t third[4] = { 5, 48, 88, 127 };
		for (int i = 0; i < 4; i++)
			for (uint32_t bar = 0; bar < 4; bar++)
				sum[i] += noticed(&at[third[i]], &dry, bar);
		ASSERT_TRUE(sum[0] < sum[1] && sum[1] < sum[2] && sum[2] < sum[3]);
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
	/* ghosts: here the hat has room in the beat's second 16th only, before the open one; a quiet hit
	 * in every beat of every bar, all bars alike */
	play((const uint8_t[4]){ 5, 0, 0, 0 }, &a);
	for (uint32_t s = 0; s < 64; s++)
	{
		ASSERT_EQ(a.n[HAT][s], (s % 4 == 0 || s % 4 == 1) ? 1 : 0);
		if (s % 4 == 1)
			ASSERT_TRUE(a.vel[HAT][s] >= 90 && a.vel[HAT][s] < 127);
	}
	ASSERT_EQ(memcmp(a.vel[SNARE], dry.vel[SNARE], 64), 0);
	/* then the snare's around the backbeat, in what is left the others; softer than the backbeat */
	play((const uint8_t[4]){ 64, 0, 0, 0 }, &a);
	for (uint32_t bar = 0; bar < 4; bar++)
	{
		ASSERT_EQ(memcmp(a.vel[SNARE], a.vel[SNARE] + 16 * bar, 16), 0);
		ASSERT_TRUE(a.vel[SNARE][16 * bar + 6] >= 76 && a.vel[SNARE][16 * bar + 6] < 115);
		ASSERT_TRUE(a.vel[SNARE][16 * bar + 14] >= 76 && a.vel[SNARE][16 * bar + 14] < 115);
		ASSERT_EQ(a.vel[SNARE][16 * bar + 4], 127);
	}
	/* one voice in each 16th until the percussion joins in from 81, and a pickup over it */
	play((const uint8_t[4]){ 80, 0, 0, 0 }, &a);
	for (uint32_t s = 0; s < 64; s++)
	{
		int added = 0;
		for (uint8_t t = 0; t < 7; t++)
			added += a.n[t][s] - dry.n[t][s];
		const bool pickup = (a.n[SNARE][s] > dry.n[SNARE][s] && dry.n[SNARE][(s + 1) % 64])
				|| (a.n[PERC][s] > dry.n[PERC][s] && dry.n[PERC][(s + 1) % 64]);
		ASSERT_TRUE(added <= (pickup ? 2 : 1));
	}
	/* the roll: 32nds in the last 16th of every beat, by a voice that may */
	play((const uint8_t[4]){ 0, 5, 0, 0 }, &a);
	for (uint32_t s = 0; s < 64; s++)
	{
		int doubles = 0;
		for (uint8_t t = 0; t < 7; t++)
			doubles += (a.n[t][s] == 2) ? 1 : 0;
		ASSERT_EQ(doubles, (s % 4 == 3) ? 1 : 0);
	}
	/* the run into every one: it rises, and is the longer the further the knob is */
	play((const uint8_t[4]){ 0, 45, 0, 0 }, &a);
	for (uint32_t bar = 0; bar < 4; bar++)
	{
		const uint32_t s = 16 * bar;
		ASSERT_TRUE(a.vel[SNARE][s + 13] >= 76 && a.vel[SNARE][s + 13] < a.vel[SNARE][s + 14] && a.vel[SNARE][s + 14] < a.vel[SNARE][s + 15]);
		ASSERT_EQ(a.n[SNARE][s + 9], 0);
		ASSERT_EQ(a.n[SNARE][s + 10] != 0, bar == 3);	/* a little longer into the phrase's one */
	}
	play((const uint8_t[4]){ 0, 127, 0, 0 }, &a);
	for (uint32_t bar = 0; bar < 4; bar++)
		for (uint32_t s = 4; s < 16; s++)
			ASSERT_EQ(a.n[SNARE][16 * bar + s], (s >= 12) ? 2 : 1);
	/* three against four: at once the missing hits of the percussion, at the end only they are left */
	play((const uint8_t[4]){ 0, 0, 1, 0 }, &a);
	for (uint32_t s = 1; s < 64; s++)
		if (s % 16 != 0 && s % 3 == 0)
			ASSERT_TRUE(a.vel[PERC][s] >= 88);
	play((const uint8_t[4]){ 0, 0, 127, 0 }, &a);
	for (uint32_t s = 1; s < 64; s++)
		if (s % 16 != 0)
		{
			ASSERT_EQ(a.n[PERC][s], (s % 3 == 0) ? 1 : 0);
			if (s % 3 != 0)
				ASSERT_EQ(a.n[HAT][s] + a.n[OPEN][s], 0);
		}
	ASSERT_EQ(memcmp(a.vel[KICK], dry.vel[KICK], 64), 0);
	ASSERT_EQ(memcmp(a.vel[BASS], dry.vel[BASS], 64), 0);
	for (uint32_t s = 4; s < 64; s += 8)
		ASSERT_EQ(a.vel[SNARE][s], 127);
	/* the holes: what is written last in a beat goes first; the backbeat and the kick late */
	play((const uint8_t[4]){ 0, 0, 0, 1 }, &a);
	for (uint32_t s = 0; s < 64; s++)
		if (s % 16 == 15)
			ASSERT_EQ(a.n[PERC][s], 0);
		else
			ASSERT_TRUE((s % 4 == 3) ? (a.vel[PERC][s] <= 51) : (a.vel[PERC][s] == dry.vel[PERC][s]));	/* 8 dB down */
	/* one beat after the other: the last, then the second, the third, the first */
	static const uint8_t from[4] = { 16, 6, 11, 1 };
	for (int beat = 0; beat < 4; beat++)
		for (int d = 0; d < 2; d++)
		{
			play((const uint8_t[4]){ 0, 0, 0, (uint8_t)(from[beat] - 1 + d) }, &a);
			for (uint32_t bar = 0; bar < 4; bar++)
				ASSERT_EQ(a.n[PERC][16 * bar + 4 * (uint32_t)beat + 3], (d || !dry.n[PERC][4 * beat + 3]) ? 0 : 1);
		}
	play((const uint8_t[4]){ 0, 0, 0, 20 }, &a);
	for (uint32_t s = 0; s < 64; s++)
		ASSERT_EQ(a.n[PERC][s], (s % 4 == 3) ? 0 : dry.n[PERC][s]);
	play((const uint8_t[4]){ 0, 0, 0, 60 }, &a);
	for (uint32_t s = 0; s < 64; s++)
	{
		ASSERT_EQ(a.n[PERC][s] + a.n[OPEN][s] + a.n[BASS][s], 0);
		ASSERT_EQ(a.vel[KICK][s] == dry.vel[KICK][s] && a.vel[SNARE][s] == dry.vel[SNARE][s], 1);
	}
	play((const uint8_t[4]){ 0, 0, 0, 127 }, &a);
	for (uint32_t s = 0; s < 64; s++)
		for (uint8_t t = 0; t < 7; t++)
			ASSERT_EQ(a.n[t][s], (s % 16 == 0) ? dry.n[t][s] : (t == KICK && s % 16 == 4) ? 1 : 0);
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
			ASSERT_TRUE(a.n[t][s] <= ((t == KICK) ? 1 : 2));	/* the rolls' */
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
	ASSERT_EQ(fake_triggers(h, SNARE, trig, 256) - snares, 2u + 4u);	/* two, and a ghost before each and on 6 and 14 */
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
	const uint32_t steps = h->reads[FAKE_READ_STEP_ON], tracks = h->reads[FAKE_READ_TRACK_STEPS], data = h->reads[FAKE_READ_STEP];
	run(h, 127);
	ASSERT_TRUE(h->reads[FAKE_READ_STEP_ON] - steps <= 64u * 14u);
	ASSERT_TRUE(h->reads[FAKE_READ_TRACK_STEPS] - tracks <= 64u * 14u * 3u);
	ASSERT_TRUE(h->reads[FAKE_READ_STEP] - data <= 64u * 14u * 4u);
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

/* the patterns that starved a knob in v0.11 or in a prototype */
static const struct { const char *name; pat_t p; } hard[] = {
	{ "a kick and a closed hat",	{ "x...x...x...x...", NULL, NULL, NULL, NULL, "..x...x...x...x.", NULL } },
	{ "the hat on the beat",	{ "x...x...x...x...", NULL, NULL, NULL, NULL, "x...x...x...x...", NULL } },
	{ "straight 16ths",		{ "x...x...x...x...", NULL, NULL, NULL, NULL, "xxxxxxxxxxxxxxxx", NULL } },
	{ "the open hat alone",		{ "x...x...x...x...", NULL, NULL, NULL, NULL, NULL, "..x...x...x...x." } },
	{ "open hat, hat and snare",	{ "x...x...x...x...", NULL, NULL, "....x.......x...", NULL, "x...x...x...x...", "..x...x...x...x." } },
	{ "a kick and a snare",		{ "x...x...x...x...", NULL, NULL, "....x.......x...", NULL, NULL, NULL } },
	{ "one hit a bar",		{ "x...x...x...x...", NULL, "......x.........", NULL, NULL, NULL, NULL } },
	{ "all of them, always",	{ "x...x...x...x...", "xxxxxxxxxxxxxxxx", "xxxxxxxxxxxxxxxx", "xxxxxxxxxxxxxxxx", "xxxxxxxxxxxxxxxx", "xxxxxxxxxxxxxxxx", "xxxxxxxxxxxxxxxx" } },
};
#define HARD (sizeof hard / sizeof hard[0])

TEST(SC14_no_pattern_starves_a_knob)
{
	static const uint8_t none[4] = { 0, 0, 0, 0 };
	for (size_t i = 0; i < HARD; i++)
	{
		playHost(host(hard[i].p), none, &dry);
		for (uint8_t k = 0; k < 4; k++)
		{
			int last = 0;
			for (uint32_t v = 5; v < 128; v += (v == 5) ? 11 : 16)	/* 5, 16, 32 .. */
			{
				uint8_t amount[4] = { 0, 0, 0, 0 };
				amount[k] = (uint8_t)v;
				playHost(host(hard[i].p), amount, &a);
				int all = 0;
				for (uint32_t bar = 0; bar < 4; bar++)
				{
					const int n = noticed(&a, &dry, bar);
					if (n == 0)
						printf("%s: knob %u at %u, bar %u\n", hard[i].name, k, (unsigned)v, (unsigned)bar);
					ASSERT_TRUE(n > 0);
					all += n;
				}
				ASSERT_TRUE(all >= last);
				last = all;
			}
		}
	}
}

/* how far the bars are from the dry ones: the velocities that differ, of every hit */
static int distance(const grid_t *wet, const grid_t *plain)
{
	int sum = 0;
	for (uint8_t t = 0; t < 7; t++)
		for (uint32_t s = 0; s < 64; s++)
			sum += abs(wet->vel[t][s] - plain->vel[t][s]) + abs(wet->rat[t][s] - plain->rat[t][s]);
	return sum;
}

TEST(SC22_the_whole_travel_does_something)
{
	/* the sparse patterns above, and one whose kick leaves the second half alone: wherever the knob
	 * stands, a quarter of its travel on the bars have changed by a 40th of the whole way or more */
	static const uint8_t none[4] = { 0, 0, 0, 0 };
	static const pat_t half = { "x.....x.........", NULL, NULL, NULL, NULL, "..x...x...x...x.", NULL };
	for (size_t i = 0; i <= HARD; i++)
	{
		const char *const *p = (i < HARD) ? hard[i].p : half;
		playHost(host(p), none, &dry);
		for (uint8_t k = 2; k < 4; k++)		/* tri and gap take away: they could run out of hits */
		{
			static int at[128];
			uint8_t amount[4] = { 0, 0, 0, 0 };
			for (uint32_t v = 1; v < 128; v++)
			{
				amount[k] = (uint8_t)v;
				playHost(host(p), amount, &a);
				at[v] = distance(&a, &dry);
			}
			/* gap from 64 on: the backbeat and the kick, few and loud, SC3; one or two hits a bar are soon gone */
			const uint32_t end = (k == SEQC_SCAT_TRI) ? 96 : (i == HARD) ? 32 : (hard[i].p[HAT] || hard[i].p[OPEN]) ? 64 : 0;
			for (uint32_t v = 1; v < end; v++)
			{
				if (40 * abs(at[v + 31] - at[v]) < at[127])
					printf("%s: knob %u stands still from %u\n", (i < HARD) ? hard[i].name : "no kick late", k, (unsigned)v);
				ASSERT_TRUE(40 * abs(at[v + 31] - at[v]) >= at[127]);
			}
		}
	}
}

TEST(SC15_an_added_hat_never_cuts_the_open_one)
{
	static const char *open[4] = { "..x...x...x...x.", "...x.......x....", "x.......x.......", "..x..x..x..x..x." };
	static const char *shut[3] = { "x...x...x...x...", "x...............", "x.x.....x.x....." };
	for (int o = 0; o < 4; o++)
		for (int c = 0; c < 3; c++)
			for (uint8_t k = 0; k < 3; k++)
				for (uint32_t v = 7; v < 128; v += 24)
				{
					const pat_t p = { "x...x...x...x...", NULL, "..xx..xx..xx.x.x", "....x.......x...", NULL, shut[c], open[o] };
					uint8_t amount[4] = { 0, 0, 0, 0 };
					amount[k] = (uint8_t)v;
					playHost(host(p), amount, &a);
					for (uint32_t s = 0; s < 64; s++)
					{
						const bool written = shut[c][s % 16] == 'x';
						if (a.n[HAT][s] <= (written ? 1 : 0))
							continue;
						/* a closed hat of scatter's: back to the open one there is a written closed hat, or a beat */
						for (uint32_t back = 0; back < 4 && back <= s; back++)
						{
							ASSERT_EQ(a.n[OPEN][s - back], 0);
							if (shut[c][(s - back) % 16] == 'x')
								break;
						}
					}
				}
}

TEST(SC16_a_muted_track_hands_its_job_on)
{
	static const uint8_t mutes[3] = { 1u << SNARE, (1u << PERC) | (1u << HAT), (uint8_t)(0x7Fu & ~((1u << KICK) | (1u << HAT))) };
	static const uint8_t none[4] = { 0, 0, 0, 0 };
	for (int fader = 0; fader < 2; fader++)
		for (int m = 0; m < 3; m++)
			for (uint8_t k = 0; k < 4; k++)
				for (uint32_t v = 5; v < 128; v += 61)	/* 5, 66, 127 */
				{
					uint8_t amount[4] = { 0, 0, 0, 0 };
					amount[k] = (uint8_t)v;
					for (int wet = 0; wet < 2; wet++)
					{
						fake_host_t *h = groove();
						for (uint8_t t = 0; t < 7; t++)
							(fader ? h->silent : h->muted)[t] = (mutes[m] >> t) & 1u;
						playHost(h, wet ? amount : none, wet ? &a : &dry);
					}
					for (uint8_t t = 0; t < 7; t++)
						if ((mutes[m] >> t) & 1u)
						{	/* a fader that is down: the track plays what is written, nobody hears it */
							memset(a.vel[t], 0, sizeof a.vel[t]); memset(a.n[t], 0, sizeof a.n[t]); memset(a.rat[t], 0, sizeof a.rat[t]);
							memset(dry.vel[t], 0, sizeof dry.vel[t]); memset(dry.n[t], 0, sizeof dry.n[t]);
						}
					for (uint32_t bar = 0; bar < 4; bar++)
						ASSERT_TRUE(noticed(&a, &dry, bar) > 0);
				}
	/* a mute in the middle of a bar: the next voice takes over from the next 16th on */
	fake_host_t *h = groove();
	seqc_setScatter((const uint8_t[4]){ 0, 90, 0, 0 });
	start(h);
	run(h, 9);
	h->muted[SNARE] = true;
	run(h, 31);
	read(h, &a);
	ASSERT_TRUE(a.n[SNARE][8] == 1 && a.n[SNARE][9] == 1 && a.n[SNARE][10] == 0);
	ASSERT_TRUE(a.n[PERC][12] >= 1 && a.n[PERC][14] >= 1 && a.n[PERC][15] >= 1);
}

TEST(SC17_a_hit_that_did_not_play_does_not_block)
{
	static const uint8_t none[4] = { 0, 0, 0, 0 };
	/* every 16th of the only hat has a hit that never plays, or one bar in four */
	static const uint8_t chance[2] = { 0, STEP_COND_1_2 + 5 };	/* 1:4 */
	const pat_t p = { "x...x...x...x...", NULL, NULL, NULL, NULL, "xxxxxxxxxxxxxxxx", NULL };
	for (int c = 0; c < 2; c++)
		for (uint8_t k = 0; k < 3; k++)
		{
			uint8_t amount[4] = { 0, 0, 0, 0 };
			amount[k] = 40;
			for (int wet = 0; wet < 2; wet++)
			{
				fake_host_t *h = host(p);
				for (uint8_t s = 0; s < 16; s++)
					fake_setStepData(h, 0, HAT, s, 127, 60, chance[c]);
				playHost(h, wet ? amount : none, wet ? &a : &dry);
			}
			for (uint32_t bar = 0; bar < 4; bar++)
			{
				ASSERT_EQ(dry.n[HAT][16 * bar + 3], (c == 1 && bar == 0) ? 1 : 0);
				if (c == 0 || bar != 0 || k != SEQC_SCAT_GHOST)	/* in a bar where all 16 play there is no room */
					ASSERT_TRUE(noticed(&a, &dry, bar) >= 3);
			}
			if (k == SEQC_SCAT_GHOST)
				for (uint32_t s = 3; s < 64; s += 4)	/* the ghost, or the written hit: one of them */
					ASSERT_EQ(a.n[HAT][s], 1);
		}
	/* nor does it keep gap waiting: a kick and a backbeat, and a snare that never plays, or a hat too
	 * soft to count */
	for (int c = 0; c < 2; c++)
		for (uint32_t v = 5; v < 80; v += 25)
		{
			for (int wet = 0; wet < 2; wet++)
			{
				fake_host_t *h = host((const pat_t){ "x...x...x...x...", NULL, NULL, c ? "....x.......x..." : "....x.......x.xx", NULL, c ? "..x...x...x...x." : NULL, NULL });
				for (uint8_t s = 0; s < 16; s++)
				{
					if (s >= 14)
						fake_setStepData(h, 0, SNARE, s, 127, 60, 0);
					fake_setStepData(h, 0, HAT, s, 40, 60, 100);
				}
				playHost(h, wet ? (const uint8_t[4]){ 0, 0, 0, (uint8_t)v } : none, wet ? &a : &dry);
			}
			for (uint32_t bar = 0; bar < 4; bar++)
			{
				ASSERT_TRUE(noticed(&a, &dry, bar) > 0);
				if (c)	/* the soft hats go one by one, as loud ones do */
					ASSERT_EQ(a.n[HAT][16 * bar + 2] + a.n[HAT][16 * bar + 6] + a.n[HAT][16 * bar + 10] + a.n[HAT][16 * bar + 14],
							(v == 5) ? 3 : (v == 30) ? 2 : 1);
			}
		}
	/* the chances of the written hits stay the same: scatter draws no numbers of its own */
	uint32_t draws[2];
	for (int wet = 0; wet < 2; wet++)
	{
		fake_host_t *h = groove();
		for (uint8_t s = 0; s < 16; s++)
			fake_setStepData(h, 0, PERC, s, 127, 60, 60);
		playHost(h, wet ? (const uint8_t[4]){ 100, 100, 0, 0 } : none, wet ? &a : &dry);
		draws[wet] = h->reads[FAKE_READ_RANDOM];
	}
	ASSERT_EQ(draws[0], draws[1]);
	for (uint32_t s = 0; s < 64; s++)
		if (dry.n[PERC][s])
			ASSERT_EQ(a.vel[PERC][s], dry.vel[PERC][s]);
}

TEST(SC18_a_turn_is_heard_from_the_next_16th)
{
	readDry();
	for (uint8_t k = 0; k < 4; k++)
		for (uint32_t at = 17; at < 33; at++)
		{
			static grid_t full;
			uint8_t amount[4] = { 0, 0, 0, 0 };
			amount[k] = 100;
			play(amount, &full);
			fake_host_t *h = groove();
			start(h);
			run(h, at);
			seqc_setScatter(amount);
			run(h, at + 8);
			seqc_setScatter((const uint8_t[4]){ 0, 0, 0, 0 });
			run(h, 63);
			read(h, &a);
			for (uint8_t t = 0; t < 7; t++)
				for (uint32_t s = 0; s < 64; s++)
				{
					const grid_t *w = (s > at && s <= at + 8) ? &full : &dry;
					ASSERT_TRUE(a.n[t][s] == w->n[t][s] && a.vel[t][s] == w->vel[t][s] && a.rat[t][s] == w->rat[t][s]);
				}
		}
}

TEST(SC19_who_wins_where)
{
	readDry();
	static grid_t roll, both;
	/* the roll plays through the holes, all of it, and between it is empty */
	play((const uint8_t[4]){ 0, 100, 0, 0 }, &roll);
	play((const uint8_t[4]){ 0, 100, 0, 127 }, &both);
	for (uint32_t s = 0; s < 64; s++)
		for (uint8_t t = 0; t < 7; t++)
			if (roll.vel[t][s] != dry.vel[t][s] || roll.n[t][s] != dry.n[t][s])
				ASSERT_TRUE(both.n[t][s] >= 1 && both.vel[t][s] >= 76);
	/* the holes take the ghosts and the threes */
	play((const uint8_t[4]){ 127, 0, 127, 127 }, &a);
	play((const uint8_t[4]){ 0, 0, 0, 127 }, &b);
	ASSERT_EQ(memcmp(&a, &b, sizeof a), 0);
	/* a ghost off the threes steps back, to half at most; on them it stays */
	play((const uint8_t[4]){ 100, 0, 0, 0 }, &a);
	play((const uint8_t[4]){ 100, 0, 127, 0 }, &b);
	int quieter = 0;
	for (uint32_t s = 0; s < 64; s++)
		for (uint8_t t = 0; t < 7; t++)
			if (dry.n[t][s] == 0 && a.n[t][s] != 0)
			{
				ASSERT_TRUE(b.vel[t][s] >= a.vel[t][s] / 2 - 1);
				if (s % 3 == 0)
					ASSERT_TRUE(b.vel[t][s] >= a.vel[t][s]);
				else
					quieter += (b.vel[t][s] < a.vel[t][s]) ? 1 : 0;
			}
	ASSERT_TRUE(quieter > 16);
	/* all four at the end: still a bar with its one, its kick and the roll into the next */
	play((const uint8_t[4]){ 127, 127, 127, 127 }, &a);
	for (uint32_t bar = 0; bar < 4; bar++)
	{
		ASSERT_EQ(a.n[KICK][16 * bar] + a.n[KICK][16 * bar + 4] + a.n[KICK][16 * bar + 8] + a.n[KICK][16 * bar + 12], 2);
		ASSERT_EQ(a.n[SNARE][16 * bar + 15], 2);
	}
}

TEST(SC20_the_added_hit)
{
	/* the sound of the last written hit, the level of the loudest, no ratchet left over in an empty
	 * step, no slide, not the velocity template */
	fake_useDynamics(true, (TrackTemplate){ 0, 0 }, NULL);
	fake_host_t *h = host((const pat_t){ "x...x...x...x...", NULL, NULL, NULL, NULL, "x...x...x...x...", NULL });
	for (uint8_t s = 0; s < 16; s += 4)
	{
		fake_setStepData(h, 0, HAT, s, (s == 8) ? 100 : 60, (uint8_t)(40 + s), 100);
		h->steps[0][HAT][s].prob |= STEP_SLIDE_FLAG;
		fake_setTiming(h, 0, HAT, (uint8_t)(s + 3), 4, 0);
	}
	h->vtpl[0][HAT] = (TrackTemplate){ .id = 3, .amount = 0 };	/* dep: the last 16ths 19 dB down */
	seqc_setScatter((const uint8_t[4]){ 1, 0, 0, 0 });
	start(h);
	run(h, 31);
	const fake_rec_t *trig[256];
	const size_t n = fake_triggers(h, HAT, trig, 256);
	int ghosts = 0;
	for (size_t i = 0; i < n; i++)
	{
		const seqc_event_t *e = &trig[i]->ev;
		if (e->absStep % 4 != 3)
			continue;
		ghosts++;
		ASSERT_EQ(e->vel, 75);
		ASSERT_EQ(e->note, 40 + e->absStep % 16 - 3);
		ASSERT_EQ(e->flags & SEQC_EVF_SLIDE, 0);
	}
	ASSERT_EQ(ghosts, 8);
	ASSERT_EQ(h->errors, 0);
	fake_useDynamics(false, (TrackTemplate){ 0, 0 }, NULL);
}

TEST(SC21_a_song_of_two_patterns)
{
	/* the pattern changes at every bar: each bar has the change, from its own hits, and its one stays */
	static const uint8_t none[4] = { 0, 0, 0, 0 };
	for (uint8_t k = 0; k < 4; k++)
		for (uint32_t v = 5; v < 128; v += 61)
		{
			uint8_t amount[4] = { 0, 0, 0, 0 };
			amount[k] = (uint8_t)v;
			for (int wet = 0; wet < 2; wet++)
			{
				fake_host_t *h = groove();
				for (uint8_t s = 0; s < 16; s++)
				{
					fake_setStep(h, 1, KICK, s, s % 4 == 0);
					fake_setStep(h, 1, HAT, s, s % 4 == 2);
				}
				h->songMode = true;
				h->song[0] = 0;
				h->song[1] = 1;
				h->song[2] = FAKE_SONG_LOOP;
				playHost(h, wet ? amount : none, wet ? &a : &dry);
				ASSERT_TRUE(h->patternChanges >= 3);
			}
			for (uint32_t bar = 0; bar < 4; bar++)
			{
				ASSERT_TRUE(noticed(&a, &dry, bar) > 0);
				for (uint8_t t = 0; t < 7; t++)
				{
					ASSERT_TRUE(a.n[t][16 * bar] == dry.n[t][16 * bar] && a.vel[t][16 * bar] == dry.vel[t][16 * bar]);
					if ((bar & 1u) && t != KICK && t != HAT)	/* no hit of the other pattern's voices */
						for (uint32_t s = 16 * bar; s < 16 * bar + 16; s++)
							ASSERT_EQ(a.n[t][s], 0);
				}
			}
		}
}

/* the ghosts lead into the pattern's own accents, one 16th before them: the snare's from 9, the last
 * of the bar first, then the percussion's; wherever the accents are; never under the kick on a beat,
 * never before a hit the pattern plays softly */
TEST(SC23_pickups_follow_the_accents)
{
	static const struct { const char *snare, *perc; uint8_t soft; int8_t at[4]; } c[] = {
		{ "....x.......x...", "................", 99, { 11, 3, -1, -1 } },
		{ "......x...x.....", "................", 99, { 9, 5, -1, -1 } },
		{ "....x.......x...", "..x....x........", 99, { 11, 3, 16 + 6, 16 + 1 } },
		{ "....x.......x...", "................", 4, { 11, -1, -1, -1 } },	/* a soft hit has no pickup */
		{ ".x.......x......", "................", 99, { -1, -1, -1, -1 } },	/* they would be on 1 and on 9 */
	};
	for (size_t i = 0; i < sizeof c / sizeof c[0]; i++)
		for (uint8_t n = 0; n <= 4; n++)
		{
			fake_host_t *h = fake_init();
			h->logMask = FAKE_LOG_BIT(FAKE_TRIGGER) | FAKE_LOG_BIT(FAKE_STEP_BOUNDARY);
			on(h, KICK, "x...x...x...x...");
			on(h, SNARE, c[i].snare);
			on(h, PERC, c[i].perc);
			on(h, HAT, "x.x.x.x.x.x.x.x.");
			if (c[i].soft < 16)
				for (uint32_t s = c[i].soft; s < 64; s += 16)
					fake_setStepData(h, 0, SNARE, s, 60, 63, 100);
			playHost(h, (const uint8_t[4]){ (uint8_t)(n ? 9 + 8 * (n - 1) : 8), 0, 0, 0 }, &a);
			for (uint32_t bar = 1; bar < 4; bar++)
				for (uint8_t j = 0; j < 4; j++)
				{
					const int at = c[i].at[j];
					if (at < 0)
						continue;
					const uint8_t v = a.vel[(at >= 16) ? PERC : SNARE][16 * bar + (uint32_t)(at & 15)];
					ASSERT_EQ(v != 0, j < n);
					ASSERT_TRUE(v == 0 || (v >= 76 && v < 115));
				}
			if (c[i].soft < 16)
				ASSERT_EQ(a.n[SNARE][16 + c[i].soft - 1], 0);
			if (i == 4 && n == 1)
				ASSERT_EQ(a.n[SNARE][16] + a.n[SNARE][16 + 8], 0);
		}
}

/* the snare is no hat: while a hat or a percussion plays, the ghosts give it its own places only, also
 * where the closed hats are written softly and the open one rings; with the backbeat on the third
 * beat, never four 16ths in a row; and there the holes leave it as late as any backbeat */
TEST(SC24_the_snare_keeps_its_places)
{
	static const struct { const char *snare, *perc, *hat, *open; uint8_t soft; uint16_t may; } c[] = {
		{ "....x.......x...", "..xx..xx..xx.x.x", "x...x...x...x...", "..x...x...x...x.", 40, 0x4A48 },	/* 3 6 9 11 14 */
		{ "....x.......x...", "................", "x...x...x...x...", "..x...x...x...x.", 127, 0x4A48 },
		{ "....x.......x...", "................", "xxxxxxxxxxxxxxxx", "................", 127, 0x4A48 },
		{ "........x.......", "................", "x...x...x...x...", "................", 127, 0x4080 },	/* 7 14 */
	};
	for (size_t i = 0; i < sizeof c / sizeof c[0]; i++)
		for (uint32_t v = 0; v < 128; v += 7)
			for (uint8_t k = 0; k < 4; k += 3)
			{
				fake_host_t *h = fake_init();
				h->logMask = FAKE_LOG_BIT(FAKE_TRIGGER) | FAKE_LOG_BIT(FAKE_STEP_BOUNDARY);
				on(h, KICK, "x...x...x...x...");
				on(h, SNARE, c[i].snare);
				on(h, PERC, c[i].perc);
				on(h, HAT, c[i].hat);
				on(h, OPEN, c[i].open);
				for (uint32_t s = 0; s < 64; s++)
					fake_setStepData(h, 0, HAT, s, c[i].soft, 63, 100);
				uint8_t amount[4] = { 0, 0, 0, 0 };
				amount[k] = (uint8_t)v;
				playHost(h, amount, &a);
				for (uint32_t s = 0; s < 64; s++)
				{
					const bool written = c[i].snare[s % 16] == 'x';
					if (k == SEQC_SCAT_GHOST && a.n[SNARE][s] != 0)
						ASSERT_TRUE(written || ((c[i].may >> (s % 16)) & 1u));
					if (k == SEQC_SCAT_GAP && written && v < 73)
						ASSERT_EQ(a.vel[SNARE][s], 127);
				}
				/* and each beat has something from the first steps on */
				if (k == SEQC_SCAT_GHOST && v != 0)
					for (uint32_t beat = 0; beat < 16; beat++)
					{
						int n = 0;
						for (uint32_t s = 4 * beat; s < 4 * beat + 4; s++)
							n += a.n[HAT][s] + a.n[PERC][s] + a.n[SNARE][s] - (c[i].hat[s % 16] == 'x')
									- (c[i].perc[s % 16] == 'x') - (c[i].snare[s % 16] == 'x');
						ASSERT_TRUE(n > 0);
					}
			}
}

TEST_MAIN()
