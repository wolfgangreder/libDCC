/*
 * RailCom replies (RCN-217).
 * SPDX-License-Identifier: Apache-2.0
 */
#include "dcc_internal.h"

#if DCC_HAS_RAILCOM

#define RC_ACK   0x0F
#define RC_NACK  0x3C

/* 6 data bits -> byte with four ones and four zeros */
static const uint8_t code_4of8[64] PROGMEM = {
    0xAC, 0xAA, 0xA9, 0xA5, 0xA3, 0xA6, 0x9C, 0x9A, 0x99, 0x95, 0x93, 0x96, 0x8E, 0x8D, 0x8B, 0xB1,
    0xB2, 0xB4, 0xB8, 0x74, 0x72, 0x6C, 0x6A, 0x69, 0x65, 0x63, 0x66, 0x5C, 0x5A, 0x59, 0x55, 0x53,
    0x56, 0x4E, 0x4D, 0x4B, 0x47, 0x71, 0xE8, 0xE4, 0xE2, 0xD1, 0xC9, 0xC5, 0xD8, 0xD4, 0xD2, 0xCA,
    0xC6, 0xCC, 0x78, 0x17, 0x1B, 0x1D, 0x1E, 0x2E, 0x36, 0x3A, 0x27, 0x2B, 0x2D, 0x35, 0x39, 0x33
};

static uint8_t encode(uint8_t v)
{
    return pgm_read_byte(&code_4of8[v & 0x3F]);
}

/* 12 bit datagram: 4 bit ID and 8 data bits */
static void datagram12(uint8_t *tx, uint8_t id, uint8_t value)
{
    tx[0] = encode((uint8_t)(id << 2) | (value >> 6));
    tx[1] = encode(value);
}

bool dcc_railcom_on(const dcc_t *d)
{
    return d->config->railcom_pin != DCC_PIN_NONE &&
           (d->options & (DCC_OPT_RAILCOM_CH1 | DCC_OPT_RAILCOM_CH2));
}

#ifdef DCC_LIB_VEHICLE
/* Channel 1 reports the active address: the consist if there is one. */
static void own_address(dcc_t *d)
{
    const dcc_address_t *e = d->list[d->active];
    uint8_t n = d->list_count[d->active];
    uint8_t high, low;

    if (n == 0)
        return;
    for (uint8_t i = 0; i < n; i++)
        if (e[i].kind >= DCC_ADDR_CONSIST_SHORT) {
            e += i;
            break;
        }
    low = (uint8_t)e->number;
    if (e->kind & 1)
        high = 0x80 | (uint8_t)(e->number >> 8);
    else
        high = e->kind == DCC_ADDR_CONSIST_SHORT ? 0x60 : 0x00;

    d->adr_toggle ^= 1;
    if (d->adr_toggle)
        datagram12(d->tx, 1, high);
    else
        datagram12(d->tx, 2, low);
    d->tx_ch1 = 2;
}
#endif

static bool same_as_last(const dcc_t *d, const dcc_slot_t *s, uint8_t length)
{
#if DCC_HAS_CV
    if (d->last_length != length)
        return false;
    for (uint8_t i = 0; i < length; i++)
        if (d->last[i] != s->data[i])
            return false;
    return true;
#else
    (void)d; (void)s; (void)length;
    return false;
#endif
}

static void reply(dcc_t *d, const dcc_slot_t *s, uint8_t size, uint16_t offset)
{
    uint8_t *tx = &d->tx[2];
    uint8_t length = s->length & 0x7F;
    uint8_t state = d->pom_state;
#ifdef DCC_LIB_VEHICLE
    bool pom = (s->data[size] & 0xE0) == 0xE0;
#else
    bool pom = length > 4;
    (void)size;
#endif

    d->tx_done = 0;
    d->tx_ch2 = 2;

    /* A CV result goes out with any later packet to this decoder, but after
     * another CV command only if it is the same one. The last command stays
     * valid for repetitions, so that a lost reply is sent again. */
    if (state >= POM_READY && (pom ? same_as_last(d, s, length) : state != POM_DELIVERED)) {
        d->tx_done = 0x80;
        if (d->pom_count == 0) {
            tx[0] = RC_ACK;
            tx[1] = RC_NACK;
            return;
        }
        datagram12(tx, 0, d->pom_value[0]);
        if (d->pom_count == 2) {
            datagram12(tx + 2, 0, d->pom_value[1]);
            d->tx_ch2 = 4;
        }
        return;
    }

    if (!pom) {
#ifdef DCC_LIB_ACCESSORY
        if (d->config->accessory_status) {
            datagram12(tx, 4, d->config->accessory_status[offset]);
            return;
        }
#endif
        uint8_t n = 0;
        uint8_t r = d->dyn_read;
        while (r != d->dyn_write && n < 2) {
            uint8_t index = d->dyn[r][0], value = d->dyn[r][1];
            tx[0] = encode((7 << 2) | (value >> 6));
            tx[1] = encode(value);
            tx[2] = encode(index);
            tx += 3;
            r = (r + 1) & 3;
            n++;
        }
        if (n) {
            d->tx_done = n;
            d->tx_ch2 = (uint8_t)(3 * n);
            return;
        }
    }
    (void)offset;
    tx[0] = RC_ACK;
    tx[1] = RC_ACK;
}

/* A new address list waits until the reply to the current CV command is out. */
static bool reply_open(const dcc_t *d)
{
    uint8_t state = d->pom_state;
    return (d->options & DCC_OPT_RAILCOM_CH2) && state != POM_NONE && state != POM_DELIVERED;
}

#define QUIET_PACKETS 650               /* about 5 s */

/* Channel 1. Only 40 us are left for this, so everything else is done in
 * dcc_railcom_reply() after channel 1 is sent. */
void dcc_railcom_prepare(dcc_t *d)
{
    if (d->pending && !reply_open(d))
        dcc_apply_addresses(d);
#ifdef DCC_LIB_VEHICLE
    uint8_t first = d->slot[d->reply_slot].data[0];

    /* after every packet to any vehicle, but not after a broadcast */
    if ((d->options & DCC_OPT_RAILCOM_CH1) && first != 0 &&
        (first < 128 || (first >= 192 && first < 232)) &&
        !((d->options & DCC_OPT_RAILCOM_CH1_AUTO) && d->adr_count >= 8))
        own_address(d);
#endif
}

/* Address match and channel 2 */
void dcc_railcom_reply(dcc_t *d)
{
    const dcc_slot_t *s = &d->slot[d->reply_slot];
    packet_address_t adr;
    uint16_t offset = 0;
    uint8_t index;

    dcc_parse_address(s->data, &adr);
    index = dcc_match(d, d->active, &adr, &offset);
    if (index == 0xFF && d->pending) {
        /* The station already uses the new address. */
        index = dcc_match(d, d->active ^ 1, &adr, &offset);
        if (index != 0xFF)
            dcc_apply_addresses(d);
    }

    if (index != 0xFF) {
        d->adr_quiet = 0;
        if (d->adr_count < 8)
            d->adr_count++;
    } else if (d->adr_quiet < QUIET_PACKETS) {
        d->adr_quiet++;
    } else {
        d->adr_count = 0;
    }

    if (index == 0xFF || !(d->options & DCC_OPT_RAILCOM_CH2))
        return;
#ifdef DCC_LIB_VEHICLE
    /* several decoders share a consist address and would disturb each other */
    if (d->list[d->active][index].kind >= DCC_ADDR_CONSIST_SHORT)
        return;
#endif
    reply(d, s, adr.size, offset);
}

bool dcc_railcom_dyn(dcc_t *d, uint8_t index, uint8_t value)
{
    uint8_t w = d->dyn_write;
    uint8_t next = (w + 1) & 3;

    if (next == d->dyn_read)
        return false;
    d->dyn[w][0] = index;
    d->dyn[w][1] = value;
    hal_barrier();
    d->dyn_write = next;
    return true;
}

#else

bool dcc_railcom_dyn(dcc_t *d, uint8_t index, uint8_t value)
{
    (void)d; (void)index; (void)value;
    return false;
}

#endif
