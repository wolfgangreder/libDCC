/*
 * CV access: service mode (RCN-216) and programming on the main (RCN-214).
 * SPDX-License-Identifier: Apache-2.0
 */
#include "dcc_internal.h"

#if DCC_HAS_CV

static bool extended_id(const dcc_t *d)
{
    return d->config->manufacturer_id > 255 || d->config->manufacturer_id == 238;
}

static bool cv_get(const dcc_t *d, uint16_t cv, uint8_t *value)
{
    uint16_t id = d->config->manufacturer_id;

    if (cv == 8) {
        *value = extended_id(d) ? 238 : (uint8_t)id;
        return true;
    }
    if (extended_id(d)) {
        if (cv == 107) {
            *value = (uint8_t)(id >> 8);
            return true;
        }
        if (cv == 108) {
            *value = (uint8_t)id;
            return true;
        }
    }
    return d->config->hooks->cv_read && d->config->hooks->cv_read(cv, value);
}

static bool cv_put(const dcc_t *d, uint16_t cv, uint8_t value)
{
    if ((cv == 107 || cv == 108) && extended_id(d))
        return false;
    return d->config->hooks->cv_write && d->config->hooks->cv_write(cv, value);
}

enum { RESULT_FAILED, RESULT_OK };

/* command: KK in bits 2 and 3 as in the long form.
 * confirm_missing: a bit verify on a CV that does not exist is confirmed
 * (recommendation of RCN-214, 6.1). */
static uint8_t cv_command(const dcc_t *d, uint8_t kk, uint16_t cv, uint8_t data)
{
    uint8_t value, mask;
    bool set;

    if (kk == 0x04)
        return cv_get(d, cv, &value) && value == data;
    if (kk == 0x0C)
        return cv_put(d, cv, data);
    if (kk != 0x08 || (data & 0xE0) != 0xE0)
        return RESULT_FAILED;

    mask = 1;
    for (uint8_t i = data & 7; i; i--)
        mask <<= 1;
    set = data & 0x08;
    if (!cv_get(d, cv, &value))
        return !(data & 0x10) && d->config->hooks->cv_read;
    if (!(data & 0x10))
        return ((value & mask) != 0) == set;
    if (cv == 8)
        return RESULT_FAILED;           /* CV 8 takes only whole commands */
    return cv_put(d, cv, set ? value | mask : value & (uint8_t)~mask);
}

/* Counts identical packets in a row. */
static uint8_t count_packet(dcc_t *d, const uint8_t *p, uint8_t length)
{
    bool same = length == d->last_length;

    for (uint8_t i = 0; same && i < length; i++)
        same = p[i] == d->last[i];
    if (same) {
        if (d->repeat != 0xFF)
            d->repeat++;
        return d->repeat;
    }
#if DCC_HAS_RAILCOM
    d->pom_state = POM_BUSY;            /* the interrupt stops reading d->last */
    hal_barrier();
#endif
    for (uint8_t i = 0; i < length; i++)
        d->last[i] = p[i];
    hal_barrier();
    d->last_length = length;
    d->repeat = 1;
    return 1;
}

/* ---- Service mode ---- */

void dcc_service_packet(dcc_t *d, const uint8_t *p, uint8_t length)
{
    uint8_t cmd = p[0];
    bool ok;

    if ((cmd & 0xF0) != 0x70) {         /* reset packet */
        d->last_length = 0;
        return;
    }
    if (count_packet(d, p, length) != 2)
        return;

    if (length == 4) {
        ok = cv_command(d, cmd & 0x0C, (((uint16_t)(cmd & 3) << 8) | p[1]) + 1, p[2]);
    } else {
        /* register mode with page register */
        uint8_t reg = cmd & 7;
        uint8_t kk = (cmd & 8) ? 0x0C : 0x04;
        if (reg == 5) {
            if (cmd & 8)
                d->page = p[1];
            ok = d->page == p[1];
        } else {
            uint16_t cv = reg + 1;
            if (reg < 4)                /* page 0 means the last page */
                cv += (uint16_t)(uint8_t)(d->page - 1) * 4;
            else if (reg == 4)
                cv = 29;
            ok = cv_command(d, kk, cv, p[1]);
        }
    }
#if DCC_HAS_ACK
    if (ok)
        dcc_ack_start(d);
#else
    (void)ok;
#endif
}

/* ---- Programming on the main ---- */

void dcc_pom_cancel(dcc_t *d)
{
    d->last_length = 0;
    d->repeat = 0;
#if DCC_HAS_RAILCOM
    if (d->pom_state == POM_BUSY)
        d->pom_state = POM_NONE;
#endif
}

/* Makes the current value(s) available for the RailCom reply. */
static void pom_result(dcc_t *d, uint16_t cv, uint8_t count)
{
#if DCC_HAS_RAILCOM
    uint8_t v[2] = { 0, 0 };
    bool ok = cv_get(d, cv, &v[0]);

    if (count == 2)
        ok = cv_get(d, cv + 1, &v[1]) && ok;
    d->pom_value[0] = v[0];
    d->pom_value[1] = v[1];
    d->pom_count = ok ? count : 0;
    hal_barrier();
    d->pom_state = ok ? POM_READY : POM_NO_CV;
#else
    (void)d; (void)cv; (void)count;
#endif
}

void dcc_pom_packet(dcc_t *d, const uint8_t *p, uint8_t length, uint8_t offset)
{
    const uint8_t *c = p + offset;
    uint8_t n = length - offset - 1;    /* command bytes */
    uint8_t kk = c[0] & 0x0C;
    uint8_t seen, value;
    uint16_t cv;

    if (length > sizeof d->last) {      /* XPOM is not supported */
        dcc_pom_cancel(d);
        return;
    }
    seen = count_packet(d, p, length);

    if ((c[0] & 0xF0) == 0xE0) {
        if (n != 3 || kk == 0)
            return;
        cv = (((uint16_t)(c[0] & 3) << 8) | c[1]) + 1;
        if (kk == 0x04 || (kk == 0x08 && !(c[2] & 0x10))) {
            if (seen == 1)              /* reading: the reply is the value */
                pom_result(d, cv, 1);
        } else if (seen == 2) {
            cv_command(d, kk, cv, c[2]);
            pom_result(d, cv, 1);
        }
        return;
    }

#ifdef DCC_LIB_VEHICLE
    /* short form */
    kk = c[0] & 0x0F;
    if (n == 2 && (kk == 2 || kk == 3)) {
        cv = kk + 21;                   /* CV 23 or 24, one packet is enough */
        if (seen == 1) {
            cv_put(d, cv, c[1]);
            pom_result(d, cv, 1);
        }
    } else if (n == 3 && seen == 2) {
        if (kk == 4)
            cv = 17;
        else if (kk == 5)
            cv = 31;
        else if (kk == 6)
            cv = 19;
        else
            return;
        cv_put(d, cv, c[1]);
        cv_put(d, cv + 1, c[2]);
        if (kk == 4 && cv_get(d, 29, &value) && !(value & 0x20))
            cv_put(d, 29, value | 0x20);
        pom_result(d, cv, 2);
    }
#else
    (void)value;
#endif
}

#endif
