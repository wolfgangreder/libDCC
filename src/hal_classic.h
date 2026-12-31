/*
 * Hardware layer for ATmega8515, 8535, 328PB and 1284P.
 *
 * Timer 1 runs freely with F_CPU / 8. Edges come from the input capture pin
 * (time stored by hardware), an external interrupt or a pin-change interrupt
 * (time read in the interrupt). Compare unit 1A makes the RailCom and ACK
 * timing.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#ifndef HAL_CLASSIC_H
#define HAL_CLASSIC_H

#include <avr/interrupt.h>
#include <avr/io.h>
#include <avr/pgmspace.h>
#include <util/atomic.h>

#define HAL_ATOMIC      ATOMIC_BLOCK(ATOMIC_RESTORESTATE)
#define hal_barrier()   __asm__ __volatile__("" ::: "memory")

#if DCC_USE_ZCD || defined(DCC_BOOT)
#error "zero-cross and bootloader libraries need an AVR DD"
#endif

#define HAL_BIT(pin)    ((uint8_t)(1 << ((pin) & 7)))

/* ---- Differences between the chips ---- */

#if defined(__AVR_ATmega8515__)
#define HAL_ICP         DCC_PIN(E, 0)
#define HAL_PINS        { 0xFF, 0xFF, 0xFF, 0xFF, 0x07, 0x00 }
#elif defined(__AVR_ATmega8535__)
#define HAL_ICP         DCC_PIN(D, 6)
#define HAL_PINS        { 0xFF, 0xFF, 0xFF, 0xFF, 0x00, 0x00 }
#elif defined(__AVR_ATmega328PB__)
#define HAL_ICP         DCC_PIN(B, 0)
#define HAL_PINS        { 0x00, 0xFF, 0x7F, 0xFF, 0x0F, 0x00 }
#define HAL_PCINT_PORT  DCC_PORT_B      /* PCMSK0 belongs to port B */
#elif defined(__AVR_ATmega1284P__)
#define HAL_ICP         DCC_PIN(D, 6)
#define HAL_PINS        { 0xFF, 0xFF, 0xFF, 0xFF, 0x00, 0x00 }
#define HAL_PCINT_PORT  DCC_PORT_A
#else
#error "device not supported"
#endif

#if defined(DCC_MINIMAL)
#define HAL_TIMSK       TIMSK
#define HAL_TIFR        TIFR
#define HAL_INT_ENABLE  GICR
#define HAL_INT_BIT(n)  ((n) ? _BV(INT1) : _BV(INT0))
#define HAL_INT_SENSE   MCUCR
#define HAL_INT_FLAGS   GIFR
#else
#define HAL_TIMSK       TIMSK1
#define HAL_TIFR        TIFR1
#define HAL_INT_ENABLE  EIMSK
#define HAL_INT_BIT(n)  ((n) ? _BV(INT1) : _BV(INT0))
#define HAL_INT_SENSE   EICRA
#define HAL_INT_FLAGS   EIFR
#endif

#ifndef TICIE1
#define TICIE1          ICIE1           /* newer name of the same bit */
#endif

/* source of the edges */
enum { HAL_SRC_ICP, HAL_SRC_INT0, HAL_SRC_INT1, HAL_SRC_PCINT };

/* PINx, DDRx and PORTx follow each other on all four chips. */
static inline volatile uint8_t *hal_port(dcc_pin_t pin)
{
    switch (pin >> 3) {
#ifdef PINA
    case DCC_PORT_A: return &PINA;
#endif
    case DCC_PORT_B: return &PINB;
    case DCC_PORT_C: return &PINC;
#ifdef PINE
    case DCC_PORT_E: return &PINE;
#endif
    default:         return &PIND;
    }
}

static inline bool hal_pin_exists(dcc_pin_t pin)
{
    static const uint8_t pins[6] PROGMEM = HAL_PINS;
    uint8_t port = pin >> 3;

    return port < 6 && (pgm_read_byte(&pins[port]) & HAL_BIT(pin));
}

static inline void hal_pin_write(dcc_pin_t pin, bool on)
{
    volatile uint8_t *p = hal_port(pin);
    uint8_t mask = HAL_BIT(pin);

    ATOMIC_BLOCK(ATOMIC_RESTORESTATE) {
        if (on)
            p[2] |= mask;
        else
            p[2] &= (uint8_t)~mask;
        p[1] |= mask;
    }
}

#ifdef HAL_PCINT_PORT
/* PCMSK3 is not next to PCMSK2. */
static inline volatile uint8_t *hal_pcmsk(dcc_pin_t pin)
{
    uint8_t group = (pin >> 3) - HAL_PCINT_PORT;
    return group == 3 ? &PCMSK3 : &PCMSK0 + group;
}
#endif

/* ---- Edge input ---- */

static inline bool hal_capture_due(const dcc_t *d)
{
    if (d->hal.source == HAL_SRC_ICP)
        return HAL_TIFR & _BV(ICF1);
    return (*d->hal.pin & d->hal.mask) != d->hal.level;
}

static inline uint16_t hal_now(const dcc_t *d)
{
    uint16_t now;
    (void)d;
    ATOMIC_BLOCK(ATOMIC_RESTORESTATE) {
        now = TCNT1;
    }
    return now;
}

static inline bool hal_capture(dcc_t *d, uint16_t *now)
{
    if (d->hal.source == HAL_SRC_ICP) {
        *now = ICR1;
        TCCR1B ^= _BV(ICES1);
        HAL_TIFR = _BV(ICF1);           /* changing the edge may set the flag */
        return true;
    }
    *now = hal_now(d);
    uint8_t level = *d->hal.pin & d->hal.mask;
    if (level == d->hal.level)
        return false;                   /* other pin of the port, or a spike */
    d->hal.level = level;
    return true;
}

static inline void hal_capture_irq_off(dcc_t *d)
{
    switch (d->hal.source) {
    case HAL_SRC_ICP:
        HAL_TIMSK &= (uint8_t)~_BV(TICIE1);
        break;
#ifdef HAL_PCINT_PORT
    case HAL_SRC_PCINT:
        *hal_pcmsk(d->config->input_pin) &= (uint8_t)~d->hal.mask;
        break;
#endif
    default:
        HAL_INT_ENABLE &= (uint8_t)~HAL_INT_BIT(d->hal.source == HAL_SRC_INT1);
        break;
    }
}

static inline void hal_input_enable(bool on)
{
    (void)on;
}

/* ---- Timer ---- */

static inline void hal_timer_stop(dcc_t *d)
{
    (void)d;
    HAL_TIMSK &= (uint8_t)~_BV(OCIE1A);
}

static inline void hal_timer_at(dcc_t *d, uint16_t when)
{
    uint16_t soon = hal_now(d) + 8;

    if ((int16_t)(when - soon) < 0)
        when = soon;
    OCR1A = when;
    HAL_TIFR = _BV(OCF1A);
    if (!d->polled)
        HAL_TIMSK |= _BV(OCIE1A);
}

static inline bool hal_timer_due(const dcc_t *d)
{
    (void)d;
    return HAL_TIFR & _BV(OCF1A);
}

static inline void hal_timer_irq_off(dcc_t *d)
{
    hal_timer_stop(d);
}

/* ---- UART ---- */

#if DCC_HAS_RAILCOM

/* offsets of the first UART register block on 328PB and 1284P */
#define HAL_UCSRA 0
#define HAL_UCSRB 1
#define HAL_UCSRC 2
#define HAL_UBRRL 4
#define HAL_UBRRH 5
#define HAL_UDR   6

#define HAL_UBRR  (F_CPU / 2000000UL - 1)       /* U2X, 250 kbaud */

static inline bool hal_uart_ready(const dcc_t *d)
{
#if defined(DCC_MINIMAL)
    (void)d;
    return UCSRA & _BV(UDRE);
#else
    return d->hal.uart[HAL_UCSRA] & _BV(UDRE0);
#endif
}

static inline void hal_uart_put(dcc_t *d, uint8_t b)
{
    while (!hal_uart_ready(d)) { }
#if defined(DCC_MINIMAL)
    UDR = b;
#else
    d->hal.uart[HAL_UDR] = b;
#endif
}

static inline bool hal_uart_init(dcc_t *d)
{
    dcc_pin_t pin = d->config->railcom_pin;

#if defined(DCC_MINIMAL)
    if (pin != DCC_PIN(D, 1))
        return false;
    hal_pin_write(pin, true);
    UBRRH = 0;
    UBRRL = HAL_UBRR;
    UCSRA = _BV(U2X);
    UCSRC = _BV(URSEL) | _BV(UCSZ1) | _BV(UCSZ0);
    UCSRB = _BV(TXEN);
#else
    volatile uint8_t *u;
    if (pin == DCC_PIN(D, 1))
        u = &UCSR0A;
#if defined(__AVR_ATmega328PB__)
    else if (pin == DCC_PIN(B, 3))
#else
    else if (pin == DCC_PIN(D, 3))
#endif
        u = &UCSR1A;
    else
        return false;
    d->hal.uart = u;
    hal_pin_write(pin, true);
    u[HAL_UBRRH] = 0;
    u[HAL_UBRRL] = HAL_UBRR;
    u[HAL_UCSRA] = _BV(U2X0);
    u[HAL_UCSRC] = _BV(UCSZ01) | _BV(UCSZ00);
    u[HAL_UCSRB] = _BV(TXEN0);
#endif
    return true;
}
#endif

/* ---- Start and stop ---- */

static inline dcc_result_t hal_init(dcc_t *d)
{
    const dcc_config_t *c = d->config;
    dcc_pin_t in = c->input_pin;
    uint8_t mask = HAL_BIT(in);
    volatile uint8_t *port;

    if (!hal_pin_exists(in) || in == c->railcom_pin)
        return DCC_ERR_PIN;
    if (in == HAL_ICP)
        d->hal.source = HAL_SRC_ICP;
    else if (in == DCC_PIN(D, 2))
        d->hal.source = HAL_SRC_INT0;
    else if (in == DCC_PIN(D, 3))
        d->hal.source = HAL_SRC_INT1;
    else
#ifdef HAL_PCINT_PORT
        d->hal.source = HAL_SRC_PCINT;
#else
        return DCC_ERR_PIN;
#endif
    if (c->ack_pin != DCC_PIN_NONE &&
        (!hal_pin_exists(c->ack_pin) || c->ack_pin == in ||
         (c->ack_pin2 != DCC_PIN_NONE && (!hal_pin_exists(c->ack_pin2) || c->ack_pin2 == in))))
        return DCC_ERR_PIN;

#if DCC_HAS_RAILCOM
    if (c->railcom_pin != DCC_PIN_NONE) {
        if (F_CPU % 2000000UL != 0)
            return DCC_ERR_CLOCK;
        if (!hal_uart_init(d))
            return DCC_ERR_PIN;
    }
#endif
    if (c->ack_pin != DCC_PIN_NONE) {
        hal_pin_write(c->ack_pin, false);
        if (c->ack_pin2 != DCC_PIN_NONE)
            hal_pin_write(c->ack_pin2, false);
    }

    port = hal_port(in);
    d->hal.pin = port;
    d->hal.mask = mask;

    ATOMIC_BLOCK(ATOMIC_RESTORESTATE) {
        port[1] &= (uint8_t)~mask;
        d->hal.level = *port & mask;

        TCCR1A = 0;
        TCCR1B = _BV(ICNC1) | _BV(CS11);
        HAL_TIMSK &= (uint8_t)~(_BV(TICIE1) | _BV(OCIE1A));

        switch (d->hal.source) {
        case HAL_SRC_ICP:
            HAL_TIFR = _BV(ICF1);
            HAL_TIMSK |= _BV(TICIE1);
            break;
        case HAL_SRC_INT0:
        case HAL_SRC_INT1: {
            bool one = d->hal.source == HAL_SRC_INT1;
            /* both edges */
            HAL_INT_SENSE = (HAL_INT_SENSE & (uint8_t)~(one ? 0x0C : 0x03)) | (one ? 0x04 : 0x01);
            HAL_INT_FLAGS = HAL_INT_BIT(one);
            HAL_INT_ENABLE |= HAL_INT_BIT(one);
            break;
        }
#ifdef HAL_PCINT_PORT
        default: {
            uint8_t group = (in >> 3) - HAL_PCINT_PORT;
            *hal_pcmsk(in) |= mask;
            PCIFR = 1 << group;
            PCICR |= 1 << group;
            break;
        }
#endif
        }
    }
    return DCC_OK;
}

static inline void hal_stop(dcc_t *d)
{
    hal_capture_irq_off(d);
    HAL_TIMSK &= (uint8_t)~_BV(OCIE1A);
    TCCR1B = 0;
#if DCC_HAS_RAILCOM
    if (d->config->railcom_pin != DCC_PIN_NONE) {
#if defined(DCC_MINIMAL)
        UCSRB = 0;
#else
        d->hal.uart[HAL_UCSRB] = 0;
#endif
    }
#endif
}

#endif
