/*
 * Hardware test on an ATmega8535: vehicle decoder.
 *
 *   PB0, PB1   F0 forward, F0 reverse
 *   PB2..PB7   F1..F6; F7..F12 are only on the trace bus
 *   PD7        speed as PWM, 977 Hz: duty = step / steps
 *
 * CVs: 1 address (3), 2..6 without function, for CV tests, 17/18 long address
 * (128), 28 RailCom channels (3), 29 configuration (10: 28 steps, RailCom).
 * Writing 8 to CV 8 restores the defaults.
 */
#include <avr/pgmspace.h>

#include "../../examples/cv_store.h"
#include "../diag.h"

static const uint8_t def_1[] PROGMEM = { 3, 1, 2, 1, 252, 126 };
static const uint8_t def_17[] PROGMEM = { 192, 128 };
static const uint8_t def_28[] PROGMEM = { 3, 0x0A };

const cv_block_t cv_blocks[] PROGMEM = {
    { 1, 6, def_1 }, { 17, 2, def_17 }, { 28, 2, def_28 },
};
const uint8_t cv_block_count = sizeof cv_blocks / sizeof cv_blocks[0];

static dcc_address_t address;
static uint16_t function_states;
static bool forward = true;
static uint8_t step;
static bool factory_reset;

static void load_address(void)
{
    if (cv_load(29) & 0x20) {
        address.kind = DCC_ADDR_LONG;
        address.number = ((uint16_t)(cv_load(17) & 0x3F) << 8) | cv_load(18);
    } else {
        address.kind = DCC_ADDR_SHORT;
        address.number = cv_load(1);
    }
    address.count = 1;
}

static uint8_t load_options(void)
{
    uint8_t cv29 = cv_load(29);
    uint8_t options = (cv29 & 0x08) ? cv_load(28) & 0x03 : 0;

    if (!(cv29 & 0x02))
        options |= DCC_OPT_SPEED_14;
    return options;
}

static void set_outputs(void)
{
    uint8_t out = (uint8_t)(function_states << 1) & 0xFC;   /* F1..F6 */

    if (function_states & 1)
        out |= forward ? 0x01 : 0x02;
    PORTB = out;
}

static void set_motor(uint8_t duty)
{
    if (duty) {
        OCR2 = duty;
        TCCR2 = _BV(WGM21) | _BV(WGM20) | _BV(COM21) | _BV(CS22);   /* / 64 */
    } else {
        TCCR2 = 0;                          /* pin low, without a short pulse */
    }
}

static void all_off(void)
{
    function_states = 0;
    step = 0;
    set_motor(0);
    set_outputs();
}

static void on_reset(void)
{
    trace_event(EV_RESET);
    all_off();
}

static void on_service_mode(bool active)
{
    diag_service(active);
    all_off();
}

static void on_speed(const dcc_address_t *a, const dcc_speed_t *s)
{
    trace_event(EV_SPEED);
    trace_word(a ? a->number : 0);
    trace_byte(s->step);
    trace_byte(s->steps);
    trace_byte(s->forward);

    step = s->step == DCC_SPEED_ESTOP ? 0 : s->step;
    forward = s->forward;
    set_motor((uint8_t)(step * 255U / s->steps));
    set_outputs();
}

static void on_functions(const dcc_address_t *a, uint8_t first, uint8_t count, uint8_t states)
{
    uint16_t mask = (uint16_t)((1U << count) - 1) << first;

    trace_event(EV_FUNCTIONS);
    trace_word(a ? a->number : 0);
    trace_byte(first);
    trace_byte(count);
    trace_byte(states);

    function_states = (function_states & ~mask) | ((uint16_t)states << first & mask);
    set_outputs();
}

static bool on_cv_read(uint16_t cv, uint8_t *value)
{
    bool ok = cv == 7 || cv_exists(cv);

    *value = cv == 7 ? DCC_VERSION_PATCH : cv_load(cv);
    diag_cv(EV_CV_READ, cv, *value, ok);
    return ok;
}

static bool on_cv_write(uint16_t cv, uint8_t value)
{
    bool ok = cv_exists(cv) || (cv == 8 && value == 8);

    if (cv == 1)
        ok = value >= 1 && value <= 127;
    diag_cv(EV_CV_WRITE, cv, value, ok);
    if (!ok)
        return false;
    if (cv == 8) {
        factory_reset = true;
        return true;
    }
    cv_store(cv, value);
    if (cv == 1 || cv == 17 || cv == 18 || cv == 29) {
        load_address();
        dcc_set_addresses(&dcc, &address, 1);
    }
    if (cv == 28 || cv == 29)
        dcc_set_options(&dcc, load_options());
    return true;
}

static const dcc_hooks_t hooks = {
    .packet       = diag_packet,
    .reset        = on_reset,
    .service_mode = on_service_mode,
    .cv_read      = on_cv_read,
    .cv_write     = on_cv_write,
    .speed        = on_speed,
    .functions    = on_functions,
};

static dcc_config_t config = {
    .hooks           = &hooks,
    .addresses       = &address,
    .address_count   = 1,
    .manufacturer_id = 13,                  /* public domain and DIY */
    .railcom_pin     = PIN_RAILCOM,
    .ack_pin         = PIN_ACK,
    .ack_pin2        = DCC_PIN_NONE,
};

int main(void)
{
    uint8_t dyn_ms = 0;

    diag_init();
    DDRD |= _BV(7);
    if (diag_defaults_wanted())
        cv_defaults();
    cv_init();
    load_address();
    config.options = load_options();
    config.input_pin = diag_input_pin();
    diag_start(&config);

    for (;;) {
        if (!diag_loop())
            continue;
        if (++dyn_ms == 250) {              /* RailCom: speed, 4 times per second */
            dyn_ms = 0;
            dcc_railcom_dyn(&dcc, 0, step);
        }
        if (factory_reset) {
            factory_reset = false;
            cv_defaults();
            load_address();
            dcc_set_options(&dcc, load_options());
            dcc_set_addresses(&dcc, &address, 1);
        }
    }
}
