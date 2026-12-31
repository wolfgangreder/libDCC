/* PC tests for the bootloader build: polling and raw packets. */
#include <stdio.h>
#include <string.h>

#include "sim.h"

static int packets;
static uint8_t last[DCC_PACKET_MAX], last_length, cv5 = 7;

static bool on_packet(const uint8_t *d, uint8_t n)
{ packets++; last_length = n; memcpy(last, d, n); return false; }
static bool on_read(uint16_t n, uint8_t *v) { *v = cv5; return n == 5; }
static bool on_write(uint16_t n, uint8_t v) { cv5 = v; return n == 5; }

static const dcc_hooks_t hooks = { .packet = on_packet, .cv_read = on_read, .cv_write = on_write };
static const dcc_address_t own = { 3, 1, DCC_ADDR_SHORT };
static const dcc_config_t config = {
    .hooks = &hooks, .addresses = &own, .address_count = 1, .manufacturer_id = 13,
    .input_pin = DCC_PIN(D, 2), .ack_pin2 = DCC_PIN_NONE,
    .options = DCC_OPT_RAILCOM_CH2,
    .railcom_pin = DCC_HAS_RAILCOM ? DCC_PIN(A, 0) : DCC_PIN_NONE,
    .ack_pin = DCC_HAS_ACK ? DCC_PIN(D, 4) : DCC_PIN_NONE,
};

int main(void)
{
    sim_reset(&config);
    sim_poll = true;
    sim_packet(5, 0x12, 0x34, 0x56, 0x78, 0x9A);
    CHECK_EQ(packets, 1);
    CHECK_EQ(last_length, 6);
    CHECK_EQ(last[4], 0x9A);
    sim_packet(10, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10);
    CHECK_EQ(packets, 2);
    CHECK_EQ(last_length, 11);

    /* raw edges for another protocol */
    uint16_t t = 0;
    CHECK(!dcc_edge_poll(&sim_dcc, &t));

#if DCC_HAS_CV
    sim_packet(4, 3, 0xEC, 4, 21); sim_packet(4, 3, 0xEC, 4, 21);
    CHECK_EQ(cv5, 21);
#if DCC_HAS_ACK
    sim_reset_packet();
    for (int i = 0; i < 3; i++) sim_packet(3, 0x74, 4, 21);
    sim_wait_ms(8);
    CHECK_EQ(sim_pulses[DCC_PIN(D, 4)], 1);
#endif
#endif
    printf("%d checks, %d failed; dcc_t has %zu bytes here\n", checks, failures, sizeof(dcc_t));
    return failures != 0;
}
