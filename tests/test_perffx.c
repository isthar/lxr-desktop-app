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
	for(int k = 0; k < 2; k++) {		/* one block to go over to the mix, then the mix */
		noise(5000);
		perfFx_process(a, b, N);
	}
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

/** a loop of a beat at 120 BPM: a kick of 50 Hz and a click of noise off the beat, 0.5 of full scale */
static void beat(int k)
{
	for(int i = 0; i < N; i++) {
		const double t = fmod((double)k * N + i, 22070.0) / FS, off = t - 0.25;
		rnd = rnd * 1664525u + 1013904223u;
		double x = 0.5 * exp(-t * 9.0) * sin(2 * 3.14159265358979 * 50.0 * t);
		if(off >= 0)
			x += 0.15 * exp(-off * 60.0) * ((double)(rnd >> 16) / 32768.0 - 1.0);
		a[2 * i] = a[2 * i + 1] = (int16_t)(32767.0 * x);
		b[2 * i] = b[2 * i + 1] = 0;
	}
	memcpy(a0, a, sizeof a);
	memcpy(b0, b, sizeof b);
}

/* a stand-in for the reverb: a low cut, then two sets of three combs of about 1.5 s */
static float comb[6][2203], lowCut;
static int combAt[6];
static void space(void)
{
	static const int len[6] = { 1499, 1759, 2039, 1579, 1861, 2203 };
	float w[2][N] = { { 0 } }, in[N];
	const float *send = perfFx_voidSend();
	for(int i = 0; i < N; i++) {
		lowCut += 0.03f * (send[i] - lowCut);
		in[i] = send[i] - lowCut;
	}
	for(int c = 0; c < 6; c++)
		for(int i = 0; i < N; i++) {
			float *p = &comb[c][combAt[c]];
			w[c / 3][i] += *p;
			*p = 0.2f * in[i] + 0.82f * *p;
			combAt[c] = (combAt[c] + 1) % len[c];
		}
	if(perfFx_voidActive())
		perfFx_voidReturn(w[0], w[1], N, 0.f);
}

static double dryMs, outMs, addMs;
static int top;
static int now;
/** seconds of the beat through the effects; the levels of its last half */
static void listen(double seconds)
{
	const int blocks = (int)(seconds * FS / N);
	double d = 0, o = 0, e = 0;
	top = 0;
	for(int k = 0; k < blocks; k++) {
		space();
		beat(now++);
		perfFx_process(a, b, N);
		if(k < blocks / 2)
			continue;
		for(int i = 0; i < 2 * N; i++) {
			d += (double)a0[i] * a0[i];
			o += (double)a[i] * a[i];
			e += ((double)a[i] - a0[i]) * ((double)a[i] - a0[i]);
			if(abs(a[i]) > top)
				top = abs(a[i]);
		}
	}
	dryMs = d; outMs = o; addMs = e;
}
static double dB(double x, double y) { return 10 * log10((x + 1e-9) / y); }

TEST(PF5_the_dirt_comes_from_nothing_and_keeps_the_loudness)
{
	double last = -200;
	perfFx_drop();
	for(int v = 1; v < 128; v += (v < 8) ? 1 : 7) {
		perfFx_set(PERFFX_DIRT, (uint8_t)v);
		listen(4.0);
		const double add = dB(addMs, dryMs), level = dB(outMs, dryMs);
		if(v == 1)
			ASSERT_TRUE(add < -40);
		ASSERT_TRUE(v < 2 || add < last + 8);	/* no step jumps in */
		ASSERT_TRUE(add > last - 1.5);		/* and none falls back */
		ASSERT_TRUE(level > -1.5 && level < 2.0);
		ASSERT_TRUE(top < 26000);
		last = add;
	}
	ASSERT_TRUE(last > -14);			/* at the end it is really there */
}

TEST(PF6_the_void_comes_from_nothing_and_goes_to_nothing)
{
	perfFx_drop();
	memset(comb, 0, sizeof comb);
	double last = -200;
	for(int v = 1; v < 128; v += (v < 8) ? 1 : 7) {
		perfFx_set(PERFFX_VOID, (uint8_t)v);
		listen(6.0);
		const double add = dB(addMs, dryMs), level = dB(outMs, dryMs);
		if(v == 1)
			ASSERT_TRUE(add < -22);
		if(v <= 64)				/* a space round the groove, far from full scale */
			ASSERT_TRUE(level > -0.5 && level < 1.2 && top < 30000);
		ASSERT_TRUE(level < 4.0);
		ASSERT_TRUE(v < 3 || add < last + 6);
		last = add;
	}
	ASSERT_TRUE(last > -3);
	perfFx_set(PERFFX_VOID, 0);
	listen(6.0);
	ASSERT_TRUE(addMs == 0);			/* bit for bit within 3 s */
	ASSERT_EQ(perfFx_voidActive(), 0);
}

/** the largest step between two samples of a 50 Hz sine at half scale while a knob goes from v0 to v1
 * in blocks blocks and rests as long */
static int steepest(perfFx_knob_t knob, int v0, int v1, int blocks)
{
	int most = 0, last = 0, first = 1;
	perfFx_drop();
	perfFx_set(knob, (uint8_t)v0);
	for(int k = -1500; k < 2 * blocks; k++) {
		if(k >= 0)
			perfFx_set(knob, (uint8_t)(k < blocks ? v0 + (v1 - v0) * k / blocks : v1));
		sine(50.0);
		for(int i = 0; i < 2 * N; i++)
			a[i] = (int16_t)(2 * a[i]);
		perfFx_process(a, b, N);
		for(int i = 0; i < N; i++) {
			if(!first && k >= 0 && abs(a[2 * i] - last) > most)
				most = abs(a[2 * i] - last);
			last = a[2 * i];
			first = 0;
		}
	}
	return most;
}

TEST(PF7_no_clicks_when_a_knob_moves)
{
	/* the sine itself moves by 114 a sample */
	ASSERT_TRUE(steepest(PERFFX_VOID, 90, 100, 100) < 260);
	ASSERT_TRUE(steepest(PERFFX_VOID, 100, 90, 100) < 260);
	ASSERT_TRUE(steepest(PERFFX_VOID, 127, 0, 120) < 400);
	ASSERT_TRUE(steepest(PERFFX_DIRT, 127, 0, 120) < 1200);
	ASSERT_TRUE(steepest(PERFFX_DIRT, 0, 127, 120) < 1200);
}

TEST(PF8_the_echo_stays_under_the_mix)
{
	perfFx_drop();
	for(int v = 100; v < 128; v += 9) {
		perfFx_set(PERFFX_DUB, (uint8_t)v);
		listen(30.0);
		ASSERT_TRUE(dB(outMs, dryMs) < 5.5);
		ASSERT_TRUE(top < 32767);
	}
	/* the mix taken away: the echo plays on alone for more than ten seconds */
	double e = 0;
	for(int k = 0; k < 7000; k++) {
		noise(0);
		perfFx_process(a, b, N);
		if(k > 6500)
			for(int i = 0; i < 2 * N; i++)
				e += (double)a[i] * a[i];
	}
	ASSERT_TRUE(sqrt(e / (499.0 * 2 * N)) > 300);
}

TEST(PF9_the_echo_stays_on_its_output)
{
	/* the kick on output 2 all the time, a hat on output 1 now and then: the returns stay on 2 */
	perfFx_drop();
	perfFx_set(PERFFX_DUB, 60);
	long wrong = 0;
	for(int k = 0; k < 6000; k++) {
		beat(k);
		memcpy(b, a, sizeof a);
		memset(a, 0, sizeof a);
		if(k > 200 && k % 345 < 20)
			for(int i = 0; i < 2 * N; i++)
				a[i] = 900;
		memcpy(a0, a, sizeof a);
		perfFx_process(a, b, N);
		for(int i = 0; i < 2 * N; i++)
			wrong += abs(a[i] - a0[i]) > 1;	/* the way through floats may take the last bit */
	}
	ASSERT_EQ(wrong, 0);
}

TEST_MAIN()
