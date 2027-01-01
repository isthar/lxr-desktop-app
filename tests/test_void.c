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
 * LICHOMAT v0.14: the bed (bed.c) in it. VO11 the colour is as loud at every place of its knob; VO12 the
 * movement: none at 0, then over phrases of 16 bars, never twice the same, and the floor stands; VO13 no more at the
 * top than the mix; VO14 the sounds alone: the groove is not in the room, their level is the knob's, as loud in each
 * colour; VO15 they stay when the groove goes and go when the sequencer stops; VO16 no knob clicks; VO17 nothing makes
 * it run away; VO18 it does not push the speaker to one side; VO19 they are tuned to the kick; VO20 without a
 * kick the bed opens over four bars, and gives half of it back at once and the rest over two; VO21 the reverb, the smear and the strings share four
 * rings, and none reads what another wrote; VO22 what is muted stays in the room, and a stop lets it go; VO23 the
 * gate: its loops, no louder and no softer on the whole, no edge that clicks, and the sounds are cut in the room;
 * VO24 a bed that is up stays over another kit or pattern; VO25 it is in the middle at the bottom and wide from
 * 1 kHz on, whatever its colour; VO26 the chord: it rings in the key of the kick, a kick with a tune does not move it,
 * and another kit's does; VO27 it is made of the groove alone, and bounded; VO28 a change of kit makes the room no
 * louder, one with a reverb of its own neither, and one with voi at 0 is no matter later; VO29 a kick on every second bar is no break, a hand that takes it
 * away is one at once; VO30 an intro without a kick opens too, and a break of minutes stays open; VO31 the first step of
 * the sounds leaves the kit's own reverb as it is; VO32 another size and tone of the room do not click in it; VO34 a clock
 * that slows down ends no break, and what a hand has muted is no gap of the pattern's; VO35 the phrases count from the
 * sequencer's start, also from one that the closed room has not seen; VO36 the chord comes out with the sounds' knob in
 * its first half only; VO37 the first phrase from power-on moves as any other does.
 *
 * LICHOMAT v0.15: VO38 voi turns a bed that stays as it turns any other; VO39 the sounds and the key stay without the room
 * too; VO40 the sounds are as loud past a room that stays as in one that is open; VO41 an empty room is not kept;
 * VO42 the sounds are as loud wherever in a beat they begin; VO43 and they come in over a bed that stays;
 * VO44 the movement and the bright end together are no riser; VO45 a hand on voi while the
 * change comes leaves the bed as loud as it was; VO46 one made of an intro's hats is made anew when the groove comes in;
 * VO47 nothing of what plays gets into a room that stays; VO48 the sounds past it are on no side.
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
#include "Soundengine/DSPAudio/FX/bed.h"
#include "Soundengine/DSPAudio/FX/djfilter.h"
#include "Soundengine/DSPAudio/FX/perfFx.h"
#include "Soundengine/DSPAudio/FX/VerbTools/VerbKernels.h"	/* MAX_ALLPASS_SIZE */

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
static int running;			/* the sequencer */
static int kickOff;			/* voice 1 is muted, or its fader is down */
static double note;			/* and its pitch */
static uint8_t kitNr;			/* the kit that is loaded */
static uint16_t patternNr;		/* the pattern that plays, and 256 times the project */
static float held[BLOCKS];		/* how far the room was held */
static enum { LEFT, MIDDLE, SIDE } watch;	/* of the main output */
static int poison;			/* noise into the shared rings after each block: 1 where nobody has anything, 2 where the strings are too */

typedef struct { int at; enum { VOID, CUT, DJ, MIX, FREEZE, LEVEL, COL, MOV, SND, GAT, RUN, STAMP, KIT, KOFF, NOTE, SIZE, TONE, PATTERN, STAB } what; int v; } Move;
enum { TAIL, BEAT, KICK, RUMBLE, BUS, BED, HUM, WILD, CHORDS };

/** Of each ring the reverb reads back 379 samples, a string 736 from its own place and the smear 557 from its */
static void spoil(void)
{
	static uint32_t r = 5;
	for (uint32_t i = 0; i < 4; i++) {
		uint32_t w;
		__fp16 *const ring = atmo_spare(i, &w);
		for (uint32_t k = 0; k < MAX_ALLPASS_SIZE - 379; k++) {
			const int string = k >= 1024 - 740 && k < 1024, smear = k >= 1620 - 557 && k < 1620;
			r = r * 1664525u + 1013904223u;
			if (!smear && (!string || poison > 1))
				ring[(w + k) % MAX_ALLPASS_SIZE] = (__fp16)((float)(int32_t)r / 2147483648.f);
		}
	}
}

/** the main output's left side, or what watch says, over BLOCKS blocks. TAIL: 1.2 s of 300 Hz into the kit's reverb, then nothing
 * at all but its tail; BEAT: a kick, a hat and a stab; KICK: the kick on a noise that goes on; BED: and on a low
 * note that hums on, HUM: without the kick; RUMBLE: the kick is in
 * the kit's reverb, and a hat off the beat on the output; BUS: a stab in the bus and nothing beside it; WILD: 3.6 s
 * of anything at full scale, then the BEAT; CHORDS: a soft kick and stabs that are all middle */
static void playHere(int16_t *to, int sound, int kitLevel, const Move *m, int moves)
{
	int16_t o1[2 * N], o2[2 * N], direct[2 * N], bus[2 * N];
	double mix = 1, stamp = 1;		/* the mix, and the kick in KICK */
	double stab = 300;			/* Hz, in BEAT */
	uint32_t rnd = 1;
	memset(activeParameters, 0, sizeof activeParameters);
	atmo_init();
	atmo_setVoid(0);
	atmo_setSounds(0);
	perfFx_drop();
	running = 1;
	kickOff = 0;
	note = 50;
	bed_set(BED_COLOUR, BED_COLOUR_HOME);
	bed_set(BED_MOVE, 0);
	bed_set(BED_GATE, 0);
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
					atmo_setSounds(0);
				}
				if (m[e].what == DJ)
					atmo_setParam(PAR_DJ_FILTER, (float)m[e].v / 127.f);
				if (m[e].what == MIX)
					mix = m[e].v;
				if (m[e].what == COL)
					bed_set(BED_COLOUR, (uint8_t)m[e].v);
				if (m[e].what == MOV)
					bed_set(BED_MOVE, (uint8_t)m[e].v);
				if (m[e].what == SND)
					atmo_setSounds((uint8_t)m[e].v);
				if (m[e].what == GAT)
					bed_set(BED_GATE, (uint8_t)m[e].v);
				if (m[e].what == STAMP)
					stamp = m[e].v;
				if (m[e].what == RUN)
					running = m[e].v;
				if (m[e].what == KIT)
					kitNr = (uint8_t)m[e].v;
				if (m[e].what == PATTERN)
					patternNr = (uint16_t)m[e].v;
				if (m[e].what == KOFF)
					kickOff = m[e].v;
				if (m[e].what == NOTE)
					note = m[e].v;
				if (m[e].what == STAB)
					stab = m[e].v;
				if (m[e].what == SIZE)
					atmo_setParam(PAR_REV_SIZE, (float)m[e].v / 127.f);
				if (m[e].what == TONE)
					atmo_setParam(PAR_REV_TONE, (float)m[e].v / 127.f);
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
					y = 0.3 * exp(-12 * off) * sin(2 * PI * stab * n / FS);
				}
			} else if (sound == RUMBLE) {
				y = 0.4 * exp(-9 * t) * sin(2 * PI * 50 * t);
				if (off >= 0)
					x = 0.12 * exp(-60 * off) * ((rnd >> 16) / 32768.0 - 1);
			} else if (sound == BUS)
				y = 0.3 * exp(-12 * t) * sin(2 * PI * 300 * n / FS);
			else if (sound == KICK)
				x = stamp * 0.6 * exp(-9 * t) * sin(2 * PI * 50 * t) + 0.05 * ((rnd >> 16) / 32768.0 - 1);
			else if (sound == BED || sound == HUM)
				x = ((sound == BED) ? 0.5 * exp(-9 * t) * sin(2 * PI * 50 * t) : 0) + 0.3 * sin(2 * PI * 62 * n / FS)
						+ 0.05 * ((rnd >> 16) / 32768.0 - 1);
			else if (sound == CHORDS) {
				static const double hz[4] = { 330, 440, 523, 880 };
				x = stamp * 0.12 * exp(-9 * t) * sin(2 * PI * 50 * t);
				for (int q = 0; q < 4 && off >= 0; q++)
					x += 0.15 * exp(-5 * off) * sin(2 * PI * hz[q] * n / FS);
			} else if (k >= 0 && k < 800)
				y = 0.3 * sin(2 * PI * 300 * n / FS);
			direct[2 * i] = direct[2 * i + 1] = (int16_t)(k < 0 ? 0 : 32767 * mix * x);
			bus[2 * i] = bus[2 * i + 1] = (int16_t)(k < 0 ? 0 : 32767 * mix * y);
		}
		memset(o1, 0, sizeof o1);
		memcpy(o2, direct, sizeof o2);
		{	/* a beat is half a second: 384 of the sequencer's ticks; voice 1 is the kick where there is one */
			const double beat = (k + 9000.0) * N / 22070.0;
			const int kick = sound != TAIL && sound != BUS && sound != HUM && mix > 0 && stamp > 0 && k >= 0;
			const uint8_t struck = kick && floor(beat) != floor(beat - N / 22070.0);
			perfFx_groove((float)note, kickOff ? PERFFX_KICK_OFF : struck, (uint8_t)running, 384 * beat, kitNr, patternNr);
		}
		if (atmo_active()) {
			atmo_process(bus, o1, o2, N);
			lastActive = k;
			if (k >= 0)
				held[k] = perfFx_voidHold();
			if (poison && k >= 20)		/* they are cleared before that */
				spoil();
		}
		for (int i = 0; i < 2 * N; i++)
			o2[i] = (int16_t)__SSAT((int32_t)o2[i] + bus[i], 16);
		djFilter_process(o1, o2, N);
		perfFx_process(o1, o2, N);
		for (int i = 0; (k >= 0) && (i < N); i++) {
			to[k * N + i] = (watch == LEFT) ? o2[2 * i] : (int16_t)((o2[2 * i] + ((watch == SIDE) ? -1 : 1) * o2[2 * i + 1]) / 2);
			wrongSide += o1[2 * i] != 0;
		}
	}
}

/** the same in a process of its own, so that each run has the same chance as any other: they compare bit for bit */
static void play(int16_t *to, int sound, int kitLevel, const Move *m, int moves)
{
	static struct { int16_t x[BLOCKS * N]; long wrongSide; int lastActive; float held[BLOCKS]; } *s;
	int status = -1;
	if (!s) {
		s = mmap(NULL, sizeof *s, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANON, -1, 0);
		if (s == MAP_FAILED)
			abort();
	}
	fflush(stdout);
	const pid_t child = fork();
	if (child == 0) {
		playHere(s->x, sound, kitLevel, m, moves);
		s->wrongSide = wrongSide;
		s->lastActive = lastActive;
		memcpy(s->held, held, sizeof held);
		_exit(0);
	}
	if (child < 0 || waitpid(child, &status, 0) != child || status != 0) {
		printf("a run ended with status %d\n", status);
		exit(1);
	}
	memcpy(to, s->x, sizeof s->x);
	wrongSide = s->wrongSide;
	lastActive = s->lastActive;
	memcpy(held, s->held, sizeof held);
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

/** the same with the ear's own loss of the low end, for sounds that are nothing but that */
static double against(int from, int to)
{
	double e[2] = { 0 };
	for (int c = 0; c < 2; c++) {
		double h = 0;
		for (int i = from * N; i < to * N; i++) {
			const double x = c ? plain[i] : out[i] - plain[i];
			h += 0.082 * (x - h);			/* 600 Hz */
			e[c] += (x - h) * (x - h);
		}
	}
	return 10 * log10((e[0] + 1e-3) / e[1]);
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
	{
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
	for (unsigned k = 0; k < sizeof v; k++) {
		PLAY(out, BEAT, 0, { 10, VOID, v[k] }, { 700, MIX, 0 }, { 3105, MIX, 1 });
		const int first = added(3105, 3450), then = added(3450, 4830);
		printf("%2d: the first beat adds %d, the next ones %d\n", v[k], first, then);
		ASSERT_TRUE(first < 1.4 * then + 5);
	}
	/* and the first step of the knob in the middle of the beat: a trace */
	PLAY(plain, BEAT, 0, { 0, MIX, 1 });
	for (int at = 1380; at < 1725; at += 69) {
		PLAY(out, BEAT, 0, { at, VOID, 1 });
		printf("its first step at %d adds %d\n", at, added(at, at + 700));
		ASSERT_TRUE(added(at, at + 700) < 800);
	}
}

TEST(VO4_a_cut_is_no_click)
{
	static const uint8_t v[] = { 20, 60, 100, 127 };
	PLAY(plain, BEAT, 0, { 0, MIX, 1 });
	for (unsigned k = 0; k < sizeof v; k++) {
		PLAY(out, BEAT, 0, { 10, VOID, v[k] }, { 3050, CUT, 0 });	/* between the hat and the kick */
		printf("%3d: step %d at the cut, %d before\n", v[k], steepest(out, 3050, 3052), steepest(out, 3020, 3050));
		ASSERT_TRUE(steepest(out, 3050, 3052) < steepest(out, 3020, 3050) + 50);
		ASSERT_TRUE(memcmp(&out[3051 * N], &plain[3051 * N], 1000 * N * sizeof *out) == 0);
	}
}

TEST(VO5_its_level_is_the_knobs)
{
	/* steady state: from a trace it is there after its first steps, then 0.2 dB a step, to a space that is still behind the
	 * mix */
	static const uint8_t v[] = { 64, 1, 8, 16, 32, 48, 80, 96, 112, 127 };
	double home = 0;
	PLAY(plain, BEAT, 0, { 0, MIX, 1 });
	for (unsigned k = 0; k < sizeof v; k++) {
		double space, mix;
		PLAY(out, BEAT, 0, { 10, VOID, v[k] });
		ear(3 * SECOND, BLOCKS, &space, &mix);
		const double is = dB(space) - dB(mix);
		printf("void %3d: %.1f dB against the mix without its bass\n", v[k], is);
		if (k == 0)
			home = is;
		const double at = v[k] / 127., law = 3 * (at - 64 / 127.) + log(fmin(8 * at, 1));
		ASSERT_TRUE(fabs(is - home - 8.686 * law) < 2.5);
		ASSERT_TRUE(is < 0);
	}
}

TEST(VO6_with_the_transport_stopped_it_only_fades)
{
	static const uint8_t v[] = { 20, 64, 127 };
	PLAY(plain, BEAT, 0, { 2070, MIX, 0 });
	for (unsigned k = 0; k < sizeof v; k++) {
		double most = 0, after = 0;
		PLAY(out, BEAT, 0, { 10, VOID, v[k] }, { 2070, MIX, 0 }, { 2070, RUN, 0 });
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
		printf("%3d: playing up to %.0f, stopped up to %.0f, 4.1 s later %d\n", v[k], most, after, end);
		ASSERT_TRUE(after < most);
		ASSERT_TRUE(end < 0.1 * most + 2);
	}
}

TEST(VO7_at_0_it_rings_out_and_the_reverb_rests)
{
	{
		/* v0.14: closed, nothing new goes in, and what is in it goes in its own time, 2.4 s at most */
		enum { GONE = 2000 + 24 * SECOND / 10 };
		PLAY(plain, BEAT, 0, { 0, MIX, 1 });
		PLAY(out, BEAT, 0, { 10, VOID, 127 }, { 2000, VOID, 0 });
		printf("the reverb rests %d blocks after\n", lastActive - 2000);
		ASSERT_TRUE(lastActive > 2000 + SECOND && lastActive < GONE);
		ASSERT_TRUE(memcmp(&out[GONE * N], &plain[GONE * N], (BLOCKS - GONE) * N * sizeof *out) == 0);
		ASSERT_TRUE(steepest(out, 2000, 2345) < steepest(out, 1310, 2000) + 50);
		const int soon = added(2100, 2400), later = added(2700, 3000), last = added(3200, 3500);
		printf("then up to %d, %d, %d\n", soon, later, last);
		ASSERT_TRUE(soon > 4 * later && later > 4 * last && later > 0);
		/* and up again: a room of its own, without what was in it */
		PLAY(plain, BEAT, 0, { 2300, MIX, 0 });
		PLAY(out, BEAT, 0, { 10, VOID, 127 }, { 2000, VOID, 0 }, { 2300, MIX, 0 }, { GONE + 50, VOID, 127 });
		ASSERT_TRUE(memcmp(&out[(GONE + 50) * N], &plain[(GONE + 50) * N], (BLOCKS - GONE - 50) * N * sizeof *out) == 0);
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
	ASSERT_TRUE(kick > 4 && bed > 2);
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
		ASSERT_TRUE(is - was > -1.6 && is - was < 1.5);
	}
	PLAY(plain, RUMBLE, 80, { 0, DJ, 110 });
	const double thin = bottom(plain, 2 * SECOND, BLOCKS);
	PLAY(out, RUMBLE, 80, { 0, DJ, 110 }, { 10, VOID, 127 });
	printf("the bass filtered out: %.1f dB, with the void at 127 %.1f\n", thin - was, bottom(out, 2 * SECOND, BLOCKS) - was);
	ASSERT_TRUE(bottom(out, 2 * SECOND, BLOCKS) < was - 12);
}

TEST(VO10_it_hears_the_bus_too)
{
	/* a kit that plays through its FX bus, with its reverb up: the room grows with the knob, until it is held back, and
	 * never falls far under what the kit has by itself; at the end it is not far from as loud as with the kit's reverb
	 * off. The stab is one note of 300 Hz, the worst there is for it: with the kit's reverb up the low cut takes 4 dB
	 * there, and the void is narrow, so what the room has at the sides goes too */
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
			ASSERT_TRUE(e > 0.9 * w && e > 0.75 * last);
			ASSERT_TRUE(v[k] != 96 || e > 1.04 * w);
			last = e;
		}
		if (level == 0)
			alone = last;
		ASSERT_TRUE(fabs(dB(last) - dB(alone)) < 6);
	}
}

/* ---- LICHOMAT v0.14: the bed ---- */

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

/** the strongest partial of what is added in the 186 ms from block at on, 95 Hz to 1.5 kHz, and its level, dB */
static double partial(int at, double *level)
{
	static double x[NF], p[NF];
	for (int i = 0; i < NF; i++) {
		x[i] = 0;
		for (int k = 0; k < 4; k++)
			x[i] += out[at * N + 4 * i + k] - plain[at * N + 4 * i + k];
	}
	spectrum(x, p);
	int top = 18;
	for (int i = 18; i < 280; i++)
		if (p[i] > p[top])
			top = i;
	const double l = log(p[top - 1] + 1), m = log(p[top] + 1), r = log(p[top + 1] + 1), d = l - 2 * m + r;
	*level = 10 * log10(p[top] + 1);
	return (top + ((d < 0) ? 0.5 * (l - r) / d : 0)) * FS / 4 / NF;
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

/** the level of what is added in windows of n blocks, dB; returns how many */
static int swell(int from, int to, int n, double *l)
{
	int k = 0;
	for (int b = from; b + n <= to; b += n, k++) {
		double e = 0;
		for (int i = b * N; i < (b + n) * N; i++)
			e += pow(out[i] - plain[i], 2);
		l[k] = 10 * log10(e / (n * N) + 1e-3);
	}
	return k;
}

/** the level of what is added over 700 Hz, dB */
static double high(int from, int to)
{
	double a = 0, b = 0, e = 0;
	for (int i = from * N; i < to * N; i++) {
		const double x = out[i] - plain[i];
		a += 0.095 * (x - a);
		b += 0.095 * (x - a - b);
		e += (x - a - b) * (x - a - b);
	}
	return 10 * log10(e / ((to - from) * N) + 1e-3);
}

TEST(VO11_the_colour_opens_the_room)
{
	/* a stab, a kick and a hat: from left to right there is ever more of the top, and never a jump; the right half is
	 * not much louder than the middle, for there the floor gives way */
	double was = -99, home = 0;
	PLAY(plain, BEAT, 0, { 0, MIX, 1 });
	for (int c = 0, k = 0; k < 9; k++, c = k < 8 ? 16 * k : 127) {
		double space, mix;
		PLAY(out, BEAT, 0, { 0, COL, c }, { 10, VOID, 64 });
		loudness(3 * SECOND, BLOCKS, &space, &mix);
		const double is = dB(space) - dB(mix), top = high(3 * SECOND, BLOCKS);
		printf("colour %3d: %.1f dB against the mix, its top %.1f dB\n", c, is, top);
		ASSERT_TRUE(k == 0 || (top > was - 1 && top < was + 3.5));
		if (c == 64)
			home = is;
		ASSERT_TRUE(c <= 64 || fabs(is - home) < 3);
		was = top;
	}
}

TEST(VO33_the_bright_is_not_held_back)
{
	/* what gives a room that is nearly all middle is held under a part of the mix. It was measured with the floor at 1,
	 * which the colour's bright end takes 4 dB down: to the right the bed went away, and without a kick it did not open */
	static const uint8_t with[] = { BEAT, KICK, HUM, CHORDS };
	for (int s = 0; s < 4; s++) {
		double is[3];
		PLAY(plain, with[s], 0, { 0, MIX, 1 });
		for (int c = 0; c < 3; c++) {
			double space, mix;
			PLAY(out, with[s], 0, { 0, COL, c == 2 ? 127 : 64 + 32 * c }, { 10, VOID, 64 });
			loudness(3 * SECOND, BLOCKS, &space, &mix);
			is[c] = dB(space) - dB(mix);
		}
		printf("sound %d: %.1f dB against the mix in the middle, %.1f, %.1f at the bright end\n", with[s], is[0], is[1], is[2]);
		ASSERT_TRUE(is[1] > is[0] - 1 && is[2] > is[0] - 1);
	}
	/* a bar and a half without the kick */
	double space[2], mix;
	PLAY(plain, CHORDS, 0, { 2070, STAMP, 0 });
	PLAY(out, CHORDS, 0, { 0, COL, 110 }, { 10, VOID, 64 }, { 2070, STAMP, 0 });
	loudness(2070 - 690, 2070, &space[0], &mix);
	loudness(BLOCKS - 690, BLOCKS, &space[1], &mix);
	printf("without a kick it is up by %.1f dB\n", dB(space[1]) - dB(space[0]));
	ASSERT_TRUE(dB(space[1]) - dB(space[0]) > 1.5);
}

TEST(VO12_the_movement)
{
	/* the look of the room itself, eight times a bar over 192 bars with a kick in each. It lets go over six bars from a
	 * phrase's line on, and from one bar to the next it is no step */
	static double top[193];
	for (int m = 0; m <= 127; m += (m < 120) ? 40 : 7) {
		double lo = 99, hi = -99, peak = 0, last = -1;
		int same = 0;
		bed_set(BED_COLOUR, BED_COLOUR_HOME);
		bed_set(BED_MOVE, (uint8_t)m);
		for (int i = 0; i < 200; i++)		/* the knobs are where they are to be */
			bed_look(0.01f, 0, 0, 0, 1);
		for (int i = 0; i <= 8 * 192; i++) {
			const bed_way_t *const w = bed_look(0.125f, 0, 0, (float)i / 8, 1);
			const double t = dB(w->top);
			ASSERT_TRUE(fabs(dB(w->floor) + 0.5) < 0.1);
			if (i % 8 == 0)
				top[i / 8] = t;
			lo = fmin(lo, t);
			hi = fmax(hi, t);
			if (i > 8 * 16 && i % 128 == 112) {	/* the fourteenth bar of a phrase is near its top */
				peak += t / 11;
				same += fabs(t - last) < 0.2;
				last = t;
			}
		}
		double trough = 0;
		for (int p = 1; p < 12; p++)
			trough += top[16 * p + 6] / 11;		/* and six bars after the line it is down */
		double step = 0;
		for (int b = 17; b < 193; b++)
			step = fmax(step, fabs(top[b] - top[b - 1]));
		printf("movement %3d: the top moves by %.1f dB, %.1f from a phrase's seventh bar to its fifteenth, %.1f at most from bar to bar\n", m,
			hi - lo, peak - trough, step);
		if (m == 0)
			ASSERT_TRUE(hi - lo < 0.1);
		else {
			ASSERT_TRUE(peak - trough > 10 * m / 127.);
			ASSERT_TRUE(hi - lo > 18 * m / 127. && hi - lo < 24);
			ASSERT_TRUE(step < 6);
			ASSERT_TRUE(same < 4);
		}
	}
	bed_set(BED_MOVE, 0);
	/* six bars without a kick: most of it is open in the first, and all of it after four; the kick is back and presses half
	 * of that down at once, and two bars later it is as before. (The chord's lines come up by as much again) */
	double shut = 0, one = 0, open = 0;
	for (int i = 0; i < 8 * 48; i++) {
		const double bar = i / 8., without = (bar > 20 && bar < 26) ? bar - 20 : 0;
		const bed_way_t *const w = bed_look(0.125f, (float)without, 0, (float)bar, 1);
		const double t = dB(w->top);
		if (bar == 20)
			shut = t;
		if (bar == 21.25)
			one = t;
		if (bar == 25.5) {
			open = t;
			ASSERT_TRUE(w->open == 1);
		}
		if (bar == 26)
			ASSERT_TRUE(w->open <= 0.5 && t < shut + 0.6 * (open - shut));
		ASSERT_TRUE(bar < 28.2 || fabs(t - shut) < 0.1);
	}
	printf("without a kick the top is up by %.1f dB after a bar and %.1f after five\n", one - shut, open - shut);
	ASSERT_TRUE(open - shut > 2 && open - shut < 3 && one - shut > 0.6 * (open - shut));
	/* and it moves: a break of five bars ends in the middle of a phrase, and another begins there; one bar without a kick,
	 * a fill, twelve bars later does not begin one: that phrase goes on to its own line, where it closes; START again at
	 * bar 45. The top never jumps up */
	bed_set(BED_MOVE, 127);
	double rise = 0, up = 0, down = 0, last = 99;
	for (int round = 0; round < 12; round++) {
		double at[45];
		for (int i = 0; i < 8 * 45; i++) {
			const double bar = i / 8., without = (bar > 18 && bar < 23) ? bar - 18 : (bar > 34 && bar < 35) ? bar - 34 : 0;
			const double t = dB(bed_look(0.125f, (float)without, without > 0, (float)bar, 1)->top);
			rise = fmax(rise, t - last);
			last = (bar > 34 && bar < 35.5) ? 99 : t;	/* the fill opens it a little */
			if (i % 8 == 0)
				at[i / 8] = t;
		}
		up += (at[38] - at[25]) / 12;
		down += (at[38] - at[44]) / 12;
	}
	printf("it moves up by %.1f dB in an eighth of a bar at most; from a break's end it opens by %.1f dB, and over the line %.1f down\n", rise, up, down);
	ASSERT_TRUE(rise < 1.5);
	ASSERT_TRUE(up > 5 && down > 5);
	/* the kick goes on the line, where the movement lets go: what opens without it is not taken back by that */
	double least[2];
	for (int m = 0; m < 2; m++) {
		bed_set(BED_MOVE, m ? 127 : 0);
		least[m] = 99;
		for (int i = 0; i < 8 * 72; i++) {
			const double bar = i / 8., without = (bar > 64) ? bar - 64 : 0;
			const double t = dB(bed_look(0.125f, (float)without, without > 0, (float)bar, 1)->top);
			if (bar > 66)
				least[m] = fmin(least[m], t);
		}
	}
	printf("the kick goes on the line: from two bars on the top is no lower than %.1f dB, and with all of the movement %.1f\n", least[0], least[1]);
	ASSERT_TRUE(least[1] > least[0] - 1);
	bed_set(BED_MOVE, 0);
}

TEST(VO13_no_more_at_the_top_than_the_mix)
{
	/* where the ear hurts first, 1.5 to 5 kHz: no third of an octave of it is 3 dB over all the mix has there */
	static double p[NF / 2 + 1];
	static const uint8_t with[] = { BEAT, KICK, BED };
	for (unsigned s = 0; s < sizeof with; s++) {
		PLAY(plain, with[s], 0, { 0, MIX, 1 });
		for (int v = 64; v <= 127; v += 63) {
			double most = -99;
			PLAY(out, with[s], 0, { 10, VOID, v });
			meanSpectrum(1, 2 * SECOND, BLOCKS, p);
			const double mix = band(p, 1500, 5000);
			meanSpectrum(0, 2 * SECOND, BLOCKS, p);
			for (double f = 1500; f * 1.26 < 5100; f *= 1.03)
				most = fmax(most, 10 * log10(band(p, f, f * 1.26) / mix));
			printf("%d, sound %d: at most %.1f dB\n", v, with[s], most);
			ASSERT_TRUE(most < 3);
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

TEST(VO14_the_sounds_alone)
{
	static const uint8_t v[] = { 1, 32, 64, 96, 127 };
	double all = 0, each[5];
	/* the groove itself is not in the room: with the sounds just on, next to nothing is there */
	PLAY(plain, BEAT, 0, { 0, MIX, 1 });
	PLAY(out, BEAT, 0, { 10, VOID, 64 });
	const double room = against(2 * SECOND, BLOCKS);
	PLAY(out, BEAT, 0, { 10, SND, 1 });
	const double trace = against(2 * SECOND, BLOCKS);
	printf("the groove in the room at 64: %.1f dB, the sounds at 1: %.1f dB\n", room, trace);
	ASSERT_TRUE(trace < room - 25);
	for (int k = 0; k < 5; k++) {
		double last = -99;
		printf("colour %3d:", (k * 127 + 2) / 4);
		for (unsigned i = 0; i < sizeof v; i++) {
			PLAY(out, BEAT, 0, { 0, COL, (k * 127 + 2) / 4 }, { 10, SND, v[i] });
			const double is = against(2 * SECOND, BLOCKS);
			printf(" %.1f", is);
			ASSERT_TRUE(is > last + 2);
			ASSERT_TRUE(is < -1);			/* behind the groove, all of them at once and with the knob at its end */
			last = is;
		}
		printf(" dB against the mix without its bass\n");
		each[k] = last;
		all += last / 5;
	}
	for (int k = 0; k < 5; k++)
		ASSERT_TRUE(fabs(each[k] - all) < 5);
}

TEST(VO15_they_stay_with_the_sequencer)
{
	static double l[64];
	for (int k = 0; k < 5; k++) {
		const int colour = (k * 127 + 2) / 4;
		/* the groove is muted: they play on */
		PLAY(plain, BEAT, 0, { 2070, MIX, 0 });
		PLAY(out, BEAT, 0, { 0, COL, colour }, { 10, SND, 100 }, { 2070, MIX, 0 });
		int n = swell(SECOND, 2070, 1380, l);
		const double was = l[0];
		n = swell(2 * SECOND + 2070, BLOCKS, 1380, l);
		printf("colour %3d: with the groove %.1f dB, 2 s after it went %.1f", colour, was, l[n - 1]);
		ASSERT_TRUE(l[n - 1] > was - 9 && l[n - 1] < was + 6);
		/* the sequencer stops: they go */
		PLAY(out, BEAT, 0, { 0, COL, colour }, { 10, SND, 100 }, { 2070, MIX, 0 }, { 2070, RUN, 0 });
		n = swell(4 * SECOND + 2070, BLOCKS, 138, l);
		printf(", 4 s after a stop %.1f\n", l[0]);
		ASSERT_TRUE(l[0] < was - 15);
		ASSERT_TRUE(steepest(out, 2071, 2400) < steepest(out, 1380, 2069) + 50);
	}
}

TEST(VO16_no_knob_clicks)
{
	/* each knob jumps from end to end in a steady noise */
	static const struct { int what, a, b; } j[] = { { COL, 64, 0 }, { COL, 0, 127 }, { COL, 127, 0 }, { MOV, 0, 127 }, { SND, 0, 127 },
		{ SND, 127, 0 }, { GAT, 0, 127 }, { GAT, 127, 0 }, { GAT, 51, 102 } };
	PLAY(plain, KICK, 0, { 0, MIX, 1 });
	for (unsigned k = 0; k < sizeof j / sizeof *j; k++) {
		PLAY(out, KICK, 0, { 0, SND, 90 }, { 0, j[k].what, j[k].a }, { 10, VOID, 90 }, { 2690, j[k].what, j[k].b });
		const int own = jump(2690 - SECOND, 2690), next = jump(2690 + SECOND, 2690 + 3 * SECOND), step = jump(2690, 2690 + 60);
		printf("knob %d from %d to %d: steps %d before, %d then, %d after\n", j[k].what, j[k].a, j[k].b, own, step, next);
		ASSERT_TRUE(step < 1.3 * (own > next ? own : next) + 20);
	}
}

TEST(VO17_nothing_makes_it_run_away)
{
	/* 3.6 s of full scale noise, squares, clicks and a voltage that stands, while every knob jumps; then the beat
	 * again, and it is as it would be without all that */
	static Move m[200];
	uint32_t r = 7;
	{
		double was, is, mix;
		PLAY(plain, BEAT, 0, { 0, MIX, 1 });
		PLAY(out, BEAT, 0, { 10, VOID, 127 });
		ear(3500, BLOCKS, &was, &mix);
		for (int i = 0; i < 195; i++) {
			r = r * 1664525u + 1013904223u;
			const int v = (int)(r >> 25), what = (int)(r >> 13 & 7);
			static const int knob[8] = { VOID, COL, MOV, SND, GAT, SND, FREEZE, LEVEL };
			m[i] = (Move){ 20 + 12 * i, knob[what], v };
		}
		m[195] = (Move){ 2450, FREEZE, 0 };
		m[196] = (Move){ 2450, LEVEL, 0 };
		m[197] = (Move){ 2450, VOID, 0 };
		m[198] = (Move){ 2900, VOID, 127 };
		m[199] = (Move){ 2450, SND, 0 };
		m[192] = (Move){ 2450, COL, 64 };
		m[193] = (Move){ 2450, MOV, 0 };
		m[194] = (Move){ 2450, GAT, 0 };
		play(plain, WILD, 0, (const Move[]){ { 0, MIX, 1 } }, 1);
		play(out, WILD, 0, m, 200);
		ear(3500, BLOCKS, &is, &mix);
		printf("after it %.1f dB louder than without\n", dB(is) - dB(was));
		ASSERT_TRUE(dB(is) - dB(was) < 3 && dB(is) - dB(was) > -6);
	}
	/* and it stands with its knob up under what goes on for ever, frozen and full: bounded, and it dies away */
	{
		PLAY(plain, WILD, 0, { 2500, MIX, 0 });
		PLAY(out, WILD, 0, { 10, VOID, 127 }, { 500, FREEZE, 127 }, { 1500, FREEZE, 0 }, { 2500, MIX, 0 }, { 2500, RUN, 0 });
		printf("up to %d, 3.6 s after %d\n", added(2, 2500), added(BLOCKS - 100, BLOCKS));
		ASSERT_TRUE(added(2500, BLOCKS) < 17000);
		ASSERT_TRUE(added(BLOCKS - 100, BLOCKS) < 3000);
	}
}

TEST(VO18_it_does_not_push_the_speaker_to_one_side)
{
	/* what no ear hears, under 15 Hz, is not a part of the sound; with a string that rings and the lowest colour too */
	static const uint8_t with[] = { BEAT, KICK, BUS };
	for (unsigned s = 0; s < sizeof with; s++) {
		PLAY(plain, with[s], 0, { 0, MIX, 1 });
		PLAY(out, with[s], 0, { 0, COL, 0 }, { 10, VOID, 127 }, { 10, SND, 127 });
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
		printf("sound %d: %.1f dB of it are under 15 Hz\n", with[s], 10 * log10(under / all));
		ASSERT_TRUE(under < 0.02 * all);
	}
}

TEST(VO19_they_are_tuned_to_the_kick)
{
	/* the hum of a kick at 50 Hz: its root and its fifth in any octave, and a semitone over them */
	static const double in[] = { 1, 1.5, 1.0595, 1.589 };
	int right = 0, all = 0;
	PLAY(plain, BEAT, 0, { 0, MIX, 1 });
	PLAY(out, BEAT, 0, { 0, COL, 0 }, { 10, SND, 127 });
	for (int b = 2 * SECOND; b < BLOCKS - 4 * NF / N; b += 100) {
		double level, best = 9;
		const double f = partial(b, &level);
		for (int k = 0; k < 4; k++)
			for (int h = 1; h <= 6; h++)		/* a harmonic of one of them */
				for (double x = 50 * in[k] * h; x < 6000; x *= 2)
					best = fmin(best, fabs(f / x - 1));
		right += best < 0.02;
		all++;
	}
	printf("the strongest partial is in tune %d times of %d\n", right, all);
	ASSERT_TRUE(right > 0.8 * all);
}

TEST(VO20_without_a_kick_it_opens)
{
	/* a steady noise with a kick, for a bar from 2070 on without, and with it again: at 120 BPM a bar is 1380 blocks. (VO12
	 * has all of the way.) Each part of the room goes its own way by some decibels, so both sides count */
	watch = MIDDLE;
	PLAY(plain, KICK, 0, { 2070, STAMP, 0 }, { 3450, STAMP, 1 });
	PLAY(out, KICK, 0, { 10, VOID, 64 }, { 2070, STAMP, 0 }, { 3450, STAMP, 1 });
	watch = LEFT;
	const double with = high(SECOND, 2070), open = high(3450 - 345, 3450), back = high(3450 + SECOND, 3450 + 1380);
	printf("over 700 Hz: with the kick %.1f dB, at the end of a bar without %.1f, with the kick again %.1f\n", with, open, back);
	ASSERT_TRUE(open > with + 1.5);
	ASSERT_TRUE(back < open - 1);
}

TEST(VO21_they_share_the_rings_and_none_hears_another)
{
	/* with noise in all of the rings that none of them needs: bit for bit the same */
	static int16_t was[BLOCKS * N];
	for (int k = 0; k < 6; k++) {
		const int with = k < 5, v = (k * 127 + 2) / 4;
		for (poison = 0; poison <= 1 + !with; poison += 1 + !with)
			PLAY(poison ? out : was, BEAT, (k & 1) ? 60 : 0, { 0, GAT, (k & 2) ? 127 : 0 }, { 0, COL, with ? v : 127 }, { 10, VOID, 100 },
				{ 10, SND, with ? 127 : 0 });
		poison = 0;
		printf("colour %3d, sounds %s: %s\n", with ? v : 127, with ? "on" : "off", memcmp(was, out, sizeof was) ? "not the same" : "the same");
		ASSERT_TRUE(memcmp(was, out, sizeof was) == 0);
	}
}

TEST(VO22_what_is_muted_stays_in_the_room)
{
	/* the whole groove goes and the sequencer runs on: the room stands, for bars; when that stops, or voi is closed,
	 * it rings out as it always did. A noise under a kick: of one tone alone the level would go its own way */
	static double l[64];
	PLAY(plain, KICK, 0, { 2070, MIX, 0 });
	for (int v = 32; v <= 127; v += 95) {
		PLAY(out, KICK, 0, { 10, VOID, v }, { 2070, MIX, 0 });
		swell(SECOND, 2070, 1380, l);
		const double was = l[0];
		swell(2070 + SECOND, BLOCKS, 345, l);
		printf("voi %3d: in the groove %.1f dB, 1 s after it went %.1f, 3.7 s after %.1f\n", v, was, l[0], l[5]);
		ASSERT_TRUE(l[0] > was - 9 && l[0] < was);
		ASSERT_TRUE(l[5] > l[0] - 2 && l[5] < was + 1);
		ASSERT_TRUE(steepest(out, 2071, BLOCKS) < steepest(out, 1380, 2069) + 50);
		const double stood = l[5];
		PLAY(out, KICK, 0, { 10, VOID, v }, { 2070, MIX, 0 }, { 2070 + SECOND, RUN, 0 });
		swell(2070 + SECOND, BLOCKS, 345, l);
		printf("    the sequencer stopped 1 s after: %.1f, 3 s later %.1f\n", l[0], l[5]);
		ASSERT_TRUE(l[5] < stood - 15);
	}
}

TEST(VO24_the_old_room_stays_under_a_new_kit)
{
	/* a bed that has been up for two bars stays over another kit, over another pattern of the same kit, and over the same
	 * pattern of another project, wherever the movement is. 1380 blocks are a bar at 120 BPM */
	static const struct { int what, to, mov; } run[3] = { { KIT, 1, 0 }, { PATTERN, 2, 127 }, { PATTERN, 256, 40 } };
	PLAY(plain, BEAT, 0, { 0, MIX, 1 });
	for (int w = 0; w < 3; w++) {
		play(out, BEAT, 0, (const Move[]){ { -4000, VOID, 64 }, { -4000, MOV, run[w].mov }, { 1000, run[w].what, run[w].to } }, 3);
		for (int b = 200; b < 1000; b++)
			ASSERT_TRUE(held[b] < 0.02);
		printf("held %.3f after a tenth of a second, %.3f at the end\n", held[1070], held[BLOCKS - 1]);
		ASSERT_TRUE(held[1070] > 0.95 && held[BLOCKS - 1] > 0.99);
	}
	/* two in a row are as one, and back to the first is no end of it either */
	PLAY(out, BEAT, 0, { -4000, VOID, 64 }, { 1000, KIT, 1 }, { 1100, KIT, 2 }, { 1400, KIT, 0 });
	for (int b = 1100; b < BLOCKS; b++)
		ASSERT_TRUE(held[b] > 0.95);
	/* one that came up less than two bars ago is none yet, nor is a room without voi; and the same kit again is no change */
	PLAY(out, BEAT, 0, { 10, VOID, 64 }, { 1000, KIT, 1 });
	ASSERT_TRUE(held[1690] < 0.02);
	PLAY(out, BEAT, 0, { -4000, SND, 64 }, { 1000, KIT, 1 });
	for (int b = 200; b < BLOCKS; b++)
		ASSERT_TRUE(held[b] == 0);
	PLAY(out, BEAT, 0, { -4000, VOID, 64 }, { 1000, KIT, 0 });
	ASSERT_TRUE(held[1690] < 0.02);
	/* the sequencer stopped: it rings out, and what plays after START has the room at once; so has a knob that was closed,
	 * with the sounds up too */
	PLAY(out, BEAT, 0, { -4000, VOID, 64 }, { 1000, KIT, 1 }, { 1400, RUN, 0 }, { 2000, RUN, 1 });
	ASSERT_TRUE(held[1380] > 0.95 && held[1690] < 0.001 && held[2200] < 0.02);
	PLAY(out, BEAT, 0, { -4000, VOID, 64 }, { -4000, SND, 40 }, { 1000, KIT, 1 }, { 1400, VOID, 0 }, { 2000, VOID, 64 });
	ASSERT_TRUE(held[1380] > 0.95 && held[1690] < 0.001 && held[4000] < 0.02);
	/* a kit with a reverb of its own has the room at once; and two bars after it the bed is one that stays again */
	PLAY(out, BEAT, 0, { -4000, VOID, 64 }, { 1000, KIT, 1 }, { 1400, LEVEL, 100 }, { 1400, KIT, 2 }, { 1700, LEVEL, 0 }, { 1700, KIT, 1 },
		{ 4850, KIT, 0 });
	printf("held %.3f before a kit with its own reverb, %.3f in it, %.3f after it, %.3f over the next change\n", held[1380], held[1600], held[4800], held[4990]);
	ASSERT_TRUE(held[1380] > 0.95 && held[1600] < 0.02 && held[4800] < 0.1 && held[4990] > 0.95);
}

TEST(VO38_voi_turns_a_bed_that_stays)
{
	/* what goes into a room that is held is next to nothing, so there the knob has the return: it is as far as the law says,
	 * 0.2 dB a step, and no less than in one that is not, where sounds that are loud keep the whole up. Each against the same
	 * bed at the same place with the knob left alone, for one that stays settles in its first seconds */
	static const int to[3] = { 64, 30, 100 };
	PLAY(plain, BEAT, 0, { 0, MIX, 1 });
	for (int s = 0; s <= 56; s += 28) {
		double is[2][3], mix;
		for (int c = 0; c < 2; c++)
			for (int k = 0; k < 3; k++) {
				PLAY(out, BEAT, 0, { -4000, VOID, 64 }, { -4000, SND, s }, { c ? 500 : -4500, KIT, 1 }, { 2000, VOID, to[k] });
				ASSERT_TRUE(c ? held[1900] > 0.95 : held[1900] < 0.02);
				loudness(3620, BLOCKS, &is[c][k], &mix);
			}
		for (int k = 1; k < 3; k++) {
			const double law = 8.686 * 3 * (to[k] - 64) / 127., any = dB(is[0][k]) - dB(is[0][0]), stays = dB(is[1][k]) - dB(is[1][0]);
			printf("sounds %2d, voi from 64 to %3d: the law %.1f dB, a bed %.1f, one that stays %.1f\n", s, to[k], law, any, stays);
			ASSERT_TRUE(fabs(stays - law) < ((s == 0) ? 0.5 : (s == 28) ? 1.5 : 3));
			ASSERT_TRUE(s || fabs(stays - any) < 0.5);
		}
	}
}

TEST(VO39_the_sounds_alone_stay_too)
{
	/* the same groove under another kit's number and another pitch of its kick: what the sounds play, in what key and how loud,
	 * is what they played; and without a bed from before they are others. So it is with voi up and a kit that has a reverb of
	 * its own, from before the change or from there on: the room is the kit's, the chord and the sounds are the bed's */
	static const struct { const char *name; int up, voi, from, lvl; } run[4] = {
		{ "up for two bars and more", -4000, 0, 0, 0 }, { "up for less than a bar", 800, 0, 0, 0 },
		{ "to a kit with its own reverb", -4000, 64, 1000, 40 }, { "from one to another", -4000, 64, -4500, 40 } };
	static int16_t was[BLOCKS * N];
	for (int c = 0; c < 4; c++) {
		PLAY(was, BEAT, 0, { run[c].from, LEVEL, run[c].lvl }, { run[c].up, SND, 64 }, { run[c].up, VOID, run[c].voi });
		PLAY(out, BEAT, 0, { run[c].from, LEVEL, run[c].lvl }, { run[c].up, SND, 64 }, { run[c].up, VOID, run[c].voi },
			{ 1000, KIT, 1 }, { 1000, NOTE, 56 });
		PLAY(plain, BEAT, 0, { 0, MIX, 1 }, { run[c].from, LEVEL, run[c].lvl });
		double off = 0, all = 0;
		for (int i = 1000 * N; i < BLOCKS * N; i++) {
			off += pow(out[i] - was[i], 2);
			all += pow(was[i] - plain[i], 2);
		}
		printf("%s: another kit changes them by %.1f dB of what they are\n", run[c].name, 10 * log10(off / all));
		ASSERT_TRUE((c == 1) ? off > 0.3 * all : off < 0.1 * all);
	}
}

TEST(VO40_the_sounds_are_no_louder_past_a_room_that_stays)
{
	/* they cannot go into it any more, and past it, without its tail, they stand out more. With nothing but them in the room
	 * they are as loud past it, within 1 dB on the mean of three kits; here closing their knob also gives the chord and the
	 * groove's wash another level, and with that the one that stays loses 4 dB less */
	static int16_t was[BLOCKS * N];
	double is[2];
	for (int c = 0; c < 2; c++) {
		PLAY(was, BEAT, 0, { -4500, KIT, c ? 0 : 1 }, { -4000, VOID, 40 }, { -4000, SND, 100 }, { 1000, KIT, 1 });
		PLAY(out, BEAT, 0, { -4500, KIT, c ? 0 : 1 }, { -4000, VOID, 40 }, { -4000, SND, 100 }, { 1000, KIT, 1 }, { 1500, SND, 0 });
		double off = 0;
		for (int i = 2600 * N; i < BLOCKS * N; i++)
			off += pow(out[i] - was[i], 2);
		is[c] = 10 * log10(off / ((BLOCKS - 2600) * N)) - 90.3;
	}
	printf("the sounds and what they lift: %.1f dB in a room that is open, %.1f past one that stays\n", is[0], is[1]);
	ASSERT_TRUE(fabs(is[1] - is[0] + 4) < 2);
}

TEST(VO41_an_empty_room_is_not_kept)
{
	/* voi up over a pattern that plays nothing, and another one after it: there is no bed to keep, so that one makes it */
	static int16_t was[BLOCKS * N];
	PLAY(was, BEAT, 0, { -4000, VOID, 64 });
	PLAY(out, BEAT, 0, { -4000, VOID, 64 }, { -500, PATTERN, 1 });
	PLAY(plain, BEAT, 0, { 0, MIX, 1 });
	double bed = 0, off = 0;
	for (int i = 0; i < BLOCKS * N; i++) {
		bed += pow(was[i] - plain[i], 2);
		off += pow(out[i] - was[i], 2);
	}
	printf("another pattern before the first sound changes the bed by %.1f dB of what it is\n", 10 * log10((off + 1e-9) / bed));
	ASSERT_TRUE(bed > 0 && off < 1e-3 * bed);
}

TEST(VO42_the_sounds_are_as_loud_wherever_they_begin)
{
	/* they go by how loud the groove is, which is its mean over their first second: taken from the one block they began with, a
	 * hit in it made them 11 dB too loud for bars, and BAR < lies on the beat. The stab is on block 2208 */
	static const int at[3] = { 2100, 2208, 2212 };
	double is[3];
	PLAY(plain, BEAT, 0, { 0, MIX, 1 });
	for (int c = 0; c < 3; c++) {
		PLAY(out, BEAT, 0, { at[c], SND, 64 });
		is[c] = against(at[c] + 2 * SECOND, at[c] + 4 * SECOND);
		printf("begun in block %d: %.1f dB against the mix without its bass\n", at[c], is[c]);
	}
	ASSERT_TRUE(fabs(is[1] - is[0]) < 2 && fabs(is[2] - is[0]) < 2);
}

TEST(VO43_the_sounds_come_in_over_a_bed_that_stays)
{
	/* their knob is at 0 when the kit changes and goes up after it: they are heard as they are without a change, and go with
	 * the groove that plays. Nothing but them is between the two runs of each, and the chord they lift */
	static int16_t was[BLOCKS * N];
	double is[2];
	for (int c = 0; c < 2; c++) {
		PLAY(was, BEAT, 0, { -4500, KIT, c ? 0 : 1 }, { -4000, VOID, 40 }, { 1000, KIT, 1 });
		PLAY(out, BEAT, 0, { -4500, KIT, c ? 0 : 1 }, { -4000, VOID, 40 }, { 1000, KIT, 1 }, { 1500, SND, 100 });
		double off = 0;
		for (int i = 2600 * N; i < BLOCKS * N; i++)
			off += pow(out[i] - was[i], 2);
		is[c] = 10 * log10(off / ((BLOCKS - 2600) * N)) - 90.3;
	}
	printf("the sounds and what they lift: %.1f dB in a room that is open, %.1f over one that stays\n", is[0], is[1]);
	ASSERT_TRUE(is[1] > is[0] - 6 && is[1] < is[0] + 2);
}

TEST(VO44_mov_and_col_together_are_no_riser)
{
	/* what they add may have 6 dB of what voi leaves free. With both at their end and all of that the bed went up to where
	 * voi's own end has it, wherever voi stood: 20 dB in eight bars */
	static const int at[][2] = { { 127, 127 }, { 64, 127 }, { 127, 64 }, { 0, 127 }, { 0, 64 } };
	for (int k = 0; k < 5; k++) {
		double most = 0;
		bed_set(BED_MOVE, (uint8_t)at[k][0]);
		bed_set(BED_COLOUR, (uint8_t)at[k][1]);
		for (int i = 0; i < 200; i++)		/* the knobs are where they are to be */
			bed_look(0.01f, 0, 0, 0, 1);
		for (int i = 0; i <= 8 * 64; i++)
			most = fmax(most, dB(bed_look(0.125f, 0, 0, (float)i / 8, 1)->rise) / 2);	/* it is a power */
		printf("mov %3d, col %3d: %.1f dB at most\n", at[k][0], at[k][1], most);
		ASSERT_TRUE(most < 6.1 && (k != 4 || most < 0.1) && (k > 2 || most > 4));
	}
	bed_set(BED_MOVE, 0);
	bed_set(BED_COLOUR, BED_COLOUR_HOME);
}

TEST(VO45_a_hand_on_voi_while_the_change_comes)
{
	/* voi down from a tenth of a bar to two bars before another kit and up again half a bar after it; or up just before it: the bed
	 * that stays is as loud as with the knob left alone. What is in the room came in over seconds, and not in that block */
	static const struct { int from, at, back; } run[6] = { { 64, 2000, 64 }, { 64, 2862, 8 }, { 64, 2310, 8 }, { 64, 1620, 8 }, { 64, 240, 8 }, { 8, 2655, 64 } };
	double was = 0, is, mix;
	PLAY(plain, BEAT, 0, { 0, MIX, 1 });
	for (int c = 0; c < 6; c++) {
		PLAY(out, BEAT, 0, { -6000, VOID, run[c].from }, { -6000, SND, 28 }, { run[c].at, VOID, run[c].back }, { 3000, KIT, 1 }, { 3690, VOID, 64 });
		ASSERT_TRUE(held[BLOCKS - 1] > 0.95);
		loudness(4200, BLOCKS, &is, &mix);
		if (c == 0)
			was = dB(is);
		printf("voi from %d to %d %.2f bars before the change: %+.1f dB\n", run[c].from, run[c].back, (3000 - run[c].at) / 1380., dB(is) - was);
		ASSERT_TRUE(fabs(dB(is) - was) < 4);
	}
}

TEST(VO46_a_bed_made_of_an_intro_s_hats)
{
	/* hats alone from the start, and with the next pattern all of the groove: the bed that stays was made for them and is not heard
	 * under it, so the room is let go and is filled anew. After a break it stays: what it was made of was the groove */
	double own, is, mix;
	PLAY(plain, KICK, 0, { 0, MIX, 1 });
	PLAY(out, KICK, 0, { -6000, VOID, 64 }, { -6000, KIT, 1 });
	ear(4200, BLOCKS, &own, &mix);
	PLAY(out, KICK, 0, { -6000, VOID, 64 }, { -6000, STAMP, 0 }, { 3000, STAMP, 1 }, { 3000, KIT, 1 });
	ear(4200, BLOCKS, &is, &mix);
	printf("from hats alone into the groove: %+.1f dB against the bed that the groove makes, held %.2f\n", dB(is) - dB(own), held[BLOCKS - 1]);
	ASSERT_TRUE(held[BLOCKS - 1] < 0.02 && fabs(dB(is) - dB(own)) < 1);
	PLAY(out, KICK, 0, { -6000, VOID, 64 }, { 1620, STAMP, 0 }, { 3000, STAMP, 1 }, { 3000, KIT, 1 });
	ear(4200, BLOCKS, &is, &mix);
	printf("from a break of a bar: %+.1f dB, held %.2f\n", dB(is) - dB(own), held[BLOCKS - 1]);
	ASSERT_TRUE(held[BLOCKS - 1] > 0.95 && fabs(dB(is) - dB(own)) < 4);
}

TEST(VO47_nothing_gets_into_a_room_that_stays)
{
	/* its loop loses a tenth of a decibel in a minute: whatever of a pattern came into it would add up, where it meets one of the
	 * room's lines, for as long as the bed stays. A stab of another pitch from the block after the change on, and then silence: the
	 * room is the same but for its level. Open, it is not */
	static int16_t was[BLOCKS * N];
	for (int c = 0; c < 2; c++) {
		double rest = 0, all = 0;
		PLAY(was, BEAT, 0, { -6000, VOID, 64 }, { c ? -6000 : 1000, KIT, 1 }, { 4000, MIX, 0 });
		PLAY(out, BEAT, 0, { -6000, VOID, 64 }, { c ? -6000 : 1000, KIT, 1 }, { 1001, STAB, 517 }, { 4000, MIX, 0 });
		for (int k = 4200; k < BLOCKS; k += 20) {	/* the leveller goes its own way in each: a gain for every 29 ms */
			double ab = 0, bb = 0, aa = 0;
			for (int i = k * N; i < (k + 20) * N; i++) {
				aa += (double)out[i] * out[i];
				ab += (double)out[i] * was[i];
				bb += (double)was[i] * was[i];
			}
			all += aa;
			rest += aa - ab * ab / (bb + 1e-3);
		}
		const double other = 10 * log10(rest / all + 1e-9);
		printf("%s, another stab for two bars: what is not the same in the room is %.0f dB under it\n", c ? "a room that is open" : "a room that stays", -other);
		ASSERT_TRUE(c ? other > -20 : other < -45);
	}
}

TEST(VO48_the_sounds_past_a_room_that_stays_are_on_no_side)
{
	/* in a room each of them comes from everywhere. Past one that stays they are all there is, and the return makes their sides
	 * wider: none of them may stand at the left or at the right alone. Two kits before the change have two scores of them, and
	 * nothing else of the bed differs */
	static int16_t x[2][2][BLOCKS * N];	/* by score; the left, and the middle */
	double most = 0;
	for (int c = 0; c < 4; c++) {
		watch = (c & 1) ? MIDDLE : LEFT;
		PLAY(x[c >> 1][c & 1], BEAT, 0, { -6000, VOID, 64 }, { -6000, KIT, 3 + (c >> 1) }, { 1000, KIT, 1 }, { 1001, SND, 127 });
	}
	watch = LEFT;
	for (int k = 1600; k + 200 <= BLOCKS; k += 200) {
		double l = 0, r = 0;
		for (int i = k * N; i < (k + 200) * N; i++) {
			const double dl = x[1][0][i] - x[0][0][i], dm = x[1][1][i] - x[0][1][i];
			l += dl * dl;
			r += (2 * dm - dl) * (2 * dm - dl);
		}
		most = fmax(most, fabs(10 * log10((l + 1) / (r + 1))));
	}
	printf("over a third of a second the left is %.1f dB from the right at most\n", most);
	ASSERT_TRUE(most < 6);
}

TEST(VO25_narrow_at_the_bottom_and_wide_on_top)
{
	/* a noise that goes on under a kick: what the sides have against the middle. On records of this kind it is -12 dB at
	 * 125 Hz, -2 at 500 and +1 to +3 from 1 to 4 kHz, in all colours */
	static double m[NF / 2 + 1], s[NF / 2 + 1];
	for (int c = 0; c <= 127; c += (c < 64) ? 64 : 63) {
		PLAY(plain, KICK, 0, { 0, MIX, 1 });
		watch = MIDDLE;
		PLAY(out, KICK, 0, { 0, COL, c }, { 10, VOID, 64 });
		meanSpectrum(0, 2 * SECOND, BLOCKS, m);
		watch = SIDE;
		PLAY(out, KICK, 0, { 0, COL, c }, { 10, VOID, 64 });
		watch = LEFT;
		memset(plain, 0, sizeof plain);
		meanSpectrum(0, 2 * SECOND, BLOCKS, s);
		const double low = 10 * log10(band(s, 88, 177) / band(m, 88, 177)), mid = 10 * log10(band(s, 354, 707) / band(m, 354, 707));
		const double high1 = 10 * log10(band(s, 707, 5657) / band(m, 707, 5657));
		printf("colour %3d: sides against middle %.1f dB at 125 Hz, %.1f at 500, %.1f from 700 to 5700\n", c, low, mid, high1);
		ASSERT_TRUE(low < -9 && mid > -4 && mid < 1.5 && high1 > 0 && high1 < 4.5);
	}
}

/* the kick's pitch, block by block (690 a second): steady; another from 2 s on; from 7 s on two that take turns, each
 * for four bars at 140 BPM; and over a change of kit at 5 s, from which on the room is the old one's for 2 s */
static double steady(int b) { (void)b; return 50; }
static double other(int b) { return b < 1380 ? 50 : 56; }
static double tune(int b) { return (b / 4760) & 1 ? 56 : 50; }
static double newKit(int b) { return b < 3450 ? 50 : b < 4830 ? 0 : 56; }
/* and with the sequencer stopped until 12 s: another kick at 2 s */
static double before(int b) { return b < 1380 ? -50 : b < 8280 ? -56 : 56; }

/** noise of the same level all over through the chord alone, at half the rate: the mean spectrum of a side of what comes
 * out from the block from on */
static void chorded(double (*kick)(int), int right, int from, int to, double *mean)
{
	static double x[NF], p[NF];
	uint32_t r = 3;
	int k = 0;
	memset(mean, 0, (NF / 2 + 1) * sizeof *mean);
	bed_chordClear();
	for (int b = 0; b < to; b++) {
		float side[2][N] = { { 0 } };	/* every other one is a sample */
		for (int i = 0; i < N; i += 2)
			for (int c = 0; c < 2; c++) {
				r = r * 1664525u + 1013904223u;
				side[c][i] = 0.1f * ((float)(r >> 16) / 32768.f - 1.f);
			}
		bed_chord(side[0], side[1], (float)kick(b), 1, N / 2);
		if (b < from)
			continue;
		for (int i = 0; i < N; i += 2) {
			x[k++] = side[right][i];
			if (k == NF) {
				k = 0;
				spectrum(x, p);
				for (int j = 0; j <= NF / 2; j++)
					mean[j] += p[j];
			}
		}
	}
}

/** how far a line stands out of what is beside it, dB */
static double line(const double *p, double hz)
{
	double in = 0, by = 0;
	int n = 0, m = 0;
	for (int i = 0; i <= NF / 2; i++) {
		const double far = fabs(i * FS / 2 / NF - hz);
		if (far < 13) {
			in += p[i];
			n++;
		} else if (far > 40 && far < 80) {
			by += p[i];
			m++;
		}
	}
	return 10 * log10(in / n / (by / m));
}

TEST(VO26_the_chord_is_in_the_key_of_the_kick)
{
	/* a kick at 50 Hz: root and fifth are at 800 and 1200, at 56 Hz they are at 896 and 1344. Each line wanders, by 4 dB rms
	 * and some of it over a quarter of a minute: so a short look is taken several times */
	static const struct { const char *name; double (*kick)(int); int from, to; double root; int times; } run[] = {
		{ "steady", steady, 1380, 11000, 800, 2 }, { "another key", other, 16500, 27000, 896, 2 },
		{ "a kick with a tune", tune, 16500, 27000, 800, 2 }, { "another kit", newKit, 4830 + 2760, 18000, 896, 2 },
		{ "from the start", before, 8280, 8280 + 3450, 896, 6 },
	};
	static double p[NF / 2 + 1], one[NF / 2 + 1];
	bed_set(BED_COLOUR, BED_COLOUR_HOME);
	for (int i = 0; i < 200; i++)
		bed_look(0.01f, 0, 0, 0, 1);
	for (unsigned k = 0; k < sizeof run / sizeof *run; k++)
		for (int right = 0; right < 2; right++) {
			memset(p, 0, sizeof p);
			for (int n = 0; n < run[k].times; n++) {
				chorded(run[k].kick, right, run[k].from, run[k].to, one);
				for (int i = 0; i <= NF / 2; i++)
					p[i] += one[i];
			}
			const double root = line(p, run[k].root), fifth = line(p, 1.5 * run[k].root), no = line(p, 1.5 * (1696 - run[k].root));
			printf("%s, %s: the root stands out by %.1f dB, its fifth by %.1f, that of the other key by %.1f\n", run[k].name,
				right ? "right" : "left", root, fifth, no);
			ASSERT_TRUE(root > 4 && fifth > 7 && no < 1.5);
		}
}

TEST(VO36_the_sounds_knob_and_the_chord)
{
	/* the chord comes out with the sounds' knob in its first half; any further and one line alone would ring. Each line
	 * wanders, so each place of the knob has a process of its own, and with it the same way to wander */
	static double p[NF / 2 + 1];
	double *const out = mmap(NULL, 3 * sizeof *out, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANON, -1, 0);
	ASSERT_TRUE(out != MAP_FAILED);
	for (int k = 0; k < 3; k++) {
		int status = -1;
		fflush(stdout);
		const pid_t child = fork();
		if (child == 0) {
			bed_set(BED_COLOUR, BED_COLOUR_HOME);
			bed_set(BED_SOUND, (uint8_t)((k * 127 + 1) / 2));
			for (int i = 0; i < 200; i++)
				bed_look(0.01f, 0, 0, 0, 1);
			chorded(steady, 0, 1380, 11000, p);
			out[k] = line(p, 1200);
			_exit(0);
		}
		ASSERT_TRUE(child > 0 && waitpid(child, &status, 0) == child && status == 0);
	}
	printf("the fifth stands out by %.1f dB, with the sounds in the middle by %.1f, at their end by %.1f\n", out[0], out[1], out[2]);
	ASSERT_TRUE(out[1] > out[0] + 1.5 && fabs(out[2] - out[1]) < 0.5);
}

TEST(VO27_it_is_made_of_the_groove)
{
	float a[N], b[N];		/* every other one is a sample */
	static double p[NF / 2 + 1];
	double most = 0;
	/* it rings on what is in the room, and on nothing else */
	chorded(steady, 0, 1000, 1400, p);
	for (int k = 0; k < 2 * SECOND; k++) {
		memset(a, 0, sizeof a);
		memset(b, 0, sizeof b);
		bed_chord(a, b, 50, 1, N / 2);
		most = 0;
		for (int i = 0; i < N; i++)
			most = fmax(most, fmax(fabs(a[i]), fabs(b[i])));
	}
	printf("2 s after the last of the noise: %.7f\n", most);
	ASSERT_TRUE(most < 1e-5);
	for (int k = 0; k < 2 * SECOND; k++) {
		for (int i = 0; i < N; i++)
			a[i] = b[i] = 1;
		bed_chord(a, b, 50, 1, N / 2);
		most = 0;
		for (int i = 0; i < N; i++)
			most = fmax(most, fmax(fabs(a[i] - 1), fabs(b[i] - 1)));
	}
	printf("of a level that stands still: %.7f\n", most);
	ASSERT_TRUE(most < 1e-5);
}

TEST(VO28_a_new_kit_is_no_louder)
{
	/* the same groove under another kit's number, so only the room's keeping is heard: what the old one leaves in it and
	 * what goes in is together hardly louder than before (without the measure for that 5 dB more) */
	static int16_t was[BLOCKS * N];
	static double a[64], b[64];
	double most = -99;
	watch = MIDDLE;
	PLAY(plain, KICK, 0, { 0, MIX, 1 });
	PLAY(out, KICK, 0, { -4000, VOID, 64 });
	const int n = swell(690, BLOCKS, 690, a);
	PLAY(out, KICK, 0, { -4000, VOID, 64 }, { 690, KIT, 1 });
	swell(690, BLOCKS, 690, b);
	watch = LEFT;
	printf("against no change, half a bar each:");
	for (int k = 0; k < n; k++) {
		printf(" %+.1f", b[k] - a[k]);
		most = fmax(most, b[k] - a[k]);
	}
	printf(" dB\n");
	ASSERT_TRUE(most < 3.2);
	/* a stab in the reverb of the kit itself: that goes in less, too, and no less than it has to */
	watch = MIDDLE;
	PLAY(plain, BUS, 0, { 0, MIX, 1 });
	for (int v = 64; v <= 127; v += 63)
		for (int own = 40; own <= 110; own += 35) {
			double least = 99;
			most = -99;
			PLAY(out, BUS, own, { 10, VOID, v });
			swell(690, BLOCKS, 690, a);
			PLAY(out, BUS, own, { 10, VOID, v }, { 690, KIT, 1 });
			swell(690, BLOCKS, 690, b);
			printf("voi %d, its own reverb at %d:", v, own);
			for (int k = 0; k < n; k++) {
				printf(" %+.1f", b[k] - a[k]);
				most = fmax(most, b[k] - a[k]);
				least = fmin(least, b[k] - a[k]);
			}
			printf(" dB\n");
			ASSERT_TRUE(most < 3.2 && least > -2.0);
		}
	watch = LEFT;
	/* one made with voi at 0 is over: a room that is opened later is a new one */
	PLAY(was, BEAT, 0, { 1500, VOID, 64 });
	PLAY(out, BEAT, 0, { 1000, KIT, 1 }, { 1500, VOID, 64 });
	ASSERT_TRUE(memcmp(was, out, sizeof was) == 0);
}

TEST(VO29_a_kick_that_comes_seldom_is_no_break)
{
	/* one on every second bar: from its second time on the bed knows it, and stays as it is. Taken away by the hand it
	 * is gone within the bar; and by another pattern, a bit after it should have come */
	double most = 0, off = 0, late = 0, soon = 9;
	bed_forget();
	for (int i = 0; i < 8 * 80; i++) {
		const double bar = i / 8.;
		const int hand = bar >= 60 && bar < 62, gone = bar >= 70;
		const double without = hand ? bar - 60 + 0.01 : gone ? bar - 70 : fmod(bar, 2);
		const bed_way_t *const w = bed_look(0.125f, (float)without, (uint8_t)hand, (float)bar, 1);
		if (bar > 6 && bar < 60)
			most = fmax(most, w->open);
		if (bar == 61.25)
			off = w->open;
		if (bar == 72.25)
			soon = w->open;
		if (bar == 73.5)
			late = w->open;
	}
	printf("open: %.2f while it plays, %.2f a bar after the hand took it, %.2f 2.25 bars after its last and %.2f after 3.5\n", most, off, soon, late);
	ASSERT_TRUE(most == 0 && off > 0.7 && soon == 0 && late > 0.7);
}

TEST(VO34_what_is_no_kick_and_no_gap)
{
	/* a break of six bars, in the middle of which the clock goes down by a tenth, and so do the bars that it has lasted */
	double least = 9;
	bed_forget();
	for (int i = 0; i < 8 * 24; i++) {
		const double bar = i / 8., without = (bar > 10 && bar < 16) ? (bar - 10) * (bar > 13 ? 0.9 : 1) : fmod(bar, 0.25);
		const bed_way_t *const w = bed_look(0.125f, (float)without, 0, (float)bar, 1);
		if (bar > 12.5 && bar < 16)
			least = fmin(least, w->open);
	}
	printf("open in the break, the clock slower: %.2f at least\n", least);
	ASSERT_TRUE(least > 0.8);
	/* a hand mutes the kick for two bars and gives it back a little before its next hit; four bars later the pattern has a
	 * break, and that opens as soon as ever */
	double soon = 0;
	bed_forget();
	for (int i = 0; i < 8 * 40; i++) {
		const double bar = i / 8., gone = bar - ((bar > 20 && bar < 22.25) ? 20 : 26);
		const double without = ((bar > 20 && bar < 22.25) || (bar > 26 && bar < 30)) ? gone : fmod(bar, 0.25);
		const bed_way_t *const w = bed_look(0.125f, (float)without, bar > 20 && bar < 22, (float)bar, 1);
		if (bar == 27.25)
			soon = w->open;
	}
	printf("1.25 bars into the next break: %.2f\n", soon);
	ASSERT_TRUE(soon > 0.7);
}

TEST(VO35_the_phrase_begins_with_the_sequencer)
{
	/* a break has set the phrase to bar 13. The room is closed; STOP and START; it opens again at bar 100: the phrase is
	 * high before bar 112, and lets go after it */
	double before = 0, after = 0;
	bed_set(BED_COLOUR, BED_COLOUR_HOME);
	bed_set(BED_MOVE, 127);
	for (int i = 0; i < 8 * 60; i++) {
		const double bar = i / 8.;
		bed_look(0.125f, (float)((bar > 8 && bar < 13) ? bar - 8 : fmod(bar, 0.25)), 0, (float)bar, 1);
	}
	bed_forget();
	bed_started();
	for (int i = 8 * 100; i < 8 * 118; i++) {
		const double bar = i / 8., t = dB(bed_look(0.125f, 0, 0, (float)bar, 1)->top);
		if (bar == 111.5)
			before = t;
		if (bar == 114.5)
			after = t;
	}
	printf("the top at bar 111.5 %.1f dB, at 114.5 %.1f\n", before, after);
	ASSERT_TRUE(before > after + 3);
	bed_set(BED_MOVE, 0);
}

TEST(VO37_the_first_phrase_moves_too)
{
	/* from power-on, with no START before this one; each test has a process of its own */
	double low = 0, high = 0;
	bed_set(BED_COLOUR, BED_COLOUR_HOME);
	bed_set(BED_MOVE, 127);
	for (int i = 0; i < 8 * 16; i++) {
		const double bar = i / 8., t = dB(bed_look(0.125f, (float)fmod(bar, 0.25), 0, (float)bar, 1)->top);
		if (bar == 3)
			low = t;
		if (bar == 14)
			high = t;
	}
	printf("the top at bar 3 %.1f dB, at 14 %.1f\n", low, high);
	ASSERT_TRUE(high > low + 5);
	bed_set(BED_MOVE, 0);
}

TEST(VO30_an_intro_opens_too)
{
	/* voice 1 is muted from power-on, and a bass on another one plays on, which an ear may take for a kick. In a kit whose
	 * first voice is no kick at all it is the kick */
	double is[2];
	watch = MIDDLE;
	PLAY(plain, RUMBLE, 0, { 0, STAMP, 0 });
	for (int off = 0; off < 2; off++) {
		PLAY(out, RUMBLE, 0, { 0, KOFF, off }, { 0, STAMP, 0 }, { 10, VOID, 64 });
		is[off] = high(2760, BLOCKS);
	}
	watch = LEFT;
	printf("over 700 Hz: %.1f dB under a bass that is the kick, %.1f with the kick muted\n", is[0], is[1]);
	ASSERT_TRUE(is[1] > is[0] + 2);
}

TEST(VO31_the_kits_own_reverb_stays)
{
	/* a stab in the kit's own reverb: the sounds' first step does nothing to it, as voi's */
	double is[3];
	PLAY(plain, BUS, 0, { 0, MIX, 1 });
	for (int k = 0; k < 3; k++) {
		double e = 0;
		PLAY(out, BUS, 60, { 10, (k == 2) ? VOID : SND, k > 0 });
		for (int i = SECOND * N; i < BLOCKS * N; i++)
			e += pow(out[i] - plain[i], 2);
		is[k] = 10 * log10(e / (BLOCKS - SECOND) / N);
	}
	printf("the kit's reverb %.1f dB, with the sounds at 1 %.1f, with voi at 1 %.1f\n", is[0], is[1], is[2]);
	ASSERT_TRUE(fabs(is[1] - is[0]) < 0.3 && fabs(is[2] - is[0]) < 0.5);
}

TEST(VO32_another_size_and_tone)
{
	/* a new kit brings another room: with the void up the one that sounds stays, or it would click. A hand's step counts
	 * at once, and so does all of it when the void has gone */
	static int16_t was[BLOCKS * N];
	PLAY(was, BEAT, 0, { 10, VOID, 110 });
	PLAY(out, BEAT, 0, { 10, VOID, 110 }, { 2000, SIZE, 20 }, { 2000, TONE, 110 });
	ASSERT_TRUE(memcmp(was, out, sizeof was) == 0);
	/* the kit after that one is near it, but not near what sounds: that is a hand's step for the room and no more */
	PLAY(was, BEAT, 0, { 10, VOID, 110 }, { 3000, SIZE, 100 - 8 }, { 3000, TONE, 64 + 8 });
	PLAY(out, BEAT, 0, { 10, VOID, 110 }, { 2000, SIZE, 20 }, { 2000, TONE, 110 }, { 3000, SIZE, 24 }, { 3000, TONE, 106 });
	double off = 0, all = 0;
	for (int i = 0; i < BLOCKS * N; i++) {
		off += ((double)was[i] - out[i]) * ((double)was[i] - out[i]);
		all += (double)was[i] * was[i];
	}
	printf("the kit after that one: off by %.1f dB of the mix\n", 10 * log10(off / all + 1e-12));
	ASSERT_TRUE(off < 1e-5 * all);
	PLAY(was, BEAT, 0, { 10, VOID, 110 }, { 3000, CUT, 0 }, { 3700, VOID, 110 });
	PLAY(out, BEAT, 0, { 10, VOID, 110 }, { 2000, SIZE, 20 }, { 2000, TONE, 110 }, { 3000, CUT, 0 }, { 3700, VOID, 110 });
	ASSERT_TRUE(memcmp(was, out, 3700 * N * sizeof *was) == 0);
	ASSERT_TRUE(memcmp(was + 3800 * N, out + 3800 * N, 1000 * N * sizeof *was) != 0);
	for (int what = SIZE; what <= TONE; what++) {
		PLAY(was, BEAT, 0, { 0, what, 100 }, { 10, VOID, 110 });
		PLAY(out, BEAT, 0, { 0, what, 100 }, { 10, VOID, 110 }, { 2000, what, 97 });
		ASSERT_TRUE(memcmp(was, out, 2000 * N * sizeof *was) == 0);
		ASSERT_TRUE(memcmp(was + 2000 * N, out + 2000 * N, 1000 * N * sizeof *was) != 0);
		/* and after such a kit the knob is not dead: the room follows a hand from where it is, and is soon where the knob is */
		static int16_t there[BLOCKS * N];
		PLAY(there, BEAT, 0, { 0, what, 40 }, { 10, VOID, 110 });
		PLAY(was, BEAT, 0, { 0, what, 90 }, { 10, VOID, 110 }, { 1000, what, 30 });
		PLAY(out, BEAT, 0, { 0, what, 90 }, { 10, VOID, 110 }, { 1000, what, 30 }, { 1100, what, 31 }, { 1110, what, 32 }, { 1120, what, 33 },
			{ 1130, what, 34 }, { 1140, what, 35 }, { 1150, what, 36 }, { 1160, what, 37 }, { 1170, what, 38 }, { 1180, what, 39 }, { 1190, what, 40 });
		ASSERT_TRUE(memcmp(was, out, 1100 * N * sizeof *was) == 0);
		double held = 0, hand = 0;
		for (int i = (BLOCKS - 1000) * N; i < BLOCKS * N; i++) {
			held += ((double)was[i] - there[i]) * ((double)was[i] - there[i]);
			hand += ((double)out[i] - there[i]) * ((double)out[i] - there[i]);
		}
		printf("%s: off by %.1f dB of what it was\n", what == SIZE ? "size" : "tone", 10 * log10(hand / held + 1e-9));
		ASSERT_TRUE(hand < 0.05 * held);
	}
}

/** the gate over n beats at 142 BPM, the knob at v from long before: the layers' decibels, block by block */
static int beats(int v, int n, float (*down)[3], bed_gate_t *p)
{
	const double tick = 384 * 142 / 60. * N / FS;
	int k = 0;
	bed_set(BED_GATE, (uint8_t)v);
	for (int i = 0; i < 2000; i++)
		bed_gate(tick * (i - 2000) + 384 * 60, 1, p);
	for (double at = 384 * 60; at < 384 * (60 + n); at += tick, k++) {
		bed_gate(at, 1, p);
		memcpy(down[k], p->down, sizeof p->down);
	}
	return k;
}

TEST(VO23_the_gate)
{
	static float d[20000][3];
	static const char *const name[3] = { "floor", "top", "sounds" };
	const double beat = 60 / 142. * FS / N;		/* blocks */
	bed_gate_t p;
	double deep[3] = { 0 };
	for (int v = 0; v <= 127; v += (v < 120) ? 24 : 7) {
		const int n = beats(v, 60, d, &p);
		printf("gate %3d:", v);
		for (int k = 0; k < 3; k++) {
			double least = 0, most = -99, power = 0, step = 0, off = 0, half[2] = { 0 };
			const int len = (int)(beat * (k == 2 && v == 127 ? 0.75 : k == 2 && v > 64 ? 3 : 1) + 0.5);
			for (int i = 0; i < n; i++) {
				least = fmin(least, d[i][k]);
				most = fmax(most, d[i][k]);
				power += pow(10, (d[i][k] + p.back[k]) / 10) / n;
				half[fmod(i / beat, 1) >= 0.5] += pow(10, d[i][k] / 10);
				if (i > 0)
					step = fmax(step, fabs(d[i][k] - d[i - 1][k]));
				if (i >= len)
					off += fabs(d[i][k] - d[i - len][k]) / n;
			}
			printf("  %s %.1f..%.1f dB, on the whole %+.1f, steps to %.1f, a loop later %.2f off", name[k], least, most, 10 * log10(power), step, off);
			ASSERT_TRUE(fabs(10 * log10(power)) < 1);		/* it is no volume knob */
			ASSERT_TRUE(step < 2.7);				/* 16 dB take 9 ms at least */
			ASSERT_TRUE(off < 1.2);
			ASSERT_TRUE(v == 0 ? least == 0 && most == 0 : -least > deep[k] - 1.5 && least > -16);
			ASSERT_TRUE(v == 0 || k == 2 || half[1] > 1.1 * half[0]);	/* the room is there on the off-beat */
			deep[k] = -least;
		}
		printf("\n");
		ASSERT_TRUE(v <= 64 ? p.past < 0.02 : p.past > 0.1);
	}
	ASSERT_TRUE(deep[0] > 14 && deep[1] > 8 && deep[1] < 11 && deep[2] > 13);
	/* the sequencer stops: it is open again */
	for (int i = 0; i < 40; i++)
		bed_gate(0, 0, &p);
	ASSERT_TRUE(p.down[0] == 0 && p.down[1] == 0 && p.down[2] == 0);
	bed_set(BED_GATE, 0);
}

TEST_MAIN()
