/* Diagnosis for the ATmega8535 test programs, see diag.h. */
#include "diag.h"

#include <avr/pgmspace.h>
#include <util/crc16.h>
#include <util/delay.h>

#if !defined(__AVR_ATmega8535__)
#error "these test programs are for the ATmega8535"
#endif

dcc_t dcc;

static volatile uint8_t errors;
static uint16_t packets;
static uint8_t reset_cause;
static uint16_t flash_crc;              /* CRC-CCITT of the whole flash */

/* ---- Free stack: RAM is filled at reset and checked later ---- */

#define FILL 0xC5
extern uint8_t _end;

__attribute__((naked, used, section(".init3"))) static void fill_stack(void)
{
    __asm__ __volatile__(
        "ldi r30, lo8(_end)\n"
        "ldi r31, hi8(_end)\n"
        "ldi r24, %0\n"
        "ldi r25, hi8(%1)\n"
        "1: st Z+, r24\n"
        "cpi r30, lo8(%1)\n"
        "cpc r31, r25\n"
        "brne 1b\n" :: "M"(FILL), "i"(RAMEND + 1));
}

static uint8_t free_stack(void)
{
    const uint8_t *p = &_end;
    uint8_t n = 0;

    while (n < 255 && *p == FILL) {
        p++;
        n++;
    }
    return n;
}

/* ---- Interrupts ---- */

/* PKT and ERR compare private members before and after the library call. */
ISR(TIMER1_CAPT_vect)
{
    uint8_t write, bit;

    DIAG_ON(DIAG_CAP);
    DIAG_OFF(DIAG_PKT);
    DIAG_OFF(DIAG_ERR);
    write = dcc.write;
    bit = dcc.bit;
    dcc_isr_capture(&dcc);
    if (dcc.write != write) {
        DIAG_ON(DIAG_PKT);
    } else if (bit != 0xFF && dcc.bit == 0xFF) {
        DIAG_ON(DIAG_ERR);
        errors++;
    }
    DIAG_OFF(DIAG_CAP);
}

ISR(INT0_vect, ISR_ALIASOF(TIMER1_CAPT_vect));   /* input PD2 */

ISR(TIMER1_COMPA_vect)
{
    DIAG_ON(DIAG_TMR);
    dcc_isr_railcom(&dcc);
    DIAG_OFF(DIAG_TMR);
}

/* ---- Trace bus, main loop only: about 2.5 us per byte ---- */

void trace_byte(uint8_t value)
{
    PORTC = value;
    DIAG_ON(DIAG_STROBE);
    _delay_us(1);
    DIAG_OFF(DIAG_STROBE);
    _delay_us(0.5);
}

void trace_event(uint8_t event)
{
    DIAG_ON(DIAG_START);
    trace_byte(event);
    DIAG_OFF(DIAG_START);
}

void trace_word(uint16_t value)
{
    trace_byte(value >> 8);
    trace_byte((uint8_t)value);
}

/* ---- Hooks ---- */

bool diag_packet(const uint8_t *data, uint8_t length)
{
    packets++;
    trace_event(EV_PACKET);
    while (length--)
        trace_byte(*data++);
    return false;                           /* the library handles it */
}

void diag_service(bool active)
{
    if (active)
        DIAG_ON(DIAG_SERVICE);
    else
        DIAG_OFF(DIAG_SERVICE);
    trace_event(EV_SERVICE);
    trace_byte(active);
}

void diag_cv(uint8_t event, uint16_t cv, uint8_t value, bool ok)
{
    trace_event(event);
    trace_word(cv);
    trace_byte(value);
    trace_byte(ok);
}

/* ---- Start and main loop ---- */

void diag_init(void)
{
    reset_cause = MCUCSR;
    MCUCSR = 0;
    PORTA = PORTB = PORTC = 0;
    DDRA = DDRB = DDRC = 0xFF;
    DDRD = _BV(PIN_LED);
    PORTD = _BV(PIN_JP_DEFAULTS) | _BV(PIN_JP_INT0) | _BV(2) | _BV(6);  /* pull-ups */
    TCCR0 = _BV(WGM01) | _BV(CS01) | _BV(CS00);     /* 1 ms: F_CPU / 64 / 250 */
    OCR0 = F_CPU / 64000UL - 1;
    flash_crc = 0xFFFF;
    for (uint16_t a = 0; a <= FLASHEND; a++)
        flash_crc = _crc_ccitt_update(flash_crc, pgm_read_byte(a));
}

bool diag_defaults_wanted(void)
{
    return !(PIND & _BV(PIN_JP_DEFAULTS));
}

dcc_pin_t diag_input_pin(void)
{
    return (PIND & _BV(PIN_JP_INT0)) ? PIN_INPUT_ICP : PIN_INPUT_INT0;
}

void diag_start(const dcc_config_t *config)
{
    dcc_result_t result = dcc_init(&dcc, config);

    trace_event(EV_BOOT);
    trace_byte(DCC_VERSION_MAJOR);
    trace_byte(DCC_VERSION_MINOR);
    trace_byte(DCC_VERSION_PATCH);
    trace_byte(result);
    trace_byte(reset_cause);

    while (result != DCC_OK) {              /* blinks the number of the error */
        for (uint8_t i = 0; i < result; i++) {
            PORTD |= _BV(PIN_LED);
            _delay_ms(200);
            PORTD &= (uint8_t)~_BV(PIN_LED);
            _delay_ms(200);
        }
        _delay_ms(1000);
    }
    PORTD |= _BV(PIN_LED);
    sei();
}

bool diag_loop(void)
{
    static uint8_t ms;

    if (dcc.read != dcc.write) {
        DIAG_ON(DIAG_PROC);
        dcc_process(&dcc);
        DIAG_OFF(DIAG_PROC);
    } else {
        dcc_process(&dcc);                  /* a new address list may wait */
    }

    if (!(TIFR & _BV(OCF0)))
        return false;
    TIFR = _BV(OCF0);
    if (++ms == 250) {
        ms = 0;
        trace_event(EV_STATUS);
        trace_word(packets);
        trace_byte(errors);
        trace_byte(free_stack());
        trace_word(flash_crc);
    }
    return true;
}
