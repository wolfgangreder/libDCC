/*
 * Accessory decoder for two turnouts and one signal, with CV numbers of the
 * ZIMO MX820. CV 513 and up are the same CVs as CV 1 and up.
 *
 *   1, 9     decoder address 1..511: low 6 bits and high 3 bits
 *   3..6     pulse time for subaddress 0..3 in 0.1 s, 0 = permanently on
 *   28, 29   RailCom
 *   33       subaddresses: ones digit first turnout, tens digit second
 *            turnout (none if the value is below 10)
 *   66, 67   address of the signal (extended format): low and high byte;
 *            not from the MX820
 *   8 = 8    factory reset
 *
 * coil_output() and signal_output() are where your hardware comes in.
 */
#include <avr/pgmspace.h>
#include <util/delay.h>

#include "board.h"
#include "cv_store.h"

static const uint8_t def_1[] PROGMEM = { 3 };
static const uint8_t def_3[] PROGMEM = { 1, 1, 1, 1 };
static const uint8_t def_28[] PROGMEM = { 2, 0x88 };
static const uint8_t def_33[] PROGMEM = { 10 };
static const uint8_t def_66[] PROGMEM = { 4, 0 };

const cv_block_t cv_blocks[] PROGMEM = {
    { 1, 1, def_1 }, { 3, 4, def_3 }, { 9, 1, 0 }, { 28, 2, def_28 },
    { 33, 1, def_33 }, { 66, 2, def_66 },
};
const uint8_t cv_block_count = sizeof cv_blocks / sizeof cv_blocks[0];

static void coil_output(uint8_t turnout, uint8_t output, bool on)
{
    (void)turnout; (void)output; (void)on;      /* set your pins here */
}

static void signal_output(uint8_t aspect)
{
    (void)aspect;                               /* set your lamps here */
}

static dcc_t dcc;
static dcc_address_t list[3];                   /* turnout, turnout, signal */
static volatile uint8_t status[3];              /* RailCom STAT1 bytes      */
static struct { uint8_t output; uint16_t ms; } pulse[2];
static bool factory_reset;

static uint8_t subaddress(uint8_t turnout)
{
    uint8_t v = cv_load(33);
    return (turnout ? v / 10 : v % 10) & 3;
}

static uint8_t load_addresses(void)
{
    uint16_t decoder = (cv_load(1) & 0x3F) | ((uint16_t)(cv_load(9) & 7) << 6);
    uint8_t n = 0;

    /* The second turnout keeps its place in the list, so that the index is
     * also the index in status[]. */
    for (uint8_t t = 0; t < 2; t++, n++) {
        list[n].kind = DCC_ADDR_ACCESSORY;
        list[n].number = (decoder ? decoder - 1 : 0) * 4 + subaddress(cv_load(33) < 10 ? 0 : t) + 1;
        list[n].count = 1;
    }
#ifndef DCC_MINIMAL
    list[n].kind = DCC_ADDR_ACCESSORY_EXT;
    list[n].number = cv_load(66) | ((uint16_t)(cv_load(67) & 7) << 8);
    list[n].count = 1;
    if (list[n].number)
        n++;
#endif
    return n;
}

static uint8_t load_options(void)
{
    return (cv_load(29) & 0x08) ? cv_load(28) & DCC_OPT_RAILCOM_CH2 : 0;
}

static void on_accessory(const dcc_address_t *a, uint16_t number, uint8_t output, bool on)
{
    uint8_t t = a->number == list[0].number ? 0 : 1;
    uint8_t time = cv_load(3 + subaddress(t));

    (void)number;
    if (on) {
        coil_output(t, output ^ 1, false);
        coil_output(t, output, true);
        pulse[t].output = output;
        pulse[t].ms = time * 100U;              /* 0: stays on */
        /* bit 6: agrees with the command, bits 0..4: state */
        status[t] = 0x40 | (output ? 2 : 1);
    } else if (time != 0) {
        coil_output(t, output, false);
    }
}

#ifndef DCC_MINIMAL
static void on_aspect(const dcc_address_t *a, uint16_t number, uint8_t aspect)
{
    (void)a; (void)number;
    signal_output(aspect);
    status[2] = 0x40 | (aspect & 0x1F);
}
#endif

static void on_reset(void)
{
    for (uint8_t t = 0; t < 2; t++) {
        pulse[t].ms = 0;
        coil_output(t, 0, false);
        coil_output(t, 1, false);
    }
    signal_output(0);
}

static void on_service_mode(bool active)
{
    if (active)
        on_reset();
}

static uint16_t low_number(uint16_t cv) { return cv > 512 ? cv - 512 : cv; }

static bool on_cv_read(uint16_t cv, uint8_t *value)
{
    cv = low_number(cv);
    if (cv == 7 || cv == 8) {                   /* CV 8 arrives here as CV 520 */
        *value = cv == 7 ? 1 : 13;
        return true;
    }
    if (!cv_exists(cv))
        return false;
    *value = cv_load(cv);
    return true;
}

static bool on_cv_write(uint16_t cv, uint8_t value)
{
    cv = low_number(cv);
    if (cv == 8 && value == 8) {
        factory_reset = true;
        return true;
    }
    if (!cv_exists(cv))
        return false;
    cv_store(cv, value);
    if (cv == 1 || cv == 9 || cv == 33 || cv == 66 || cv == 67)
        dcc_set_addresses(&dcc, list, load_addresses());
    if (cv == 28 || cv == 29)
        dcc_set_options(&dcc, load_options());
    return true;
}

static const dcc_hooks_t hooks = {
    .reset        = on_reset,
    .service_mode = on_service_mode,
    .cv_read      = on_cv_read,
    .cv_write     = on_cv_write,
    .accessory    = on_accessory,
#ifndef DCC_MINIMAL
    .aspect       = on_aspect,
#endif
};

static dcc_config_t config = {
    .hooks            = &hooks,
    .addresses        = list,
    .manufacturer_id  = 13,
    .input_pin        = BOARD_INPUT_PIN,
    .railcom_pin      = BOARD_RAILCOM_PIN,
    .ack_pin          = BOARD_ACK_PIN,
    .ack_pin2         = DCC_PIN_NONE,
    .accessory_status = status,
    .capture_timer    = 0,
    .railcom_timer    = 1,
    .event_channel    = BOARD_EVENT_CHANNEL,
};

DCC_CAPTURE_ISR(BOARD_CAPTURE_VECT, dcc)
DCC_RAILCOM_ISR(BOARD_RAILCOM_VECT, dcc)

int main(void)
{
    board_clock();
    cv_init();
    config.address_count = load_addresses();
    config.options = load_options();
    if (dcc_init(&dcc, &config) != DCC_OK)
        for (;;) { }
    sei();
    for (;;) {
        dcc_process(&dcc);
        _delay_ms(1);
        for (uint8_t t = 0; t < 2; t++)
            if (pulse[t].ms && --pulse[t].ms == 0)
                coil_output(t, pulse[t].output, false);
        if (factory_reset) {
            _delay_ms(10);
            cv_defaults();
            factory_reset = false;
            dcc_set_options(&dcc, load_options());
            dcc_set_addresses(&dcc, list, load_addresses());
        }
    }
}
