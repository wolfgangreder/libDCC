/*
 * Main loop part: takes stored packets and calls the hooks.
 * SPDX-License-Identifier: Apache-2.0
 */
#include "dcc_internal.h"

#if DCC_HAS_CV
static void show_service(dcc_t *d, uint8_t active)
{
    if (active == d->service_seen)
        return;
    d->service_seen = active;
    d->last_length = 0;
    d->page = 1;
    if (d->config->hooks->service_mode)
        d->config->hooks->service_mode(active);
}
#endif

#if DCC_HAS_UPDATE
/* MDU start sequence: broadcast CV verify commands for CV 8, then CV 105 and
 * 106 alternating; they carry 4 bytes ID and 4 bytes serial number. */
static void track_update(dcc_t *d, const uint8_t *p, uint8_t length)
{
    uint8_t pos = d->update_pos;
    uint8_t cv, value;

    if (length != 5 || p[1] != 0xE4) {
        d->update_pos = 0;
        return;
    }
    cv = p[2];
    value = p[3];
    if (cv == 7 && value >= 0xFE) {
        d->update_pos = 1;
        return;
    }
    if (pos == 0)
        return;
    if (cv == 104 + ((pos - 1) & 1)) {
        d->update_data[pos - 1] = value;
        if (pos == 8) {
            d->update_pos = 0;
            if (d->config->hooks->update_request)
                d->config->hooks->update_request(d->update_data, d->update_data + 4);
            return;
        }
        d->update_pos = pos + 1;
    } else if (pos < 2 || cv != 104 + (pos & 1) || value != d->update_data[pos - 2]) {
        d->update_pos = 0;              /* not a repetition either */
    }
}
#endif

static void handle(dcc_t *d, const dcc_slot_t *s)
{
    const dcc_hooks_t *h = d->config->hooks;
    const uint8_t *p = s->data;
    uint8_t length = s->length & 0x7F;

#if DCC_HAS_CV
    uint8_t service = s->length >> 7;
    show_service(d, service);
#endif

    if (h->packet && h->packet(p, length))
        return;

#if DCC_HAS_CV
    if (service) {
        dcc_service_packet(d, p, length);
        return;
    }
#endif

    if (length == 3 && (p[0] | p[1]) == 0 && h->reset)
        h->reset();

#if DCC_HAS_UPDATE
    if (p[0] == 0)
        track_update(d, p, length);
#endif

#if DCC_HAS_ADDRESS
    packet_address_t adr;
    dcc_address_t entry;
    uint16_t offset;
    uint8_t index, list;

    dcc_parse_address(p, &adr);
    if (adr.kind == ADR_BROADCAST) {
#if DCC_HAS_CV
        dcc_pom_cancel(d);
#endif
#if defined(DCC_LIB_VEHICLE) && !defined(DCC_BOOT)
        dcc_command(d, NULL, &adr, p, length);
#endif
        return;
    }

    list = d->active;
    index = dcc_match(d, list, &adr, &offset);
    if (index == 0xFF)
        return;
    entry = d->list[list][index];       /* a hook may change the list */

#if DCC_HAS_CV
#ifdef DCC_LIB_VEHICLE
    if (length > adr.size + 1 && (p[adr.size] & 0xE0) == 0xE0) {
        if (entry.kind < DCC_ADDR_CONSIST_SHORT)
            dcc_pom_packet(d, p, length, adr.size);
        return;
    }
#else
    if (length > 4) {
        /* basic accessory: 1AAA-1AA0 selects CV access */
        if (adr.kind == DCC_ADDR_ACCESSORY_EXT || (p[1] & 0x09) == 0x08)
            dcc_pom_packet(d, p, length, adr.size);
        return;
    }
#endif
    dcc_pom_cancel(d);
#endif

#ifndef DCC_BOOT
    dcc_command(d, &entry, &adr, p, length);
#else
    (void)entry;
#endif
#endif
}

void dcc_process(dcc_t *d)
{
    uint8_t slot;

#if DCC_HAS_ADDRESS
#if DCC_HAS_RAILCOM
    /* With RailCom the interrupt changes the list after the reply. */
    bool hold = dcc_railcom_on(d) &&
#if DCC_HAS_CV
                !(d->service & SERVICE_ACTIVE) &&
#endif
                (d->options & DCC_OPT_RAILCOM_CH2) &&
                d->pom_state != POM_NONE && d->pom_state != POM_DELIVERED;
#else
    const bool hold = false;
#endif
    if (!hold) {
        HAL_ATOMIC {
            if (d->pending)
                dcc_apply_addresses(d);
        }
    }
#endif

    while ((slot = d->read) != d->write) {
        hal_barrier();
        handle(d, &d->slot[slot]);
        hal_barrier();
        slot++;
        d->read = slot == DCC_SLOTS ? 0 : slot;
#if DCC_HAS_ADDRESS
#if DCC_HAS_RAILCOM
        if (!dcc_railcom_on(d))
#endif
        {
            HAL_ATOMIC {
                if (d->pending)
                    dcc_apply_addresses(d);
            }
        }
#endif
    }
}
