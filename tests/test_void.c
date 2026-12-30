/*
 * test_void.c
 *
 * LICHOMAT v0.12: the void with the kit's own reverb, the real perfFx.c, atmo.c, Reverb.c and DjFilter.c
 * in FxBus_process()'s and mixer.c's order, on output 2 as the factory routing has it. VO1 the void only
 * adds, under a bound, and in silence nothing (test_perffx PF6: over a silent room bit for bit); VO2 the kit's own reverb stays
 * as it is; VO3 the first hit after silence is no burst; VO4 a cut is no click, and the mix is itself
 * again; VO5 its level follows the knob evenly and stays under the mix; VO6 with the transport stopped the
 * tail only fades; VO7 at 0 it is gone within half a second and the reverb rests; VO8 the kick ducks it; VO9 a
 * kit with the kick in its own reverb keeps its bottom, and the DJ filter still takes it away; VO10 it hears the voices in the FX bus with the
 * kit's reverb up as well.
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
#define SECOND 690			/* blocks */
#define PI 3.14159265358979

uint8_t fxBus_delaySync;
uint8_t activeParameters[NUM_PARAMS];

static int16_t out[BLOCKS * N], plain[BLOCKS * N];
static long wrongSide;
static int lastActive;			/* the last block the reverb was computed in */

typedef struct { int at; enum { VOID, CUT, DJ, MIX } what; int v; } Move;
enum { TAIL, BEAT, KICK, RUMBLE, BUS, BED, HUM };

/** the main output's left side over BLOCKS blocks. TAIL: 1.2 s of 300 Hz into the kit's reverb, then nothing
 * at all but its tail; BEAT: a kick, a hat and a stab; KICK: the kick on a noise that goes on; BED: and on a low
 * note that hums on, HUM: without the kick; RUMBLE: the kick is in
 * the kit's reverb, and a hat off the beat on the output; BUS: a stab in the bus and nothing beside it */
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
	lastActive = -1;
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
			} else if (sound == RUMBLE) {
				y = 0.4 * exp(-9 * t) * sin(2 * PI * 50 * t);
				if (off >= 0)
					x = 0.12 * exp(-60 * off) * ((rnd >> 16) / 32768.0 - 1);
			} else if (sound == BUS)
				y = 0.3 * exp(-12 * t) * sin(2 * PI * 300 * n / FS);
			else if (sound == KICK)
				x = 0.6 * exp(-9 * t) * sin(2 * PI * 50 * t) + 0.05 * ((rnd >> 16) / 32768.0 - 1);
			else if (sound == BED || sound == HUM)
				x = ((sound == BED) ? 0.5 * exp(-9 * t) * sin(2 * PI * 50 * t) : 0) + 0.3 * sin(2 * PI * 62 * n / FS)
						+ 0.05 * ((rnd >> 16) / 32768.0 - 1);
			else if (k >= 0 && k < 800)
				y = 0.3 * sin(2 * PI * 300 * n / FS);
			direct[2 * i] = direct[2 * i + 1] = (int16_t)(k < 0 ? 0 : 32767 * mix * x);
			bus[2 * i] = bus[2 * i + 1] = (int16_t)(k < 0 ? 0 : 32767 * mix * y);
		}
		memset(o1, 0, sizeof o1);
		memcpy(o2, direct, sizeof o2);
		if (atmo_active()) {
			atmo_process(bus, o1, o2, N);
			lastActive = k;
		}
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

static double dB(double x) { return 20 * log10(x + 1e-9); }

/** the loudness of what the effect adds, and of the mix without its bass, a rough ear */
static void ear(int from, int to, double *space, double *mix)
{
	double a = 0, b = 0, h = 0;
	for (int i = from * N; i < to * N; i++) {
		const double x = out[i] - plain[i];
		h += 0.034 * (plain[i] - h);		/* 240 Hz */
		a += x * x;
		b += (plain[i] - h) * (plain[i] - h);
	}
	*space = sqrt(a / ((to - from) * N));
	*mix = sqrt(b / ((to - from) * N));
}

TEST(VO1_the_mix_stays_as_it_is)
{
	/* up to the top, with a beat, on the output the mix is on, and with the kit's reverb up as well */
	for (int level = 0; level <= 100; level += 100) {
		PLAY(plain, BEAT, level, { 0, MIX, 1 });
		PLAY(out, BEAT, level, { 690, VOID, 127 });
		ASSERT_TRUE(memcmp(out, plain, 690 * N * sizeof *out) == 0);
		ASSERT_EQ(wrongSide, 0);
		int most = 0;
		for (int i = 690 * N; i < BLOCKS * N; i++)
			most = abs(out[i] - plain[i]) > most ? abs(out[i] - plain[i]) : most;
		printf("kit reverb %d: the void adds up to %d\n", level, most);
		ASSERT_TRUE(most > 500);
		ASSERT_TRUE(most < 17000);
	}
	/* and with nothing to answer it is silent */
	PLAY(plain, KICK, 0, { 0, MIX, 0 });
	PLAY(out, KICK, 0, { 0, MIX, 0 }, { 10, VOID, 127 });
	ASSERT_TRUE(memcmp(out, plain, sizeof out) == 0);
}

TEST(VO2_the_kits_reverb_stays_as_it_is)
{
	/* only the kit's tail plays: the knob's first step, back and a cut are no click, and at the first step the
	 * tail is as loud as it was. With the DJ filter closed too: the void does not open it */
	static const uint8_t at[] = { 0, 10, 64, 110, 127 };
	for (unsigned k = 0; k < sizeof at; k++) {
		PLAY(plain, TAIL, 100, { 100, DJ, at[k] });
		PLAY(out, TAIL, 100, { 100, DJ, at[k] }, { 1000, VOID, 1 }, { 1400, VOID, 0 }, { 2000, VOID, 1 }, { 2100, CUT, 0 });
		const double was = loud(plain, 1000, 1400), is = loud(out, 1000, 1400);
		printf("dj %3d: the tail %.0f, with the void at 1 %.0f; steps %d %d %d (%d)\n", at[k], was, is,
			steepest(out, 1000, 1003), steepest(out, 1400, 1900), steepest(out, 2100, 2103), steepest(plain, 990, 1000));
		ASSERT_EQ(wrongSide, 0);
		ASSERT_TRUE(fabs(dB(is + 10) - dB(was + 10)) < 1.0);
		ASSERT_TRUE(steepest(out, 1000, 1003) < 1.2 * steepest(plain, 1000, 1003) + 20);
		ASSERT_TRUE(steepest(out, 1400, 1900) < 1.2 * steepest(plain, 1400, 1900) + 20);
		ASSERT_TRUE(steepest(out, 2100, 2103) < 1.2 * steepest(plain, 2100, 2103) + 20);
	}
}

TEST(VO3_the_first_hit_after_silence_is_no_burst)
{
	/* the knob at v, 6 s without the mix, and it comes back; the second beat is what it should be like */
	static const uint8_t v[] = { 1, 20, 64, 100, 127 };
	for (unsigned k = 0; k < sizeof v; k++) {
		PLAY(plain, BEAT, 0, { 700, MIX, 0 }, { 3105, MIX, 1 });
		PLAY(out, BEAT, 0, { 10, VOID, v[k] }, { 700, MIX, 0 }, { 3105, MIX, 1 });
		const int first = added(3105, 3450), then = added(3450, 4830);
		printf("void %2d: the first beat adds %d, the next ones %d\n", v[k], first, then);
		ASSERT_TRUE(first < 1.4 * then + 5);
	}
	/* and the first step of the knob in the middle of the beat: a trace */
	PLAY(plain, BEAT, 0, { 0, MIX, 1 });
	for (int at = 1380; at < 1725; at += 69) {
		PLAY(out, BEAT, 0, { at, VOID, 1 });
		ASSERT_TRUE(added(at, at + 700) < 800);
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

TEST(VO5_its_level_is_the_knobs)
{
	/* steady state: from a trace, evenly up, to a space that is still behind the mix */
	static const uint8_t v[] = { 1, 16, 32, 48, 64, 80, 96, 112, 127 };
	double last = -99;
	PLAY(plain, BEAT, 0, { 0, MIX, 1 });
	for (unsigned k = 0; k < sizeof v; k++) {
		double space, mix;
		PLAY(out, BEAT, 0, { 10, VOID, v[k] });
		ear(3 * SECOND, BLOCKS, &space, &mix);
		const double is = dB(space) - dB(mix);
		printf("void %3d: %.1f dB against the mix without its bass\n", v[k], is);
		if (k == 0)
			ASSERT_TRUE(is < -20);
		else
			ASSERT_TRUE(is > last + 0.8 && is < last + 6);
		ASSERT_TRUE(is < 3);
		last = is;
	}
}

TEST(VO6_with_the_transport_stopped_it_only_fades)
{
	static const uint8_t v[] = { 20, 64, 127 };
	PLAY(plain, BEAT, 0, { 2070, MIX, 0 });
	for (unsigned k = 0; k < sizeof v; k++) {
		double most = 0, after = 0;
		PLAY(out, BEAT, 0, { 10, VOID, v[k] }, { 2070, MIX, 0 });
		for (int b = 690; b < 4800; b += 69) {		/* 0.1 s */
			double s = 0;
			for (int i = b * N; i < (b + 138) * N; i++)
				s += pow(out[i] - plain[i], 2);
			s = sqrt(s / (138 * N));
			if (b < 2070 - 138)
				most = s > most ? s : most;
			else if (b >= 2070)
				after = s > after ? s : after;
		}
		const int end = added(4900, 5000);
		printf("void %3d: playing up to %.0f, stopped up to %.0f, 4.1 s later %d\n", v[k], most, after, end);
		ASSERT_TRUE(after < most);
		ASSERT_TRUE(end < 0.1 * most + 2);
	}
}

TEST(VO7_at_0_it_is_gone_and_the_reverb_rests)
{
	PLAY(plain, BEAT, 0, { 0, MIX, 1 });
	PLAY(out, BEAT, 0, { 10, VOID, 127 }, { 2000, VOID, 0 });
	printf("the reverb rests %d blocks after\n", lastActive - 2000);
	ASSERT_TRUE(lastActive < 2000 + SECOND / 2);
	ASSERT_TRUE(memcmp(&out[(2000 + SECOND / 2) * N], &plain[(2000 + SECOND / 2) * N], 2000 * N * sizeof *out) == 0);
	ASSERT_TRUE(steepest(out, 2000, 2345) < steepest(out, 1310, 2000) + 50);
	/* and up again: a room of its own, without what was in it */
	PLAY(plain, BEAT, 0, { 2300, MIX, 0 });
	PLAY(out, BEAT, 0, { 10, VOID, 127 }, { 2000, VOID, 0 }, { 2300, MIX, 0 }, { 2500, VOID, 127 });
	ASSERT_TRUE(memcmp(&out[2500 * N], &plain[2500 * N], 2000 * N * sizeof *out) == 0);
}

/** how far the space is down just after each kick against just before the next, dB */
static double deep(int sound)
{
	double under = 0, over = 0;
	PLAY(plain, sound, 0, { 0, MIX, 1 });
	PLAY(out, sound, 0, { 10, VOID, 80 });
	for (int beat = 4; beat < 13; beat++) {			/* a kick each 344.8 blocks, from block 0 on less 9000 */
		const int at = (int)((beat + 27) * 22070.0 / N) - 9000 + 1;
		if (at < 1400 || at + 340 > BLOCKS)
			continue;
		double a = 0, b = 0;
		for (int i = 0; i < 40 * N; i++) {
			a += pow(out[(at + 10) * N + i] - plain[(at + 10) * N + i], 2);
			b += pow(out[(at + 295) * N + i] - plain[(at + 295) * N + i], 2);
		}
		under += a;
		over += b;
	}
	return 10 * log10(over / under);
}

TEST(VO8_it_breathes_with_the_kick)
{
	/* a steady noise and a kick each half second; the kick on a bed of bass too; the bed alone moves nothing */
	const double kick = deep(KICK), bed = deep(BED), hum = deep(HUM);
	printf("the space under the kick is %.1f dB down, on a bed %.1f, under the bed alone %.1f\n", kick, bed, hum);
	ASSERT_TRUE(kick > 4 && bed > 4);
	ASSERT_TRUE(fabs(hum) < 1);
}

/** the level under 120 Hz from 0.35 s after a kick on, where the kick itself is over: the room's bottom */
static double bottom(const int16_t *x, int from, int to)
{
	double p[3] = { 0 }, e = 0;
	long n = 0;
	for (int i = from * N; i < to * N; i++) {
		double y = x[i];
		for (int k = 0; k < 3; k++)
			y = p[k] += 0.017 * (y - p[k]);
		if (fmod(i + 9000.0 * N, 22070.0) > 0.35 * FS) {
			e += y * y;
			n++;
		}
	}
	return dB(sqrt(e / n));
}

TEST(VO9_a_kits_rumble_stays)
{
	/* the kick in the kit's own reverb: its bottom is the kit's, however far the knob, not the void's to duck or
	 * to thin. And the void does not bring it back behind the DJ filter */
	static const uint8_t v[] = { 1, 40, 64, 100, 127 };
	PLAY(plain, RUMBLE, 80, { 0, MIX, 1 });
	const double was = bottom(plain, 2 * SECOND, BLOCKS);
	for (unsigned k = 0; k < sizeof v; k++) {
		PLAY(out, RUMBLE, 80, { 10, VOID, v[k] });
		const double is = bottom(out, 2 * SECOND, BLOCKS);
		printf("void %3d: the bottom %+.2f dB\n", v[k], is - was);
		ASSERT_TRUE(is - was > -1.2 && is - was < 1.5);
	}
	PLAY(plain, RUMBLE, 80, { 0, DJ, 110 });
	const double thin = bottom(plain, 2 * SECOND, BLOCKS);
	PLAY(out, RUMBLE, 80, { 0, DJ, 110 }, { 10, VOID, 127 });
	printf("the bass filtered out: %.1f dB, with the void at 127 %.1f\n", thin - was, bottom(out, 2 * SECOND, BLOCKS) - was);
	ASSERT_TRUE(bottom(out, 2 * SECOND, BLOCKS) < was - 12);
}

TEST(VO10_it_hears_the_bus_too)
{
	/* a kit that plays through its FX bus, with its reverb up: the room grows with every step of the knob, and never
	 * falls under what the kit has by itself; at the end it is about as loud as with the kit's reverb off */
	static const uint8_t v[] = { 1, 32, 64, 96, 127 };
	double alone = 0;
	for (int level = 0; level <= 80; level += 40) {
		double last = 0;
		PLAY(plain, BUS, level, { 0, MIX, 1 });
		for (unsigned k = 0; k < sizeof v; k++) {
			double e = 0, w = 0;
			PLAY(out, BUS, level, { 10, VOID, v[k] });
			for (int i = 2 * SECOND * N; i < BLOCKS * N; i++)
				if (fmod(i + 9000.0 * N, 22070.0) > 0.3 * FS) {	/* the stab is over: the room */
					e += (double)out[i] * out[i];
					w += (double)plain[i] * plain[i];
				}
			e = sqrt(e / 1e6);
			w = sqrt(w / 1e6);
			printf("kit reverb %d, void %3d: the room %.1f, the kit's own %.1f\n", level, v[k], e, w);
			ASSERT_TRUE(e > w && e > last);
			ASSERT_TRUE(v[k] != 32 || e > 1.04 * w);
			last = e;
		}
		if (level == 0)
			alone = last;
		ASSERT_TRUE(fabs(dB(last) - dB(alone)) < 3);
	}
}

TEST_MAIN()
