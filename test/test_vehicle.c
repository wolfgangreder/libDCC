/* PC tests for libDCCv, also built with the minimal profile and as libDCCvc. */
#include <stdio.h>
#include <string.h>

#include "sim.h"

/* ---- application under test ---- */
static struct {
    int reset, service_on, service_off, reads, writes, packets, speeds, functions, binaries,
        analogs, consists, updates;
    dcc_speed_t speed;
    uint16_t number;
    uint8_t first, count, states, channel, value, consist;
    bool on, reversed, broadcast;
    uint32_t f0_31;
    uint8_t id[8];
} app;

static uint8_t cv[1025];
static bool cv_known[1025];
static bool swallow, follow_address;
static dcc_address_t follow;

static void on_reset(void) { app.reset++; }
static void on_service(bool a) { if (a) app.service_on++; else app.service_off++; }
static bool on_packet(const uint8_t *d, uint8_t n) { (void)d; (void)n; app.packets++; return swallow; }
static bool on_read(uint16_t n, uint8_t *v) { app.reads++; *v = cv[n]; return cv_known[n]; }

static bool on_write(uint16_t n, uint8_t v)
{
    app.writes++;
    if (!cv_known[n])
        return false;
    cv[n] = v;
    if (follow_address && n == 1) {
        follow.number = v;
        follow.count = 1;
        follow.kind = DCC_ADDR_SHORT;
        CHECK_EQ(dcc_set_addresses(&sim_dcc, &follow, 1), DCC_OK);
    }
    return true;
}

static void on_speed(const dcc_address_t *a, const dcc_speed_t *s)
{
    app.speeds++;
    app.speed = *s;
    app.broadcast = a == NULL;
    app.number = a ? a->number : 0;
}

static void on_functions(const dcc_address_t *a, uint8_t first, uint8_t count, uint8_t states)
{
    (void)a;
    app.functions++;
    app.first = first;
    app.count = count;
    app.states = states;
    if (first < 32)
        app.f0_31 = (app.f0_31 & ~(((1ULL << count) - 1) << first)) | ((uint32_t)states << first);
}

static void on_binary(const dcc_address_t *a, uint16_t n, bool on)
{ (void)a; app.binaries++; app.number = n; app.on = on; }
static void on_analog(const dcc_address_t *a, uint8_t c, uint8_t v)
{ (void)a; app.analogs++; app.channel = c; app.value = v; }
static void on_consist(const dcc_address_t *a, uint8_t n, bool r)
{ (void)a; app.consists++; app.consist = n; app.reversed = r; }
static void on_update(const uint8_t *id, const uint8_t *sn)
{ app.updates++; memcpy(app.id, id, 4); memcpy(app.id + 4, sn, 4); }

static const dcc_hooks_t hooks = {
    .reset = on_reset, .service_mode = on_service, .cv_read = on_read, .cv_write = on_write,
    .packet = on_packet, .update_request = on_update, .speed = on_speed, .functions = on_functions,
    .binary_state = on_binary, .analog = on_analog, .consist = on_consist,
};
static const dcc_address_t own[] = {
    { 3, 1, DCC_ADDR_SHORT }, { 1000, 1, DCC_ADDR_LONG },
};
static dcc_config_t config;

#define ACK1 DCC_PIN(D, 4)
#define ACK2 DCC_PIN(D, 5)

static void start(uint8_t options)
{
    config = (dcc_config_t){
        .hooks = &hooks, .addresses = own, .address_count = 2, .options = options,
        .manufacturer_id = 13, .input_pin = DCC_PIN(D, 2),
#if DCC_HAS_RAILCOM
        .railcom_pin = DCC_PIN(A, 0),
#else
        .railcom_pin = DCC_PIN_NONE,
#endif
        .ack_pin = ACK1, .ack_pin2 = ACK2, .railcom_timer = 1,
    };
    memset(cv, 0, sizeof cv);
    memset(cv_known, 0, sizeof cv_known);
    for (int i = 1; i <= 100; i++)
        cv_known[i] = true;
    cv[1] = 3; cv[29] = 0x0E;
    swallow = follow_address = false;
    sim_reset(&config);
    memset(&app, 0, sizeof app);
}

/* ---- bits and packets ---- */
static void test_bits(void)
{
    start(0);
    sim_packet(2, 3, 0x74);
    CHECK_EQ(app.speeds, 1);

    /* tolerance limits of RCN-210 for decoders */
    static const double limits[][2] = { { 52, 90 }, { 64, 90 }, { 52, 5000 }, { 64, 9990 } };
    for (int i = 0; i < 4; i++) {
        start(0);
        sim_one = limits[i][0];
        sim_zero = limits[i][1];
        if (sim_zero > 5500)                /* a whole packet of these is not needed */
            sim_zero = 9900;
        sim_packet(2, 3, 0x74);
        CHECK_EQ(app.speeds, 1);
    }

    /* outside: neither one nor zero */
    start(0);
    sim_one = 40;
    sim_packet(2, 3, 0x74);
    CHECK_EQ(app.packets, 0);
    start(0);
    sim_zero = 78;
    sim_packet(2, 3, 0x74);
    CHECK_EQ(app.packets, 0);

    /* stretched zero, only one half */
    start(0);
    sim_ones(17);
    uint8_t p[3] = { 3, 0x74, 3 ^ 0x74 };
    for (int i = 0; i < 3; i++) {
        sim_half(100); sim_half(i == 1 ? 7000 : 100);
        for (int b = 7; b >= 0; b--)
            sim_bit((p[i] >> b) & 1);
    }
    sim_bit(1);
    dcc_process(&sim_dcc);
    CHECK_EQ(app.speeds, 1);
}

static void test_packets(void)
{
    /* 9 sync bits are too few, 10 are enough */
    start(0);
    sim_wait_ms(1);
    sim_half(500);
    sim_preamble = 9;
    sim_packet(2, 3, 0x74);
    CHECK_EQ(app.packets, 0);
    sim_half(500);
    sim_preamble = 10;
    sim_packet(2, 3, 0x74);
    CHECK_EQ(app.packets, 1);

    /* wrong checksum, then a good packet */
    start(0);
    uint8_t bad[3] = { 3, 0x74, 0x00 };
    sim_raw(bad, 3);
    CHECK_EQ(app.packets, 0);
    sim_idle();
    CHECK_EQ(app.packets, 1);

    /* too short and too long */
    start(0);
    uint8_t two[2] = { 0x55, 0x55 };
    sim_raw(two, 2);
    uint8_t zeros[DCC_PACKET_MAX + 1] = { 0 };
    sim_raw(zeros, DCC_PACKET_MAX + 1);
    CHECK_EQ(app.packets, 0);
    sim_raw(zeros, DCC_PACKET_MAX);
    CHECK_EQ(app.packets, 1);

    /* interrupted packet: both halves differ */
    start(0);
    sim_ones(17); sim_bit(0); sim_bit(1); sim_half(58); sim_half(100);
    sim_packet(2, 3, 0x74);
    CHECK_EQ(app.packets, 1);

    /* full buffer: old packets stay, new ones are dropped, it recovers */
    start(0);
    sim_auto_process = false;
    for (int i = 0; i < 10; i++)
        sim_packet(2, 3, 0x40 | (i & 1));
    dcc_process(&sim_dcc);
    CHECK_EQ(app.packets, DCC_SLOTS - 1);
    sim_auto_process = true;
    sim_packet(2, 3, 0x74);
    CHECK_EQ(app.packets, DCC_SLOTS);

    /* the packet hook can stop processing */
    start(0);
    swallow = true;
    sim_packet(2, 3, 0x74);
    CHECK_EQ(app.packets, 1);
    CHECK_EQ(app.speeds, 0);
}

static unsigned rnd(void)
{
    static uint32_t x = 12345;
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    return x;
}

static void test_foreign(void)
{
    /* Motorola: 26/182 us; mfx: 50 or 100 us between edges; noise */
    start(0);
    for (int i = 0; i < 20000; i++) {
        int b = rnd() & 1;
        sim_half(b ? 182 : 26);
        sim_half(b ? 26 : 182);
    }
    dcc_process(&sim_dcc);
    CHECK_EQ(app.packets, 0);
    for (int i = 0; i < 20000; i++) {
        if (rnd() & 1) { sim_half(50); sim_half(50); } else sim_half(100);
        if (i % 1000 == 0) dcc_process(&sim_dcc);
    }
    CHECK_EQ(app.speeds + app.functions + app.writes + app.reset, 0);
    for (int i = 0; i < 20000; i++)
        sim_half(5 + rnd() % 300);
    dcc_process(&sim_dcc);
    CHECK_EQ(app.packets, 0);
    sim_packet(2, 3, 0x74);
    CHECK_EQ(app.speeds, 1);
}

/* ---- commands ---- */
static void test_speed(void)
{
    start(0);
    /* table of RCN-212: 01RG0 G4G3G2G1 */
    for (int v = 0; v < 32; v++) {
        sim_packet(2, 3, 0x60 | (v & 1) << 4 | v >> 1);
        CHECK_EQ(app.speed.step, v < 2 ? 0 : v < 4 ? DCC_SPEED_ESTOP : v - 3);
        CHECK_EQ(app.speed.steps, 28);
        CHECK(app.speed.forward);
    }
    for (int v = 0; v < 128; v++) {
        sim_packet(3, 3, 0x3F, v);
        CHECK_EQ(app.speed.step, v == 0 ? 0 : v == 1 ? DCC_SPEED_ESTOP : v - 1);
        CHECK_EQ(app.speed.steps, 126);
        CHECK(!app.speed.forward);
    }
    /* long address 1000 = 0x03E8, other addresses, broadcast */
    app.speeds = 0;
    sim_packet(4, 0xC3, 0xE8, 0x3F, 0x85);
    CHECK_EQ(app.speeds, 1);
    CHECK_EQ(app.number, 1000);
    CHECK_EQ(app.speed.step, 4);
    sim_packet(4, 0xC3, 0xE9, 0x3F, 0x85);
    sim_packet(2, 4, 0x74);
    sim_idle();
    CHECK_EQ(app.speeds, 1);
    sim_packet(2, 0, 0x61);
    CHECK_EQ(app.speeds, 2);
    CHECK(app.broadcast);
    CHECK_EQ(app.speed.step, DCC_SPEED_ESTOP);

    dcc_set_options(&sim_dcc, DCC_OPT_SPEED_14);
    sim_packet(2, 3, 0x7F);
    CHECK_EQ(app.speed.step, 14);
    CHECK_EQ(app.speed.steps, 14);
    CHECK_EQ(app.first * 10 + app.count, 1);
    CHECK_EQ(app.states, 1);
    sim_packet(2, 3, 0x80 | 0x15);          /* F0 has no meaning here */
    CHECK_EQ(app.first * 10 + app.count, 14);
    CHECK_EQ(app.states, 5);
}

static void test_functions(void)
{
    start(0);
    sim_packet(2, 3, 0x80 | 0x11);          /* F0 and F1 */
    CHECK_EQ(app.first, 0); CHECK_EQ(app.count, 5); CHECK_EQ(app.states, 3);
    sim_packet(2, 3, 0xB8);
    CHECK_EQ(app.first, 5); CHECK_EQ(app.count, 4); CHECK_EQ(app.states, 8);
    sim_packet(2, 3, 0xA1);
    CHECK_EQ(app.first, 9); CHECK_EQ(app.count, 4); CHECK_EQ(app.states, 1);

    static const uint8_t group[][2] = { { 0xDE, 13 }, { 0xDF, 21 }, { 0xD8, 29 }, { 0xD9, 37 },
                                        { 0xDA, 45 }, { 0xDB, 53 }, { 0xDC, 61 } };
    for (int i = 0; i < 7; i++) {
        app.functions = 0;
        sim_packet(3, 3, group[i][0], 0x5A);
#ifdef DCC_MINIMAL
        CHECK_EQ(app.functions, 0);
#else
        CHECK_EQ(app.functions, 1);
        CHECK_EQ(app.first, group[i][1]); CHECK_EQ(app.count, 8); CHECK_EQ(app.states, 0x5A);
#endif
    }
#ifndef DCC_MINIMAL
    app.speeds = 0;
    sim_packet(7, 3, 0x3C, 0x85, 0x01, 0x02, 0x04, 0x08);
    CHECK_EQ(app.speeds, 1);
    CHECK_EQ(app.speed.step, 4);
    CHECK_EQ(app.f0_31, 0x08040201);
    sim_packet(3, 3, 0xDD, 0x80 | 50);
    CHECK_EQ(app.binaries, 1); CHECK_EQ(app.number, 50); CHECK(app.on);
    sim_packet(4, 3, 0xC0, 0x05, 0x02);
    CHECK_EQ(app.binaries, 2); CHECK_EQ(app.number, 261); CHECK(!app.on);
    sim_packet(4, 3, 0x3D, 1, 99);
    CHECK_EQ(app.analogs, 1); CHECK_EQ(app.channel, 1); CHECK_EQ(app.value, 99);
    sim_packet(3, 3, 0x13, 77);
    CHECK_EQ(app.consists, 1); CHECK_EQ(app.consist, 77); CHECK(app.reversed);
#endif
    CHECK_EQ(app.reset, 0);
    sim_reset_packet();
    CHECK_EQ(app.reset, 1);
    sim_packet(2, 3, 0);
    CHECK_EQ(app.reset, 2);
    sim_packet(2, 4, 0);
    CHECK_EQ(app.reset, 2);
}

/* ---- service mode ---- */
static int pulses(void) { return sim_pulses[ACK1] + sim_pulses[ACK2]; }

static void service(int n, uint8_t a, uint8_t b, uint8_t c, int repeats)
{
    for (int i = 0; i < 3; i++) sim_reset_packet();
    for (int i = 0; i < repeats; i++) {
        if (n == 3) sim_packet(3, a, b, c); else sim_packet(2, a, b);
    }
    sim_wait_ms(10);
    sim_half(100);
}

static void test_service(void)
{
    start(0);
    /* not without a reset packet before; these are speed-like packets for address 124 */
    sim_packet(3, 0x7C, 0, 5); sim_packet(3, 0x7C, 0, 5);
    CHECK_EQ(app.writes, 0);
    /* or with another packet in between */
    sim_reset_packet(); sim_idle();
    sim_packet(3, 0x7C, 0, 5); sim_packet(3, 0x7C, 0, 5);
    CHECK_EQ(app.writes + app.service_on, 0);

    service(3, 0x7C, 0, 5, 1);                      /* once is not enough */
    CHECK_EQ(app.writes, 0);
    CHECK_EQ(app.service_on, 1);
    service(3, 0x7C, 0, 5, 5);                      /* write CV 1 = 5 */
    CHECK_EQ(app.writes, 1); CHECK_EQ(cv[1], 5); CHECK_EQ(pulses(), 1);
    CHECK(sim_pulse_ms > 5.5 && sim_pulse_ms < 6.5);
    service(3, 0x74, 0, 5, 5); CHECK_EQ(pulses(), 2);     /* verify, right */
    CHECK_EQ(sim_pulses[ACK1], 1); CHECK_EQ(sim_pulses[ACK2], 1);
    service(3, 0x74, 0, 6, 5); CHECK_EQ(pulses(), 2);     /* verify, wrong */

    cv[2] = 0x04;
    service(3, 0x78, 1, 0xE8 | 2, 5); CHECK_EQ(pulses(), 3);  /* bit 2 is 1 */
    service(3, 0x78, 1, 0xE0 | 2, 5); CHECK_EQ(pulses(), 3);  /* bit 2 is 0? */
    service(3, 0x78, 1, 0xF8 | 7, 5); CHECK_EQ(pulses(), 4);  /* set bit 7 */
    CHECK_EQ(cv[2], 0x84);
    service(3, 0x78, 1, 0xF0 | 2, 5); CHECK_EQ(pulses(), 5);
    CHECK_EQ(cv[2], 0x80);

    /* CV 8 is answered by the library, writing goes to the hook */
    service(3, 0x74, 7, 13, 5); CHECK_EQ(pulses(), 6);
    app.writes = 0;
    service(3, 0x7C, 7, 8, 5); CHECK_EQ(app.writes, 1); CHECK_EQ(pulses(), 7);

    /* CV 1024 does not exist here: byte verify silent, bit verify always */
    service(3, 0x77, 0xFF, 0, 5); CHECK_EQ(pulses(), 7);
    service(3, 0x7B, 0xFF, 0xE8, 5); CHECK_EQ(pulses(), 8);
    service(3, 0x7B, 0xFF, 0xE0, 5); CHECK_EQ(pulses(), 9);
    service(3, 0x7F, 0xFF, 0, 5); CHECK_EQ(pulses(), 9);

    /* register mode: register 5 is CV 29, paging through register 6 */
    service(2, 0x7C, 0x06, 0, 5); CHECK_EQ(cv[29], 6);
    service(2, 0x7D, 13, 0, 5);                     /* page 13: CV 49..52 */
    service(2, 0x7A, 0x77, 0, 5); CHECK_EQ(cv[51], 0x77);
    service(2, 0x7D, 1, 0, 5);
    service(2, 0x78, 44, 0, 5); CHECK_EQ(cv[1], 44);

    /* the reset hook stays quiet in service mode, it could stop the ACK pulse */
    int resets = app.reset;
    sim_reset_packet();
    CHECK_EQ(app.reset, resets);
    CHECK_EQ(app.service_off, 0);
    sim_packet(2, 3, 0x74);
    CHECK_EQ(app.service_off, 1);
    CHECK_EQ(app.speeds, 1);
    sim_packet(3, 0x7C, 0, 5); sim_packet(3, 0x7C, 0, 5);
    CHECK_EQ(cv[1], 44);

    /* extended manufacturer ID */
    start(0);
    config.manufacturer_id = 0x123;
    service(3, 0x74, 7, 238, 5); CHECK_EQ(pulses(), 1);
    service(3, 0x74, 106, 0x01, 5); CHECK_EQ(pulses(), 2);
    service(3, 0x74, 107, 0x23, 5); CHECK_EQ(pulses(), 3);
}

/* ---- programming on the main ---- */
static void test_pom(void)
{
    start(0);
    sim_packet(4, 3, 0xEC, 1, 50);
    CHECK_EQ(app.writes, 0);
    sim_packet(2, 5, 0x74);                 /* other decoder: does not matter */
    sim_packet(4, 3, 0xEC, 1, 50);
    CHECK_EQ(app.writes, 1); CHECK_EQ(cv[2], 50);
    sim_packet(4, 3, 0xEC, 1, 50); sim_packet(4, 3, 0xEC, 1, 50);
    CHECK_EQ(app.writes, 1);                /* once per command */

    sim_packet(4, 3, 0xEC, 1, 60);
    sim_packet(2, 3, 0x74);                 /* packet for us in between */
    sim_packet(4, 3, 0xEC, 1, 60);
    CHECK_EQ(cv[2], 50);
    sim_packet(2, 0, 0x60);                 /* broadcast in between */
    sim_packet(4, 3, 0xEC, 1, 60);
    CHECK_EQ(cv[2], 50);
    sim_packet(4, 3, 0xEC, 1, 60);
    CHECK_EQ(cv[2], 60);

    sim_packet(4, 3, 0xE8, 1, 0xF8); sim_packet(4, 3, 0xE8, 1, 0xF8);
    CHECK_EQ(cv[2], 61);
    sim_packet(5, 0xC3, 0xE8, 0xEC, 2, 7); sim_packet(5, 0xC3, 0xE8, 0xEC, 2, 7);
    CHECK_EQ(cv[3], 7);

    /* broadcast must not write */
    sim_packet(4, 0, 0xEC, 1, 1); sim_packet(4, 0, 0xEC, 1, 1);
    CHECK_EQ(cv[2], 61);

    /* short forms */
    sim_packet(3, 3, 0xF2, 9);
    CHECK_EQ(cv[23], 9);
    sim_packet(3, 3, 0xF3, 8);
    CHECK_EQ(cv[24], 8);
    sim_packet(4, 3, 0xF4, 0xC7, 0xD0);
    CHECK_EQ(cv[17], 0);
    sim_packet(4, 3, 0xF4, 0xC7, 0xD0);
    CHECK_EQ(cv[17], 0xC7); CHECK_EQ(cv[18], 0xD0); CHECK_EQ(cv[29], 0x2E);

    /* invalid address lists change nothing */
    dcc_address_t bad[] = { { 0, 1, DCC_ADDR_SHORT }, { 128, 1, DCC_ADDR_SHORT },
        { 127, 2, DCC_ADDR_SHORT }, { 10240, 1, DCC_ADDR_LONG }, { 5, 0, DCC_ADDR_SHORT },
        { 5, 1, DCC_ADDR_ACCESSORY }, { 5, 1, 99 } };
    for (int i = 0; i < 7; i++)
        CHECK_EQ(dcc_set_addresses(&sim_dcc, &bad[i], 1), DCC_ERR_ADDRESS);
    CHECK_EQ(dcc_set_addresses(&sim_dcc, own, DCC_MAX_ADDRESSES + 1), DCC_ERR_ADDRESS);
    app.speeds = 0;
    sim_packet(2, 3, 0x74);
    CHECK_EQ(app.speeds, 1);

#ifndef DCC_MINIMAL
    /* no CV access through a consist address */
    dcc_address_t list[] = { { 3, 1, DCC_ADDR_SHORT }, { 40, 1, DCC_ADDR_CONSIST_SHORT } };
    CHECK_EQ(dcc_set_addresses(&sim_dcc, list, 2), DCC_OK);
    sim_packet(2, 40, 0x74);
    CHECK_EQ(app.speeds, 2);
    sim_packet(4, 40, 0xEC, 1, 1); sim_packet(4, 40, 0xEC, 1, 1);
    CHECK_EQ(cv[2], 61);
#endif
}

/* ---- RailCom ---- */
#if DCC_HAS_RAILCOM
static const uint8_t code[64] = {
    0xAC,0xAA,0xA9,0xA5,0xA3,0xA6,0x9C,0x9A,0x99,0x95,0x93,0x96,0x8E,0x8D,0x8B,0xB1,
    0xB2,0xB4,0xB8,0x74,0x72,0x6C,0x6A,0x69,0x65,0x63,0x66,0x5C,0x5A,0x59,0x55,0x53,
    0x56,0x4E,0x4D,0x4B,0x47,0x71,0xE8,0xE4,0xE2,0xD1,0xC9,0xC5,0xD8,0xD4,0xD2,0xCA,
    0xC6,0xCC,0x78,0x17,0x1B,0x1D,0x1E,0x2E,0x36,0x3A,0x27,0x2B,0x2D,0x35,0x39,0x33 };

static int decode(int i)
{
    if (i >= sim_tx_count) return -1;
    for (int n = 0; n < 64; n++) if (code[n] == sim_tx[i].byte) return n;
    return 0x100 | sim_tx[i].byte;
}
static int datagram(int i) { return decode(i) << 6 | decode(i + 1); }   /* ID and 8 bits */

static void check_times(void)
{
    for (int i = 0; i < sim_tx_count; i++) {
        double t = sim_tx[i].us;
        CHECK((t >= 80 && t + 40 <= 177) || (t >= 193 && t + 40 <= 454));
        int bits = 0;
        for (int b = 0; b < 8; b++) bits += sim_tx[i].byte >> b & 1;
        CHECK_EQ(bits, 4);
    }
}

static void test_railcom(void)
{
    const uint8_t both = DCC_OPT_RAILCOM_CH1 | DCC_OPT_RAILCOM_CH2;

    start(both);
    sim_cutout = true;
    sim_packet(2, 3, 0x74);
    check_times();
    CHECK_EQ(sim_tx_count, 4);
    int first = datagram(0);
    CHECK_EQ(sim_tx[2].byte, 0x0F);
    sim_packet(2, 9, 0x74);                 /* other decoder: channel 1 only */
    check_times();
    CHECK_EQ(sim_tx_count, 2);
    int second = datagram(0);
    CHECK((first == 0x100 && second == 0x203) || (first == 0x203 && second == 0x100));
    sim_idle();             CHECK_EQ(sim_tx_count, 0);
    sim_packet(2, 0, 0x61); CHECK_EQ(sim_tx_count, 0);
    sim_packet(3, 0x81, 0xF9, 0); CHECK_EQ(sim_tx_count, 0);    /* accessory */

    /* station without cutout: silence, and reception goes on */
    app.speeds = 0;
#ifndef DCC_ZCD
    sim_cutout = false;
    for (int i = 0; i < 5; i++) {
        sim_packet(2, 3, 0x74);
        CHECK_EQ(sim_tx_count, 0);
    }
    CHECK_EQ(app.speeds, 5);
    sim_cutout = true;
#else
    CHECK(sim_input_is_on);
    CHECK(sim_input_on_us > 488 && sim_input_on_us < 495);
    for (int i = 0; i < 5; i++)
        sim_packet(2, 3, 0x74);
    CHECK_EQ(app.speeds, 5);
#endif

    /* CV read: first two ACK, then the value, also for repetitions */
    dcc_set_options(&sim_dcc, DCC_OPT_RAILCOM_CH2);
    cv[2] = 0xA7;
    sim_packet(4, 3, 0xE4, 1, 0);
    CHECK_EQ(sim_tx_count, 2); CHECK_EQ(sim_tx[0].byte, 0x0F); CHECK_EQ(sim_tx[1].byte, 0x0F);
    sim_packet(4, 3, 0xE4, 1, 0); check_times(); CHECK_EQ(datagram(0), 0xA7);
    sim_packet(4, 3, 0xE4, 1, 0); CHECK_EQ(datagram(0), 0xA7);
    CHECK_EQ(app.reads, 1);
    sim_packet(2, 3, 0x74); CHECK_EQ(sim_tx[0].byte, 0x0F);     /* already delivered */
    cv[2] = 0x11;                                               /* read again */
    sim_packet(4, 3, 0xE4, 1, 0); CHECK_EQ(sim_tx[0].byte, 0x0F);
    sim_packet(2, 3, 0x74); CHECK_EQ(datagram(0), 0x11);        /* with any command */

    /* write: never the old value */
    sim_packet(4, 3, 0xEC, 1, 0x42); CHECK_EQ(sim_tx[0].byte, 0x0F);
    sim_packet(4, 3, 0xEC, 1, 0x42); CHECK_EQ(sim_tx[0].byte, 0x0F);
    sim_packet(4, 3, 0xEC, 1, 0x42); CHECK_EQ(datagram(0), 0x42);
    /* missing CV: ACK and NACK */
    sim_packet(4, 3, 0xE7, 0xFF, 0); sim_packet(4, 3, 0xE7, 0xFF, 0);
    CHECK_EQ(sim_tx[0].byte, 0x0F); CHECK_EQ(sim_tx[1].byte, 0x3C);
    /* CV 17 and 18: two datagrams */
    for (int i = 0; i < 3; i++) sim_packet(4, 3, 0xF4, 0xC3, 0xE8);
    CHECK_EQ(sim_tx_count, 4); CHECK_EQ(datagram(0), 0xC3); CHECK_EQ(datagram(2), 0xE8);

    /* dynamic values: two per packet, 18 bit each */
    CHECK(dcc_railcom_dyn(&sim_dcc, 0, 88));
    CHECK(dcc_railcom_dyn(&sim_dcc, 26, 0xC5));
    CHECK(dcc_railcom_dyn(&sim_dcc, 7, 1));
    CHECK(!dcc_railcom_dyn(&sim_dcc, 7, 2));
    sim_packet(2, 3, 0x74);
    check_times();
    CHECK_EQ(sim_tx_count, 6);
    CHECK_EQ(datagram(0), 0x700 | 88); CHECK_EQ(decode(2), 0);
    CHECK_EQ(datagram(3), 0x700 | 0xC5); CHECK_EQ(decode(5), 26);
    sim_packet(2, 3, 0x74);
    CHECK_EQ(sim_tx_count, 3); CHECK_EQ(datagram(0), 0x701);
    sim_packet(2, 3, 0x74);
    CHECK_EQ(sim_tx_count, 2);

    /* new address: the reply still goes out on the old one */
    follow_address = true;
    sim_packet(4, 3, 0xEC, 0, 9); sim_packet(4, 3, 0xEC, 0, 9);
    app.speeds = 0;
    sim_packet(2, 3, 0x74); CHECK_EQ(datagram(0), 9);
    sim_packet(2, 3, 0x74); CHECK_EQ(sim_tx_count, 0);
    sim_packet(2, 9, 0x74); CHECK_EQ(sim_tx_count, 2);
    /* ... or the station changes over at once */
    sim_packet(4, 9, 0xEC, 0, 12); sim_packet(4, 9, 0xEC, 0, 12);
    app.speeds = 0;
    sim_packet(2, 12, 0x74); CHECK_EQ(app.speeds, 1); CHECK_EQ(datagram(0), 12);

    /* automatic channel 1: off after 8 packets, on again after a while */
    start(both | DCC_OPT_RAILCOM_CH1_AUTO);
    sim_cutout = true;
    for (int i = 0; i < 8; i++) { sim_packet(2, 3, 0x74); CHECK_EQ(sim_tx_count, 4); }
    sim_packet(2, 3, 0x74); CHECK_EQ(sim_tx_count, 2);
    sim_packet(2, 9, 0x74); CHECK_EQ(sim_tx_count, 0);
    for (int i = 0; i < 700; i++) sim_idle();
    sim_packet(2, 9, 0x74); CHECK_EQ(sim_tx_count, 2);

    /* long address and consist in channel 1; no reply in channel 2 for a consist */
#ifndef DCC_MINIMAL
    start(both);
    sim_cutout = true;
    dcc_address_t list[] = { { 1000, 1, DCC_ADDR_LONG }, { 40, 1, DCC_ADDR_CONSIST_SHORT } };
    CHECK_EQ(dcc_set_addresses(&sim_dcc, list, 1), DCC_OK);
    sim_packet(2, 9, 0x74); int a = datagram(0);
    sim_packet(2, 9, 0x74); int b = datagram(0);
    CHECK_EQ(a + b, 0x183 + 0x2E8);
    CHECK_EQ(dcc_set_addresses(&sim_dcc, list, 2), DCC_OK);
    sim_packet(2, 40, 0x74); a = datagram(0); CHECK_EQ(sim_tx_count, 2);
    sim_packet(2, 9, 0x74); b = datagram(0);
    CHECK_EQ(a + b, 0x160 + 0x228);
#endif

    /* no replies in service mode, but ACK pulses */
    start(both);
    sim_cutout = true;
    sim_reset_packet(); sim_reset_packet();
    for (int i = 0; i < 4; i++) { sim_packet(3, 0x74, 0, 3); CHECK_EQ(sim_tx_count, 0); }
    sim_wait_ms(8);
    CHECK_EQ(pulses(), 1);
}
#endif

#if DCC_VERSION < DCC_VERSION_NUMBER(0, 0, 0) || DCC_VERSION >= DCC_VERSION_NUMBER(99, 0, 0)
#error "DCC_VERSION cannot be compared"
#endif

static void test_version(void)
{
    /* TEST_VERSION is the version CMake read from the header */
    CHECK(strcmp(DCC_VERSION_STRING, TEST_VERSION) == 0);
    CHECK_EQ(DCC_VERSION, DCC_VERSION_MAJOR * 10000L + DCC_VERSION_MINOR * 100L + DCC_VERSION_PATCH);
    CHECK(DCC_VERSION_NUMBER(0, 1, 0) < DCC_VERSION_NUMBER(0, 1, 1));
    CHECK(DCC_VERSION_NUMBER(0, 1, 99) < DCC_VERSION_NUMBER(0, 2, 0));
    CHECK(DCC_VERSION_NUMBER(0, 99, 99) < DCC_VERSION_NUMBER(1, 0, 0));
}

static void test_config(void)
{
    start(0);
    config.manufacturer_id = 0;
    CHECK_EQ(dcc_init(&sim_dcc, &config), DCC_ERR_CONFIG);
    config.manufacturer_id = 4096;
    CHECK_EQ(dcc_init(&sim_dcc, &config), DCC_ERR_CONFIG);
    config.manufacturer_id = 13;
    config.hooks = NULL;
    CHECK_EQ(dcc_init(&sim_dcc, &config), DCC_ERR_CONFIG);
    config.hooks = &hooks;
    config.address_count = DCC_MAX_ADDRESSES + 1;
    CHECK_EQ(dcc_init(&sim_dcc, &config), DCC_ERR_ADDRESS);
}

#if DCC_HAS_UPDATE
static void test_update(void)
{
    static const uint8_t v[8] = { 0x01, 0x02, 0x03, 0x04, 0xAA, 0xBB, 0xBB, 0xDD };
    start(0);
    for (int broken = 1; broken >= 0; broken--) {
        for (int r = 0; r < 2; r++) sim_packet(4, 0, 0xE4, 7, 0xFF);
        for (int i = 0; i < 8; i++)
            for (int r = 0; r < 2; r++)         /* each packet twice */
                sim_packet(4, 0, 0xE4, broken && i == 5 ? 100 : 104 + (i & 1), v[i]);
        CHECK_EQ(app.updates, !broken);
    }
    CHECK(memcmp(app.id, v, 8) == 0);
    CHECK_EQ(app.writes, 0);
}
#endif

int main(void)
{
    test_bits();
    test_packets();
    test_foreign();
    test_speed();
    test_functions();
    test_service();
    test_pom();
#if DCC_HAS_RAILCOM
    test_railcom();
#endif
#if DCC_HAS_UPDATE
    test_update();
#endif
    test_version();
    test_config();
    printf("%d checks, %d failed\n", checks, failures);
    return failures != 0;
}
