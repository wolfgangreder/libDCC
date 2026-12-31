/*
 * Commands for accessory decoders (RCN-213).
 * SPDX-License-Identifier: Apache-2.0
 */
#include "dcc_internal.h"

#if defined(DCC_LIB_ACCESSORY) && !defined(DCC_BOOT)

void dcc_command(dcc_t *d, const dcc_address_t *a, const packet_address_t *adr,
                 const uint8_t *data, uint8_t length)
{
    const dcc_hooks_t *h = d->config->hooks;

    if (adr->kind == DCC_ADDR_ACCESSORY) {
        if (length == 3 && h->accessory)
            h->accessory(a, adr->number, data[1] & 1, data[1] & 0x08);
    }
#ifndef DCC_MINIMAL
    else if (length == 4 && h->aspect)
        h->aspect(a, adr->number, data[2]);
#endif
}

#endif
