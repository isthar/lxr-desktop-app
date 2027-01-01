/*
 * test_perffx.c
 *
 * LICHOMAT v0.10: the macro effects of the PLAY screen (perfFx.c). LICHOMAT v0.12: GU, the guard that takes
 * them away when blocks come late, with a stand-in for the CPU meter; the void's sound is in test_void.c.
 * LICHOMAT v0.14: GU11, the bed's sounds go and come back with the room they are in.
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

#include "Soundengine/DSPAudio/FX/Reverb.h"	/* MAX_ALLPASS_SIZE */
#include "Soundengine/DSPAudio/FX/bed.h"
#include "Soundengine/DSPAudio/FX/perfFx.h"

#define N 64
#define FS 44140.0

/* the CPU meter's stand-in: the blocks that came late, and the last one's load */
static uint32_t lateBlocks;
static uint16_t load = 10;
uint32_t cpuMeter_lateBlocks(void) { return lateBlocks; }
uint16_t cpuMeter_blockPct(void) { return load; }

/* the rings of the reverb's input allpasses, which the bed lives in; the reverb goes on by half a block a block */
static __fp16 rings[4][MAX_ALLPASS_SIZE];
static uint32_t ringAt;
__fp16 *atmo_spare(uint32_t i, uint32_t *w) { *w = ringAt; return rings[i]; }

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
	perfFx_mix(1, 0, 0);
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

TEST(PF2_the_echo_dies_away_and_leaves_the_mix_alone)
{
	int loud = 0, k;
	perfFx_drop();
	perfFx_set(PERFFX_DUB, 70);
	for(k = 0; k < 40; k++) {		/* 58 ms of noise, and the knob closed: a step of the sequencer that opens it */
		noise(8000);
		perfFx_process(a, b, N);
	}
	perfFx_set(PERFFX_DUB, 0);
	for(k = 0; k < 600; k++) {
		noise(0);
		perfFx_process(a, b, N);
		for(int i = 0; i < 2 * N; i++)
			if(abs(a[i]) > 500)
				loud = k;
	}
	printf("over 500 until %.0f ms\n", loud * 1.45);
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
	for(int k = 0; k < 20000; k++) {	/* 29 s, half of it in silence */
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

/** a loop of a beat at 120 BPM: a kick of 50 Hz with a tick of noise on it, and a click of noise off the beat, 0.5 of full
 * scale; their faders; the DJ filter, which leaves so much of what the echo hears; and what stands still in the mix. What the
 * mixer tells of them goes with it: the loudest fader of what has played since the first beat, and whether something was
 * struck; at 0 a voice is muted */
static double kick = 0.5, tick = 0, click = 0.15, fader = 1, kickFader = 1, open = 1, still = 0;
static void beat(int k)
{
	static int played[2];
	int struck[2] = { 0, 0 };
	double most = -1;
	for(int i = 0; i < N; i++) {
		const double t = fmod((double)k * N + i, 22070.0) / FS, off = t - 0.25;
		rnd = rnd * 1664525u + 1013904223u;
		const double hiss = (double)(rnd >> 16) / 32768.0 - 1.0;
		double x = still + kickFader * (kick * exp(-t * 9.0) * sin(2 * 3.14159265358979 * 50.0 * t) + open * tick * exp(-t * 60.0) * hiss);
		if(off >= 0)
			x += fader * open * click * exp(-off * 60.0) * hiss;
		struck[0] |= (kick > 0) && (t < 0.5 / FS);
		struck[1] |= (click > 0) && (off >= 0) && (off < 1.0 / FS);
		a[2 * i] = a[2 * i + 1] = (int16_t)(32767.0 * x);
		b[2 * i] = b[2 * i + 1] = 0;
	}
	for(int v = 0; v < 2; v++) {
		played[v] = struck[v] || (k && played[v]);
		if(played[v])
			most = fmax(most, v ? fader : kickFader);
	}
	perfFx_mix((float)most, struck[0] || struck[1], open < 1);
	memcpy(a0, a, sizeof a);
	memcpy(b0, b, sizeof b);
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

/** the void's return as a noise of amplitude amp */
static void wetNoise(double amp)
{
	float w[2][N];
	for(int i = 0; i < N; i++)
		for(int c = 0; c < 2; c++) {
			rnd = rnd * 1664525u + 1013904223u;
			w[c][i] = (float)(amp * ((double)(rnd >> 16) / 32768.0 - 1.0));
		}
	perfFx_voidReturn(w[0], w[1], N, 0.f);
	ringAt = (ringAt + N / 2) % MAX_ALLPASS_SIZE;
}

TEST(PF6_the_void_only_adds_and_never_clips)
{
	int16_t in[2 * N], bus[2 * N] = { 0 };
	perfFx_drop();
	noise(0);
	perfFx_process(a, b, N);
	perfFx_set(PERFFX_VOID, 127);
	/* a silent room: the mix is itself, bit for bit, at any level */
	for(int k = 0; k < 300; k++) {
		noise(32767);
		perfFx_voidIn(in, bus, a, b, N, 0.f);
		wetNoise(0);
		perfFx_process(a, b, N);
		ASSERT_TRUE(same());
	}
	/* a loud one: it goes on the output the mix is on, gives way where the mix is loud, and full scale stays
	 * full scale, not over it: a sample can only come nearer to it */
	long added = 0;
	for(int k = 0; k < 3000; k++) {
		noise(32767);
		if(k % 7 == 0)
			for(int i = 0; i < 2 * N; i++)
				a[i] = a0[i] = (i & 8) ? 32767 : -32768;
		perfFx_voidIn(in, bus, a, b, N, 0.f);
		wetNoise(k < 1000 ? 0.1 : 4.0);
		perfFx_process(a, b, N);
		ASSERT_TRUE(!memcmp(b, b0, sizeof b));
		for(int i = 0; i < 2 * N; i++) {
			const double d = a0[i] / 32768.0, room = 32768.0 * (1.0 - d * d);
			added += a[i] != a0[i];
			ASSERT_TRUE(fabs((double)a[i] - a0[i]) <= 0.5 * room + 1.0);
		}
	}
	ASSERT_TRUE(added > 100000);
	perfFx_drop();
	noise(20000);
	perfFx_process(a, b, N);
	noise(20000);
	perfFx_process(a, b, N);
	ASSERT_TRUE(same());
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
	ASSERT_TRUE(steepest(PERFFX_DIRT, 127, 0, 120) < 1200);
	ASSERT_TRUE(steepest(PERFFX_DIRT, 0, 127, 120) < 1200);
}

TEST(PF8_the_echo_stays_under_the_mix)
{
	perfFx_drop();
	for(int v = 100; v < 128; v += 9) {
		perfFx_set(PERFFX_DUB, (uint8_t)v);
		listen(30.0);
		printf("dub %d: the mix with it %.2f dB over the dry, top %d\n", v, dB(outMs, dryMs), top);
		ASSERT_TRUE(dB(outMs, dryMs) < 6.5);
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

/** a knob that is opened for 0.4 s on a click and closed: what comes of it in the two seconds after, seen from then */
static double thrown(void)
{
	double e = 0;
	while(fabs(fmod((double)now * N, 22070.0) / FS - 0.245) > 0.001) {
		beat(now++);
		perfFx_process(a, b, N);
	}
	perfFx_set(PERFFX_DUB, 90);
	for(int k = 0; k < 1650; k++) {
		if(k == 276)
			perfFx_set(PERFFX_DUB, 0);
		beat(now++);
		perfFx_process(a, b, N);
		for(int i = 0; (k > 276) && (i < 2 * N); i++)
			e += ((double)a[i] - a0[i]) * ((double)a[i] - a0[i]);
	}
	return e;
}

/** what the echo adds a second, with all the faders there and the DJ filter so far open */
static double level(double faders, double left, double seconds)
{
	fader = kickFader = faders;
	open = left;
	listen(seconds);
	return addMs / seconds;
}

TEST(PF11_the_echo_goes_down_with_the_faders)
{
	/* LICHOMAT v0.14: the send's leveller made good what they took away, and the echo stood over the groove */
	static const double hats[4] = { 0.9, 0.6, 0.12, 0.03 }, down[4] = { 0.85, 0.5, 0.2, 0.03 };
	double e[4];
	kick = 0.05;
	for(int i = 0; i < 4; i++) {
		perfFx_drop();
		perfFx_set(PERFFX_DUB, 40);
		click = hats[i];
		e[i] = level(1, 1, 12);
	}
	printf("0.9 against 0.6: %.1f dB, 0.12 against 0.03: %.1f dB\n", dB(e[0], e[1]), dB(e[2], e[3]));
	ASSERT_TRUE(fabs(dB(e[0], e[1])) < 1.0);		/* one kit's as loud as another's */
	ASSERT_NEAR(dB(e[2], e[3]), 12.0, 1.5);			/* and under that it goes with what it hears */
	/* a loud kit's and a soft one's go down as their faders do, but for the last part of the way up, whether they were there
	 * when it began or go there while it plays */
	for(int soft = 0; soft < 2; soft++) {
		click = soft ? 0.15 : 0.9;
		for(int k = 0; k < 4; k++) {
			/* a soft kit that is nearly down is less than the send's leveller lifts */
			const double want = 20 * log10(fmin(down[k] / 0.72, 1)), under = (!soft || (k < 3)) ? 1.5 : 9.0;
			perfFx_drop();
			perfFx_set(PERFFX_DUB, 40);
			const double first = level(down[k], 1, 4), there = level(down[k], 1, 12);
			perfFx_drop();
			perfFx_set(PERFFX_DUB, 40);
			const double full = level(1, 1, 12), soon = level(down[k], 1, 8), later = level(down[k], 1, 12);
			printf("hats %.2f, faders at %.2f: %.1f dB, %.1f in the knob's first 4 s, in the play %.1f after 6 s, %.1f after 12\n", click,
				down[k], dB(there, full), dB(first, full), dB(soon, full), dB(later, full));
			ASSERT_TRUE(dB(there, full) < want + 1.5 && dB(there, full) > want - under);
			ASSERT_NEAR(dB(first, there), 0.0, 2.5);	/* from the first seconds of the knob's on */
			/* they count a second late on the way down, all but closed ones some seconds */
			ASSERT_TRUE(dB(soon, full) < want + ((k < 3) ? 3.0 : 9.0) && dB(soon, full) > want - under);
			ASSERT_TRUE(dB(later, full) < want + 1.5 && dB(later, full) > want - under);
			ASSERT_NEAR(dB(level(1, 1, 5), full), 0.0, 1.5);	/* and it is back at once */
		}
	}
	/* it steps back for what is loud in the mix, and for the same with the faders half way */
	double steady[2] = { 0, 0 };
	for(int half = 0; half < 2; half++) {
		const double up = half ? 0.5 : 1;
		perfFx_drop();
		perfFx_set(PERFFX_DUB, 10);		/* so little of it that the tape does not level it */
		for(int k = 0; k < 9000; k++) {
			noise((int)(26000 * up));
			perfFx_mix((float)up, k % 345 == 0, 0);
			perfFx_process(a, b, N);
			for(int i = 0; (k > 6000) && (i < 2 * N); i++)
				steady[half] += ((double)a[i] - a0[i]) * ((double)a[i] - a0[i]);
		}
	}
	printf("in a loud mix that does not stop, faders at 0.50: %.1f dB\n", dB(steady[1], steady[0]));
	ASSERT_NEAR(dB(steady[1], steady[0]), 20 * log10(0.5 / 0.72), 1.0);
	/* a knob opened for one hit finds it there: the first is as loud as one after many */
	double first = 0, later = 0;
	fader = kickFader = 1;
	click = 0.45;
	for(int k = 0; k < 16; k++) {
		perfFx_drop();
		first += thrown();
		perfFx_set(PERFFX_DUB, 1);
		listen(6.0);
		later += thrown();
	}
	printf("the first throw against a later one: %.1f dB\n", dB(first, later));
	ASSERT_NEAR(dB(first, later), 0.0, 1.5);
	kick = 0.5;
	click = 0.15;
}

TEST(PF12_the_echo_goes_on_under_the_filter)
{
	/* the filter leaves less and less of what the echo hears: it is not to go with it, as with a fader; a kit that is soft by
	 * itself stays so; and one that begins there is as loud as most */
	kick = 0.2;
	for(int soft = 0; soft < 2; soft++) {
		click = soft ? 0.1 : 0.6;
		perfFx_drop();
		perfFx_set(PERFFX_DUB, 64);
		const double open = level(1, 1, 12), shut = level(1, 0.15, 20), again = level(1, 1, 12);
		printf("hats %.1f: with 0.15 of them left %+.1f dB, all of them again %+.1f\n", click, dB(shut, open), dB(again, open));
		ASSERT_TRUE(dB(shut, open) > (soft ? -6.0 : -4.0) && dB(shut, open) < 1.5);	/* 0.13 had as much of it */
		ASSERT_NEAR(dB(again, open), 0.0, 1.0);
	}
	/* also when the knob was turned up while the last of what played before rang out: that is no kit's loudness */
	click = 0.6;
	for(int rings = 0; rings < 2; rings++) {
		perfFx_drop();
		perfFx_set(PERFFX_DUB, 64);
		for(int k = 0; rings && (k < 700); k++) {
			noise(200);
			perfFx_process(a, b, N);
		}
		const double begun = level(1, 0.15, 12), full = level(1, 1, 12);
		printf("begun under the filter%s %+.1f dB\n", rings ? " after a tail" : "", dB(begun, full));
		ASSERT_TRUE(dB(begun, full) > -4.0 && dB(begun, full) < 1.5);
	}
	/* a soft hat was all there was until the filter closed, and the rest came in under it: as loud as what that leaves of it */
	perfFx_drop();
	perfFx_set(PERFFX_DUB, 64);
	click = 0.02;
	kick = 0;
	level(1, 1, 12);
	click = 0.6;
	kick = 0.05;
	const double came = level(1, 0.15, 12), full = level(1, 1, 12);
	printf("come in under the filter %+.1f dB\n", dB(came, full));
	ASSERT_TRUE(dB(came, full) > 20 * log10(0.15) && dB(came, full) < 1.5);
}

/** the echo in the second second after a hand has taken the faders down, the kick's too or not, or muted it all at once where
 * the hand began */
enum { PULLED, KICK_LEFT, MUTED };
static double after(double bars, int how)
{
	const double was[2] = { kick, click };
	const int n = (int)(bars * 2.0 * FS / N);
	perfFx_drop();
	perfFx_set(PERFFX_DUB, 64);
	now = 0;
	level(1, 1, 12);
	if(how == MUTED)
		kick = click = 0;
	for(int i = 0; i < n; i++) {
		const double up = 1.0 - (i + 1.0) / n;		/* a fader's volume is its place squared */
		if(how != MUTED)
			fader = up * up;
		if(how == PULLED)
			kickFader = fader;
		beat(now++);
		perfFx_process(a, b, N);
	}
	listen(2.0);
	kick = was[0];
	click = was[1];
	fader = kickFader = 1;
	return addMs;
}

TEST(PF13_what_rings_in_it_stays_when_the_faders_go_down)
{
	/* LICHOMAT v0.14: they are before the echo, as with a desk's send. Taken down in a beat, a bar or two they leave more of it
	 * than a mute where the hand began, for they fed it meanwhile; and nothing louder than it was */
	double more[3], loud[3];
	kick = 0.2;
	click = 0.6;
	for(int k = 0; k < 3; k++) {
		static const double bars[3] = { 0.25, 1, 2 };
		more[k] = dB(after(bars[k], PULLED), after(bars[k], MUTED));
		loud[k] = dB(after(bars[k], PULLED), after(0, MUTED));
		printf("down in %.2f bars: %+.1f dB against a mute where that began, %+.1f against one where it ends\n", bars[k], more[k], loud[k]);
	}
	for(int k = 0; k < 3; k++)
		ASSERT_TRUE(more[k] > 1.0 && loud[k] < 1.5);
	/* the kick left in: its own tick goes on in the echo, as loud whether the rest was taken down or muted */
	tick = 0.06;
	perfFx_drop();
	perfFx_set(PERFFX_DUB, 64);
	now = 0;
	level(1, 1, 12);
	fader = 0;
	listen(24.0);
	const double down = addMs;
	level(1, 1, 24);
	click = 0;
	listen(24.0);
	printf("the kick alone, the rest down against muted: %.1f dB, against the mix %.1f\n", dB(down, addMs), dB(addMs, dryMs));
	ASSERT_NEAR(dB(down, addMs), 0.0, 1.0);
	ASSERT_TRUE(dB(addMs, dryMs) > -25.0);
}

TEST(PF14_what_stands_still_in_the_mix_is_no_hit)
{
	/* LICHOMAT v0.14: the drive of some kits leaves a constant in it, up to a third of full scale, also with the faders down.
	 * Nobody hears it, but the echo stepped back for it as for a mix, and a kick, that never stop */
	double plays[2], rings[2];
	kick = 0.5;
	click = 0.4;
	for(int k = 0; k < 2; k++) {
		still = k ? 0.3 : 0;
		perfFx_drop();
		perfFx_set(PERFFX_DUB, 110);
		plays[k] = level(1, 1, 12);
		fader = kickFader = 0;
		listen(4.0);
		rings[k] = addMs;
	}
	still = 0;
	fader = kickFader = 1;
	printf("with a constant of 0.3: %.1f dB in the play, %.1f with the faders down\n", dB(plays[1], plays[0]), dB(rings[1], rings[0]));
	ASSERT_NEAR(dB(plays[1], plays[0]), 0.0, 1.0);
	ASSERT_NEAR(dB(rings[1], rings[0]), 0.0, 1.0);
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
			wrong += a[i] != a0[i];
	}
	ASSERT_EQ(wrong, 0);
}

TEST(PF10_a_cut_line_does_not_come_back)
{
	/* an echo at its loudest, cut, and the knob up again at once and a little later: in silence it is silence */
	for(int wait = 0; wait < 40; wait += 13) {
		perfFx_drop();
		perfFx_set(PERFFX_DUB, 127);
		for(int k = 0; k < 2000; k++) {
			noise(20000);
			perfFx_process(a, b, N);
		}
		perfFx_drop();
		noise(0);
		perfFx_process(a, b, N);
		for(int k = 0; k < wait; k++) {
			noise(0);
			perfFx_process(a, b, N);
		}
		perfFx_set(PERFFX_DUB, 100);
		for(int k = 0; k < 1000; k++) {
			noise(0);
			perfFx_process(a, b, N);
			ASSERT_TRUE(same());
		}
	}
}

/* ---- the guard ---- */

#define BIT(e) (1u << (e))
#define SECOND 690

static int base, cost[PERFFX_KNOBS];
static uint8_t was;
static int fading, at, went[64], cameAt[64], wentN, cameN, lates, firstOff[PERFFX_KNOBS];

/** all three on, the meter as it would be: base and what each effect that is still there costs, a block later */
static void begin(int b0_, int dub, int voi, int dirt)
{
	base = b0_;
	cost[PERFFX_DUB] = dub; cost[PERFFX_VOID] = voi; cost[PERFFX_DIRT] = dirt;
	perfFx_drop();
	load = 10;
	for(int k = 0; k < 40; k++) {
		noise(0);
		perfFx_process(a, b, N);
	}
	perfFx_set(PERFFX_DUB, 90);
	perfFx_set(PERFFX_VOID, 60);
	perfFx_set(PERFFX_DIRT, 70);
	was = perfFx_guarded();
	fading = at = wentN = cameN = lates = 0;
	memset(firstOff, 0, sizeof firstOff);
}

static void play(int blocks, int lateFrom)
{
	for(int k = 0; k < blocks; k++, at++) {
		int16_t in[2 * N], bus[2 * N] = { 0 };
		beat(at);
		if(perfFx_voidActive()) {
			perfFx_voidIn(in, bus, a, b, N, 0.f);
			wetNoise(0.1);
		}
		else if(!firstOff[PERFFX_VOID])
			firstOff[PERFFX_VOID] = at;
		perfFx_process(a, b, N);
		const uint8_t is = perfFx_guarded();
		for(int e = 0; e < PERFFX_KNOBS; e++) {
			if((is & BIT(e)) && !(was & BIT(e))) {
				if(wentN < 64) went[wentN] = e * 100000 + at;
				wentN++;
				fading = 10;
			}
			if(!(is & BIT(e)) && (was & BIT(e))) {
				if(cameN < 64) cameAt[cameN] = e * 100000 + at;
				cameN++;
			}
		}
		was = is;
		int sum = base;
		for(int e = 0; e < PERFFX_KNOBS; e++)
			if(!(is & BIT(e)) || fading)
				sum += cost[e];
		if(fading) fading--;
		load = (uint16_t)sum;
		if(lateFrom && sum >= lateFrom) {
			lateBlocks++;
			lates++;
		}
	}
}

TEST(GU1_it_leaves_alone_what_fits)
{
	/* a mean of 92 with single blocks far over it, and a late block now and then */
	begin(71, 5, 11, 5);
	for(int k = 0; k < 60; k++) {
		play(100, 0);
		load = 130;
		if(k % 3 == 0)
			lateBlocks++;
	}
	ASSERT_EQ(perfFx_guarded(), 0);
	ASSERT_EQ(wentN, 0);
}

TEST(GU2_two_late_blocks_take_the_void_first)
{
	begin(74, 5, 16, 5);
	play(SECOND, 0);				/* 100 %, but the mean of 16 is over 96: at once */
	ASSERT_TRUE(wentN >= 1 && went[0] / 100000 == PERFFX_VOID && went[0] % 100000 < 40);
	ASSERT_EQ(perfFx_guarded(), BIT(PERFFX_VOID));	/* 84 is enough */
	/* it was faded in 10 to 20 ms and then is not computed */
	const int gone = firstOff[PERFFX_VOID] - went[0] % 100000;
	printf("the void is out %d blocks after\n", gone);
	ASSERT_TRUE(gone >= 7 && gone <= 14);
	/* the late blocks alone, under a mean of 96 */
	begin(69, 5, 16, 5);
	play(SECOND, 0);
	ASSERT_EQ(perfFx_guarded(), 0);
	lateBlocks++;
	play(60, 0);
	ASSERT_EQ(perfFx_guarded(), 0);
	lateBlocks++;
	play(3, 0);
	ASSERT_EQ(perfFx_guarded(), BIT(PERFFX_VOID));
	/* v0.14: on two hits a sixteenth apart, 125 ms at 120 BPM: a tick on each of them, under a mean that says nothing */
	begin(69, 5, 16, 5);
	play(SECOND, 0);
	lateBlocks++;
	play(86, 0);
	ASSERT_EQ(perfFx_guarded(), 0);
	lateBlocks++;
	play(3, 0);
	ASSERT_EQ(perfFx_guarded(), BIT(PERFFX_VOID));
	/* and not for blocks that are late for a reason of their own */
	begin(34, 5, 16, 5);
	play(SECOND, 0);
	lateBlocks += 5;
	play(100, 0);
	ASSERT_EQ(perfFx_guarded(), 0);
}

TEST(GU3_one_after_another_until_it_fits)
{
	static const int order[] = { PERFFX_VOID, PERFFX_DIRT, PERFFX_DUB };
	begin(97, 5, 16, 5);				/* nothing helps: they all go */
	play(SECOND, 100);
	ASSERT_EQ(wentN, 3);
	for(int k = 0; k < 3; k++)
		ASSERT_EQ(went[k] / 100000, order[k]);
	printf("all three gone after %.0f ms, %d late blocks\n", (went[2] % 100000 - went[0] % 100000) * 1.45, lates);
	ASSERT_TRUE(went[2] % 100000 - went[0] % 100000 < 100);
	/* and nothing of them is left: the mix is itself */
	play(1, 100);
	ASSERT_TRUE(same());
	begin(87, 5, 16, 5);				/* without the void and the dirt it is 92 */
	play(SECOND, 0);
	ASSERT_EQ(perfFx_guarded(), BIT(PERFFX_VOID) | BIT(PERFFX_DIRT));
}

TEST(GU4_they_come_back_when_there_is_room)
{
	begin(84, 5, 16, 5);				/* 110: the void goes, then 94 stays */
	play(SECOND, 0);
	ASSERT_EQ(perfFx_guarded(), BIT(PERFFX_VOID));
	base = 64;					/* 74 + 16 is not under 88 */
	play(10 * SECOND, 0);
	ASSERT_EQ(perfFx_guarded(), BIT(PERFFX_VOID));
	base = 60;					/* 70 + 16 is */
	const int from = at;
	play(3 * SECOND, 0);
	ASSERT_EQ(perfFx_guarded(), 0);
	printf("the void is back after %.2f s\n", (cameAt[0] % 100000 - from) * 0.00145);
	ASSERT_TRUE(cameAt[0] % 100000 - from >= 2 * SECOND - 10);
	/* the last that went is the first that comes, each after two seconds of its own */
	begin(97, 5, 16, 5);
	play(SECOND, 0);
	base = 44;
	play(12 * SECOND, 0);
	ASSERT_EQ(cameN, 3);
	ASSERT_EQ(cameAt[0] / 100000, PERFFX_DUB);
	ASSERT_EQ(cameAt[1] / 100000, PERFFX_DIRT);
	ASSERT_EQ(cameAt[2] / 100000, PERFFX_VOID);
	for(int k = 1; k < 3; k++)
		ASSERT_TRUE(cameAt[k] % 100000 - cameAt[k - 1] % 100000 >= 2 * SECOND - 10);
}

TEST(GU5_it_does_not_flap)
{
	/* a groove that has room for three seconds and none for one, for two minutes */
	begin(64, 5, 16, 5);
	for(int k = 0; k < 30; k++) {
		base = 60;
		play(3 * SECOND, 0);
		base = 82;
		play(SECOND, 0);
	}
	printf("in 2 minutes %d times gone\n", wentN);
	ASSERT_TRUE(wentN >= 1 && wentN <= 6);
}

TEST(GU6_the_hand_brings_it_back)
{
	begin(84, 5, 16, 5);
	play(SECOND, 0);
	ASSERT_EQ(perfFx_guarded(), BIT(PERFFX_VOID));
	base = 64;
	perfFx_set(PERFFX_VOID, 30);			/* another place on the knob is not enough */
	play(SECOND, 0);
	ASSERT_EQ(perfFx_guarded(), BIT(PERFFX_VOID));
	perfFx_set(PERFFX_VOID, 0);
	play(2, 0);
	ASSERT_EQ(perfFx_guarded(), 0);
	perfFx_set(PERFFX_VOID, 30);
	play(2, 0);
	ASSERT_EQ(perfFx_voidActive(), 1);
	/* the drop does the same for all */
	begin(97, 5, 16, 5);
	play(SECOND, 0);
	ASSERT_EQ(perfFx_guarded(), 7);
	perfFx_drop();
	play(1, 0);
	ASSERT_EQ(perfFx_guarded(), 0);
}

TEST(GU7_no_click_when_one_goes_or_comes)
{
	/* a 50 Hz sine, one effect at a time, taken away and given back: no step much larger than with it on */
	for(int e = 0; e < PERFFX_KNOBS; e++) {
		if(e == PERFFX_VOID)
			continue;
		int before = 0, after = 0, last = 0;
		perfFx_drop();
		load = 10;
		perfFx_set((perfFx_knob_t)e, 110);
		for(int k = 0; k < 6000; k++) {
			load = (k >= 2000 && k < 2050) ? 99 : 40;
			sine(50.0);
			perfFx_process(a, b, N);
			if(k == 2060)
				ASSERT_EQ(perfFx_guarded(), BIT(e));
			if(k == 2080)
				ASSERT_TRUE(same());
			for(int i = 0; i < N; i++) {
				const int step = abs(a[2 * i] - last);
				last = a[2 * i];
				if(k < 1000)
					continue;
				if(k < 2000) before = step > before ? step : before;
				else after = step > after ? step : after;
			}
		}
		ASSERT_EQ(perfFx_guarded(), 0);
		printf("effect %d: the largest step %d, with the guard %d\n", e, before, after);
		ASSERT_TRUE(after < 1.5 * before + 60);
	}
}

TEST(GU8_a_tail_goes_too)
{
	/* it is there with the dub knob at 0: 0 there is not the hand that turns it off */
	int flips = 0, last = 0;
	perfFx_drop();
	load = 10;
	perfFx_set(PERFFX_DUB, 120);
	for(int k = 0; k < 2500; k++) {
		noise(9000);
		perfFx_process(a, b, N);
	}
	perfFx_set(PERFFX_DUB, 0);
	for(int k = 0; k < SECOND; k++) {
		load = 110;
		noise(9000);
		perfFx_process(a, b, N);
		flips += (perfFx_guarded() != 0) != last;
		last = perfFx_guarded() != 0;
		if(k > 40)
			ASSERT_TRUE(same());
	}
	ASSERT_EQ(flips, 2);
	/* and the next turn is a new one */
	load = 40;
	for(int k = 0; k < 40; k++) {
		noise(9000);
		perfFx_process(a, b, N);
	}
	ASSERT_EQ(perfFx_guarded(), 0);
	perfFx_set(PERFFX_DUB, 60);
	for(int k = 0; k < SECOND; k++) {
		noise(9000);
		perfFx_process(a, b, N);
	}
	ASSERT_TRUE(!same());
}

TEST(GU9_the_fade_ends_at_nothing)
{
	/* what the effect adds to a sine, at the block after its last: no step from what was left of it */
	static const uint8_t at[PERFFX_KNOBS] = { 110, 127, 127 };
	double turn = 0;
	for(int e = 0; e < PERFFX_KNOBS; e++) {
		int own = 0, end = -1, last = 0;
		perfFx_drop();
		load = 10;
		for(int k = 0; k < 900; k++) {
			noise(0);
			perfFx_process(a, b, N);
		}
		perfFx_set((perfFx_knob_t)e, at[e]);
		for(int k = 0; k < 3100 && end < 0; k++) {
			load = (k >= 3000) ? 110 : 40;
			sine(700.0);
			if(perfFx_voidActive()) {
				int16_t in[2 * N], bus[2 * N] = { 0 };
				float w[2][N];
				perfFx_voidIn(in, bus, a, b, N, 0.f);
				for(int i = 0; i < N; i++) {
					w[0][i] = w[1][i] = (float)(0.3 * sin(turn));
					turn += 2 * 3.14159265358979 * 400.0 / FS;
				}
				perfFx_voidReturn(w[0], w[1], N, 0.f);
				ringAt = (ringAt + N / 2) % MAX_ALLPASS_SIZE;
			}
			perfFx_process(a, b, N);
			const int first = abs(a[0] - a0[0] - last);
			for(int i = 0; i < N; i++) {
				const int q = a[2 * i] - a0[2 * i];
				if(k > 1500 && k < 3000 && abs(q - last) > own)
					own = abs(q - last);
				last = q;
			}
			if(perfFx_guarded() && same())
				end = first;
		}
		printf("effect %d: its own steps up to %d, the one at its end %d\n", e, own, end);
		ASSERT_TRUE(own > 100 && end >= 0 && end < own / 20);
	}
}

TEST(GU10_a_spike_is_not_its_cost)
{
	/* 20 ms far over the block while the void fades, then all is as before: it is back in seconds, not only when
	 * the hand turns it to 0 */
	begin(39, 5, 16, 5);
	play(SECOND, 0);
	base = 300;
	play(14, 100);
	base = 39;
	play(SECOND, 0);
	ASSERT_EQ(perfFx_guarded(), BIT(PERFFX_VOID));
	const int from = at;
	play(8 * SECOND, 0);
	ASSERT_EQ(perfFx_guarded(), 0);
	printf("the void is back after %.2f s\n", (cameAt[0] % 100000 - from + SECOND) * 0.00145);
}

/* LICHOMAT v0.14 */
TEST(GU11_the_beds_sounds_go_and_come_with_the_room)
{
	/* with the void at 0 they need the room by themselves: it goes for them, and comes back with them */
	perfFx_groove(50.f, 0, 1, 0., 0, 0);
	begin(84, 5, 16, 5);
	perfFx_set(PERFFX_VOID, 0);
	bed_set(BED_SOUND, 100);
	play(SECOND, 0);
	ASSERT_EQ(perfFx_guarded(), BIT(PERFFX_VOID));
	ASSERT_EQ(perfFx_voidActive(), 0);
	play(4 * SECOND, 0);
	ASSERT_EQ(perfFx_guarded(), BIT(PERFFX_VOID));		/* 94 and 16 is too much */
	base = 60;
	play(5 * SECOND, 0);
	ASSERT_EQ(perfFx_guarded(), 0);
	ASSERT_EQ(perfFx_voidActive(), 1);
	/* the hand that has both at 0 begins anew */
	base = 84;
	play(SECOND, 0);
	ASSERT_EQ(perfFx_guarded(), BIT(PERFFX_VOID));
	base = 60;
	bed_set(BED_SOUND, 0);
	play(2, 0);
	ASSERT_EQ(perfFx_guarded(), 0);
	ASSERT_EQ(perfFx_voidActive(), 0);
	bed_set(BED_SOUND, 60);
	play(2, 0);
	ASSERT_EQ(perfFx_voidActive(), 1);
}

/* LICHOMAT v0.15 */
TEST(GU12_a_bed_that_stays_goes_with_the_room)
{
	/* up for two bars and more, and another kit: it stays. The guard takes the room, and what comes back is a new one */
	perfFx_groove(50.f, 0, 1, 0., 0, 0);
	begin(39, 5, 16, 5);
	play(6 * SECOND, 0);
	ASSERT_TRUE(perfFx_voidActive() && perfFx_voidHold() < 0.5f);
	perfFx_groove(56.f, 0, 1, 1., 1, 0);
	play(SECOND, 0);
	printf("held %.3f over another kit\n", perfFx_voidHold());
	ASSERT_TRUE(perfFx_voidHold() > 0.95f);
	base = 84;
	play(SECOND, 0);
	ASSERT_EQ(perfFx_guarded(), BIT(PERFFX_VOID));
	ASSERT_TRUE(perfFx_voidHold() == 0.f);
	base = 39;
	play(9 * SECOND, 0);
	printf("held %.3f when it is back\n", perfFx_voidHold());
	ASSERT_EQ(perfFx_guarded(), 0);
	ASSERT_TRUE(perfFx_voidActive() && perfFx_voidHold() < 0.5f);
}

TEST_MAIN()
