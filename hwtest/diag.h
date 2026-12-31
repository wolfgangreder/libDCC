/*
 * Diagnosis for the ATmega8535 test programs: pins, trace bus and jumpers.
 * README.md in this folder describes wiring and scope setup.
 */
#ifndef DIAG_H
#define DIAG_H

#include <avr/interrupt.h>
#include <avr/io.h>

#include "dcc.h"

/* ---- Port A: real-time signals, scope D0..D7 ---- */
#define DIAG_CAP      0     /* high: edge interrupt runs                      */
#define DIAG_TMR      1     /* high: timer interrupt runs (RailCom, ACK)      */
#define DIAG_PKT      2     /* rises: packet accepted, falls: next edge       */
#define DIAG_ERR      3     /* rises: packet rejected or lost, falls: next edge */
#define DIAG_PROC     4     /* high: dcc_process() works on a packet          */
#define DIAG_SERVICE  5     /* high: service mode                             */
#define DIAG_START    6     /* high: the trace byte is an event number        */
#define DIAG_STROBE   7     /* rising edge: trace byte valid                  */

#define DIAG_ON(bit)  (PORTA |= _BV(bit))       /* one instruction each */
#define DIAG_OFF(bit) (PORTA &= (uint8_t)~_BV(bit))

/* ---- Port C: trace bus, scope D8..D15 ----
 *
 * An event is its number (with START high) and then its bytes. Numbers of two
 * bytes: high byte first. */
enum {
    EV_BOOT      = 0x01,    /* major, minor, patch, result of dcc_init(), MCUCSR */
    EV_STATUS    = 0x02,    /* packets (2), errors, free stack, flash CRC (2);
                               every 250 ms                                      */
    EV_PACKET    = 0x10,    /* all bytes with checksum                           */
    EV_RESET     = 0x11,    /* -                                                 */
    EV_SERVICE   = 0x12,    /* 1 begin, 0 end                                    */
    EV_CV_READ   = 0x13,    /* CV (2), value, 1 = exists                         */
    EV_CV_WRITE  = 0x14,    /* CV (2), value, 1 = accepted                       */
    EV_SPEED     = 0x20,    /* address (2), step, steps, 1 = forward             */
    EV_FUNCTIONS = 0x21,    /* address (2), first, count, states                 */
    EV_ACCESSORY = 0x30     /* number (2), output, 1 = on                        */
};

void trace_event(uint8_t event);
void trace_byte(uint8_t value);
void trace_word(uint16_t value);

/* ---- Port D ---- */
#define PIN_JP_DEFAULTS  0                  /* to GND at reset: CVs to default  */
#define PIN_RAILCOM      DCC_PIN(D, 1)
#define PIN_INPUT_INT0   DCC_PIN(D, 2)
#define PIN_JP_INT0      3                  /* to GND at reset: input is PD2    */
#define PIN_ACK          DCC_PIN(D, 4)
#define PIN_LED          5                  /* on: running, blinks: init error  */
#define PIN_INPUT_ICP    DCC_PIN(D, 6)
                                            /* PD7: motor PWM, vehicle only     */

extern dcc_t dcc;

void diag_init(void);                       /* first call in main() */
bool diag_defaults_wanted(void);
dcc_pin_t diag_input_pin(void);
void diag_start(const dcc_config_t *config);    /* dcc_init() and sei()       */
bool diag_loop(void);                       /* dcc_process(); true once per ms */

/* parts of the hooks that both programs share */
bool diag_packet(const uint8_t *data, uint8_t length);
void diag_service(bool active);
void diag_cv(uint8_t event, uint16_t cv, uint8_t value, bool ok);

#endif
