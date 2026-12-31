/*
 * Start, stop and options.
 * SPDX-License-Identifier: Apache-2.0
 */
#include "dcc_internal.h"

dcc_result_t dcc_init(dcc_t *d, const dcc_config_t *c)
{
    dcc_result_t r;
    uint8_t *p = (uint8_t *)d;

    if (c->hooks == NULL || c->manufacturer_id == 0 || c->manufacturer_id > 4095)
        return DCC_ERR_CONFIG;
#if !DCC_HAS_RAILCOM
    if (c->railcom_pin != DCC_PIN_NONE)
        return DCC_ERR_PIN;
#endif
#if !DCC_HAS_ACK
    if (c->ack_pin != DCC_PIN_NONE)
        return DCC_ERR_PIN;
#endif

    for (uint16_t i = 0; i < sizeof *d; i++)
        p[i] = 0;
    d->config = c;
    d->options = c->options;
    d->bit = DCC_HUNT;
#if DCC_HAS_CV
    d->page = 1;
#endif

    r = dcc_set_addresses(d, c->addresses, c->address_count);
    if (r != DCC_OK)
        return r;
#if DCC_HAS_ADDRESS
    dcc_apply_addresses(d);
#endif
    return hal_init(d);
}

void dcc_set_options(dcc_t *d, uint8_t options)
{
    d->options = options;
}

void dcc_stop(dcc_t *d)
{
    HAL_ATOMIC {
        hal_stop(d);
#if DCC_HAS_ACK
        if (d->step == STEP_ACK) {
            hal_pin_write(d->config->ack_pin, false);
            if (d->config->ack_pin2 != DCC_PIN_NONE)
                hal_pin_write(d->config->ack_pin2, false);
        }
#endif
#if DCC_HAS_TIMER
        d->step = STEP_IDLE;
#endif
    }
}
