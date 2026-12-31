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
 * LICHOMAT v0.13: the void's other kinds, a screech, metal and a roar. VO3, VO4, VO6 and VO7 are played with
 * each of them. VO11 back in the room it is the room, bit for bit; VO12 each kind is as loud as the room at
 * every step of the knob; VO13 none has more at the top than the mix has there; VO14 no tone stands still for a
 * beat; VO15 one crosses over to another in 20 to 60 ms without a click or a burst; VO16 each is a sound of its
 * own; VO17 nothing makes one run away; VO18 none of them pushes the speaker to one side; VO19 none begins with a
 * shriek.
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
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>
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

typedef struct { int at; enum { VOID, CUT, DJ, MIX, KIND, FREEZE, LEVEL } what; int v; } Move;
enum { TAIL, BEAT, KICK, RUMBLE, BUS, BED, HUM, WILD };
static uint8_t kind;			/* the void's, from the start of play() on */
static const char *const kindName[PERFFX_VOID_KINDS] = { "room", "screech", "metal", "roar" };
#define EACH_KIND for (kind = 0; kind < PERFFX_VOID_KINDS; kind++)

/** the main output's left side over BLOCKS blocks. TAIL: 1.2 s of 300 Hz into the kit's reverb, then nothing
 * at all but its tail; BEAT: a kick, a hat and a stab; KICK: the kick on a noise that goes on; BED: and on a low
 * note that hums on, HUM: without the kick; RUMBLE: the kick is in
 * the kit's reverb, and a hat off the beat on the output; BUS: a stab in the bus and nothing beside it; WILD: 3.6 s
 * of anything at full scale, then the BEAT */
static void play(int16_t *to, int sound, int kitLevel, const Move *m, int moves)
{
	int16_t o1[2 * N], o2[2 * N], direct[2 * N], bus[2 * N];
	double mix = 1;
	uint32_t rnd = 1;
	memset(activeParameters, 0, sizeof activeParameters);
	atmo_init();
	atmo_setVoid(0);
	perfFx_drop();
	perfFx_setVoidKind(kind);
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
				if (m[e].what == KIND)
					perfFx_setVoidKind((uint8_t)m[e].v);
				if (m[e].what == FREEZE)
					atmo_setParam(PAR_REV_FREEZE, (float)m[e].v / 127.f);
				if (m[e].what == LEVEL)
					atmo_setParam(PAR_REV_LEVEL, (float)m[e].v / 127.f);
			}
		for (int i = 0; i < N; i++) {
			const double n = (double)k * N + i, t = fmod(n + 9000.0 * N, 22070.0) / FS, off = t - 0.25;
			double x = 0, y = 0;
			rnd = rnd * 1664525u + 1013904223u;
			if (sound == WILD && k < 2500) {
				static double amp, hz;
				if (i == 0 && k % 37 == 0) {
					amp = (rnd >> 30) ? 1 : 0;
					hz = 20 + 9000 * pow((rnd >> 8 & 0xffff) / 65536.0, 3);
				}
				switch (k / 100 % 5) {
				case 0: x = amp * ((rnd >> 16) / 32768.0 - 1); break;
				case 1: x = amp * (sin(2 * PI * hz * n / FS) > 0 ? 1 : -1); break;
				case 2: x = amp; y = -amp; break;
				case 3: x = y = amp * sin(2 * PI * hz * n / FS); break;
				default: x = (i == 0 && k % 9 == 0) ? 1 : 0; break;
				}
				x = fmax(fmin(x, 1), -1) * 0.9999;
				y *= 0.9999;
			} else if (sound == BEAT || sound == WILD) {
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
	EACH_KIND {
		PLAY(out, KICK, 0, { 0, MIX, 0 }, { 10, VOID, 127 });
		ASSERT_TRUE(memcmp(out, plain, sizeof out) == 0);
	}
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
	PLAY(plain, BEAT, 0, { 700, MIX, 0 }, { 3105, MIX, 1 });
	EACH_KIND for (unsigned k = 0; k < sizeof v; k++) {
		PLAY(out, BEAT, 0, { 10, VOID, v[k] }, { 700, MIX, 0 }, { 3105, MIX, 1 });
		const int first = added(3105, 3450), then = added(3450, 4830);
		printf("%s %2d: the first beat adds %d, the next ones %d\n", kindName[kind], v[k], first, then);
		ASSERT_TRUE(first < 1.4 * then + 5);
	}
	/* and the first step of the knob in the middle of the beat: a trace */
	PLAY(plain, BEAT, 0, { 0, MIX, 1 });
	EACH_KIND for (int at = 1380; at < 1725; at += 69) {
		PLAY(out, BEAT, 0, { at, VOID, 1 });
		printf("%s: its first step at %d adds %d\n", kindName[kind], at, added(at, at + 700));
		ASSERT_TRUE(added(at, at + 700) < (kind ? 3000 : 800));	/* a resonance peaks more than a room as loud */
	}
}

TEST(VO4_a_cut_is_no_click)
{
	static const uint8_t v[] = { 20, 60, 100, 127 };
	PLAY(plain, BEAT, 0, { 0, MIX, 1 });
	EACH_KIND for (unsigned k = 0; k < sizeof v; k++) {
		PLAY(out, BEAT, 0, { 10, VOID, v[k] }, { 3050, CUT, 0 });	/* between the hat and the kick */
		printf("%s %3d: step %d at the cut, %d before\n", kindName[kind], v[k], steepest(out, 3050, 3052), steepest(out, 3020, 3050));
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
	EACH_KIND for (unsigned k = 0; k < sizeof v; k++) {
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
		printf("%s %3d: playing up to %.0f, stopped up to %.0f, 4.1 s later %d\n", kindName[kind], v[k], most, after, end);
		ASSERT_TRUE(after < most);
		ASSERT_TRUE(end < 0.1 * most + 2);
	}
}

TEST(VO7_at_0_it_is_gone_and_the_reverb_rests)
{
	EACH_KIND {
		PLAY(plain, BEAT, 0, { 0, MIX, 1 });
		PLAY(out, BEAT, 0, { 10, VOID, 127 }, { 2000, VOID, 0 });
		printf("%s: the reverb rests %d blocks after\n", kindName[kind], lastActive - 2000);
		ASSERT_TRUE(lastActive < 2000 + SECOND / 2);
		ASSERT_TRUE(memcmp(&out[(2000 + SECOND / 2) * N], &plain[(2000 + SECOND / 2) * N], 2000 * N * sizeof *out) == 0);
		ASSERT_TRUE(steepest(out, 2000, 2345) < steepest(out, 1310, 2000) + 50);
		/* and up again: a room of its own, without what was in it */
		PLAY(plain, BEAT, 0, { 2300, MIX, 0 });
		PLAY(out, BEAT, 0, { 10, VOID, 127 }, { 2000, VOID, 0 }, { 2300, MIX, 0 }, { 2500, VOID, 127 });
		ASSERT_TRUE(memcmp(&out[2500 * N], &plain[2500 * N], 2000 * N * sizeof *out) == 0);
	}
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

/* ---- LICHOMAT v0.13: the other kinds ---- */

#define NF 2048
/** the power of x's bins, a cosine window of NF samples */
static void spectrum(const double *x, double *p)
{
	static double re[NF], im[NF];
	for (int i = 0, j = 0; i < NF; i++) {
		re[j] = x[i] * (0.5 - 0.5 * cos(2 * PI * i / NF));
		im[j] = 0;
		int bit = NF >> 1;
		for (; j & bit; bit >>= 1)
			j ^= bit;
		j |= bit;
	}
	for (int len = 2; len <= NF; len <<= 1)
		for (int i = 0; i < NF; i += len)
			for (int k = 0; k < len / 2; k++) {
				const double c = cos(2 * PI * k / len), s = -sin(2 * PI * k / len);
				const int a = i + k, b = a + len / 2;
				const double r = re[b] * c - im[b] * s, q = re[b] * s + im[b] * c;
				re[b] = re[a] - r; im[b] = im[a] - q;
				re[a] += r; im[a] += q;
			}
	for (int i = 0; i <= NF / 2; i++)
		p[i] = re[i] * re[i] + im[i] * im[i];
}

/** the mean spectrum from block a to b of what the effect adds, or of the mix */
static void meanSpectrum(int mix, int a, int b, double *mean)
{
	static double x[NF], p[NF];
	memset(mean, 0, (NF / 2 + 1) * sizeof *mean);
	for (int at = a * N; at + NF < b * N; at += NF / 2) {
		for (int i = 0; i < NF; i++)
			x[i] = mix ? plain[at + i] : out[at + i] - plain[at + i];
		spectrum(x, p);
		for (int i = 0; i <= NF / 2; i++)
			mean[i] += p[i];
	}
}

static double band(const double *p, double lo, double hi)
{
	double s = 0;
	for (int i = 0; i <= NF / 2; i++)
		if (i * FS / NF >= lo && i * FS / NF < hi)
			s += p[i];
	return s;
}

/** the strongest partial of what is added from block at on, and its level, dB */
static double partial(int at, double *level)
{
	static double x[NF], p[NF];
	for (int i = 0; i < NF; i++)
		x[i] = out[at * N + i] - plain[at * N + i];
	spectrum(x, p);
	int top = 9;
	for (int i = 9; i < 280; i++)			/* 190 Hz to 6 kHz */
		if (p[i] > p[top])
			top = i;
	const double l = log(p[top - 1] + 1), m = log(p[top] + 1), r = log(p[top + 1] + 1), d = l - 2 * m + r;
	*level = 10 * log10(p[top] + 1);
	return (top + ((d < 0) ? 0.5 * (l - r) / d : 0)) * FS / NF;
}

/** the longest time in blocks in which the strongest partial keeps its pitch within 2 % and its level within 10 dB */
static int longest(int a, int b, double *lowest, double *highest)
{
	int most = 0;
	*lowest = 1e9;
	*highest = 0;
	for (int from = a; from < b; from += 16) {
		double l0, l1;
		const double f0 = partial(from, &l0);
		*lowest = fmin(*lowest, f0);
		*highest = fmax(*highest, f0);
		int to = from;
		while (to + 16 < b && fabs(partial(to + 16, &l1) / f0 - 1) < 0.02 && fabs(l1 - l0) < 10)
			to += 16;
		if (to - from > most)
			most = to - from;
	}
	return most;
}

/** how much what is added swings 25 to 75 times a second, against its mean */
static double growl(int a, int b)
{
	static double x[NF], p[NF];
	double swing = 0, mean = 0;
	for (int at = a * N; at + 32 * NF < b * N; at += 8 * NF) {
		for (int i = 0; i < NF; i++) {
			x[i] = 0;
			for (int j = 0; j < 32; j++)
				x[i] += abs(out[at + 32 * i + j] - plain[at + 32 * i + j]);
		}
		spectrum(x, p);				/* each bin is 0.67 Hz */
		for (int i = 37; i < 111; i++)
			swing += p[i];
		mean += p[0];
	}
	return sqrt(swing / mean);
}

/** play() from where the void is now, which goes on drifting from one to the next: in a process of its own */
static int16_t *apart(int sound, const Move *m, int moves)
{
	int16_t *shared = mmap(NULL, sizeof out, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANON, -1, 0);
	fflush(stdout);
	const pid_t child = fork();
	if (child == 0) {
		play(shared, sound, 0, m, moves);
		_exit(0);
	}
	waitpid(child, NULL, 0);
	return shared;
}

TEST(VO11_back_in_the_room_it_is_the_room)
{
	kind = PERFFX_VOID_ROOM;
	for (int k = 1; k < PERFFX_VOID_KINDS; k++) {
		int16_t *const room = apart(BEAT, (const Move[]){ { 10, VOID, 100 } }, 1);
		int16_t *const trip = apart(BEAT, (const Move[]){ { 10, VOID, 100 }, { 1500, KIND, k }, { 2500, KIND, PERFFX_VOID_ROOM } }, 3);
		memcpy(plain, room, sizeof plain);
		memcpy(out, trip, sizeof out);
		munmap(room, sizeof plain);
		munmap(trip, sizeof out);
		ASSERT_TRUE(memcmp(out, plain, 1500 * N * sizeof *out) == 0);
		ASSERT_TRUE(added(1540, 2500) > 500);
		ASSERT_TRUE(memcmp(&out[2520 * N], &plain[2520 * N], (BLOCKS - 2520) * N * sizeof *out) == 0);
	}
	perfFx_setVoidKind(PERFFX_VOID_KINDS);			/* there is none */
	ASSERT_EQ(perfFx_voidKind(), PERFFX_VOID_ROOM);
}

/** the loudness of what is added and of the mix, K-weighted (ITU-R BS.1770) */
static void loudness(int from, int to, double *space, double *mix)
{
	double sum[2] = { 0 }, s[2][4] = { { 0 } };
	const double g = pow(10, 3.999843853973347 / 40), w1 = 2 * PI * 1681.974450955533 / FS, w2 = 2 * PI * 38.13547087602444 / FS;
	const double al = sin(w1) / (2 * 0.7071752369554196), c1 = cos(w1), r = 2 * sqrt(g) * al, be = sin(w2) / (2 * 0.5003270373238773), c2 = cos(w2);
	const double a0 = (g + 1) - (g - 1) * c1 + r, h0 = 1 + be;
	const double b[3] = { g * ((g + 1) + (g - 1) * c1 + r) / a0, -2 * g * ((g - 1) + (g + 1) * c1) / a0, g * ((g + 1) + (g - 1) * c1 - r) / a0 };
	const double a[2] = { 2 * ((g - 1) - (g + 1) * c1) / a0, ((g + 1) - (g - 1) * c1 - r) / a0 };
	for (int i = 0; i < to * N; i++)
		for (int c = 0; c < 2; c++) {
			const double x = c ? plain[i] : out[i] - plain[i];
			const double y = b[0] * x + s[c][0];
			s[c][0] = b[1] * x - a[0] * y + s[c][1];
			s[c][1] = b[2] * x - a[1] * y;
			const double z = (1 + c2) / (2 * h0) * y + s[c][2];
			s[c][2] = -(1 + c2) / h0 * y + 2 * c2 / h0 * z + s[c][3];
			s[c][3] = (1 + c2) / (2 * h0) * y - (1 - be) / h0 * z;
			if (i >= from * N)
				sum[c] += z * z;
		}
	*space = sqrt(sum[0]);
	*mix = sqrt(sum[1]);
}

TEST(VO12_each_kind_is_as_loud_as_the_room)
{
	static const uint8_t v[] = { 1, 32, 64, 96, 127 };
	static const uint8_t with[] = { BEAT, KICK, RUMBLE };
	double room[sizeof with][sizeof v];
	EACH_KIND for (unsigned s = 0; s < sizeof with; s++) {
		double last = 0, off = 0;
		PLAY(plain, with[s], 0, { 0, MIX, 1 });
		printf("%s, sound %d:", kindName[kind], with[s]);
		for (unsigned k = 0; k < sizeof v; k++) {
			double space, mix;
			PLAY(out, with[s], 0, { 10, VOID, v[k] });
			loudness(3 * SECOND, BLOCKS, &space, &mix);
			const double is = dB(space) - dB(mix);
			printf(" %.1f", is);
			if (kind == PERFFX_VOID_ROOM)
				room[s][k] = is;
			off += (is - room[s][k]) / sizeof v;
			ASSERT_TRUE(k == 0 || is > last - 1);
			ASSERT_TRUE(fabs(is - room[s][k]) < 5.5);
			last = is;
		}
		printf("; %+.1f dB beside the room\n", off);
		ASSERT_TRUE(fabs(off) < 3.5);
	}
}

TEST(VO13_no_more_at_the_top_than_the_mix)
{
	/* where the ear hurts first, 1.5 to 5 kHz: no third of an octave of it is 3 dB over all the mix has there */
	static double p[NF / 2 + 1];
	static const uint8_t with[] = { BEAT, KICK, BED };
	EACH_KIND for (unsigned s = 0; s < sizeof with; s++) {
		PLAY(plain, with[s], 0, { 0, MIX, 1 });
		for (int v = 64; v <= 127; v += 63) {
			double most = -99;
			PLAY(out, with[s], 0, { 10, VOID, v });
			meanSpectrum(1, 2 * SECOND, BLOCKS, p);
			const double mix = band(p, 1500, 5000);
			meanSpectrum(0, 2 * SECOND, BLOCKS, p);
			for (double f = 1500; f * 1.26 < 5100; f *= 1.03)
				most = fmax(most, 10 * log10(band(p, f, f * 1.26) / mix));
			printf("%s %d, sound %d: at most %.1f dB\n", kindName[kind], v, with[s], most);
			ASSERT_TRUE(most < 3);
		}
	}
}

TEST(VO14_no_tone_stands_still)
{
	/* a beat is 345 blocks; the kick, a hat and a stab that is always the same tone, and a kick in a steady noise */
	static const uint8_t with[] = { BEAT, KICK };
	EACH_KIND for (unsigned s = 0; s < sizeof with; s++) {
		PLAY(plain, with[s], 0, { 0, MIX, 1 });
		for (int v = 40; v <= 120; v += 40) {
			double lo, hi;
			PLAY(out, with[s], 0, { 10, VOID, v });
			const int still = longest(2 * SECOND, BLOCKS - 40, &lo, &hi);
			printf("%s %d, sound %d: still for %d blocks, from %.0f to %.0f Hz\n", kindName[kind], v, with[s], still, lo, hi);
			if (kind == PERFFX_VOID_ROOM)
				continue;
			ASSERT_TRUE(still < 345);
			ASSERT_TRUE(kind == PERFFX_VOID_ROAR || hi > 1.4 * lo);	/* that one keeps the stab's pitch, and tears it */
		}
	}
}

/** the largest step of what is added */
static int jump(int from, int to)
{
	int most = 0;
	for (int i = from * N; i < to * N; i++) {
		const int d = abs((out[i] - plain[i]) - (out[i - 1] - plain[i - 1]));
		most = d > most ? d : most;
	}
	return most;
}

TEST(VO15_a_change_is_no_click_and_no_burst)
{
	/* in the steady noise, just before a kick and in the middle of one; 41 blocks are 60 ms, 14 are 20. The way
	 * from one to another is through the room, so its steps are among them */
	int room = 0;
	PLAY(plain, KICK, 0, { 0, MIX, 1 });
	for (int a = 0; a < PERFFX_VOID_KINDS; a++)
		for (int b = 0; b < PERFFX_VOID_KINDS; b++) {
			if (a == b)
				continue;
			for (int at = 2690; at < 3035; at += 85) {
				kind = (uint8_t)a;
				PLAY(out, KICK, 0, { 10, VOID, 100 }, { at, KIND, b });
				const int own = jump(at - SECOND, at), next = jump(at + 100, at + 100 + SECOND), step = jump(at, at + 60);
				const int before = added(at - SECOND, at), after = added(at + 100, at + 100 + SECOND), most = added(at, at + 100);
				if (a == PERFFX_VOID_ROOM && own > room)
					room = own;
				if (at == 2690)
					printf("%s to %s: steps %d, %d, %d; peaks %d, %d, %d\n", kindName[a], kindName[b], own, step, next, before, most, after);
				ASSERT_TRUE(step < 1.2 * (own > next ? own : next) + 20 || step < 0.8 * room);
				ASSERT_TRUE(most < 1.6 * (before > after ? before : after) + 20);
			}
			/* to the room it can be seen how long it takes: the other is still there after 20 ms */
			if (b == PERFFX_VOID_ROOM) {
				kind = (uint8_t)a;
				int16_t *const from = apart(KICK, (const Move[]){ { 10, VOID, 100 }, { 2690, KIND, b } }, 2);
				kind = PERFFX_VOID_ROOM;
				int16_t *const to = apart(KICK, (const Move[]){ { 10, VOID, 100 } }, 1);
				const int early = memcmp(&from[2704 * N], &to[2704 * N], N * sizeof *to);
				const int late = memcmp(&from[2731 * N], &to[2731 * N], 1000 * N * sizeof *to);
				munmap(from, sizeof out);
				munmap(to, sizeof out);
				ASSERT_TRUE(early != 0);
				ASSERT_TRUE(late == 0);
			}
		}
}

TEST(VO16_each_is_a_sound_of_its_own)
{
	/* a stab of 300 Hz in the kit's bus, at 40: the room keeps its pitch, a screech and the metal have most of
	 * their sound elsewhere, and under a kick and a noise only the roar growls */
	static double p[NF / 2 + 1];
	double own[PERFFX_VOID_KINDS], am[PERFFX_VOID_KINDS];
	EACH_KIND {
		PLAY(plain, BUS, 0, { 0, MIX, 1 });
		PLAY(out, BUS, 0, { 10, VOID, 40 });
		meanSpectrum(0, 2 * SECOND, BLOCKS, p);
		own[kind] = band(p, 260, 340) / band(p, 100, 8000);
		PLAY(plain, KICK, 0, { 0, MIX, 1 });
		PLAY(out, KICK, 0, { 10, VOID, 40 });
		am[kind] = growl(2 * SECOND, BLOCKS);
		printf("%s: %.0f %% at the stab's pitch, growls by %.2f\n", kindName[kind], 100 * own[kind], am[kind]);
	}
	ASSERT_TRUE(own[PERFFX_VOID_ROOM] > 0.8);
	ASSERT_TRUE(own[PERFFX_VOID_SCREECH] < 0.4 && own[PERFFX_VOID_METAL] < 0.4);
	for (int k = 0; k < PERFFX_VOID_ROAR; k++)
		ASSERT_TRUE(am[PERFFX_VOID_ROAR] > 1.4 * am[k]);
}

TEST(VO17_nothing_makes_it_run_away)
{
	/* 3.6 s of full scale noise, squares, clicks and a voltage that stands, while every knob jumps and the
	 * kinds change; then the beat again, and it is as it would be without all that */
	static Move m[200];
	uint32_t r = 7;
	EACH_KIND {
		double was, is, mix;
		PLAY(plain, BEAT, 0, { 0, MIX, 1 });
		PLAY(out, BEAT, 0, { 10, VOID, 127 });
		ear(3500, BLOCKS, &was, &mix);
		for (int i = 0; i < 195; i++) {
			r = r * 1664525u + 1013904223u;
			const int v = (int)(r >> 25), what = (int)(r >> 13 & 7);
			m[i] = (Move){ 20 + 12 * i, what < 3 ? VOID : what < 6 ? KIND : what == 6 ? FREEZE : LEVEL,
					what >= 3 && what < 6 ? v % PERFFX_VOID_KINDS : v };
		}
		m[195] = (Move){ 2450, FREEZE, 0 };
		m[196] = (Move){ 2450, LEVEL, 0 };
		m[197] = (Move){ 2450, VOID, 0 };
		m[198] = (Move){ 2900, VOID, 127 };
		m[199] = (Move){ 2900, KIND, kind };
		play(plain, WILD, 0, (const Move[]){ { 0, MIX, 1 } }, 1);
		play(out, WILD, 0, m, 200);
		ear(3500, BLOCKS, &is, &mix);
		printf("%s: after it %.1f dB louder than without\n", kindName[kind], dB(is) - dB(was));
		ASSERT_TRUE(fabs(dB(is) - dB(was)) < 9);	/* the metal is by turns nearer and farther from the stab's tone */
	}
	/* and it stands with its knob up under what goes on for ever, frozen and full: bounded, and it dies away */
	EACH_KIND {
		PLAY(plain, WILD, 0, { 2500, MIX, 0 });
		PLAY(out, WILD, 0, { 10, VOID, 127 }, { 500, FREEZE, 127 }, { 1500, FREEZE, 0 }, { 2500, MIX, 0 });
		printf("%s: up to %d, 3.6 s after %d\n", kindName[kind], added(2, 2500), added(BLOCKS - 100, BLOCKS));
		ASSERT_TRUE(added(2500, BLOCKS) < 17000);
		ASSERT_TRUE(added(BLOCKS - 100, BLOCKS) < 3000);
	}
}

TEST(VO18_none_pushes_the_speaker_to_one_side)
{
	/* what no ear hears, under 15 Hz, is not a part of the sound: the screech is bent by its own swing, and that
	 * alone would have the left side lean out with every howl */
	static const uint8_t with[] = { BEAT, KICK, BUS };
	EACH_KIND for (unsigned s = 0; s < sizeof with; s++) {
		PLAY(plain, with[s], 0, { 0, MIX, 1 });
		PLAY(out, with[s], 0, { 10, VOID, 127 });
		const double c = 1 - exp(-2 * PI * 15 / FS);
		double l0 = 0, l1 = 0, l2 = 0, under = 0, all = 0;
		for (int i = SECOND * N; i < BLOCKS * N; i++) {
			const double x = out[i] - plain[i];
			l0 += c * (x - l0);
			l1 += c * (l0 - l1);
			l2 += c * (l1 - l2);
			if (i >= 2 * SECOND * N) {
				under += l2 * l2;
				all += x * x;
			}
		}
		printf("%s, sound %d: %.1f dB of it are under 15 Hz\n", kindName[kind], with[s], 10 * log10(under / all));
		ASSERT_TRUE(under < 0.02 * all);
	}
}

/** the loudest 50 ms between 1.5 and 5 kHz from block a to b, of what is added or of the mix, dB */
static double sting(int mix, int a, int b)
{
	const double lo = 1 - exp(-2 * PI * 1500 / FS), hi = 1 - exp(-2 * PI * 5000 / FS);
	double h[4] = { 0 }, l[4] = { 0 }, sum = 0, most = 0;
	for (int i = (a - 34) * N; i < b * N; i++) {
		double x = mix ? plain[i] : out[i] - plain[i];
		for (int k = 0; k < 4; k++) {		/* four poles on each side */
			h[k] += lo * (x - h[k]);
			x -= h[k];
		}
		for (int k = 0; k < 4; k++)
			x = l[k] += hi * (x - l[k]);
		sum += (i >= a * N) * x * x;
		if (i % (7 * N) == 0) {			/* a window that forgets in 50 ms, looked at every 10 */
			most = fmax(most, sum);
			sum *= exp(-10. / 50);
		}
	}
	return 10 * log10(most + 1e-9);
}

TEST(VO19_a_kind_does_not_begin_with_a_shriek)
{
	/* what a kind has at the top is held under the mix's by means that it does not have yet: in its first quarter of
	 * a second it is well under what it has there later, or the mix ever. After another kind, and when the knob
	 * comes up from 0 with the kind chosen before: nothing is known of the mix then either */
	static const uint8_t with[] = { BEAT, BUS };
	for (unsigned s = 0; s < sizeof with; s++) {
		PLAY(plain, with[s], 0, { 0, MIX, 1 });
		const double mix = sting(1, SECOND, BLOCKS);
		for (int b = 1; b < PERFFX_VOID_KINDS; b++)
			for (int a = -1; a < PERFFX_VOID_KINDS; a++) {
				double most = -99;
				if (a == b)
					continue;
				for (int at = 2690; at < 3035; at += 230) {
					kind = (uint8_t)(a < 0 ? b : a);
					if (a < 0)
						PLAY(out, with[s], 0, { 10, VOID, 0 }, { at, VOID, 127 });
					else
						PLAY(out, with[s], 0, { 10, VOID, 90 }, { at, KIND, b });
					const double first = sting(0, at + 14, at + 172), later = sting(0, at + SECOND, BLOCKS);
					most = fmax(most, first - fmax(mix, later));
				}
				printf("sound %d, %s to %s: %+.1f dB\n", with[s], a < 0 ? "0" : kindName[a], kindName[b], most);
				ASSERT_TRUE(most < -8);
			}
	}
}

TEST_MAIN()
