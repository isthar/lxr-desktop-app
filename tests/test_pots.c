/*
 * test_pots.c
 *
 * LICHOMAT v0.14: the four pots (adcPots.c): a turn counts in full whatever its speed; what a worn or a noisy
 * wiper makes of it; the lists; where a pot stands at power-up is no turn. The menu is the test's own.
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
#include "seqc_test.h"

#include "IO/adcPots.h"
#include "menu/menu.h"
#include "Parameters.h"

/* the menu: a page of two screens; its first pot turns something of the type `type`, or the tempo */
const Page menuPages[NUM_PAGES][NUM_SUB_PAGES] = { { { .bot1 = 5 }, { .bot1 = PAR_BPM } } };
static uint8_t screen;
uint8_t menu_activePage;
uint8_t activeParameters[NUM_PARAMS];
static uint8_t type = DTYPE_0B127;
static int value, up, down, biggest, calls;
uint8_t menu_getDisplayParameterType(uint8_t pos) { (void)pos; return type; }
uint8_t getMenuIndx(void) { return (uint8_t)(screen << PAGE_SHIFT); }
void menu_repaint(void) {}
uint8_t menu_parseKnobValue(uint8_t potNr, int16_t diff)
{
	if(potNr != 0)
		return 0;
	calls++;
	value += diff;
	value = (value < 0) ? 0 : (value > 127) ? 127 : value;
	if(diff > 0) up += diff; else down -= diff;
	if(abs(diff) > biggest) biggest = abs(diff);
	return 1;
}

/* the pot: two wipers over one round track, a quarter of a turn apart, each a triangle over a turn */
static double at, lo = 0., hi = 1.;
static int noise = 3;
static uint32_t rnd = 1;
static uint16_t wiper(double deg)
{
	double t = fmod(deg, 360.);
	if(t < 0) t += 360.;
	t = (t < 180.) ? t / 180. : (360. - t) / 180.;
	rnd = rnd * 1664525u + 1013904223u;
	double v = fmin(fmax(lo + t * (hi - lo), 0.), 1.) * 4095. + (noise ? (double)(rnd >> 16) / 65536. * (2 * noise + 1) - noise : 0.);
	v = fmin(fmax(v, 0.), 4095.);
	return (uint16_t)((uint16_t)v << 4);
}
static void place(double deg)
{
	at = deg;
	adc_buf[0] = wiper(deg + 90.);
	adc_buf[1] = wiper(deg);
}
/* there in steps of so many degrees a look; then a few looks at rest */
static void turn(double deg, double each)
{
	while(fabs(at - deg) > 1e-9)
	{
		place(fabs(deg - at) <= each ? deg : at + ((deg > at) ? each : -each));
		adc_checkPots();
	}
	for(int i = 0; i < 40; i++)
	{
		place(deg);
		adc_checkPots();
	}
}
static void fresh(int v) { value = v; up = down = biggest = calls = 0; }

TEST(PO1_a_turn_counts_in_full_whatever_its_speed)
{
	/* a look comes every 0.1 to 1 ms: up to 6 degrees of a quick hand between two of them */
	static const double each[] = { 0.01, 0.05, 0.3, 1., 2.5, 6., 20. };
	place(33.);
	adc_checkPots();
	for(size_t k = 0; k < sizeof each / sizeof each[0]; k++)
		for(int from = 0; from < 360; from += 24)
		{
			turn(from, 0.05);
			fresh(0);
			turn(from + 200., each[k]);
			ASSERT_TRUE(up - down >= 98 && up - down <= 101);
			ASSERT_TRUE(down <= 1);
			ASSERT_TRUE(biggest <= 8);
			fresh(127);
			turn(from, each[k]);			/* and back */
			ASSERT_TRUE(down - up >= 97 && down - up <= 101);	/* the last 2 degrees do not show, nor what was left */
		}
	/* 0 to 127 in 254 degrees */
	turn(0., 0.05);
	fresh(0);
	turn(249., 0.05);
	ASSERT_TRUE(value < 127);
	turn(258., 0.05);
	ASSERT_EQ(value, 127);
}

TEST(PO2_a_pot_at_rest_does_nothing)
{
	static const int noises[] = { 0, 3, 12, 19 };
	for(size_t k = 0; k < 4; k++)
		for(int deg = 0; deg < 360; deg += 7)
		{
			noise = 0;
			turn(deg, 0.5);
			noise = noises[k];
			fresh(64);
			for(int i = 0; i < 3000; i++)
			{
				place(deg);
				adc_checkPots();
			}
			ASSERT_TRUE(up + down <= 1);		/* what was left of the turn before */
		}
	noise = 3;
}

TEST(PO3_a_bad_wiper)
{
	/* the track's ends worn away, and noise: the value never leaps, and the way stays about the same */
	static const struct { double lo, hi; int noise; } bad[] = { { 0., 1., 15 }, { -.05, 1.05, 3 }, { .05, .95, 3 }, { -.03, .97, 10 } };
	for(size_t k = 0; k < sizeof bad / sizeof bad[0]; k++)
	{
		lo = bad[k].lo;
		hi = bad[k].hi;
		noise = bad[k].noise;
		for(int from = 0; from < 360; from += 24)
		{
			turn(from, 0.05);
			fresh(0);
			turn(from + 360., 0.2);
			ASSERT_TRUE(biggest <= 8);
			ASSERT_TRUE(up - down >= 160 && up - down <= 200);
		}
	}
	lo = 0.;
	hi = 1.;
	noise = 3;
}

TEST(PO4_lists_and_the_tempos_lowest_two)
{
	place(0.);
	adc_checkPots();
	turn(10., 0.05);
	type = DTYPE_MENU;
	turn(20., 0.05);
	fresh(0);
	turn(20. + 320., 0.3);
	ASSERT_TRUE(up >= 19 && up <= 20 && down == 0);
	/* another parameter on the pot, back and forth: no step the wrong way at first */
	for(int from = 0; from < 360; from += 11)
		for(int way = -1; way <= 1; way += 2)
		{
			type = DTYPE_MENU;
			turn(from - 40. * way, 0.3);
			turn(from, 0.3);
			type = DTYPE_0B127;
			fresh(64);
			turn(from + 9. * way, 0.05);
			ASSERT_TRUE(way > 0 ? up >= 3 && down == 0 : down >= 3 && up == 0);
		}
	/* the tempo: 0 and 1 are the clocks from outside, a slip of the hand does not leave them */
	screen = 1;
	activeParameters[PAR_BPM] = 1;
	turn(100., 0.3);
	turn(100. + 13., 0.05);
	fresh(0);
	turn(100. + 26., 0.05);
	ASSERT_EQ(up, 1);
	activeParameters[PAR_BPM] = 120;
	turn(100. + 46., 0.05);
	ASSERT_TRUE(up >= 9);
	screen = 0;
}

TEST(PO5_where_it_stands_at_power_up_is_no_turn)
{
	/* the first readings are 0 or the pot's own: nothing is turned; the first turn counts */
	adc_checkPots();
	adc_checkPots();
	place(140.);
	for(int i = 0; i < 20; i++)
		adc_checkPots();
	ASSERT_EQ(calls, 0);
	turn(160., 0.05);
	ASSERT_TRUE(up >= 9 && up <= 10 && down == 0);
}

TEST_MAIN()
