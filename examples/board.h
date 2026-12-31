/*
 * Pins, timers and clock of the examples, per chip. Change them to match your
 * circuit; doc/API.md lists what is possible.
 */
#ifndef BOARD_H
#define BOARD_H

#include <avr/interrupt.h>
#include <avr/io.h>

#include "dcc.h"

#if defined(__AVR_ARCH__) && __AVR_ARCH__ >= 100        /* ATmega4809, AVR DD */

#define BOARD_CAPTURE_VECT  TCB0_INT_vect
#define BOARD_RAILCOM_VECT  TCB1_INT_vect
#define BOARD_RAILCOM_PIN   DCC_PIN(A, 0)
#define BOARD_ACK_PIN       DCC_PIN(D, 4)
#define BOARD_EVENT_CHANNEL 2                   /* 2 or 3 for ports C and D */
#ifdef EXAMPLE_ZCD
#define BOARD_INPUT_PIN     DCC_PIN(C, 2)
#else
#define BOARD_INPUT_PIN     DCC_PIN(D, 5)
#endif

static inline void board_clock(void)
{
#if defined(__AVR_ATmega4809__)
    /* 16 MHz; the FREQSEL fuse must select 16 MHz */
    _PROTECTED_WRITE(CLKCTRL.MCLKCTRLB, 0);
#else
    _PROTECTED_WRITE(CLKCTRL.OSCHFCTRLA, CLKCTRL_FRQSEL_24M_gc);
#endif
}

#else                                                   /* classic AVR */

/* Timer 1 with its input capture pin: exact edge times. */
#define BOARD_CAPTURE_VECT  TIMER1_CAPT_vect
#define BOARD_RAILCOM_VECT  TIMER1_COMPA_vect
#define BOARD_ACK_PIN       DCC_PIN(D, 4)
#define BOARD_EVENT_CHANNEL 0
#if defined(__AVR_ATmega8515__)
#define BOARD_INPUT_PIN     DCC_PIN(E, 0)
#elif defined(__AVR_ATmega328PB__)
#define BOARD_INPUT_PIN     DCC_PIN(B, 0)
#else
#define BOARD_INPUT_PIN     DCC_PIN(D, 6)
#endif
#if DCC_HAS_RAILCOM
#define BOARD_RAILCOM_PIN   DCC_PIN(D, 1)
#else
#define BOARD_RAILCOM_PIN   DCC_PIN_NONE
#endif

static inline void board_clock(void) { }                /* set by fuses */

#endif

#endif
