/*
 * Edge timing -> bits -> packets, and the timer steps for RailCom and ACK.
 * SPDX-License-Identifier: Apache-2.0
 */
#include "dcc_internal.h"

static uint8_t next_slot(uint8_t slot)
{
    slot++;
    return slot == DCC_SLOTS ? 0 : slot;
}

#if DCC_HAS_CV
/* Service mode starts with a service mode packet directly after a reset packet
 * and ends with the first packet that is neither (RCN-216). */
static uint8_t track_service(dcc_t *d, const dcc_slot_t *s)
{
    uint8_t state = d->service;

    if (s->length == 3 && (s->data[0] | s->data[1]) == 0)
        state |= SERVICE_ARMED;
    else if ((s->data[0] & 0xF0) == 0x70 && s->length <= 4 && state)
        state = SERVICE_ACTIVE;
    else
        state = 0;
    d->service = state;
    return state & SERVICE_ACTIVE;
}
#endif

static void packet_end(dcc_t *d)
{
    uint8_t slot = d->write;
    dcc_slot_t *s = &d->slot[slot];
    uint8_t next;

    if (d->sum != 0 || s->length < 3)
        return;

#if DCC_HAS_CV
    bool service = track_service(d, s);
    if (service)
        s->length |= SLOT_SERVICE;
#else
    const bool service = false;
#endif

#if DCC_HAS_RAILCOM
    if (!service && d->step == STEP_IDLE && dcc_railcom_on(d)) {
        if (DCC_USE_ZCD)
            hal_input_enable(false);
        d->packet_end = d->last_edge;
        d->reply_slot = slot;
        d->step = STEP_PREPARE;
        hal_timer_at(d, d->packet_end + RC_PREPARE);
    }
#else
    (void)service;
#endif

    /* If the buffer is full the packet is lost; its slot is used again. */
    next = next_slot(slot);
    if (next != d->read) {
        hal_barrier();
        d->write = next;
    }
}

void dcc_edge(dcc_t *d, uint16_t now)
{
    uint16_t dt = now - d->last_edge;
    uint8_t kind = 0;

    d->last_edge = now;

    if (dt >= ZERO_MIN) {
#if ZERO_MAX_US * (DCC_TICK_HZ / 1000UL) / 1000UL < 65535UL
        if (dt <= US(ZERO_MAX_US))
#endif
            kind = 2;
    } else if (dt >= ONE_MIN && dt <= ONE_MAX) {
        kind = 1;
    }

#if DCC_HAS_RAILCOM
    /* A half-bit straight after the packet: there is no cutout, stay silent. */
    if (!DCC_USE_ZCD && (d->step == STEP_PREPARE || d->step == STEP_CH1) && dt > US(45)) {
        d->step = STEP_IDLE;
        hal_timer_stop(d);
    }
#endif

    if (d->bit == DCC_HUNT) {
        if (kind == 1) {
            if (d->ones != 0xFF)
                d->ones++;
        } else {
            if (kind == 2 && d->ones >= SYNC_HALVES) {
                d->bit = 0;             /* first half of the start bit */
                d->half = 2;
                d->sum = 0;
                d->slot[d->write].length = 0;
            }
            d->ones = 0;
        }
        return;
    }

    if (d->half == 0 && kind != 0) {
        d->half = kind;
        return;
    }
    if (kind == 0 || kind != d->half)
        goto resync;

    /* bit complete */
    d->half = 0;
    if (d->bit == 0) {                  /* start bit or packet end bit */
        if (kind == 1) {
            packet_end(d);
            d->ones = 2;                /* may count as a sync bit */
            d->bit = DCC_HUNT;
            return;
        }
        d->bit = 1;
        return;
    }
    d->shift = (uint8_t)(d->shift << 1) | (kind & 1);
    if (d->bit++ == 8) {
        dcc_slot_t *s = &d->slot[d->write];
        uint8_t n = s->length;
        if (n >= DCC_PACKET_MAX)
            goto resync;
        s->data[n] = d->shift;
        s->length = n + 1;
        d->sum ^= d->shift;
        d->bit = 0;
    }
    return;

resync:
    d->bit = DCC_HUNT;
    d->ones = kind == 1;
}

/* ---- Timer ---- */

#if DCC_HAS_ACK
static void ack_pins(const dcc_t *d, bool on)
{
    dcc_pin_t pin = d->config->ack_pin;
    if (d->ack_second && d->config->ack_pin2 != DCC_PIN_NONE)
        pin = d->config->ack_pin2;
    hal_pin_write(pin, on);
}

#define ACK_MS 6

void dcc_ack_start(dcc_t *d)
{
    if (d->config->ack_pin == DCC_PIN_NONE)
        return;
    HAL_ATOMIC {
        if (d->step == STEP_IDLE) {
            d->ack_second ^= 1;         /* other direction than last time */
            ack_pins(d, true);
            d->ack_count = ACK_MS;
            d->step = STEP_ACK;
            hal_timer_at(d, hal_now(d) + US(1000));
        }
    }
}
#endif

#if DCC_HAS_TIMER
void dcc_timer_event(dcc_t *d)
{
#if DCC_HAS_RAILCOM
    uint16_t late = hal_now(d) - d->packet_end;
#endif

    hal_timer_stop(d);

    switch (d->step) {
#if DCC_HAS_RAILCOM
    case STEP_PREPARE:
        d->tx_ch1 = 0;
        d->tx_ch2 = 0;
        dcc_railcom_prepare(d);
        if (d->tx_ch1) {
            d->step = STEP_CH1;
            hal_timer_at(d, d->packet_end + RC_CH1);
            return;
        }
        dcc_railcom_reply(d);
        break;

    case STEP_CH1:
        if (late <= RC_CH1_LATE) {
            hal_uart_put(d, d->tx[0]);
            hal_uart_put(d, d->tx[1]);
        }
        dcc_railcom_reply(d);
        break;

    case STEP_CH2:
        if (late > US(RC_CH2_END) - d->tx_ch2 * US(40)) {
            d->tx_ch2 = 0;              /* too late, keep the data for next time */
            break;
        }
        hal_uart_put(d, d->tx[2]);
        d->tx_pos = 1;
        /* now it counts as delivered */
        if (d->tx_done & 0x80)
            d->pom_state = POM_DELIVERED;
        d->dyn_read = (d->dyn_read + (d->tx_done & 3)) & 3;
        /* fall through */
    case STEP_CH2_MORE:
        /* The UART holds two bytes: refill once per byte time. */
        if (d->tx_pos < d->tx_ch2 && hal_uart_ready(d))
            hal_uart_put(d, d->tx[2 + d->tx_pos++]);
        if (d->tx_pos < d->tx_ch2) {
            d->step = STEP_CH2_MORE;
            hal_timer_at(d, d->packet_end + late + US(44));
            return;
        }
        d->tx_ch2 = 0;
        break;

    case STEP_INPUT_ON:
        hal_input_enable(true);
        d->step = STEP_IDLE;
        return;
#endif
#if DCC_HAS_ACK
    case STEP_ACK:
        if (--d->ack_count) {
            hal_timer_at(d, hal_now(d) + US(1000));
            return;
        }
        ack_pins(d, false);
        d->step = STEP_IDLE;
        return;
#endif
    default:
        d->step = STEP_IDLE;
        return;
    }

#if DCC_HAS_RAILCOM
    if (d->tx_ch2) {
        d->step = STEP_CH2;
        hal_timer_at(d, d->packet_end + RC_CH2);
    } else if (DCC_USE_ZCD) {
        d->step = STEP_INPUT_ON;
        hal_timer_at(d, d->packet_end + RC_INPUT_ON);
    } else {
        d->step = STEP_IDLE;
    }
#endif
}
#endif

/* ---- Entry points ---- */

void dcc_isr_capture(dcc_t *d)
{
    uint16_t now;

    if (hal_capture(d, &now))
        dcc_edge(d, now);
}

void dcc_isr_railcom(dcc_t *d)
{
#if DCC_HAS_TIMER
    dcc_timer_event(d);
#else
    (void)d;
#endif
}

void dcc_poll(dcc_t *d)
{
    hal_capture_irq_off(d);
#if DCC_HAS_TIMER
    if (!d->polled) {
        d->polled = 1;
        hal_timer_irq_off(d);
    }
    if (d->step != STEP_IDLE && hal_timer_due(d))
        dcc_timer_event(d);
#endif
    if (hal_capture_due(d))
        dcc_isr_capture(d);
}

bool dcc_edge_poll(dcc_t *d, uint16_t *ticks)
{
    uint16_t now;

    hal_capture_irq_off(d);
    if (!hal_capture_due(d) || !hal_capture(d, &now))
        return false;
    *ticks = now - d->last_edge;
    d->last_edge = now;
    return true;
}
