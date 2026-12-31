/* libDCC internals. SPDX-License-Identifier: Apache-2.0 */
#ifndef DCC_INTERNAL_H
#define DCC_INTERNAL_H

#include "dcc.h"

/* Exactly one of these is set by the build. */
#if defined(DCC_LIB_VEHICLE) == defined(DCC_LIB_ACCESSORY)
#error "define DCC_LIB_VEHICLE or DCC_LIB_ACCESSORY"
#endif

#ifdef DCC_ZCD
#define DCC_USE_ZCD 1
#else
#define DCC_USE_ZCD 0
#endif

#define US(us) DCC_US_TO_TICKS(us)

/* ---- Decoder states and limits ---- */

#define DCC_HUNT        0xFF    /* dcc->bit: counting sync bits */
#define SYNC_HALVES     20      /* 10 sync bits are required (RCN-211) */

/* Half-bit limits. RCN-210 demands 52..64 us and 90..10000 us; the margin
 * covers interrupt latency on inputs without hardware capture. */
#define ONE_MIN         US(48)
#define ONE_MAX         US(72)
#define ZERO_MIN        US(84)
#define ZERO_MAX_US     10000UL

#define SLOT_SERVICE    0x80
#define SERVICE_ACTIVE  0x01
#define SERVICE_ARMED   0x02

/* ---- Timer steps ---- */

enum {
    STEP_IDLE,
    STEP_PREPARE,       /* build the RailCom reply */
    STEP_CH1,
    STEP_CH2,
    STEP_CH2_MORE,
    STEP_INPUT_ON,      /* zero-cross detector back on */
    STEP_ACK
};

/* RailCom times after the last edge of the packet end bit, RCN-217 */
#define RC_PREPARE      US(40)
#define RC_CH1          US(80)
#define RC_CH1_LATE     US(96)      /* 2 bytes must end by 177 us */
#define RC_CH2          US(193)
#define RC_CH2_END      454UL
#define RC_INPUT_ON     US(490)

/* pom_state */
enum { POM_NONE, POM_BUSY, POM_READY, POM_NO_CV, POM_DELIVERED };

/* ---- Packet address ---- */

enum { ADR_NONE = 0xF0, ADR_BROADCAST = 0xF1 };  /* else dcc_address_kind_t */

typedef struct {
    uint16_t number;
    uint8_t  kind;
    uint8_t  size;      /* address bytes */
} packet_address_t;

void dcc_parse_address(const uint8_t *data, packet_address_t *out);
/* Index of the matching entry or 0xFF; *offset counts all addresses before. */
uint8_t dcc_match(const dcc_t *dcc, uint8_t list, const packet_address_t *adr,
                  uint16_t *offset);
void dcc_apply_addresses(dcc_t *dcc);

/* ---- Between the modules ---- */

void dcc_edge(dcc_t *dcc, uint16_t now);
void dcc_timer_event(dcc_t *dcc);

bool dcc_railcom_on(const dcc_t *dcc);
void dcc_railcom_prepare(dcc_t *dcc);
void dcc_railcom_reply(dcc_t *dcc);

void dcc_ack_start(dcc_t *dcc);

void dcc_service_packet(dcc_t *dcc, const uint8_t *data, uint8_t length);
void dcc_pom_packet(dcc_t *dcc, const uint8_t *data, uint8_t length, uint8_t offset);
void dcc_pom_cancel(dcc_t *dcc);

void dcc_command(dcc_t *dcc, const dcc_address_t *a, const packet_address_t *adr,
                 const uint8_t *data, uint8_t length);

/* ---- Hardware ---- */

#if !defined(__AVR__)
#include "hal_host.h"
#elif __AVR_ARCH__ >= 100
#include "hal_modern.h"
#else
#include "hal_classic.h"
#endif

#endif
