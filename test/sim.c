/* Simulated track signal and hardware for the PC tests. */
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "sim.h"

#define TICKS_PER_US (DCC_TICK_HZ / 1e6)

dcc_t    sim_dcc;
bool     sim_cutout, sim_poll, sim_auto_process = true, sim_input_is_on;
double   sim_one = 58, sim_zero = 100, sim_input_on_us, sim_pulse_ms;
int      sim_preamble = 17;
sim_tx_t sim_tx[64];
int      sim_tx_count, sim_pulses[256];
int      failures, checks;

static double now_us;               /* start at a large value to test wrap */
static double end_us;
static double byte_end, byte_start;
static bool   timer_on, edge_due;
static uint16_t timer_when;
static double timer_us, pulse_start[256];
static bool   level[256];

static uint16_t ticks(double us) { return (uint16_t)(uint64_t)(us * TICKS_PER_US); }

/* ---- called by the library ---- */
bool     sim_capture_due(void) { return edge_due; }
uint16_t sim_capture(void)     { edge_due = false; return ticks(now_us); }
uint16_t sim_now(void)         { return ticks(now_us); }
void     sim_timer_stop(void)  { timer_on = false; }
bool     sim_timer_due(void)   { return timer_on && now_us >= timer_us; }

void sim_timer_at(uint16_t when)
{
    int16_t wait = (int16_t)(when - ticks(now_us));
    timer_when = when;
    timer_us = now_us + (wait < 4 ? 4 : wait) / TICKS_PER_US;
    timer_on = true;
}

bool sim_uart_ready(void)
{
    if (byte_start <= now_us)
        return true;
    now_us += 1 / TICKS_PER_US;     /* the library waits */
    return false;
}

void sim_uart_put(uint8_t b)
{
    byte_start = byte_end > now_us ? byte_end : now_us;
    byte_end = byte_start + 40;
    if (sim_tx_count < 64) {
        sim_tx[sim_tx_count].byte = b;
        sim_tx[sim_tx_count++].us = byte_start - end_us;
    }
}

void sim_pin(dcc_pin_t pin, bool on)
{
    if (on && !level[pin])
        pulse_start[pin] = now_us;
    if (!on && level[pin]) {
        sim_pulses[pin]++;
        sim_pulse_ms = (now_us - pulse_start[pin]) / 1000;
    }
    level[pin] = on;
}

void sim_input(bool on)
{
    sim_input_is_on = on;
    if (on)
        sim_input_on_us = now_us - end_us;
}

/* ---- time ---- */
static void run_until(double us)
{
    if (sim_poll) {
        while (now_us + 20 < us) {
            now_us += 20;
            dcc_poll(&sim_dcc);
        }
    } else {
        while (timer_on && timer_us <= us) {
            if (timer_us > now_us)
                now_us = timer_us;
            dcc_isr_railcom(&sim_dcc);
        }
    }
    if (us > now_us)
        now_us = us;
}

static double edge_us;

static void edge(void)
{
    edge_due = true;
    if (sim_poll)
        dcc_poll(&sim_dcc);
    else if (sim_input_is_on)
        dcc_isr_capture(&sim_dcc);
}

void sim_half(double us)
{
    edge_us += us;
    run_until(edge_us);
    edge();
}

void sim_bit(int one)
{
    sim_half(one ? sim_one : sim_zero);
    sim_half(one ? sim_one : sim_zero);
}

void sim_ones(int n) { while (n--) sim_bit(1); }

void sim_raw(const uint8_t *data, int n)
{
    sim_ones(sim_preamble);
    for (int i = 0; i < n; i++) {
        sim_bit(0);
        for (int b = 7; b >= 0; b--)
            sim_bit((data[i] >> b) & 1);
    }
    end_us = edge_us + 2 * sim_one;
    sim_tx_count = 0;
    sim_bit(1);
    if (sim_cutout) {
        sim_half(29);                       /* cutout starts */
        sim_half(431);                      /* ... and ends after 460 us */
        sim_ones(2);
    } else {
        sim_ones(5);
    }
    if (sim_auto_process)
        dcc_process(&sim_dcc);
}

void sim_packet(int n, ...)
{
    uint8_t p[16], sum = 0;
    va_list ap;

    va_start(ap, n);
    for (int i = 0; i < n; i++)
        sum ^= p[i] = (uint8_t)va_arg(ap, int);
    va_end(ap);
    p[n] = sum;
    sim_raw(p, n + 1);
}

void sim_idle(void)         { sim_packet(2, 0xFF, 0x00); }
void sim_reset_packet(void) { sim_packet(2, 0x00, 0x00); }

void sim_wait_ms(double ms)
{
    edge_us += ms * 1000;
    run_until(edge_us);
}

void sim_reset(const dcc_config_t *config)
{
    memset(sim_pulses, 0, sizeof sim_pulses);
    memset(level, 0, sizeof level);
    timer_on = edge_due = false;
    byte_end = byte_start = 0;
    edge_us = now_us = 30000;
    sim_cutout = sim_poll = false;
    sim_auto_process = true;
    sim_input_is_on = true;
    sim_one = 58;
    sim_zero = 100;
    sim_preamble = 17;
    sim_tx_count = 0;
    CHECK_EQ(dcc_init(&sim_dcc, config), DCC_OK);
    sim_half(50);
}
