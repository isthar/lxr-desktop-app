/*
 * test_hook.c
 *
 * M3 and M4 with the firmware (stage 1b spec 3.3, 4.2, 12.1): the HAL_GetTick()
 * rule in a normal pass and an immediate kit load; the tier hook during the
 * long firmware calls, menu_showSdError()'s HAL_Delay(2000), called and inside
 * a pass, and during the boot splash; TIM2 parked by every pass, and firing every
 * 6,004 cycles inside a HAL_Delay(); v0.5: a kit load inside soundengine_process() leaves
 * TIM2 masked. Each test boots without a card (fast, no files) unless it says otherwise.
 *
 * Copyright (C) 2026 Tomasz Krzywicki
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * Licensed under the GNU General Public License version 3, with the additional
 * permission and terms in NOTICE.md. See LICENSE and NOTICE.md in the root of
 * the repository.
 */
#include "stm32f7xx_hal.h"
#include "menu/menu.h"
#include "menu/screensaver.h"
#include "Preset/PresetManager.h"
#include "Soundengine/Soundengine.h"
#include "emu_test.h"

/* a wrapper that counts TIM2 bodies around the real one that emu_powerOn() installed,
 * and sorts the intervals between them: 6,004 cycles, or 204 after a block request
 * (lastRequest, which the hook of M3_fw_sd_error sets) */
static void (*realTim2)(void);
static uint64_t tim2Bodies, tim2First, tim2Last, tim2Regular, tim2AfterRequest, lastRequest;
static void countTim2(void)
{
	const uint64_t now = emu_now();
	if (!tim2Bodies++)
		tim2First = now;
	else if (now - tim2Last == 6004u)
		tim2Regular++;
	else if (now == lastRequest + 204u)
		tim2AfterRequest++;
	tim2Last = now;
	realTim2();
}

static void bootNoCard(emu_hook_t hook)
{
	emu_config_t cfg;
	emu_configDefaults(&cfg);
	cfg.cardIn = 0;
	cfg.hook = hook;
	emu_powerOn(&cfg);
	realTim2 = emu_fw.tim2;
	emu_fw.tim2 = countTim2;
	emu_runUntil(1u);
}

/* the last pass started at the time it ended: no time passed in it */
static int lastPassTookNoTime(void)
{
	emu_trailEntry_t e[EMU_TRAIL_LENGTH];
	const unsigned n = emu_trail(e, EMU_TRAIL_LENGTH);
	for (unsigned i = n; i-- > 0;)
		if (e[i].kind == EMU_TRAIL_PASS)
			return e[i].t == emu_now();
	return 0;
}

extern TIM_HandleTypeDef htim2;
/* USE_INTERRUPT_ONLY_DURING_SAVE_PROJ (config.h:30): the boot leaves TIM2 off; the
 * save and load paths start it, as this does */
static void startTim2(void *arg) { (void)arg; HAL_TIM_Base_Start_IT(&htim2); }

TEST(M3_fw_normal_pass)
{
	bootNoCard(NULL);
	emu_directCall(startTim2, NULL);
	emu_testRunMs(100);
	tim2Bodies = 0;	/* none fired so far either: the first pass parked it at once */
	for (int i = 0; i < 2000; i++)
	{
		emu_runUntil(emu_now() + 1u);
		ASSERT_TRUE(lastPassTookNoTime());
		emu_counters_t c;
		emu_getCounters(&c);
		ASSERT_TRUE(c.tickCalls <= 512u);
	}
	ASSERT_EQ(tim2Bodies, 0);	/* M4: every pass parks TIM2 before it fires (CNT 1950) */
	/* and not because it stopped: it is still started, with its update interrupt */
	ASSERT_TRUE(htim2.Instance->CR1 & TIM_CR1_CEN);
	ASSERT_TRUE(htim2.Instance->DIER & TIM_IT_UPDATE);
}

static void kitLoad(void *arg) { (void)arg; preset_loadDrumsetRam(0, 0, 1); }

TEST(M3_fw_kit_load)
{
	bootNoCard(NULL);
	const uint64_t before = emu_now();
	emu_directCall(kitLoad, NULL);	/* the immediate load: soundengine_process() after every parameter */
	ASSERT_EQ(emu_now(), before);
	emu_counters_t c;
	emu_getCounters(&c);
	ASSERT_TRUE(c.tickCalls > 100u && c.tickCalls <= 512u);	/* about 250 (spec 4.2) */
}

/* LICHOMAT v0.5, review of Task 7 (S17): a kit autoload inside a core callback runs within an
 * outer soundengine_process(), which masks TIM2's update interrupt for its seq_tick() and its
 * render; preset_loadDrumsetRam() calls soundengine_process() again after every parameter. Each
 * nested call leaves the mask as it found it: during a card operation (TIM2 started) TIM2 would
 * otherwise preempt the outer seq_tick(), and its render the posting of a record. 3 ms with TIM2
 * masked after the load: two block requests, and no TIM2 body. An outer call unmasks it at its
 * end, as before. */
static uint64_t bodiesMasked;
static int maskedAfterLoad, unmaskedAfterOuter;
static void nestedKitLoad(void *arg)
{
	(void)arg;
	HAL_TIM_Base_Start_IT(&htim2);			/* a card operation: TIM2 renders */
	__HAL_TIM_DISABLE_IT(&htim2, TIM_IT_UPDATE);	/* as the outer soundengine_process() */
	preset_loadDrumsetRam(0, 0, 1);
	maskedAfterLoad = !(htim2.Instance->DIER & TIM_IT_UPDATE);
	HAL_Delay(3);
	bodiesMasked = tim2Bodies;
	__HAL_TIM_ENABLE_IT(&htim2, TIM_IT_UPDATE);
	soundengine_process();
	unmaskedAfterOuter = (htim2.Instance->DIER & TIM_IT_UPDATE) != 0u;
	HAL_TIM_Base_Stop_IT(&htim2);
}

TEST(M3_fw_nested_kit_load)
{
	bootNoCard(NULL);
	emu_counters_t c0, c1;
	emu_getCounters(&c0);
	emu_directCall(nestedKitLoad, NULL);
	emu_getCounters(&c1);
	printf("M3_fw_nested_kit_load: masked after the load %d, %llu block requests and %llu TIM2 bodies in the 3 ms\n",
			maskedAfterLoad, (unsigned long long)(c1.blocks - c0.blocks), (unsigned long long)bodiesMasked);
	ASSERT_TRUE(c1.blocks - c0.blocks >= 2u);
	ASSERT_TRUE(maskedAfterLoad);
	ASSERT_EQ(bodiesMasked, 0);
	ASSERT_TRUE(unmaskedAfterOuter);
}

/* the hook injects a DIN byte at its 100th block call after the test zeroes
 * blockCalls, and reads the counters at the 300th: the input arrived while the
 * firmware call ran */
static uint64_t blockCalls, dinAt300;
static void injectExtra(uint64_t now, emu_hookReason_t why)
{
	if (why != EMU_HOOK_BLOCK)
		return;
	lastRequest = now;
	if (++blockCalls == 100u)
	{
		static const uint8_t clock = 0xF8;
		emu_inDin(now + 1000u, &clock, 1);
	}
	if (blockCalls == 300u)
	{
		emu_counters_t c;
		emu_getCounters(&c);
		dinAt300 = c.dinIn;
	}
}
static const double blockSec = 64.0 / 44140.625;	/* a fake device at the audio rate */
static void sdError(void *arg) { (void)arg; menu_showSdError(FR_DISK_ERR); }

TEST(M3_fw_sd_error)
{
	emu_testTierReset(8u, blockSec);
	bootNoCard(emu_testTierHook);
	emu_counters_t c0, c1;
	emu_getCounters(&c0);
	blockCalls = 0;
	emu_tier.extra = injectExtra;
	const double wall0 = emu_tier.wall;
	const uint64_t start = emu_now();
	emu_directCall(sdError, NULL);	/* TIM2 started, HAL_Delay(2000) (menu.c:1996, :2041) */
	emu_getCounters(&c1);
	const double blocks = (double)(c1.blocks - c0.blocks);
	ASSERT_TRUE(emu_now() - start >= 2000u * EMU_CYCLES_PER_MS);
	ASSERT_NEAR(blocks, 1379.4, 1.5);					/* 1,379 blocks inside one call (spec 3.3: about 1,378) */
	ASSERT_NEAR((double)blockCalls, blocks, 0.5);		/* the hook ran at each of them */
	ASSERT_NEAR(emu_tier.wall - wall0, 2.0, 0.02);		/* paced by the ring in real time */
	ASSERT_EQ(c1.underruns, c0.underruns);				/* TIM2 renders every block */
	ASSERT_EQ(dinAt300, c0.dinIn + 1u);					/* the hook's input arrived during the call */
	ASSERT_EQ(c1.passes, c0.passes);					/* no pass inside a direct call */
	/* M4: TIM2 fires every 6,004 cycles inside the HAL_Delay(), and 204 after each request */
	ASSERT_TRUE(tim2Bodies > 70000u);
	ASSERT_NEAR((double)(tim2Last - tim2First) / (double)(tim2Bodies - 1u), 6004.0, 300.0);
	/* exactly: each interval is 6,004 cycles, or ends 204 after a request (the mean,
	 * 313,181 / 53, would be the same for any period from 5,906 to 6,018 cycles) */
	ASSERT_EQ(tim2Regular + tim2AfterRequest, tim2Bodies - 1u);
	ASSERT_NEAR((double)tim2AfterRequest, blocks, 1.0);
}

static void nearTimeout(void *arg) { (void)arg; screensaver_timer = 2u * 60u * 1000u - 50u; }

/* The longest pass, from a hook that copies the trail: the start of the pass that
 * runs now is the trail's last EMU_TRAIL_PASS entry, which the first hook in it
 * still finds; the pass lasts at least to the last hook in it. */
static uint64_t passStart, longStart, longLength, dinAtLongEnd;
/* A block hook comes at its request's body (spec 3.3): the trail's last block
 * body is at the hook's time. usb_flushMidi() holds PRIMASK around a paid
 * HAL_GetTick(), and a body released there was hooked up to 248 us late. */
static unsigned blockHooksSeen, lateBlockHooks;
static void longPassExtra(uint64_t now, emu_hookReason_t why)
{
	emu_trailEntry_t e[EMU_TRAIL_LENGTH];
	const unsigned n = emu_trail(e, EMU_TRAIL_LENGTH);
	for (unsigned i = n; i-- > 0;)
		if (e[i].kind == EMU_TRAIL_PASS)
		{
			passStart = e[i].t;
			break;
		}
	if (why == EMU_HOOK_BLOCK)
	{
		blockHooksSeen++;
		for (unsigned i = n; i-- > 0;)
			if (e[i].kind == EMU_TRAIL_BODY && e[i].arg == EMU_SRC_BLOCK)
			{
				lateBlockHooks += e[i].t != now;
				break;
			}
	}
	injectExtra(now, why);
	if (emu_inPass() && now - passStart > longLength)
	{
		longStart = passStart;
		longLength = now - passStart;
		emu_counters_t c;
		emu_getCounters(&c);
		dinAtLongEnd = c.dinIn;		/* at the last hook in the longest pass */
	}
}

TEST(M3_fw_screensaver)
{
	emu_testTierReset(8u, blockSec);
	bootNoCard(emu_testTierHook);
	emu_directCall(nearTimeout, NULL);	/* the test hook of spec 5.3: near its 2-minute timeout */
	emu_testRunMs(200);
	ASSERT_EQ(screensaver_Active, 1);	/* it started */
	emu_tier.extra = longPassExtra;
	const uint64_t pressAt = emu_now();
	emu_inButton(pressAt, 1u, 1);		/* voice 1 wakes it */
	emu_inButton(pressAt + 50u * EMU_CYCLES_PER_MS, 1u, 0);
	emu_testRunMs(20);
	/* v0.14: the wake is over in the pass that sees the press. It waited for the end of the
	 * screensaver's SCREENSAVER_PROCESS_SPEED step (500 ms), 350 ms of it for this press; the
	 * specs' 361-465 ms (3.3) were other presses. */
	ASSERT_EQ(screensaver_Active, 0);
	ASSERT_TRUE(longLength < EMU_CYCLES_PER_MS);

	/* The screensaver again, and a card that cannot be read is put in: menu_showSdError() wakes
	 * the display and waits in HAL_Delay(2000), inside one pass. */
	emu_directCall(nearTimeout, NULL);
	emu_testRunMs(200);
	ASSERT_EQ(screensaver_Active, 1);
	emu_counters_t c0, c1;
	emu_getCounters(&c0);
	const uint64_t timeHooks0 = emu_tier.timeHooks;
	const double wall0 = emu_tier.wall;
	blockCalls = 0;
	blockHooksSeen = 0;
	longLength = 0;
	const uint64_t cardAt = emu_now();
	emu_inCard(cardAt, 1);
	emu_testRunMs(2500);
	ASSERT_EQ(screensaver_Active, 0);
	ASSERT_TRUE(longStart >= cardAt && longStart - cardAt < EMU_CYCLES_PER_MS);
	ASSERT_NEAR((double)longLength / EMU_CYCLES_PER_MS, 2000.0, 2.0);
	/* the hook ran once per ms throughout that pass, and nowhere else */
	ASSERT_NEAR((double)(emu_tier.timeHooks - timeHooks0), (double)longLength / EMU_CYCLES_PER_MS, 2.0);
	ASSERT_TRUE(emu_tier.wall - wall0 > 2.49);	/* the blocks were paced throughout */
	ASSERT_TRUE(blockHooksSeen > 1700u);		/* about 1,724 in 2.5 s */
	ASSERT_EQ(lateBlockHooks, 0);
	emu_getCounters(&c1);
	ASSERT_EQ(c1.underruns, c0.underruns);
	ASSERT_EQ(dinAt300, c0.dinIn + 1u);
	/* the byte injected at the 100th block, about 145 ms into the pass, arrived in it */
	ASSERT_EQ(dinAtLongEnd, c0.dinIn + 1u);
	const uint64_t passes = c1.passes;
	emu_testRunMs(100);
	emu_getCounters(&c1);
	ASSERT_TRUE(c1.passes - passes > 300u);	/* the passes go on */
}

TEST(M3_fw_splash_paced)
{
	char card[512];
	emu_testCard(card, sizeof card, 120);
	emu_testTierReset(8u, blockSec);
	emu_config_t cfg;
	emu_configDefaults(&cfg);
	cfg.cardDir = card;
	cfg.hook = emu_testTierHook;
	emu_testBoot(&cfg);
	/* the wall clock followed the virtual clock to the codec start: the splash showed 1 s */
	ASSERT_NEAR(emu_tier.wall, 1.0, 0.002);
}

TEST_MAIN()
