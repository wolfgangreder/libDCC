/*
 * Vehicle and function decoder with the CV numbers of the ZIMO MS and MN
 * decoders. Numbers, meaning and defaults are from the ZIMO manual "MS sound
 * decoders and MN non-sound decoders"; deviations are listed below.
 *
 *   1, 17, 18, 29   address and basic settings; writing CV 1 selects the
 *                   short address (clears CV 29 bit 5)
 *   19              consist address
 *   2, 5, 6         start, top and middle speed
 *   3, 4            acceleration and braking time (stored only)
 *   7, 65           software version and sub-version, read only
 *   8 = 8           factory reset
 *   28              RailCom
 *   33..46, 61      function mapping; CV 61 = 97: without left shift
 *   67..94          speed table, used if CV 29 bit 4 is set
 *   400..428        input mapping for F0..F28
 *   430..507,       17 groups of the "Swiss mapping": F key, M key, A1/A2
 *   800..823        forward, A1/A2 reverse
 *
 * Deviations from MS/MN:
 *   - CV 28 is 3 by default, not 131: bit 7, automatic logon (RCN-218), is
 *     not supported.
 *   - The default speed table is a straight line, ZIMO's is bent.
 *   - No dimming, so CV 508..512 and the high beam (M key = 255) are missing.
 *   - No long consist address (CV 20); functions follow both the own and the
 *     consist address (CV 21, 22 are missing).
 *
 * motor_output() and light_output() are where your hardware comes in.
 */
#include <avr/pgmspace.h>
#include <util/delay.h>

#include "board.h"
#include "cv_store.h"

/* ---- CV table ---- */

static const uint8_t def_1[] PROGMEM = { 3, 1, 2, 1, 1, 1 };          /* CV 1..6 */
static const uint8_t def_17[] PROGMEM = { 192, 128, 0 };              /* CV 17..19 */
static const uint8_t def_28[] PROGMEM = { 3, 14 };                    /* CV 28, 29 */
static const uint8_t def_33[] PROGMEM = { 1, 2, 4, 8, 2, 4, 8, 16, 4, 8, 16, 32, 64, 128 };
static const uint8_t def_67[] PROGMEM = {
    9, 18, 27, 36, 46, 55, 64, 73, 82, 91, 100, 109, 118, 128,
    137, 146, 155, 164, 173, 182, 191, 200, 209, 219, 228, 237, 246, 255
};

const cv_block_t cv_blocks[] PROGMEM = {
    { 1, 6, def_1 }, { 17, 3, def_17 }, { 28, 2, def_28 }, { 33, 14, def_33 },
    { 61, 1, 0 }, { 67, 28, def_67 }, { 400, 29, 0 }, { 430, 78, 0 }, { 800, 24, 0 },
};
const uint8_t cv_block_count = sizeof cv_blocks / sizeof cv_blocks[0];

#define SOFTWARE_VERSION    1           /* CV 7 */
#define SOFTWARE_SUBVERSION 0           /* CV 65 */

/* ---- Hardware ---- */

static void motor_output(uint8_t duty, bool forward)
{
    (void)duty; (void)forward;          /* set your PWM here */
}

/* bit 0 front light, bit 1 rear light, bit 2 FO1, bit 3 FO2, ... bit 14 FO13 */
static void light_output(uint16_t outputs)
{
    (void)outputs;                      /* set your output pins here */
}

/* ---- Decoder ---- */

static dcc_t dcc;
static dcc_address_t list[2];           /* [0] own address, [1] consist */
static uint32_t keys;                   /* F0..F28 as received */
static bool forward = true;
static bool service, factory_reset;

static uint8_t load_addresses(void)
{
    uint8_t count = 1;

    list[0].count = 1;
    if (cv_load(29) & 0x20) {
        list[0].kind = DCC_ADDR_LONG;
        list[0].number = (uint16_t)((cv_load(17) & 0x3F) << 8) | cv_load(18);
    } else {
        list[0].kind = DCC_ADDR_SHORT;
        list[0].number = cv_load(1);
    }
#ifndef DCC_MINIMAL
    if (cv_load(19) & 0x7F) {
        list[1].kind = DCC_ADDR_CONSIST_SHORT;
        list[1].number = cv_load(19) & 0x7F;
        list[1].count = 1;
        count = 2;
    }
#endif
    return count;
}

static uint8_t load_options(void)
{
    uint8_t cv29 = cv_load(29), options = 0;

    if (cv29 & 0x08)                    /* RailCom: same bits as CV 28 */
        options = cv_load(28) & (DCC_OPT_RAILCOM_CH1 | DCC_OPT_RAILCOM_CH2 |
                                 DCC_OPT_RAILCOM_CH1_AUTO);
    if (!(cv29 & 0x02))
        options |= DCC_OPT_SPEED_14;
    return options;
}

/* ---- Functions ---- */

static bool key(uint8_t f)              /* 29 means F0 */
{
    return (keys >> (f == 29 ? 0 : f)) & 1;
}

/* Function f after the input mapping, CV 400..428:
 *   0 the same key; 1..29 key F1..F28, F0; 30..58 the same, only forward;
 *   59..87 only reverse; 101..187 like 1..87 with inverted key;
 *   252 always on; 253 always off; 254 on when forward; 255 when reverse */
static bool function_on(uint8_t f)
{
    uint8_t from = cv_load(400 + f), group;
    bool inverted = false;

    switch (from) {
    case 252: return true;
    case 253: return false;
    case 254: return forward;
    case 255: return !forward;
    }
    if (from > 100) {
        inverted = true;
        from -= 100;
    }
    if (from == 0 || from > 87)
        return key(f);
    from--;
    group = from / 29;
    if ((group == 1 && !forward) || (group == 2 && forward))
        return false;
    return key(from % 29 + 1) != inverted;
}

/* A1/A2 value of the Swiss mapping: 1..13 = FO1..FO13, 14 front, 15 rear light */
static uint16_t swiss_output(uint8_t v)
{
    v &= 0x0F;
    if (v >= 1 && v <= 13)
        return 4U << (v - 1);
    return v == 14 ? 1 : v == 15 ? 2 : 0;
}

static uint16_t mapped(uint8_t f, bool shifted)
{
    uint8_t cv = f == 0 ? (forward ? 33 : 34) : 34 + f;
    uint16_t out = cv_load(cv);

    if (shifted && cv >= 37)
        out <<= cv >= 41 ? 6 : 3;
    return out;
}

static void update_outputs(void)
{
    bool shifted = cv_load(61) != 97;
    uint16_t on = 0, off = 0, extra = 0;

    if (service) {
        light_output(0);
        return;
    }
    for (uint8_t f = 0; f <= 12; f++)
        if (function_on(f))
            on |= mapped(f, shifted);

    for (uint16_t cv = 430; cv < 824; cv = cv == 502 ? 800 : cv + 6) {
        uint8_t f = cv_load(cv), m = cv_load(cv + 1);
        uint8_t mkey = m & 0x1F, side = forward ? 2 : 4;
        if ((f & 0x7F) == 0 || (f & 0x7F) > 29 || m == 255)
            continue;
        if (function_on((f & 0x7F) == 29 ? 0 : f & 0x7F) == (bool)(f & 0x80))
            continue;                   /* bit 7 inverts the F key */
        if (mkey >= 1 && mkey <= 29) {
            uint8_t mf = mkey == 29 ? 0 : mkey;
            if (mf <= 12 && !(m & (forward ? 0x40 : 0x20)))
                off |= mapped(mf, shifted);
            if ((m & 0x80) && !function_on(mf))
                continue;
        }
        extra |= swiss_output(cv_load(cv + side)) | swiss_output(cv_load(cv + side + 1));
    }
    light_output((on & ~off) | extra);
}

static void on_functions(const dcc_address_t *a, uint8_t first, uint8_t count, uint8_t states)
{
    uint32_t before = keys;

    (void)a;
    for (uint8_t i = 0; i < count && first + i < 29; i++) {
        uint32_t bit = 1UL << (first + i);
        if ((states >> i) & 1)
            keys |= bit;
        else
            keys &= ~bit;
    }
    if (keys != before)                 /* stations repeat the commands */
        update_outputs();
}

/* ---- Speed ---- */

/* 0..255 for a step; linear between CV 2, 6 and 5 or by the speed table */
static uint8_t duty_for(uint8_t step, uint8_t steps)
{
    uint8_t s28 = (uint8_t)(((uint16_t)step * 28 + steps - 1) / steps);
    uint8_t low, high, middle;

    if (step == 0)
        return 0;
    if (cv_load(29) & 0x10)
        return cv_load(66 + s28);
    low = cv_load(2);
    high = cv_load(5);
    middle = cv_load(6);
    if (high < 2)
        high = 255;
    if (middle < 2)                     /* ZIMO: 1 means one third */
        middle = high / 3;
    uint8_t half = steps / 2;
    if (step <= half)
        return (uint8_t)(low + ((int16_t)middle - low) * (int32_t)step / half);
    return (uint8_t)(middle + ((int16_t)high - middle) * (int32_t)(step - half) / (steps - half));
}

static void on_speed(const dcc_address_t *a, const dcc_speed_t *s)
{
    bool dir = s->forward;

    if (a == NULL) {                    /* broadcast: stop only */
        motor_output(0, forward);
        return;
    }
    /* in a consist only the consist address drives */
    if (cv_load(19) & 0x7F) {
        if (a->kind != DCC_ADDR_CONSIST_SHORT)
            return;
        if (cv_load(19) & 0x80)
            dir = !dir;
    }
    if (cv_load(29) & 0x01)
        dir = !dir;
    if (dir != forward) {
        forward = dir;
        update_outputs();
    }
    motor_output(s->step == DCC_SPEED_ESTOP ? 0 : duty_for(s->step, s->steps), forward);
}

#ifndef DCC_MINIMAL
static void on_consist(const dcc_address_t *a, uint8_t address, bool reversed)
{
    (void)a;
    cv_store(19, (uint8_t)(address | (reversed ? 0x80 : 0)));
    dcc_set_addresses(&dcc, list, load_addresses());
}
#endif

/* ---- CVs and states ---- */

static bool on_cv_read(uint16_t cv, uint8_t *value)
{
    if (cv == 7) {
        *value = SOFTWARE_VERSION;
        return true;
    }
    if (cv == 65) {
        *value = SOFTWARE_SUBVERSION;
        return true;
    }
    if (!cv_exists(cv))
        return false;
    *value = cv_load(cv);
    return true;
}

static bool on_cv_write(uint16_t cv, uint8_t value)
{
    if (cv == 8 && value == 8) {        /* too long for the ACK window */
        factory_reset = true;
        return true;
    }
    if (!cv_exists(cv))
        return false;
    if (cv == 1 && (value == 0 || value > 127))
        return false;
    cv_store(cv, value);
    if (cv == 1)                        /* the short address is active now */
        cv_store(29, cv_load(29) & ~0x20);
    if (cv == 1 || (cv >= 17 && cv <= 19) || cv == 29)
        dcc_set_addresses(&dcc, list, load_addresses());
    if (cv == 28 || cv == 29)
        dcc_set_options(&dcc, load_options());
    update_outputs();
    return true;
}

static void on_reset(void)
{
    motor_output(0, forward);
    keys = 0;
    update_outputs();
}

static void on_service_mode(bool active)
{
    service = active;
    motor_output(0, forward);
    update_outputs();
}

static const dcc_hooks_t hooks = {
    .reset        = on_reset,
    .service_mode = on_service_mode,
    .cv_read      = on_cv_read,
    .cv_write     = on_cv_write,
    .speed        = on_speed,
    .functions    = on_functions,
#ifndef DCC_MINIMAL
    .consist      = on_consist,
#endif
};

static dcc_config_t config = {
    .hooks           = &hooks,
    .addresses       = list,
    .manufacturer_id = 13,              /* public domain and DIY */
    .input_pin       = BOARD_INPUT_PIN,
    .railcom_pin     = BOARD_RAILCOM_PIN,
    .ack_pin         = BOARD_ACK_PIN,
    .ack_pin2        = DCC_PIN_NONE,
    .capture_timer   = 0,
    .railcom_timer   = 1,
    .event_channel   = BOARD_EVENT_CHANNEL,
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
        if (factory_reset) {
            _delay_ms(10);              /* let the ACK pulse finish */
            cv_defaults();
            factory_reset = false;
            dcc_set_options(&dcc, load_options());
            dcc_set_addresses(&dcc, list, load_addresses());
        }
    }
}
