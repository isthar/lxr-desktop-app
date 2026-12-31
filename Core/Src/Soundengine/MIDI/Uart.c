/*
 * MidiUart.c
 *
 * Copyright (C) 2012-2026 Erica Synths
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * This file is part of the LXR firmware. It is licensed under the GNU General
 * Public License version 3, with the additional permission and terms in
 * NOTICE.md. See LICENSE and NOTICE.md in the root of the repository.
 */

#include <Soundengine/MIDI/CortexParser.h>
#include "stm32f7xx_hal.h"
#include "Soundengine/MIDI/MidiParser.h"
#include "Soundengine/MIDI/Uart.h"
#include "Soundengine/FIFO.h"
#include "Soundengine/config.h"
#include "Soundengine/Sequencer/seq_platform.h"
#include "main.h"

#include <stdint.h>

 /* USART2 MIDI configured as follow:
	 - BaudRate = 31250 baud
	 - Word Length = 8 Bits
	 - One Stop Bit
	 - No parity
	 - Hardware flow control disabled (RTS and CTS signals)
	 - Receive and transmit enabled
*/
//-----------------------------------------------------------------------------
//we need a TX and RX FIFO for every uart

static Fifo fifo_midiTx;
static Fifo fifo_midiRx;
//LICHOMAT v0.5: each received byte's stamp (DWT >> 8) at the byte's FIFO index (plan v0.5, S9)
static volatile uint16_t uart_midiRxStamp[BUFFER_SIZE];

static Fifo fifo_frontTx;
static FifoBig fifo_frontRx; //we use a bigger fifo here because we have lots of data coming in for the preset
						//todo test if necessary!
//-----------------------------------------------------------------------------
void uart_clearFrontFifo()
{
	fifo_clear(&fifo_frontTx);
	fifoBig_clear(&fifo_frontRx);
}
//-----------------------------------------------------------------------------
void USART3_IRQHandler(void)
{
	//LICHOMAT: the time stamp first, as close to the arrival of the byte as possible
	const uint32_t stamp = seqp_stamp();
	uint32_t isrflags = READ_REG((&huart3)->Instance->ISR);
	uint8_t data = 0;
	
  //if Receive interrupt (rx not empty)
	__HAL_UART_CLEAR_OREFLAG(&huart3);

	if ((isrflags & USART_ISR_RXNE) != RESET)
	{
		// UART_Receive_IT(huart);
		data = (uint8_t)(USART3->RDR & (uint16_t)0xFF);

		//LICHOMAT (D8): realtime bytes, Song Position Pointers and Program Changes go to the
		//DIN sync queue with the stamp (N14); every byte also goes to the RX FIFO below, for
		//the MIDI parser
		seqp_dinByteIn(data, stamp);

		// put the received data in the RX midi buffer
    // fifo_bufferIn(&fifo_midiRx, data);
    uart_midiRxStamp[fifo_midiRx.write] = (uint16_t)(stamp >> 8);	//LICHOMAT v0.5: before fifo_bufferIn() moves the write index
    if (fifo_bufferIn(&fifo_midiRx, data) == 0)
    {
    }
	}

	//uint8_t test = ;// __HAL_UART_GET_IT(&huart2, UART_IT_TXE);
	if ((isrflags & USART_ISR_TXE) != RESET)
	{
    if (fifo_bufferOut(&fifo_midiTx,&data) == 1) // If there is data in the output buffer to send
    {
      USART3->TDR = (data & (uint16_t)0x01FF);
    }
    else // If buffer empty
    {
      // Disable Transmit Data Register empty interrupt
      __HAL_UART_DISABLE_IT(&huart3,UART_IT_TXE);
    }
	}
}

//-----------------------------------------------------------------------------
//LICHOMAT (D8): only seq_tick() parses the received bytes, at most maxBytes per call
void uart_processMidi(uint8_t maxBytes)
{
	uint8_t data;
	//LICHOMAT v0.5: the byte's stamp, read once the write index covers the byte and before
	//fifo_bufferOut() frees its slot (plan v0.5 P8, S9)
	while(maxBytes-- && (fifo_midiRx.read != fifo_midiRx.write))
	{
		midiParser_rxStamp = uart_midiRxStamp[fifo_midiRx.read];
		fifo_bufferOut(&fifo_midiRx, &data);
		midiParser_parseUartData(data);
	}
}

//-----------------------------------------------------------------------------
uint8_t uart_midiWaiting(void)
{
	return fifo_midiRx.read != fifo_midiRx.write;
}
//-----------------------------------------------------------------------------
void uart_sendMidi(MidiMsg msg)
{
	//LICHOMAT v0.13: the interrupt enabled once for the message's bytes: the register is on a slow bus
	fifo_bufferIn(&fifo_midiTx, msg.status);
	if(msg.bits.length) {
		fifo_bufferIn(&fifo_midiTx, msg.data1);
		if(msg.bits.length > 1)
			fifo_bufferIn(&fifo_midiTx, msg.data2);
	}
	__HAL_UART_ENABLE_IT(&huart3, UART_IT_TXE);
}
//-----------------------------------------------------------------------------
void uart_sendMidiByte(uint8_t data)
{
	//put data in the output fifo
	fifo_bufferIn(&fifo_midiTx,data);

	//enable Transmit Data Register empty interrupt
	__HAL_UART_ENABLE_IT(&huart3, UART_IT_TXE);

};
//-----------------------------------------------------------------------------
void uart_processFront()
{
#if UART_DEBUG_ECHO_MODE
	uint8_t data;
	if(fifoBig_bufferOut(&fifo_frontRx,&data))
	{
		//echo back received data
		uart_sendFrontpanelByte(data);
	}
#else
	uint8_t data;
	if(fifoBig_bufferOut(&fifo_frontRx,&data))
	{
		frontParser_parseUartData(data);
	}
#endif
}
//-----------------------------------------------------------------------------
#include "frontPanelParser_ui.h"
void uart_sendFrontpanelByte(uint8_t data)
{

#if 1
	frontPanel_parseData(data);
#else
	//do not send anything besides sysex data while sysex mode is active!
	if(frontParser_sysexActive == 0)
	{
		//put data in the output fifo
		fifo_bufferIn(&fifo_frontTx,data);

		//enable Transmit Data Register empty interrupt
	//	USART_ITConfig(USART3, USART_IT_TXE, ENABLE);
	}
#endif
};
//-----------------------------------------------------------------------------
void uart_sendFrontpanelSysExByte(uint8_t data)
{
	//put data in the output fifo
	fifo_bufferIn(&fifo_frontTx,data);

	//enable Transmit Data Register empty interrupt
	//USART_ITConfig(USART3, USART_IT_TXE, ENABLE);
}
//-----------------------------------------------------------------------------
void initMidiUart()
{
	//init the fifo
	fifo_init(&fifo_midiTx);
	fifo_init(&fifo_midiRx);

	/*
	 * UART2, APB1
	 *
	 */
#if 0

	USART_InitTypeDef USART_InitStructure;
	GPIO_InitTypeDef GPIO_InitStructure;
	USART_ClockInitTypeDef USART_ClockInitStructure;

	RCC_AHB1PeriphClockCmd(RCC_AHB1Periph_GPIOA, ENABLE); // Enable GPIOA on APB1 peripheral clock
    RCC_APB1PeriphClockCmd(RCC_APB1Periph_USART2, ENABLE); // Enable USART2 Clock

    //Set USART2 Rx (PA.03) as AF push-pull
    GPIO_InitStructure.GPIO_Pin 	= GPIO_Pin_3;
    GPIO_InitStructure.GPIO_Mode 	= GPIO_Mode_AF ;
    GPIO_InitStructure.GPIO_Speed 	= GPIO_Speed_50MHz;
    GPIO_InitStructure.GPIO_OType	= GPIO_OType_PP;
    GPIO_InitStructure.GPIO_PuPd	= GPIO_PuPd_DOWN;

    GPIO_Init(GPIOA, &GPIO_InitStructure);

    //TX pin
    GPIO_InitStructure.GPIO_Pin 	= GPIO_Pin_2;
    GPIO_InitStructure.GPIO_Mode 	= GPIO_Mode_AF ;
    GPIO_InitStructure.GPIO_Speed 	= GPIO_Speed_50MHz;
    GPIO_InitStructure.GPIO_OType	= GPIO_OType_OD;
    GPIO_InitStructure.GPIO_PuPd	= GPIO_PuPd_UP;
    GPIO_Init(GPIOA, &GPIO_InitStructure);

    //configure AF
    GPIO_PinAFConfig(GPIOA,GPIO_PinSource2 ,GPIO_AF_USART2);
    GPIO_PinAFConfig(GPIOA,GPIO_PinSource3 ,GPIO_AF_USART2);

    //uart clock
    USART_ClockStructInit(&USART_ClockInitStructure);
    USART_ClockInit(USART2, &USART_ClockInitStructure);

    //init the uart
	USART_InitStructure.USART_BaudRate = 31250;
	USART_InitStructure.USART_WordLength = USART_WordLength_8b;
	USART_InitStructure.USART_StopBits = USART_StopBits_1;
	USART_InitStructure.USART_Parity = USART_Parity_No;
	USART_InitStructure.USART_HardwareFlowControl = USART_HardwareFlowControl_None;
	USART_InitStructure.USART_Mode = USART_Mode_Rx | USART_Mode_Tx;

	USART_Init(USART2, &USART_InitStructure); // Now do the setup

	//Enable USART2
	USART_Cmd(USART2, ENABLE);

	//Enable inmterrupt
	//configure NVIC
	NVIC_InitTypeDef NVIC_InitStructure;
	//select NVIC channel to configure
	NVIC_InitStructure.NVIC_IRQChannel = USART2_IRQn;
	//set priority to lowest
	NVIC_InitStructure.NVIC_IRQChannelPreemptionPriority = 0x0F;
	//set subpriority to lowest
	NVIC_InitStructure.NVIC_IRQChannelSubPriority = 0x0F;
	//enable IRQ channel
	NVIC_InitStructure.NVIC_IRQChannelCmd = ENABLE;
	//update NVIC registers
	NVIC_Init(&NVIC_InitStructure);
	//disable Transmit Data Register empty interrupt
	USART_ITConfig(USART2, USART_IT_TXE, DISABLE);
	//enable Receive Data register not empty interrupt
	USART_ITConfig(USART2, USART_IT_RXNE, ENABLE);
#endif
}
//-------------------------------------------------------------------------------------------

void initFrontpanelUart()
{
	//fifo init
	fifo_init(&fifo_frontTx);
	fifoBig_init(&fifo_frontRx);
	/*
	 * UART3, APB1
	 * (PB10 TX, PB11 RX)
	 *
	 */

#if 0

	USART_InitTypeDef USART_InitStructure;
	GPIO_InitTypeDef GPIO_InitStructure;
	USART_ClockInitTypeDef USART_ClockInitStructure;

	RCC_AHB1PeriphClockCmd(RCC_AHB1Periph_GPIOB, ENABLE); // Enable GPIOD on APB1 peripheral clock
    RCC_APB1PeriphClockCmd(RCC_APB1Periph_USART3, ENABLE); // Enable USART3 Clock

    //Set USART3 Rx (PB.11) as AF push-pull
    GPIO_InitStructure.GPIO_Pin 	= GPIO_Pin_11;
    GPIO_InitStructure.GPIO_Mode 	= GPIO_Mode_AF ;
    GPIO_InitStructure.GPIO_Speed 	= GPIO_Speed_50MHz;
    GPIO_InitStructure.GPIO_OType	= GPIO_OType_PP;
    GPIO_InitStructure.GPIO_PuPd	= GPIO_PuPd_DOWN;

    GPIO_Init(GPIOB, &GPIO_InitStructure);

    //TX pin
    GPIO_InitStructure.GPIO_Pin 	= GPIO_Pin_10;
    GPIO_InitStructure.GPIO_Mode 	= GPIO_Mode_AF ;
    GPIO_InitStructure.GPIO_Speed 	= GPIO_Speed_50MHz;
    GPIO_InitStructure.GPIO_OType	= GPIO_OType_PP;
    GPIO_InitStructure.GPIO_PuPd	= GPIO_PuPd_NOPULL;
    GPIO_Init(GPIOB, &GPIO_InitStructure);

    //configure AF
    GPIO_PinAFConfig(GPIOB,GPIO_PinSource11 ,GPIO_AF_USART3);
    GPIO_PinAFConfig(GPIOB,GPIO_PinSource10,GPIO_AF_USART3);

    //uart clock
    USART_ClockStructInit(&USART_ClockInitStructure);
    USART_ClockInit(USART3, &USART_ClockInitStructure);

    //init the uart
	//USART_InitStructure.USART_BaudRate = 38400UL;
    //USART_InitStructure.USART_BaudRate = 1000000UL;
    USART_InitStructure.USART_BaudRate = 500000UL;

	USART_InitStructure.USART_WordLength = USART_WordLength_8b;
	USART_InitStructure.USART_StopBits = USART_StopBits_1;
	USART_InitStructure.USART_Parity = USART_Parity_No;
	USART_InitStructure.USART_HardwareFlowControl = USART_HardwareFlowControl_None;
	USART_InitStructure.USART_Mode = USART_Mode_Rx | USART_Mode_Tx;

	USART_Init(USART3, &USART_InitStructure); // Now do the setup

	//Enable USART3
	USART_Cmd(USART3, ENABLE);

	//Enable inmterrupt
	//configure NVIC
	NVIC_InitTypeDef NVIC_InitStructure;
	//select NVIC channel to configure
	NVIC_InitStructure.NVIC_IRQChannel = USART3_IRQn;
	//set priority to lowest
	NVIC_InitStructure.NVIC_IRQChannelPreemptionPriority = 0x0F;
	//set subpriority to lowest
	NVIC_InitStructure.NVIC_IRQChannelSubPriority = 0x0F;
	//enable IRQ channel
	NVIC_InitStructure.NVIC_IRQChannelCmd = ENABLE;
	//update NVIC registers
	NVIC_Init(&NVIC_InitStructure);
	//disable Transmit Data Register empty interrupt
	USART_ITConfig(USART3, USART_IT_TXE, DISABLE);
	//enable Receive Data register not empty interrupt
	USART_ITConfig(USART3, USART_IT_RXNE, ENABLE);
#endif
}
