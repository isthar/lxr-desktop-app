/*
 * test_perffx.c
 *
 * LICHOMAT v0.10: the macro effects of the PLAY screen (perfFx.c).
 *
 * Copyright (C) 2026 Tomasz Krzywicki
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * Licensed under the GNU General Public License version 3, with the additional
 * permission and terms in NOTICE.md. See LICENSE and NOTICE.md in the root of
 * the repository.
 */
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "seqc_test.h"

#include "Soundengine/DSPAudio/FX/perfFx.h"

#define N 64
#define FS 44140.0

static int16_t a[2 * N], b[2 * N], a0[2 * N], b0[2 * N];
static uint32_t rnd = 1;
static double phase;

static void noise(int amp)
{
	for(int i = 0; i < 2 * N; i++) {
		rnd = rnd * 1664525u + 1013904223u;
		a[i] = (int16_t)((int)(rnd >> 16) % (2 * amp + 1) - amp);
		b[i] = 0;
	}
	memcpy(a0, a, sizeof a);
	memcpy(b0, b, sizeof b);
}

static void sine(double hz)
{
	for(int i = 0; i < N; i++) {
		a[2 * i] = a[2 * i + 1] = (int16_t)(8000.0 * sin(phase));
		phase = fmod(phase + 2 * 3.14159265358979 * hz / FS, 2 * 3.14159265358979);
		b[2 * i] = b[2 * i + 1] = 0;
	}
	memcpy(a0, a, sizeof a);
}

static int same(void) { return !memcmp(a, a0, sizeof a) && !memcmp(b, b0, sizeof b); }

TEST(PF1_off_and_after_the_drop_it_is_bit_for_bit)
{
	perfFx_drop();
	for(int k = 0; k < 20; k++) {
		noise(20000);
		perfFx_process(a, b, N);
	}
	ASSERT_TRUE(same());
	perfFx_set(PERFFX_DUB, 127);
	perfFx_set(PERFFX_WARP, 110);
	perfFx_set(PERFFX_DIRT, 90);
	for(int k = 0; k < 2000; k++) {
		noise(20000);
		perfFx_process(a, b, N);
	}
	ASSERT_TRUE(!same());
	perfFx_drop();
	for(int k = 0; k < 3; k++) {
		noise(20000);
		perfFx_process(a, b, N);
	}
	ASSERT_TRUE(same());
}

TEST(PF2_a_throw_echoes_dies_away_and_leaves_the_mix_alone)
{
	int loud = 0, k;
	perfFx_drop();
	for(k = 0; k < 40; k++) {		/* 58 ms of noise, thrown */
		perfFx_throw(1);
		noise(8000);
		perfFx_process(a, b, N);
	}
	perfFx_throw(0);
	for(k = 0; k < 600; k++) {
		noise(0);
		perfFx_process(a, b, N);
		for(int i = 0; i < 2 * N; i++)
			if(abs(a[i]) > 1000)
				loud = k;
	}
	ASSERT_TRUE(loud > 250);		/* the second repeat is there */
	for(k = 0; k < 12000; k++) {
		noise(0);
		perfFx_process(a, b, N);
	}
	noise(9000);
	perfFx_process(a, b, N);
	ASSERT_TRUE(same());			/* the tail has ended by itself */
}

TEST(PF3_everything_full_stays_in_bounds)
{
	perfFx_drop();
	perfFx_set(PERFFX_DUB, 127);
	perfFx_set(PERFFX_VOID, 127);
	perfFx_set(PERFFX_DIRT, 127);
	double late = 0;
	for(int k = 0; k < 20000; k++) {	/* 29 s, the warp sweeping, half of it in silence */
		perfFx_set(PERFFX_WARP, (uint8_t)(k / 8 % 128));
		noise((k < 10000) ? 32000 : 0);
		perfFx_process(a, b, N);
		if(k > 19000)
			for(int i = 0; i < 2 * N; i++)
				late += (double)a[i] * a[i];
	}
	ASSERT_TRUE(late == late);
	perfFx_drop();
	noise(5000);
	perfFx_process(a, b, N);
	ASSERT_TRUE(same());
}

/** the power of the left output at hz over a second of a 1 kHz sine */
static double power(uint8_t warp, double hz)
{
	double re = 0, im = 0;
	perfFx_drop();
	perfFx_set(PERFFX_WARP, warp);
	for(int k = 0; k < 1100; k++) {
		sine(1000.0);
		perfFx_process(a, b, N);
		if(k >= 400)
			for(int i = 0; i < N; i++) {
				const double t = 2 * 3.14159265358979 * hz * (double)(k * N + i) / FS;
				re += a[2 * i] * cos(t);
				im += a[2 * i] * sin(t);
			}
	}
	return re * re + im * im;
}

TEST(PF4_warp_shifts_up_on_the_right_and_down_on_the_left)
{
	const double hz = 0.12 * exp(7.4);	/* 196 Hz at the ends */
	ASSERT_TRUE(power(127, 1000 + hz) > 50 * power(127, 1000 - hz));
	ASSERT_TRUE(power(1, 1000 - hz) > 50 * power(1, 1000 + hz));
}

TEST_MAIN()
