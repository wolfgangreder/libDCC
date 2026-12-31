/* PC tests for libDCCa, also with the minimal profile. */
#include <stdio.h>
#include <string.h>

#include "sim.h"

static struct { int accessories, aspects, resets, writes; uint16_t number; uint8_t output, aspect; bool on; } app;
static uint8_t cv[1025];

static void on_accessory(const dcc_address_t *a, uint16_t n, uint8_t o, bool on)
{ CHECK(a && n >= a->number && n < a->number + a->count); app.accessories++; app.number = n; app.output = o; app.on = on; }
static void on_aspect(const dcc_address_t *a, uint16_t n, uint8_t v)
{ CHECK(a); app.aspects++; app.number = n; app.aspect = v; }
static void on_reset(void) { app.resets++; }
static bool on_read(uint16_t n, uint8_t *v) { *v = cv[n]; return true; }
static bool on_write(uint16_t n, uint8_t v) { app.writes++; cv[n] = v; return true; }

static const dcc_hooks_t hooks = { .reset = on_reset, .cv_read = on_read, .cv_write = on_write,
                                   .accessory = on_accessory, .aspect = on_aspect };
static dcc_address_t list[2];
static volatile uint8_t status[8];
static dcc_config_t config;

static void start(void)
{
    list[0] = (dcc_address_t){ 10, 4, DCC_ADDR_ACCESSORY };
    list[1] = (dcc_address_t){ 50, 1, DCC_ADDR_ACCESSORY_EXT };
    config = (dcc_config_t){ .hooks = &hooks, .addresses = list, .manufacturer_id = 13,
        .options = DCC_OPT_RAILCOM_CH2 | DCC_OPT_RAILCOM_CH1, .input_pin = DCC_PIN(D, 2),
        .railcom_pin = DCC_HAS_RAILCOM ? DCC_PIN(A, 0) : DCC_PIN_NONE,
        .ack_pin = DCC_PIN(D, 4), .ack_pin2 = DCC_PIN_NONE, .accessory_status = status };
#ifdef DCC_MINIMAL
    config.address_count = 1;
#else
    config.address_count = 2;
#endif
    sim_reset(&config);
    memset(&app, 0, sizeof app);
}

/* user address -> the two address bytes */
static void bytes(int user, int *b1, int *b2)
{
    int n = (user + 3) & 0x7FF;
    *b1 = 0x80 | (n >> 2 & 0x3F);
    *b2 = (~(n >> 8) & 7) << 4 | (n & 3) << 1;
}

static void switch_it(int user, int output, int on)
{
    int a, b;
    bytes(user, &a, &b);
    sim_packet(2, a, 0x80 | b | on << 3 | output);
}

static void aspect(int user, int value)
{
    int a, b;
    bytes(user, &a, &b);
    sim_packet(3, a, b | 1, value);
}

static void pom(int user, bool ext, int cmd, int low, int data)
{
    int a, b;
    bytes(user, &a, &b);
    sim_packet(5, a, ext ? b | 1 : 0x88 | b, cmd, low, data);
}

int main(void)
{
    /* table 1 of RCN-213 */
    static const int table[][3] = { { 1, 0x81, 0xF0 }, { 252, 0xBF, 0xF6 }, { 253, 0x80, 0xE0 },
        { 508, 0xBF, 0xE6 }, { 509, 0x80, 0xD0 }, { 2044, 0xBF, 0x86 }, { 2045, 0x80, 0xF0 },
        { 2048, 0x80, 0xF6 } };
    for (unsigned i = 0; i < sizeof table / sizeof table[0]; i++) {
        start();
        dcc_address_t one = { (uint16_t)table[i][0], 1, DCC_ADDR_ACCESSORY };
        CHECK_EQ(dcc_set_addresses(&sim_dcc, &one, 1), DCC_OK);
        dcc_process(&sim_dcc);
        sim_packet(2, table[i][1], table[i][2] | 0x09);
        CHECK_EQ(app.accessories, 1);
        CHECK_EQ(app.number, table[i][0]);
        CHECK_EQ(app.output, 1); CHECK(app.on);
    }

    start();
    for (int n = 1; n <= 2048; n++)
        switch_it(n, 0, 0);
    CHECK_EQ(app.accessories, 4);
    CHECK_EQ(app.number, 13); CHECK_EQ(app.output, 0); CHECK(!app.on);
    CHECK_EQ(app.aspects, 0);
    aspect(10, 1);                          /* extended packet, basic address */
    aspect(50, 17);
    switch_it(50, 1, 1);
#ifdef DCC_MINIMAL
    CHECK_EQ(app.aspects, 0);
#else
    CHECK_EQ(app.aspects, 1); CHECK_EQ(app.aspect, 17); CHECK_EQ(app.number, 50);
#endif
    CHECK_EQ(app.accessories, 4);
    sim_packet(2, 0x83, 0x78);              /* NOP does nothing */
    sim_packet(2, 3, 0x74);                 /* vehicle packet neither */
    CHECK_EQ(app.accessories, 4);
    CHECK_EQ(app.resets, 0);
    sim_reset_packet();
    CHECK_EQ(app.resets, 1);

    /* CV access */
    pom(10, false, 0xEC, 32, 55); CHECK_EQ(app.writes, 0);
    pom(10, false, 0xEC, 32, 55); CHECK_EQ(cv[33], 55);
    pom(14, false, 0xEC, 32, 56); pom(14, false, 0xEC, 32, 56);
    CHECK_EQ(cv[33], 55);
#ifndef DCC_MINIMAL
    pom(50, true, 0xEC, 32, 57); pom(50, true, 0xEC, 32, 57);
    CHECK_EQ(cv[33], 57);
#endif
    sim_reset_packet();
    sim_packet(3, 0x7C, 5, 99); sim_packet(3, 0x7C, 5, 99);
    CHECK_EQ(cv[6], 99);
    sim_wait_ms(8);
    CHECK_EQ(sim_pulses[DCC_PIN(D, 4)], 1);

#if DCC_HAS_RAILCOM
    /* STAT1: ID 4 and the byte of this address, nothing in channel 1 */
    start();
    sim_cutout = true;
    status[2] = 0x41; status[4] = 0x5A;
    switch_it(12, 1, 1);
    CHECK_EQ(sim_tx_count, 2);
    CHECK_EQ(sim_tx[0].byte, 0xB4);         /* 0100 01 = 0x11 */
    CHECK_EQ(sim_tx[1].byte, 0xAA);         /* 00 0001 */
    CHECK(sim_tx[0].us >= 193 && sim_tx[0].us < 200);
#ifndef DCC_MINIMAL
    aspect(50, 3);
    CHECK_EQ(sim_tx[1].byte, 0x66);         /* 0x5A: 01 1010 = 0x1A */
#endif
    switch_it(20, 1, 1);
    CHECK_EQ(sim_tx_count, 0);
    cv[33] = 0xFF;
    pom(10, false, 0xE4, 32, 0);
    CHECK_EQ(sim_tx[0].byte, 0x0F);
    pom(10, false, 0xE4, 32, 0);
    CHECK_EQ(sim_tx[0].byte, 0xA5);         /* 0000 11 */
    CHECK_EQ(sim_tx[1].byte, 0x33);
#endif

    dcc_address_t bad[] = { { 0, 1, DCC_ADDR_ACCESSORY }, { 2047, 3, DCC_ADDR_ACCESSORY },
                            { 3, 1, DCC_ADDR_SHORT } };
    for (int i = 0; i < 3; i++)
        CHECK_EQ(dcc_set_addresses(&sim_dcc, &bad[i], 1), DCC_ERR_ADDRESS);

    printf("%d checks, %d failed\n", checks, failures);
    return failures != 0;
}
