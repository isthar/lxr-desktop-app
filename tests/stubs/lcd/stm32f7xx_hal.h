/*
 * stm32f7xx_hal.h (stubs/lcd)
 *
 * The host stand-in for the HAL in tests/stubs/ with what test_lcd.c needs on top for the
 * firmware's menu.c, lcd.c and screensaver.c: the port of the display's pins, the delays, and the
 * string functions a byte at a time.
 *
 * Each use of the port and of the cycle counter is a call into the test. There the model of the
 * display looks at the pins as the last access left them, and time goes on.
 *
 * Copyright (C) 2026 Tomasz Krzywicki
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * Licensed under the GNU General Public License version 3, with the additional
 * permission and terms in NOTICE.md. See LICENSE and NOTICE.md in the root of
 * the repository.
 */
#ifndef HOST_LCD_STM32F7XX_HAL_H_
#define HOST_LCD_STM32F7XX_HAL_H_

#include "../stm32f7xx_hal.h"

typedef struct { volatile uint32_t ODR, BSRR; } GPIO_TypeDef;
GPIO_TypeDef *lcdTest_port(void);
DWT_Type *lcdTest_dwt(void);
#define GPIOE (lcdTest_port())
#undef DWT
#define DWT (lcdTest_dwt())

#define GPIO_PIN_7 0x0080u
#define GPIO_PIN_8 0x0100u
#define GPIO_PIN_9 0x0200u
#define GPIO_PIN_10 0x0400u
#define GPIO_PIN_11 0x0800u
#define GPIO_PIN_12 0x1000u

void HAL_Delay(uint32_t ms);
HAL_StatusTypeDef HAL_TIM_Base_Start(TIM_HandleTypeDef *htim);
HAL_StatusTypeDef HAL_TIM_Base_Stop(TIM_HandleTypeDef *htim);

/* only the firmware files (CMakeLists.txt): an interrupt may come between any two bytes */
#ifdef LCD_TEST_FIRMWARE
void *lcdTest_copy(void *to, const void *from, size_t n);
void *lcdTest_fill(void *to, int byte, size_t n);
char *lcdTest_text(char *to, const char *from);
#undef memcpy
#undef memset
#undef strcpy
#define memcpy(to, from, n) lcdTest_copy((to), (from), (n))
#define memset(to, byte, n) lcdTest_fill((to), (byte), (n))
#define strcpy(to, from) lcdTest_text((to), (from))
#endif

#endif /* HOST_LCD_STM32F7XX_HAL_H_ */
