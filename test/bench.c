/*
 * Run time of the interrupt parts, for the instruction simulator in avr-gdb.
 * Built as "bench" with the examples, run with scripts/bench.py. The hardware
 * is only memory there, so the packet is put into the buffer directly.
 */
#include "dcc_internal.h"

static dcc_t dcc;
static const dcc_hooks_t hooks = { 0 };
#ifdef DCC_LIB_VEHICLE
static const dcc_address_t list[] = {
    { 100, 1, DCC_ADDR_SHORT }, { 5, 1, DCC_ADDR_SHORT }, { 6, 1, DCC_ADDR_SHORT },
    { 1000, 1, DCC_ADDR_LONG },
};
static const uint8_t packet[] = { 0xC3, 0xE8, 0x3F, 0x85, 0x91 };
#endif
static const dcc_config_t config = {
    .hooks = &hooks, .addresses = list, .address_count = 4, .manufacturer_id = 13,
    .options = DCC_OPT_RAILCOM_CH1 | DCC_OPT_RAILCOM_CH2,
    .input_pin = DCC_PIN(D, 6), .railcom_pin = DCC_PIN(D, 1), .ack_pin = DCC_PIN(D, 4),
    .ack_pin2 = DCC_PIN_NONE,
};

/* breakpoints of the script */
void __attribute__((noinline)) bench_edge(void)    { dcc_isr_capture(&dcc); }
void __attribute__((noinline)) bench_end(void)     { dcc_isr_capture(&dcc); }
void __attribute__((noinline)) bench_prepare(void) { dcc_isr_railcom(&dcc); }
void __attribute__((noinline)) bench_reply(void)   { dcc_isr_railcom(&dcc); }
void __attribute__((noinline)) bench_done(void)    { __asm__ __volatile__("nop"); }

static uint16_t t;
static void half(uint16_t us) { t += US(us); ICR1 = t; TCNT1 = t; }

int main(void)
{
    dcc_init(&dcc, &config);
    for (uint8_t i = 0; i < 40; i++) { half(58); dcc_isr_capture(&dcc); }
    for (uint8_t i = 0; i < sizeof packet; i++) {
        half(100); dcc_isr_capture(&dcc); half(100); dcc_isr_capture(&dcc);
        for (uint8_t b = 0x80; b; b >>= 1) {
            uint8_t us = packet[i] & b ? 58 : 100;
            half(us); dcc_isr_capture(&dcc);
            half(us);
            if (i == 2 && b == 1) bench_edge(); else dcc_isr_capture(&dcc);
        }
    }
    half(58); dcc_isr_capture(&dcc);
    half(58); bench_end();                      /* packet complete */
    dcc_railcom_dyn(&dcc, 0, 1);
    dcc_railcom_dyn(&dcc, 1, 2);
    TCNT1 = t + US(40);
    bench_prepare();
    TCNT1 = t + US(80);
    bench_reply();                              /* sends channel 1, builds channel 2 */
    bench_done();
    for (;;) { }
}
