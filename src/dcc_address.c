/*
 * Address list and packet addresses.
 * SPDX-License-Identifier: Apache-2.0
 */
#include "dcc_internal.h"

#if DCC_HAS_ADDRESS

void dcc_parse_address(const uint8_t *p, packet_address_t *out)
{
    uint8_t b = p[0];

    out->kind = ADR_NONE;
    out->number = 0;
    out->size = 1;
    if (b == 0) {
        out->kind = ADR_BROADCAST;
        return;
    }
#ifdef DCC_LIB_VEHICLE
    if (b < 128) {
        out->kind = DCC_ADDR_SHORT;
        out->number = b;
    } else if (b >= 192 && b < 232) {
        out->kind = DCC_ADDR_LONG;
        out->number = (uint16_t)((b & 0x3F) << 8) | p[1];
        out->size = 2;
    }
#else
    if ((b & 0xC0) == 0x80) {
        uint8_t c = p[1];
        uint16_t n = (uint16_t)(((uint16_t)(~c & 0x70) << 4) | ((uint16_t)(b & 0x3F) << 2) |
                                ((c >> 1) & 3));
        /* user address 1 is DCC address 4 (RCN-213) */
        out->number = ((n - 4) & 0x7FF) + 1;
        out->size = 2;
        if (c & 0x80)
            out->kind = DCC_ADDR_ACCESSORY;
        else if ((c & 0x09) == 0x01)
            out->kind = DCC_ADDR_ACCESSORY_EXT;
    }
#endif
}

uint8_t dcc_match(const dcc_t *d, uint8_t list, const packet_address_t *adr, uint16_t *offset)
{
    const dcc_address_t *e = d->list[list];
    uint16_t before = 0;

    if (adr->kind >= ADR_NONE)
        return 0xFF;
    for (uint8_t i = 0; i < d->list_count[list]; i++, e++) {
        uint8_t kind = e->kind;
#ifdef DCC_LIB_VEHICLE
        kind &= 1;                      /* a consist looks like any address */
#endif
        uint16_t n = adr->number - e->number;
        if (kind == adr->kind && n < e->count) {
            *offset = before + n;
            return i;
        }
        before += e->count;
    }
    return 0xFF;
}

/* Called with interrupts off. */
void dcc_apply_addresses(dcc_t *d)
{
    d->active ^= 1;
    d->pending = 0;
#if DCC_HAS_RAILCOM
    d->adr_count = 0;
#endif
}

static bool valid(const dcc_address_t *a)
{
    uint16_t first = 1, last;

    switch (a->kind) {
#ifdef DCC_LIB_VEHICLE
#ifndef DCC_MINIMAL
    case DCC_ADDR_CONSIST_SHORT:
#endif
    case DCC_ADDR_SHORT:
        last = 127;
        break;
#ifndef DCC_MINIMAL
    case DCC_ADDR_CONSIST_LONG:
#endif
    case DCC_ADDR_LONG:
        first = 0;
        last = 10239;
        break;
#else
#ifndef DCC_MINIMAL
    case DCC_ADDR_ACCESSORY_EXT:
#endif
    case DCC_ADDR_ACCESSORY:
        last = 2048;
        break;
#endif
    default:
        return false;
    }
    return a->count != 0 && a->number >= first && a->number <= last &&
           a->count - 1U <= (uint16_t)(last - a->number);
}

dcc_result_t dcc_set_addresses(dcc_t *d, const dcc_address_t *a, uint8_t count)
{
    uint8_t target;

    if (count > DCC_MAX_ADDRESSES || (count != 0 && a == NULL))
        return DCC_ERR_ADDRESS;
    for (uint8_t i = 0; i < count; i++)
        if (!valid(&a[i]))
            return DCC_ERR_ADDRESS;

    /* Without "pending" the interrupt leaves both lists alone. */
    d->pending = 0;
    hal_barrier();
    target = d->active ^ 1;
    for (uint8_t i = 0; i < count; i++)
        d->list[target][i] = a[i];
    d->list_count[target] = count;
    hal_barrier();
    d->pending = 1;                     /* used after the current reply */
    return DCC_OK;
}

#else

dcc_result_t dcc_set_addresses(dcc_t *d, const dcc_address_t *a, uint8_t count)
{
    (void)d; (void)a; (void)count;
    return DCC_OK;                      /* this build passes on every packet */
}

#endif
