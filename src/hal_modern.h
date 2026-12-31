/*
 * Hardware layer for ATmega4809 and AVR DD.
 *
 * Input: port pin or zero-cross detector -> event system -> TCB in capture
 * mode. The TCB runs freely and stores the time of one edge direction; after
 * each edge the direction is changed. A second TCB makes the RailCom and ACK
 * timing.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#ifndef HAL_MODERN_H
#define HAL_MODERN_H

#include <avr/interrupt.h>
#include <avr/io.h>
#include <avr/pgmspace.h>
#include <util/atomic.h>

#define HAL_ATOMIC      ATOMIC_BLOCK(ATOMIC_RESTORESTATE)
#define hal_barrier()   __asm__ __volatile__("" ::: "memory")

#if defined(TCB4)
#define HAL_TCB_COUNT 5
#elif defined(TCB3)
#define HAL_TCB_COUNT 4
#elif defined(TCB2)
#define HAL_TCB_COUNT 3
#else
#define HAL_TCB_COUNT 2
#endif

/* CLK_PER / 2; the enumerator has a different name on 4809 and DD */
#define HAL_TCB_RUN     ((1 << 1) | TCB_ENABLE_bm)

#define HAL_PORT(pin)   ((PORT_t *)&PORTA + ((pin) >> 3))
#define HAL_BIT(pin)    ((uint8_t)(1 << ((pin) & 7)))

#if DCC_USE_ZCD && !defined(ZCD3)
#error "the zero-cross libraries need an AVR DD"
#endif

static inline void hal_pin_write(dcc_pin_t pin, bool on)
{
    if (on)
        HAL_PORT(pin)->OUTSET = HAL_BIT(pin);
    else
        HAL_PORT(pin)->OUTCLR = HAL_BIT(pin);
    HAL_PORT(pin)->DIRSET = HAL_BIT(pin);
}

/* ---- Edge input ---- */

static inline bool hal_capture_due(const dcc_t *d)
{
    return d->hal.capture->INTFLAGS & TCB_CAPT_bm;
}

static inline bool hal_capture(dcc_t *d, uint16_t *now)
{
    TCB_t *t = d->hal.capture;

    *now = t->CCMP;                     /* also clears the flag */
    t->EVCTRL ^= TCB_EDGE_bm;
    return true;
}

static inline void hal_capture_irq_off(dcc_t *d)
{
    d->hal.capture->INTCTRL = 0;
}

static inline void hal_input_enable(bool on)
{
#if DCC_USE_ZCD
    ZCD3.CTRLA = on ? ZCD_ENABLE_bm : 0;
#else
    (void)on;
#endif
}

/* ---- Timer ---- */

#if DCC_HAS_TIMER

static inline uint16_t hal_now(const dcc_t *d)
{
    uint16_t now;
    ATOMIC_BLOCK(ATOMIC_RESTORESTATE) {
        now = d->hal.capture->CNT;
    }
    return now;
}

static inline void hal_timer_stop(dcc_t *d)
{
    d->hal.timer->CTRLA = 0;
    d->hal.timer->INTFLAGS = TCB_CAPT_bm;
}

/* Interrupts are off when these are called. */
static inline void hal_timer_at(dcc_t *d, uint16_t when)
{
    TCB_t *t = d->hal.timer;
    int16_t wait = (int16_t)(when - hal_now(d));

    if (wait < 4)
        wait = 4;
    t->CTRLA = 0;
    t->CNT = 0;
    t->CCMP = (uint16_t)wait;
    t->INTFLAGS = TCB_CAPT_bm;
    t->CTRLA = HAL_TCB_RUN;
}

static inline bool hal_timer_due(const dcc_t *d)
{
    return d->hal.timer->INTFLAGS & TCB_CAPT_bm;
}

static inline void hal_timer_irq_off(dcc_t *d)
{
    d->hal.timer->INTCTRL = 0;
}

#endif

/* ---- UART ---- */

#if DCC_HAS_RAILCOM

#define HAL_UART_BAUD   ((uint16_t)((8ULL * F_CPU + 125000UL) / 250000UL))  /* CLK2X */

static inline bool hal_uart_ready(const dcc_t *d)
{
    return d->hal.uart->STATUS & USART_DREIF_bm;
}

static inline void hal_uart_put(dcc_t *d, uint8_t b)
{
    while (!hal_uart_ready(d)) { }
    d->hal.uart->TXDATAL = b;
}

typedef struct { uint8_t pin, uart, mask, route; } hal_uart_pin_t;

static inline bool hal_uart_init(dcc_t *d)
{
    static const hal_uart_pin_t table[] PROGMEM = {
        { DCC_PIN(A, 0), 0, PORTMUX_USART0_gm, PORTMUX_USART0_DEFAULT_gc },
        { DCC_PIN(A, 4), 0, PORTMUX_USART0_gm, PORTMUX_USART0_ALT1_gc },
        { DCC_PIN(C, 0), 1, PORTMUX_USART1_gm, PORTMUX_USART1_DEFAULT_gc },
#if defined(__AVR_ATmega4809__)
        { DCC_PIN(C, 4), 1, PORTMUX_USART1_gm, PORTMUX_USART1_ALT1_gc },
        { DCC_PIN(F, 0), 2, PORTMUX_USART2_gm, PORTMUX_USART2_DEFAULT_gc },
        { DCC_PIN(F, 4), 2, PORTMUX_USART2_gm, PORTMUX_USART2_ALT1_gc },
        { DCC_PIN(B, 0), 3, PORTMUX_USART3_gm, PORTMUX_USART3_DEFAULT_gc },
        { DCC_PIN(B, 4), 3, PORTMUX_USART3_gm, PORTMUX_USART3_ALT1_gc },
#else
        { DCC_PIN(A, 2), 0, PORTMUX_USART0_gm, PORTMUX_USART0_ALT2_gc },
        { DCC_PIN(D, 4), 0, PORTMUX_USART0_gm, PORTMUX_USART0_ALT3_gc },
        { DCC_PIN(C, 1), 0, PORTMUX_USART0_gm, PORTMUX_USART0_ALT4_gc },
        { DCC_PIN(D, 6), 1, PORTMUX_USART1_gm, PORTMUX_USART1_ALT2_gc },
#endif
    };
    dcc_pin_t pin = d->config->railcom_pin;

    for (uint8_t i = 0; i < sizeof table / sizeof table[0]; i++) {
        if (pgm_read_byte(&table[i].pin) != pin)
            continue;
        PORTMUX.USARTROUTEA = (PORTMUX.USARTROUTEA & (uint8_t)~pgm_read_byte(&table[i].mask)) |
                              pgm_read_byte(&table[i].route);
        d->hal.uart = &USART0 + pgm_read_byte(&table[i].uart);
        hal_pin_write(pin, true);
        d->hal.uart->BAUD = HAL_UART_BAUD;
        d->hal.uart->CTRLC = USART_CHSIZE_8BIT_gc;
        d->hal.uart->CTRLB = USART_TXEN_bm | USART_RXMODE_CLK2X_gc;
        return true;
    }
    return false;
}
#endif

/* ---- Start and stop ---- */

/* Pins that exist, per port */
#if defined(__AVR_ATmega4809__)
#define HAL_PINS { 0xFF, 0x3F, 0xFF, 0xFF, 0x0F, 0x7F }
#elif defined(__AVR_AVR16DD14__) || defined(__AVR_AVR32DD14__) || defined(__AVR_AVR64DD14__)
#define HAL_PINS { 0x03, 0x00, 0x0E, 0xF0, 0x00, 0xC0 }
#elif defined(__AVR_AVR16DD20__) || defined(__AVR_AVR32DD20__) || defined(__AVR_AVR64DD20__)
#define HAL_PINS { 0xFF, 0x00, 0x0E, 0xF0, 0x00, 0xC0 }
#elif defined(__AVR_AVR16DD28__) || defined(__AVR_AVR32DD28__) || defined(__AVR_AVR64DD28__)
#define HAL_PINS { 0xFF, 0x00, 0x0F, 0xFE, 0x00, 0xC3 }
#elif defined(__AVR_AVR16DD32__) || defined(__AVR_AVR32DD32__) || defined(__AVR_AVR64DD32__)
#define HAL_PINS { 0xFF, 0x00, 0x0F, 0xFE, 0x00, 0xFF }
#else
#error "device not supported"
#endif

static inline bool hal_pin_exists(dcc_pin_t pin)
{
    static const uint8_t pins[6] PROGMEM = HAL_PINS;
    uint8_t port = pin >> 3;

    return port < 6 && (pgm_read_byte(&pins[port]) & HAL_BIT(pin));
}

static inline dcc_result_t hal_init(dcc_t *d)
{
    const dcc_config_t *c = d->config;
    dcc_pin_t in = c->input_pin;
    uint8_t generator, user;
    TCB_t *t;

    if (!hal_pin_exists(in) || in == c->railcom_pin)
        return DCC_ERR_PIN;
    if (c->capture_timer >= HAL_TCB_COUNT)
        return DCC_ERR_TIMER;
#if DCC_USE_ZCD
    if (in != DCC_PIN(C, 2) || c->event_channel > 5)
        return DCC_ERR_PIN;
    generator = EVSYS_CHANNEL0_ZCD3_gc;
#else
    /* Two channels per pair of ports: 0/1 for A and B, 2/3 for C and D, ... */
    if ((c->event_channel ^ (in >> 3)) & 0xFE)
        return DCC_ERR_PIN;
    generator = 0x40 | (in & 0x0F);     /* odd ports: 0x48.. */
#endif

#if DCC_HAS_ACK
    if (c->ack_pin != DCC_PIN_NONE) {
        if (!hal_pin_exists(c->ack_pin) || c->ack_pin == in ||
            (c->ack_pin2 != DCC_PIN_NONE && (!hal_pin_exists(c->ack_pin2) || c->ack_pin2 == in)))
            return DCC_ERR_PIN;
    }
#endif
#if DCC_HAS_TIMER
    if (c->railcom_pin != DCC_PIN_NONE || c->ack_pin != DCC_PIN_NONE) {
        if (c->railcom_timer >= HAL_TCB_COUNT || c->railcom_timer == c->capture_timer)
            return DCC_ERR_TIMER;
        t = &TCB0 + c->railcom_timer;
        d->hal.timer = t;
        t->CTRLA = 0;
        t->CTRLB = TCB_CNTMODE_INT_gc;
        t->EVCTRL = 0;
        t->INTFLAGS = TCB_CAPT_bm;
#ifndef DCC_BOOT
        t->INTCTRL = TCB_CAPT_bm;
#endif
    }
#endif
#if DCC_HAS_RAILCOM
    if (c->railcom_pin != DCC_PIN_NONE) {
        if (F_CPU < 4000000UL)
            return DCC_ERR_CLOCK;
        if (!hal_pin_exists(c->railcom_pin) || !hal_uart_init(d))
            return DCC_ERR_PIN;
    }
#endif
#if DCC_HAS_ACK
    if (c->ack_pin != DCC_PIN_NONE) {
        hal_pin_write(c->ack_pin, false);
        if (c->ack_pin2 != DCC_PIN_NONE)
            hal_pin_write(c->ack_pin2, false);
    }
#endif

    HAL_PORT(in)->DIRCLR = HAL_BIT(in);
#if DCC_USE_ZCD
    PORTC.PIN2CTRL = PORT_ISC_INPUT_DISABLE_gc;
    hal_input_enable(true);
#endif

    user = c->event_channel + 1;
#if defined(__AVR_ATmega4809__)
    (&EVSYS.CHANNEL0)[c->event_channel] = generator;
    (&EVSYS.USERTCB0)[c->capture_timer] = user;
#else
    (&EVSYS.CHANNEL0)[c->event_channel] = generator;
    (&EVSYS.USERTCB0CAPT)[c->capture_timer * 2] = user;
#endif

    t = &TCB0 + c->capture_timer;
    d->hal.capture = t;
    t->CTRLA = 0;
    t->CTRLB = TCB_CNTMODE_CAPT_gc;
    t->CNT = 0;
    t->EVCTRL = TCB_CAPTEI_bm | TCB_FILTER_bm;
    t->INTFLAGS = TCB_CAPT_bm;
#ifndef DCC_BOOT
    t->INTCTRL = TCB_CAPT_bm;
#endif
    t->CTRLA = HAL_TCB_RUN;
    return DCC_OK;
}

static inline void hal_stop(dcc_t *d)
{
    const dcc_config_t *c = d->config;

    d->hal.capture->INTCTRL = 0;
    d->hal.capture->CTRLA = 0;
    d->hal.capture->EVCTRL = 0;
    d->hal.capture->INTFLAGS = TCB_CAPT_bm;
    (&EVSYS.CHANNEL0)[c->event_channel] = 0;
#if defined(__AVR_ATmega4809__)
    (&EVSYS.USERTCB0)[c->capture_timer] = 0;
#else
    (&EVSYS.USERTCB0CAPT)[c->capture_timer * 2] = 0;
#endif
    hal_input_enable(false);
#if DCC_HAS_TIMER
    if (d->hal.timer) {
        d->hal.timer->INTCTRL = 0;
        hal_timer_stop(d);
    }
#endif
#if DCC_HAS_RAILCOM
    if (d->hal.uart)
        d->hal.uart->CTRLB = 0;
#endif
}

#endif
