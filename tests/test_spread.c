/*
 * test_spread.c
 *
 * LICHOMAT v0.13: seqc_setSpread() leaves the early parts of the next 16th for a later
 * seqc_process(), and seqc_host_t.patternView() lets the core read the pattern in place. Both
 * are about when the work is done, not about what plays: random patterns, with everything that a
 * step can have, play the same events at the same times with and without the two, while the tempo,
 * the scatter knobs, landings, skip-once, the kick out by hand, the song position, the transport and
 * the sync mode change at any moment and calls come late. What the core reads without being told (the pattern, mutes, rolls, the pending
 * pattern) changes in the boundary's own callback: later, it would reach the early hits (seq_core.h).
 *
 * Copyright (C) 2026 Tomasz Krzywicki
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * Licensed under the GNU General Public License version 3, with the additional
 * permission and terms in NOTICE.md. See LICENSE and NOTICE.md in the root of
 * the repository.
 */
#include "seqc_test.h"
#include "fake_host.h"

#define PATTERNS 3
#define SPREAD ((uint32_t)((uint64_t)SEQC_CPU_HZ * 160u / 44140u))	/* sequencer.c's: 2.5 blocks */
#define LOGGED (FAKE_LOG_ALL & ~(FAKE_LOG_BIT(FAKE_PEEK) | FAKE_LOG_BIT(FAKE_SEEK)))	/* asked at another time */

static uint32_t rnd;
static uint32_t rn(uint32_t n)
{
	rnd = rnd * 1664525u + 1013904223u;
	return (rnd >> 8) % n;
}

/* the patterns in the firmware's layout, for the view */
static uint16_t viewOn[PATTERNS][4][FAKE_NUM_TRACKS];
static uint8_t viewFine[PATTERNS][FAKE_NUM_TRACKS][STEP_FINE_BYTES];
static uint32_t views;

static void syncView(const fake_host_t *h)
{
	for (int p = 0; p < PATTERNS; p++)
		for (int t = 0; t < FAKE_NUM_TRACKS; t++)
		{
			for (int bar = 0; bar < 4; bar++)
				viewOn[p][bar][t] = (uint16_t)(h->mainSteps[p][t] >> (16 * bar));
			for (int s = 0; s < FAKE_NUM_STEPS; s++)
				stepFine_set(viewFine[p][t], (uint8_t)s, h->fine[p][t][s]);
		}
}

static void patternView(void *ctx, uint8_t pattern, seqc_view_t *view)
{
	const fake_host_t *h = ctx;
	views++;
	for (int bar = 0; bar < 4; bar++)
		view->on[bar] = viewOn[pattern][bar];
	view->step = h->steps[pattern][0];
	view->timing = h->timing[pattern][0];
	view->length = h->length[pattern];
	view->groove = h->groove[pattern];
	view->fine = viewFine[pattern][0];
	view->tmpl = h->tmpl[pattern];
	view->vtmpl = h->vtpl[pattern];
}

static void randomStep(fake_host_t *h, uint8_t p, uint8_t t, uint8_t s, int rich)
{
	fake_setStep(h, p, t, s, rn(5) < 3);
	fake_setStepData(h, p, t, s, (uint8_t)rn(128), (uint8_t)(36 + rn(40)), 100);
	h->steps[p][t][s].prob = 100;
	if (!rich)
		return;
	if (rn(4) == 0)
		h->steps[p][t][s].prob = (uint8_t)(rn(STEP_PROB_CODES) | (rn(4) ? 0 : STEP_SLIDE_FLAG));
	if (rn(3) == 0)
		h->timing[p][t][s].flam = (uint8_t)rn(6);
	if (rn(3) == 0)
		fake_setMicro(h, p, t, s, (int)rn(169) - 84);
	if (rn(6) == 0)
		fake_setPlocks(h, p, t, s, (uint8_t)rn(128), (uint8_t)rn(128), FAKE_NO_AUTOMATION, 0);
}

static void randomPattern(fake_host_t *h, uint8_t p, int rich)
{
	static const uint8_t lengths[] = { 0, 16, 16, 16, 12, 32, 64, 15, 7, 1 };
	const uint8_t all = lengths[rn(sizeof lengths)];
	for (uint8_t t = 0; t < FAKE_NUM_TRACKS; t++)
	{
		fake_setLength(h, p, t, rn(3) ? all : lengths[rn(sizeof lengths)]);
		if (rich && rn(4) == 0)
			fake_setTempo(h, p, t, (uint8_t)rn(GROOVE_TEMPO_COUNT));
		if (rich && rn(3) == 0)
			fake_setGroove(h, p, t, (uint8_t)rn(9), (uint8_t)rn(26), (int8_t)((int)rn(46) - 15));
		if (rich && rn(3) == 0)
			fake_setTemplate(h, p, t, (uint8_t)rn(12), (int)rn(201));
		if (rich && rn(3) == 0)
			fake_setVelTemplate(h, p, t, (uint8_t)rn(9), (int)rn(201));
		for (uint8_t s = 0; s < FAKE_NUM_STEPS; s++)
			randomStep(h, p, t, s, rich);
	}
}

/* at a boundary, before its hits are made: what the player and the menus change between two 16ths */
static int rich_;
static void onBoundary(fake_host_t *h, uint32_t absStep)
{
	(void)absStep;
	const uint8_t p = (uint8_t)rn(PATTERNS), t = (uint8_t)rn(FAKE_NUM_TRACKS);
	switch (rn(24))
	{
	case 0: h->muted[t] = !h->muted[t]; break;
	case 1: h->silent[t] = !h->silent[t]; break;
	case 2: h->rollRate[t] = rn(2) ? SEQC_ROLL(1u << rn(5), 1u + rn(4)) : 0; break;
	case 3: h->pendingPattern = p; h->reload = rn(2); break;
	case 4: h->shuffle = (uint8_t)(rn(2) ? rn(128) : 0); break;
	case 5: fake_setLength(h, p, t, (uint8_t)rn(65)); break;
	case 6: if (rich_) fake_setTempo(h, p, t, (uint8_t)rn(GROOVE_TEMPO_COUNT)); break;
	case 7: case 8: case 9: randomStep(h, p, t, (uint8_t)rn(64), rich_); break;
	default: break;
	}
	syncView(h);
}

/* 6 s of a random song; the log is the result */
static fake_host_t *play(uint32_t seed, uint32_t spread, bool view, bool idle)
{
	static const UserTemplate user[USER_TEMPLATES] = {
		{ { 0, 10, -20, 30, 0, -84, 84, 5 }, { 0, -3, -6, -1 } }, { { -7, 7 }, { -12 } }, { { 40 }, { 0 } }, { { 0 }, { 0 } } };
	rnd = seed;
	rich_ = seed % 3 != 0;		/* a third of them plain: the core's shorter way */
	fake_useMicro(true);
	fake_useDynamics(true, (TrackTemplate){ 0, 0 }, user);
	fake_host_t *h = fake_init();
	if (view)
		h->host.patternView = patternView;
	seqc_init(&h->host, SEQC_CPU_HZ);
	seqc_setSpread(spread);
	seqc_setRollRamp(rn(2));
	h->logMask = LOGGED;
	fake_seed(h, seed);
	for (uint8_t p = 0; p < PATTERNS; p++)
		randomPattern(h, p, rich_);
	h->shuffle = (uint8_t)(rn(2) ? rn(128) : 0);
	syncView(h);
	h->onStepBoundary = onBoundary;
	seqc_setTempo(60.f + (float)rn(240));
	fake_process(h, 0);
	seqc_start();
	fake_process(h, 0);

	seqc_time_t now = 0;
	const seqc_time_t end = fake_msToCycles(6000.);
	double clock = 0.;		/* the next sync event of a slave */
	uint8_t mode = SEQC_SYNC_INTERNAL;
	double period = fake_clockCycles(130.);
	while (now < end)
	{
		/* some ten calls a block, now and then a late one (a kit load) */
		now += 20000u + rn(25000);
		if (rn(3000) == 0)
			now += fake_msToCycles(rn(400));
		h->now = now;
		switch (rn(2500))
		{
		case 0: case 1: seqc_setTempo(40.f + (float)rn(260)); break;
		case 2: case 3: seqc_skipOnce((uint8_t)rn(7), (uint8_t)rn(64)); break;
		case 4: seqc_setFill(rn(2)); break;
		case 5: case 6: case 7:
		{
			uint8_t amount[SEQC_SCAT_KNOBS];
			for (int k = 0; k < SEQC_SCAT_KNOBS; k++)
				amount[k] = (uint8_t)(rn(2) ? rn(128) : 0);
			seqc_setScatter(amount);
			break;
		}
		case 8: seqc_landHold(); break;
		case 9: seqc_landAt(seqc_nextLine((uint8_t)(1u << rn(5)), (uint8_t)rn(8)), (uint8_t)rn(5)); break;
		case 10: seqc_landOff(); break;
		case 11: if (rn(2)) { seqc_stop(); fake_process(h, now); seqc_start(); } break;
		case 12: if (rn(3) == 0) seqc_rewind(); break;
		case 13:
			if (rn(2))
			{
				mode = mode == SEQC_SYNC_INTERNAL ? SEQC_SYNC_MIDI : SEQC_SYNC_INTERNAL;
				seqc_setSyncMode((seqc_sync_t)mode);
				clock = (double)now;
				if (mode == SEQC_SYNC_MIDI && rn(2))
					fake_sync(h, SEQC_EV_START, now);
				else if (!seqc_isRunning())
					seqc_start();
			}
			break;
		case 14: case 15: case 16: case 17: seqc_kickHold(); break;
		case 18: case 19: case 20: case 21: seqc_kickBack(); break;
		case 22: seqc_kickHold(); seqc_kickBack(); break;
		case 23: seqc_songPosition((uint16_t)rn(200)); break;
		case 24: { seqc_recPlace_t pl; (void)seqc_recordPlace((uint8_t)rn(7), now - rn(200000), &pl); } break;
		default: break;
		}
		if (mode == SEQC_SYNC_MIDI)
			for (; clock <= (double)now; clock += period)
				seqc_syncEvent(SEQC_EV_CLOCK, (seqc_time_t)clock);
		/* the firmware asks this first and lets the call be when nothing is due */
		if (!idle || !seqc_idle(now))
			fake_process(h, now);
	}
	return h;
}

static fake_rec_t one[FAKE_LOG_SIZE];

static void compare(uint32_t seed, uint32_t spread, bool view, size_t *triggers)
{
	fake_host_t *h = play(seed, 0, false, false);
	ASSERT_EQ(h->errors, 0);
	ASSERT_EQ(h->logLost, 0);
	const size_t n = h->logCount;
	memcpy(one, h->log, n * sizeof one[0]);
	h = play(seed, spread, view, true);
	ASSERT_EQ(h->errors, 0);
	for (size_t i = 0; i < n && i < h->logCount; i++)
	{
		const fake_rec_t *a = &one[i], *b = &h->log[i];
		const int same = a->kind == b->kind && a->time == b->time && a->tick == b->tick && a->absStep == b->absStep
			&& a->track == b->track && a->value == b->value && a->pattern == b->pattern && a->arg == b->arg
			&& (a->kind != FAKE_TRIGGER || memcmp(&a->ev, &b->ev, sizeof a->ev) == 0);
		if (!same)
		{
			printf("seed %u, entry %zu of %zu:\n", seed, i, n);
			fake_printLog(h, i > 3 ? i - 3 : 0, i + 2);
			memcpy(h->log, one, n * sizeof one[0]);
			printf("it was:\n");
			fake_printLog(h, i > 3 ? i - 3 : 0, i + 2);
		}
		ASSERT_TRUE(same);
		*triggers += a->kind == FAKE_TRIGGER;
	}
	ASSERT_EQ(h->logCount, n);
}

#ifndef SEEDS
#define SEEDS 150
#endif

/* the early parts later */
TEST(SP1_the_early_parts_later)
{
	size_t triggers = 0;
	for (uint32_t s = 1; s <= SEEDS && !seqc_test_failed_; s++)
		compare(s, SPREAD, false, &triggers);
	ASSERT_TRUE(triggers > SEEDS * 100u);
}

/* the pattern read in place */
TEST(SP2_the_pattern_in_place)
{
	size_t triggers = 0;
	views = 0;
	for (uint32_t s = 1; s <= SEEDS && !seqc_test_failed_; s++)
		compare(s, 0, true, &triggers);
	ASSERT_TRUE(triggers > SEEDS * 100u && views > SEEDS);
}

/* both, as the firmware has them */
TEST(SP3_both)
{
	size_t triggers = 0;
	for (uint32_t s = SEEDS + 1; s <= 3 * SEEDS && !seqc_test_failed_; s++)
		compare(s, SPREAD, true, &triggers);
	ASSERT_TRUE(triggers > SEEDS * 200u);
}

TEST_MAIN()
