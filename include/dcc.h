/*
 * libDCC - DCC decoder library for AVR
 *
 * One header for all libraries (libDCCv, libDCCa, libDCCvc, libDCCac and the
 * _boot builds). See doc/API.md for the description and doc/GLOSSARY.md for
 * the abbreviations.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#ifndef DCC_H
#define DCC_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#if defined(__AVR__)
#include <avr/interrupt.h>
#include <avr/io.h>
#endif

#ifdef __cplusplus
extern "C" {
#endif

/* ---- Version ---------------------------------------------------------
 *
 * Semantic versioning, https://semver.org. This is the only place where the
 * version is set; CMake reads it from here. 0.x.y is beta: a new minor version
 * may change the API.
 */
#define DCC_VERSION_MAJOR 0
#define DCC_VERSION_MINOR 0
#define DCC_VERSION_PATCH 1

/* For comparisons, also in #if: DCC_VERSION >= DCC_VERSION_NUMBER(0, 2, 0).
 * Minor and patch go up to 99. */
#define DCC_VERSION_NUMBER(major, minor, patch) \
    ((major) * 10000UL + (minor) * 100UL + (patch))
#define DCC_VERSION \
    DCC_VERSION_NUMBER(DCC_VERSION_MAJOR, DCC_VERSION_MINOR, DCC_VERSION_PATCH)

/* as text, "major.minor.patch" */
#define DCC_VERSION_TEXT2(major, minor, patch) #major "." #minor "." #patch
#define DCC_VERSION_TEXT1(major, minor, patch) DCC_VERSION_TEXT2(major, minor, patch)
#define DCC_VERSION_STRING \
    DCC_VERSION_TEXT1(DCC_VERSION_MAJOR, DCC_VERSION_MINOR, DCC_VERSION_PATCH)

/* ---- Build profile ---------------------------------------------------
 *
 * These macros change the size of dcc_t, so the application must use the same
 * values as the library. CMake passes them on automatically. If they differ,
 * linking fails with an undefined dcc_init_... symbol.
 *
 *   DCC_BOOT           bootloader build (lib..._boot)
 *   DCC_BOOT_CV        bootloader: service mode and POM CV access
 *   DCC_BOOT_ACK       bootloader: ACK pulse, needs DCC_BOOT_CV
 *   DCC_BOOT_RAILCOM   bootloader: RailCom replies
 *   DCC_MINIMAL_RAILCOM  ATmega8515/8535: include RailCom
 *   DCC_ENABLE_UPDATE  recognise the MDU start sequence
 *   DCC_MAX_ADDRESSES  entries in the address list
 */
#if defined(__AVR_ATmega8515__) || defined(__AVR_ATmega8535__)
#define DCC_MINIMAL 1
#endif

#if defined(DCC_BOOT)
#  define DCC_PACKET_MAX 11
#  define DCC_SLOTS 2
#  ifdef DCC_BOOT_CV
#    define DCC_HAS_CV 1
#  else
#    define DCC_HAS_CV 0
#  endif
#  ifdef DCC_BOOT_ACK
#    define DCC_HAS_ACK 1
#  else
#    define DCC_HAS_ACK 0
#  endif
#  ifdef DCC_BOOT_RAILCOM
#    define DCC_HAS_RAILCOM 1
#  else
#    define DCC_HAS_RAILCOM 0
#  endif
#  ifndef DCC_MAX_ADDRESSES
#    define DCC_MAX_ADDRESSES 1
#  endif
#elif defined(DCC_MINIMAL)
#  define DCC_PACKET_MAX 6
#  define DCC_SLOTS 3
#  define DCC_HAS_CV 1
#  define DCC_HAS_ACK 1
#  ifdef DCC_MINIMAL_RAILCOM
#    define DCC_HAS_RAILCOM 1
#  else
#    define DCC_HAS_RAILCOM 0
#  endif
#else
#  define DCC_PACKET_MAX 11
#  define DCC_SLOTS 4
#  define DCC_HAS_CV 1
#  define DCC_HAS_ACK 1
#  define DCC_HAS_RAILCOM 1
#endif

#ifndef DCC_MAX_ADDRESSES
#define DCC_MAX_ADDRESSES 4
#endif

#ifdef DCC_ENABLE_UPDATE
#define DCC_HAS_UPDATE 1
#else
#define DCC_HAS_UPDATE 0
#endif

#if DCC_HAS_ACK && !DCC_HAS_CV
#error "DCC_BOOT_ACK needs DCC_BOOT_CV"
#endif
#define DCC_HAS_TIMER   (DCC_HAS_ACK || DCC_HAS_RAILCOM)
/* The address list is needed for CV access, RailCom and all normal builds. */
#define DCC_HAS_ADDRESS (DCC_HAS_CV || DCC_HAS_RAILCOM)

/* ---- Pins ---- */

typedef uint8_t dcc_pin_t;

#define DCC_PIN(port, bit)  ((dcc_pin_t)((DCC_PORT_##port << 3) | (bit)))
#define DCC_PIN_NONE        ((dcc_pin_t)0xFF)

enum { DCC_PORT_A, DCC_PORT_B, DCC_PORT_C, DCC_PORT_D, DCC_PORT_E, DCC_PORT_F };

/* ---- Addresses ---- */

typedef enum {
    DCC_ADDR_SHORT,          /* vehicle, 1..127                      */
    DCC_ADDR_LONG,           /* vehicle, 0..10239                    */
    DCC_ADDR_CONSIST_SHORT,  /* consist, 1..127; no CV access        */
    DCC_ADDR_CONSIST_LONG,   /* consist, 0..10239; no CV access      */
    DCC_ADDR_ACCESSORY,      /* basic accessory, 1..2048             */
    DCC_ADDR_ACCESSORY_EXT   /* extended accessory (signal), 1..2048 */
} dcc_address_kind_t;

typedef struct {
    uint16_t number;         /* first address                        */
    uint8_t  count;          /* consecutive addresses, normally 1    */
    uint8_t  kind;           /* dcc_address_kind_t                   */
} dcc_address_t;

/* ---- Speed ---- */

#define DCC_SPEED_ESTOP 0xFF

typedef struct {
    uint8_t step;            /* 0 = stop, 1..steps, DCC_SPEED_ESTOP  */
    uint8_t steps;           /* 14, 28 or 126                        */
    bool    forward;
} dcc_speed_t;

/* ---- Hooks: unused ones stay NULL ---- */

typedef struct {
    /* all libraries */
    void (*reset)(void);
    void (*service_mode)(bool active);
    bool (*cv_read)(uint16_t cv, uint8_t *value);
    bool (*cv_write)(uint16_t cv, uint8_t value);
    bool (*packet)(const uint8_t *data, uint8_t length); /* with checksum byte */
    void (*update_request)(const uint8_t id[4], const uint8_t serial[4]);

    /* libDCCv */
    void (*speed)(const dcc_address_t *a, const dcc_speed_t *speed);
    void (*functions)(const dcc_address_t *a, uint8_t first, uint8_t count, uint8_t states);
    void (*binary_state)(const dcc_address_t *a, uint16_t number, bool on);
    void (*analog)(const dcc_address_t *a, uint8_t channel, uint8_t value);
    void (*consist)(const dcc_address_t *a, uint8_t address, bool reversed);

    /* libDCCa */
    void (*accessory)(const dcc_address_t *a, uint16_t number, uint8_t output, bool on);
    void (*aspect)(const dcc_address_t *a, uint16_t number, uint8_t aspect);
} dcc_hooks_t;

/* ---- Configuration ---- */

#define DCC_OPT_RAILCOM_CH1       0x01  /* send own address in channel 1        */
#define DCC_OPT_RAILCOM_CH2       0x02  /* ACK, CV values and status, channel 2 */
#define DCC_OPT_RAILCOM_CH1_AUTO  0x04  /* channel 1 off once addressed         */
#define DCC_OPT_SPEED_14          0x08  /* 14 steps, F0 in the speed command    */

/* The library keeps a pointer: configuration and hooks must stay valid. */
typedef struct {
    const dcc_hooks_t   *hooks;
    const dcc_address_t *addresses;
    uint8_t              address_count;
    uint8_t              options;          /* DCC_OPT_...                       */
    uint16_t             manufacturer_id;  /* 1..4095, 0 is an error            */
    dcc_pin_t            input_pin;        /* always PC2 for the ZCD libraries  */
    dcc_pin_t            railcom_pin;      /* UART TX pin or DCC_PIN_NONE       */
    dcc_pin_t            ack_pin;          /* high during ACK, or DCC_PIN_NONE  */
    dcc_pin_t            ack_pin2;         /* second motor pin, or DCC_PIN_NONE */
    const volatile uint8_t *accessory_status; /* libDCCa: RailCom status or NULL */
    uint8_t              capture_timer;    /* 4809/DD: TCB number, else ignored */
    uint8_t              railcom_timer;    /* 4809/DD: TCB number, else ignored */
    uint8_t              event_channel;    /* 4809/DD only, else ignored        */
} dcc_config_t;

typedef enum {
    DCC_OK,
    DCC_ERR_PIN,             /* pin cannot be used for this purpose  */
    DCC_ERR_TIMER,           /* timer missing or used twice          */
    DCC_ERR_CLOCK,           /* F_CPU cannot produce 250 kbaud       */
    DCC_ERR_ADDRESS,         /* out of range, wrong kind or too many */
    DCC_ERR_CONFIG           /* hooks missing, manufacturer ID 0     */
} dcc_result_t;

/* ---- Decoder object ----
 *
 * Complete type so that you can place it in RAM. All members are private.
 */

typedef struct {
    uint8_t length;          /* bit 7: received in service mode */
    uint8_t data[DCC_PACKET_MAX];
} dcc_slot_t;

typedef struct {
#if defined(__AVR_ARCH__) && __AVR_ARCH__ >= 100
    TCB_t   *capture;
#  if DCC_HAS_TIMER
    TCB_t   *timer;
#  endif
#  if DCC_HAS_RAILCOM
    USART_t *uart;
#  endif
#elif defined(__AVR__)
    volatile uint8_t *pin;
    uint8_t mask;
    uint8_t level;
    uint8_t source;
#  if DCC_HAS_RAILCOM
    volatile uint8_t *uart;
#  endif
#else
    uint8_t unused;
#endif
} dcc_hal_t;

typedef struct dcc {
    const dcc_config_t *config;
    dcc_hal_t hal;

    /* bit and packet decoder, owned by the interrupt */
    uint16_t last_edge;
    uint8_t  ones;           /* one half-bits in a row            */
    uint8_t  bit;            /* DCC_HUNT or position in the byte  */
    uint8_t  half;           /* first half: 0 none, 1 one, 2 zero */
    uint8_t  shift;
    uint8_t  sum;
    volatile uint8_t write;  /* slot being filled                 */
    volatile uint8_t read;   /* next slot for dcc_process()       */
    volatile uint8_t options;
    dcc_slot_t slot[DCC_SLOTS];

#if DCC_HAS_ADDRESS
    dcc_address_t list[2][DCC_MAX_ADDRESSES];
    uint8_t  list_count[2];
    volatile uint8_t active; /* list in use                       */
    volatile uint8_t pending;
#endif

#if DCC_HAS_CV
    volatile uint8_t service; /* bit 0 active, bit 1 last packet was reset */
    uint8_t  service_seen;
    uint8_t  page;
    uint8_t  repeat;
    volatile uint8_t last_length;
    uint8_t  last[8];
#endif

#if DCC_HAS_TIMER
    volatile uint8_t step;   /* what the timer does next          */
    uint8_t  polled;
#endif
#if DCC_HAS_ACK
    uint8_t  ack_count;
    uint8_t  ack_second;
#endif

#if DCC_HAS_RAILCOM
    uint16_t packet_end;
    uint8_t  reply_slot;
    uint8_t  tx[8];          /* 0..1 channel 1, 2..7 channel 2    */
    uint8_t  tx_ch1;
    uint8_t  tx_ch2;
    uint8_t  tx_pos;
    uint8_t  tx_done;        /* what to mark as delivered         */
    uint8_t  adr_toggle;
    uint8_t  adr_count;
    uint16_t adr_quiet;
    volatile uint8_t pom_state;
    uint8_t  pom_count;
    uint8_t  pom_value[2];
    volatile uint8_t dyn_write;
    volatile uint8_t dyn_read;
    uint8_t  dyn[4][2];
#endif

#if DCC_HAS_UPDATE
    uint8_t  update_pos;
    uint8_t  update_data[8];
#endif
} dcc_t;

/* ---- Functions ---- */

/* The name of dcc_init contains the build profile, see above. */
#define DCC_NAME2(b, c, a, r, u, n) dcc_init_##b##c##a##r##u##_##n
#define DCC_NAME1(b, c, a, r, u, n) DCC_NAME2(b, c, a, r, u, n)
#if defined(DCC_BOOT)
#  define DCC_PROFILE b
#elif defined(DCC_MINIMAL)
#  define DCC_PROFILE m
#else
#  define DCC_PROFILE n
#endif
#if DCC_HAS_CV
#  define DCC_TAG_CV 1
#else
#  define DCC_TAG_CV 0
#endif
#if DCC_HAS_ACK
#  define DCC_TAG_ACK 1
#else
#  define DCC_TAG_ACK 0
#endif
#if DCC_HAS_RAILCOM
#  define DCC_TAG_RAILCOM 1
#else
#  define DCC_TAG_RAILCOM 0
#endif
#define dcc_init DCC_NAME1(DCC_PROFILE, DCC_TAG_CV, DCC_TAG_ACK, DCC_TAG_RAILCOM, \
                           DCC_HAS_UPDATE, DCC_MAX_ADDRESSES)

dcc_result_t dcc_init(dcc_t *dcc, const dcc_config_t *config);
void         dcc_process(dcc_t *dcc);
dcc_result_t dcc_set_addresses(dcc_t *dcc, const dcc_address_t *addresses, uint8_t count);
void         dcc_set_options(dcc_t *dcc, uint8_t options);
bool         dcc_railcom_dyn(dcc_t *dcc, uint8_t index, uint8_t value);
void         dcc_stop(dcc_t *dcc);

/* Without interrupts, for example in a bootloader */
void         dcc_poll(dcc_t *dcc);
bool         dcc_edge_poll(dcc_t *dcc, uint16_t *ticks);

/* Clock of the edge timer, for dcc_edge_poll() */
#if defined(__AVR_ARCH__) && __AVR_ARCH__ >= 100
#define DCC_TICK_HZ       (F_CPU / 2)
#elif defined(__AVR__)
#define DCC_TICK_HZ       (F_CPU / 8)
#else
#define DCC_TICK_HZ       2000000UL
#endif
#define DCC_US_TO_TICKS(us) \
    ((uint16_t)((uint32_t)(us) * (uint32_t)(DCC_TICK_HZ / 1000UL) / 1000UL))

/* ---- Interrupt connection ---- */

void dcc_isr_capture(dcc_t *dcc);
void dcc_isr_railcom(dcc_t *dcc);

#define DCC_CAPTURE_ISR(vector, object)  ISR(vector) { dcc_isr_capture(&(object)); }
#define DCC_RAILCOM_ISR(vector, object)  ISR(vector) { dcc_isr_railcom(&(object)); }

#ifdef __cplusplus
}
#endif

#endif
