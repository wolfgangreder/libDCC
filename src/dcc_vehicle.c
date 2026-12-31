/*
 * Commands for vehicle and function decoders (RCN-212).
 * SPDX-License-Identifier: Apache-2.0
 */
#include "dcc_internal.h"

#if defined(DCC_LIB_VEHICLE) && !defined(DCC_BOOT)

static void functions(const dcc_t *d, const dcc_address_t *a, uint8_t first, uint8_t count,
                      uint8_t states)
{
    if (d->config->hooks->functions)
        d->config->hooks->functions(a, first, count, states);
}

static void speed(const dcc_t *d, const dcc_address_t *a, uint8_t step, uint8_t steps,
                  bool forward)
{
    dcc_speed_t s;

    if (!d->config->hooks->speed)
        return;
    s.step = step;
    s.steps = steps;
    s.forward = forward;
    d->config->hooks->speed(a, &s);
}

static void speed_126(const dcc_t *d, const dcc_address_t *a, uint8_t v)
{
    uint8_t step = v & 0x7F;

    if (step == 1)
        step = DCC_SPEED_ESTOP;
    else if (step)
        step--;
    speed(d, a, step, 126, v & 0x80);
}

void dcc_command(dcc_t *d, const dcc_address_t *a, const packet_address_t *adr,
                 const uint8_t *data, uint8_t length)
{
    const uint8_t *c = data + adr->size;
    uint8_t n = length - adr->size - 1; /* command bytes */
    uint8_t b = c[0];
    bool f0_in_speed = d->options & DCC_OPT_SPEED_14;

    if (length <= adr->size + 1)
        return;

    if ((b & 0xC0) == 0x40) {           /* 14 or 28 steps */
        uint8_t v = b & 0x0F;
        if (n != 1)
            return;
        if (f0_in_speed) {
            speed(d, a, v == 0 ? 0 : v == 1 ? DCC_SPEED_ESTOP : v - 1, 14, b & 0x20);
            if (a)
                functions(d, a, 0, 1, (b >> 4) & 1);
        } else {
            v = (uint8_t)(v << 1) | ((b >> 4) & 1);
            speed(d, a, v < 2 ? 0 : v < 4 ? DCC_SPEED_ESTOP : v - 3, 28, b & 0x20);
        }
        return;
    }

    if ((b & 0xC0) == 0x80) {           /* F0..F12 */
        if (n != 1)
            return;
        if (b & 0x20)
            functions(d, a, (b & 0x10) ? 5 : 9, 4, b & 0x0F);
        else if (f0_in_speed)
            functions(d, a, 1, 4, b & 0x0F);
        else
            functions(d, a, 0, 5, (uint8_t)((b & 0x0F) << 1) | ((b >> 4) & 1));
        return;
    }

    if (b == 0x3F) {
        if (n == 2)
            speed_126(d, a, c[1]);
        return;
    }

    if (b == 0x00) {                    /* reset for this address only */
        if (n == 1 && a && d->config->hooks->reset)
            d->config->hooks->reset();
        return;
    }

#ifndef DCC_MINIMAL
    if (b == 0x3C) {                    /* speed and F0..F31 */
        if (n < 3 || n > 6)
            return;
        speed_126(d, a, c[1]);
        for (uint8_t i = 2; i < n; i++)
            functions(d, a, (uint8_t)((i - 2) * 8), 8, c[i]);
        return;
    }
    if (b == 0x3D) {
        if (n == 3 && d->config->hooks->analog)
            d->config->hooks->analog(a, c[1], c[2]);
        return;
    }
    if ((b & 0xFE) == 0x12) {
        if (n == 2 && !(c[1] & 0x80) && d->config->hooks->consist)
            d->config->hooks->consist(a, c[1], b & 1);
        return;
    }
    if (b == 0xC0 || b == 0xDD) {
        uint16_t number = c[1] & 0x7F;
        if (n != (b == 0xDD ? 2 : 3))
            return;
        if (b == 0xC0)
            number |= (uint16_t)c[2] << 7;
        if (d->config->hooks->binary_state)
            d->config->hooks->binary_state(a, number, c[1] & 0x80);
        return;
    }
    if (n == 2 && b >= 0xD8 && b <= 0xDF) {
        uint8_t first;
        if (b >= 0xDE)
            first = b == 0xDE ? 13 : 21;
        else
            first = 29 + (uint8_t)(b - 0xD8) * 8;
        functions(d, a, first, 8, c[1]);
    }
#endif
}

#endif
