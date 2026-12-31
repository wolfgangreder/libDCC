/*
 * Hardware test on an ATmega8535: accessory decoder with 4 turnouts.
 *
 *   PB0, PB1   turnout 1, output 0 and 1
 *   PB2, PB3   turnout 2 ... PB6, PB7 turnout 4
 *
 * CVs (513 and up are the same as 1 and up): 1 and 9 decoder address, low 6 and
 * high 3 bits (1: turnouts 1..4), 3..6 pulse time of the turnouts in 0.1 s,
 * 0 = permanently on (5), 28 RailCom channels (2), 29 configuration (136:
 * accessory decoder, RailCom). Writing 8 to CV 8 restores the defaults.
 */
#include <avr/pgmspace.h>

#include "../../examples/cv_store.h"
#include "../diag.h"

static const uint8_t def_1[] PROGMEM = { 1 };
static const uint8_t def_3[] PROGMEM = { 5, 5, 5, 5 };
static const uint8_t def_28[] PROGMEM = { 2, 0x88 };

const cv_block_t cv_blocks[] PROGMEM = {
    { 1, 1, def_1 }, { 3, 4, def_3 }, { 9, 1, 0 }, { 28, 2, def_28 },
};
const uint8_t cv_block_count = sizeof cv_blocks / sizeof cv_blocks[0];

static dcc_address_t address;
static volatile uint8_t status[4];          /* RailCom STAT1 bytes */
static uint16_t pulse_ms[4];
static bool factory_reset;

static void load_address(void)
{
    uint16_t decoder = (cv_load(1) & 0x3F) | ((uint16_t)(cv_load(9) & 7) << 6);

    address.kind = DCC_ADDR_ACCESSORY;
    address.number = (decoder ? decoder - 1 : 0) * 4 + 1;
    address.count = 4;
}

static uint8_t load_options(void)
{
    return (cv_load(29) & 0x08) ? cv_load(28) & DCC_OPT_RAILCOM_CH2 : 0;
}

static void turnout_off(uint8_t t)
{
    pulse_ms[t] = 0;
    PORTB &= (uint8_t)~(3 << (2 * t));
}

static void all_off(void)
{
    for (uint8_t t = 0; t < 4; t++)
        turnout_off(t);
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

static void on_accessory(const dcc_address_t *a, uint16_t number, uint8_t output, bool on)
{
    uint8_t t = (uint8_t)(number - a->number);
    uint8_t time;

    trace_event(EV_ACCESSORY);
    trace_word(number);
    trace_byte(output);
    trace_byte(on);
    if (t > 3)
        return;

    time = cv_load(3 + t);
    if (on) {
        turnout_off(t);
        PORTB |= (uint8_t)((output ? 2 : 1) << (2 * t));
        pulse_ms[t] = time * 100U;
        /* bit 6: agrees with the command, bits 0..4: state */
        status[t] = 0x40 | (output ? 2 : 1);
    } else if (time) {
        turnout_off(t);
    }
}

static uint16_t low_number(uint16_t cv) { return cv > 512 ? cv - 512 : cv; }

static bool on_cv_read(uint16_t cv, uint8_t *value)
{
    uint16_t low = low_number(cv);
    bool ok = low == 7 || low == 8 || cv_exists(low);   /* CV 520 comes here */

    *value = low == 7 ? DCC_VERSION_PATCH : low == 8 ? 13 : cv_load(low);
    diag_cv(EV_CV_READ, cv, *value, ok);
    return ok;
}

static bool on_cv_write(uint16_t cv, uint8_t value)
{
    uint16_t low = low_number(cv);
    bool ok = cv_exists(low) || (low == 8 && value == 8);

    diag_cv(EV_CV_WRITE, cv, value, ok);
    if (!ok)
        return false;
    if (low == 8) {
        factory_reset = true;
        return true;
    }
    cv_store(low, value);
    if (low == 1 || low == 9) {
        load_address();
        dcc_set_addresses(&dcc, &address, 1);
    }
    if (low == 28 || low == 29)
        dcc_set_options(&dcc, load_options());
    return true;
}

static const dcc_hooks_t hooks = {
    .packet       = diag_packet,
    .reset        = on_reset,
    .service_mode = on_service_mode,
    .cv_read      = on_cv_read,
    .cv_write     = on_cv_write,
    .accessory    = on_accessory,
};

static dcc_config_t config = {
    .hooks            = &hooks,
    .addresses        = &address,
    .address_count    = 1,
    .manufacturer_id  = 13,                 /* public domain and DIY */
    .railcom_pin      = PIN_RAILCOM,
    .ack_pin          = PIN_ACK,
    .ack_pin2         = DCC_PIN_NONE,
    .accessory_status = status,
};

int main(void)
{
    diag_init();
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
        for (uint8_t t = 0; t < 4; t++)
            if (pulse_ms[t] && --pulse_ms[t] == 0)
                turnout_off(t);
        if (factory_reset) {
            factory_reset = false;
            cv_defaults();
            load_address();
            dcc_set_options(&dcc, load_options());
            dcc_set_addresses(&dcc, &address, 1);
        }
    }
}
