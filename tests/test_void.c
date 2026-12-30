/*
 * test_void.c
 *
 * LICHOMAT v0.11: the void with the kit's own reverb, the real perfFx.c, atmo.c, Reverb.c and DjFilter.c
 * in FxBus_process()'s and mixer.c's order, on output 2 as the factory routing has it. VO1 the reverb
 * changes hands without a click or a gap, also while nothing else plays; VO2 the same behind a closed DJ
 * filter; VO3 the first hit after silence is no burst; VO4 a cut is no click, and the mix is itself again.
 *
 * Copyright (C) 2026 Tomasz Krzywicki
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * Licensed under the GNU General Public License version 3, with the additional
 * permission and terms in NOTICE.md. See LICENSE and NOTICE.md in the root of
 * the repository.
 */
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "seqc_test.h"
#include "Parameters.h"
#include "stm32f7xx_hal.h"
#include "Soundengine/DSPAudio/FX/atmo.h"
#include "Soundengine/DSPAudio/FX/djfilter.h"
#include "Soundengine/DSPAudio/FX/perfFx.h"

#define N 64
#define FS 44140.0
#define BLOCKS 5000
#define PI 3.14159265358979

uint8_t fxBus_delaySync;
uint8_t activeParameters[NUM_PARAMS];

static int16_t out[BLOCKS * N], plain[BLOCKS * N];
static long wrongSide;

typedef struct { int at; enum { VOID, CUT, DJ, MIX } what; int v; } Move;
enum { TAIL, BEAT };

/** the main output's left side over BLOCKS blocks. TAIL: 1.2 s of 300 Hz into the kit's reverb, then nothing
 * at all but its tail; BEAT: a kick, a hat and a stab */
static void play(int16_t *to, int sound, int kitLevel, const Move *m, int moves)
{
	int16_t o1[2 * N], o2[2 * N], direct[2 * N], bus[2 * N];
	double mix = 1;
	uint32_t rnd = 1;
	memset(activeParameters, 0, sizeof activeParameters);
	atmo_init();
	atmo_setVoid(0);
	perfFx_drop();
	wrongSide = 0;
	for (int k = -9000; k < BLOCKS; k++) {
		if (k == 0) {
			atmo_setParam(PAR_REV_LEVEL, (float)kitLevel / 127.f);
			atmo_setParam(PAR_REV_DECAY, 100.f / 127.f);
		}
		for (int e = 0; e < moves; e++)
			if (m[e].at == k) {
				if (m[e].what == VOID)
					atmo_setVoid((uint8_t)m[e].v);
				if (m[e].what == CUT) {
					perfFx_drop();
					atmo_setVoid(0);
				}
				if (m[e].what == DJ)
					atmo_setParam(PAR_DJ_FILTER, (float)m[e].v / 127.f);
				if (m[e].what == MIX)
					mix = m[e].v;
			}
		for (int i = 0; i < N; i++) {
			const double n = (double)k * N + i, t = fmod(n + 9000.0 * N, 22070.0) / FS, off = t - 0.25;
			double x = 0, y = 0;
			rnd = rnd * 1664525u + 1013904223u;
			if (sound == BEAT) {
				x = 0.6 * exp(-9 * t) * sin(2 * PI * 50 * t);
				if (off >= 0) {
					x += 0.12 * exp(-60 * off) * ((rnd >> 16) / 32768.0 - 1);
					y = 0.3 * exp(-12 * off) * sin(2 * PI * 300 * n / FS);
				}
			} else if (k >= 0 && k < 800)
				y = 0.3 * sin(2 * PI * 300 * n / FS);
			direct[2 * i] = direct[2 * i + 1] = (int16_t)(k < 0 ? 0 : 32767 * mix * x);
			bus[2 * i] = bus[2 * i + 1] = (int16_t)(k < 0 ? 0 : 32767 * mix * y);
		}
		memset(o1, 0, sizeof o1);
		memcpy(o2, direct, sizeof o2);
		if (atmo_active() || perfFx_voidActive())
			atmo_process(bus, N);
		for (int i = 0; i < 2 * N; i++)
			o2[i] = (int16_t)__SSAT((int32_t)o2[i] + bus[i], 16);
		djFilter_process(o1, o2, N);
		perfFx_process(o1, o2, N);
		for (int i = 0; (k >= 0) && (i < N); i++) {
			to[k * N + i] = o2[2 * i];
			wrongSide += o1[2 * i] != 0;
		}
	}
}

static int steepest(const int16_t *x, int from, int to)
{
	int most = 0;
	for (int i = from * N; i < to * N; i++)
		if (abs(x[i] - x[i - 1]) > most)
			most = abs(x[i] - x[i - 1]);
	return most;
}

static double loud(const int16_t *x, int from, int to)
{
	double s = 0;
	for (int i = from * N; i < to * N; i++)
		s += (double)x[i] * x[i];
	return sqrt(s / ((to - from) * N));
}

/** the largest sample of what the effect adds */
static int added(int from, int to)
{
	int most = 0;
	for (int i = from * N; i < to * N; i++)
		if (abs(out[i] - plain[i]) > most)
			most = abs(out[i] - plain[i]);
	return most;
}

#define PLAY(to, sound, level, ...) \
	play(to, sound, level, (const Move[]){ __VA_ARGS__ }, (int)(sizeof (const Move[]){ __VA_ARGS__ } / sizeof(Move)))

TEST(VO1_the_kits_reverb_changes_hands_unheard)
{
	/* only the tail plays when the knob leaves 0, comes back and is cut */
	PLAY(plain, TAIL, 100, { 0, VOID, 0 });
	PLAY(out, TAIL, 100, { 1000, VOID, 1 }, { 1200, VOID, 0 }, { 2000, VOID, 1 }, { 2100, CUT, 0 });
	const int own = steepest(plain, 990, 1000);
	printf("the tail's own step %d; in %d, out %d, cut %d; loudness %.0f, then %.0f\n", own, steepest(out, 1000, 1003),
		steepest(out, 1200, 1900), steepest(out, 2100, 2103), loud(plain, 1000, 1002), loud(out, 1000, 1002));
	ASSERT_EQ(wrongSide, 0);
	ASSERT_TRUE(steepest(out, 1000, 1003) < 2 * own);
	ASSERT_TRUE(steepest(out, 1200, 1900) < 2 * own);
	ASSERT_TRUE(steepest(out, 2100, 2103) < 2 * own);
	ASSERT_TRUE(loud(out, 1000, 1002) > 0.7 * loud(plain, 1000, 1002));
	ASSERT_TRUE(loud(out, 1000, 1002) < 1.4 * loud(plain, 1000, 1002));
}

TEST(VO2_a_closed_filter_stays_closed)
{
	static const uint8_t at[] = { 0, 10, 110, 127 };
	for (unsigned k = 0; k < sizeof at; k++) {
		PLAY(plain, TAIL, 100, { 900, DJ, at[k] });
		PLAY(out, TAIL, 100, { 900, DJ, at[k] }, { 1000, VOID, 1 }, { 1400, VOID, 0 });
		const double was = loud(plain, 1000, 1020), is = loud(out, 1000, 1020);
		const double back0 = loud(plain, 1850, 2100), back1 = loud(out, 1850, 2100);
		printf("dj %3d: the tail %.0f, with the void at 1 %.0f, step %d (%d); after it %.0f (%.0f)\n", at[k], was, is,
			steepest(out, 1000, 1010), steepest(plain, 1000, 1010), back1, back0);
		ASSERT_TRUE(is < 1.6 * was + 30);
		ASSERT_TRUE(steepest(out, 1000, 1010) < 2 * steepest(plain, 1000, 1010) + 150);	/* the filter's own start: -44 dB */
		ASSERT_TRUE(steepest(out, 1400, 2100) < 2 * steepest(plain, 1400, 2100) + 30);
		ASSERT_TRUE(back1 < 1.6 * back0 + 30);
	}
}

TEST(VO3_the_first_hit_after_silence_is_no_burst)
{
	/* the knob at v, 6 s without the mix, and it comes back; the second beat is what it should be like */
	static const uint8_t v[] = { 1, 20, 40, 60, 80 };
	for (unsigned k = 0; k < sizeof v; k++) {
		PLAY(plain, BEAT, 0, { 700, MIX, 0 }, { 3105, MIX, 1 });
		PLAY(out, BEAT, 0, { 10, VOID, v[k] }, { 700, MIX, 0 }, { 3105, MIX, 1 });
		const int first = added(3105, 3450), then = added(3450, 4830);
		printf("void %2d: the first beat adds %d, the next ones %d\n", v[k], first, then);
		ASSERT_TRUE(first < 1.8 * then);
	}
	/* and the first step of the knob in the middle of the beat: a trace */
	PLAY(plain, BEAT, 0, { 0, MIX, 1 });
	for (int at = 1380; at < 1725; at += 69) {
		PLAY(out, BEAT, 0, { at, VOID, 1 });
		ASSERT_TRUE(added(at, at + 700) < 2000);
	}
}

TEST(VO4_a_cut_is_no_click)
{
	static const uint8_t v[] = { 20, 60, 100, 127 };
	PLAY(plain, BEAT, 0, { 0, MIX, 1 });
	for (unsigned k = 0; k < sizeof v; k++) {
		PLAY(out, BEAT, 0, { 10, VOID, v[k] }, { 3050, CUT, 0 });	/* between the hat and the kick */
		printf("void %3d: step %d at the cut, %d before\n", v[k], steepest(out, 3050, 3052), steepest(out, 3020, 3050));
		ASSERT_TRUE(steepest(out, 3050, 3052) < steepest(out, 3020, 3050) + 50);
		ASSERT_TRUE(memcmp(&out[3051 * N], &plain[3051 * N], 1000 * N * sizeof *out) == 0);
	}
}

TEST_MAIN()
