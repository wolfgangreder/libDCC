# libDCC API

This describes the API (application programming interface). It is implemented and tested on the PC, but not yet on hardware.

Abbreviations are explained where they first appear and in the [glossary](GLOSSARY.md).

## Idea

- The library receives DCC (Digital Command Control) packets, picks out those for your addresses and calls **your hooks** (functions you write and the library calls).
- The library stores **no CVs** (configuration variables, the decoder's settings). Every CV read or write is passed to your hooks. You decide where CVs live and what they mean.
- At init you provide the addresses, the pins and timers, the manufacturer ID and the hook table.
- When a CV write changes an address, you give the library the new address list.

## Library names

A library name is built from up to four parts:

`libDCC` + **decoder type** + **input** + **build**

| Part | Value | Meaning |
|---|---|---|
| Decoder type | `v` | vehicle and function decoder |
| | `a` | accessory decoder |
| Input | *(nothing)* | normal digital input pin |
| | `c` | zero **c**rossing: input through the ZCD (zero-cross detector), only on AVR DD (Microchip's AVR chips with DD in the name, such as AVR64DD32) |
| Build | *(nothing)* | normal application |
| | `_boot` | small version for bootloaders, AVR DD only |

| | Normal input | Zero crossing |
|---|---|---|
| Vehicle and function | `libDCCv`, `libDCCv_boot` | `libDCCvc`, `libDCCvc_boot` |
| Accessory | `libDCCa`, `libDCCa_boot` | `libDCCac`, `libDCCac_boot` |

Example: `libDCCvc_boot` is the vehicle decoder with zero-cross input for a bootloader. The file is `libDCCvc_boot.a`; the linker option is `-lDCCvc_boot`. Link exactly one of them.

There is no separate library for function decoders, because they receive the same commands. Your firmware simply ignores `step` in the `speed` hook and uses only `forward`, for example for direction-dependent lights.

All libraries share one header, `dcc.h`, and the same function names, so switching libraries does not change your function calls. Everything in the header starts with `dcc_` or `DCC_`.

## Quick start: vehicle decoder

The options switch on RailCom (feedback from the decoder to the command station). TCB (timer/counter type B) is the timer type used on 4809 and DD, and ISR (interrupt service routine) is the function that handles an interrupt.

```c
#include "dcc.h"

/* Your application */
extern void    motor_set(uint8_t step, uint8_t steps, bool forward);
extern void    motor_emergency_stop(void);
extern void    output_set(uint8_t function, bool on);
extern void    outputs_off(void);
extern bool    cv_exists(uint16_t cv);
extern uint8_t cv_load(uint16_t cv);
extern void    cv_store(uint16_t cv, uint8_t value);

static dcc_t         dcc;
static dcc_address_t address;

static void load_address(void)
{
    if (cv_load(29) & 0x20) {
        address.kind   = DCC_ADDR_LONG;
        address.number = (uint16_t)((cv_load(17) & 0x3F) << 8) | cv_load(18);
    } else {
        address.kind   = DCC_ADDR_SHORT;
        address.number = cv_load(1);
    }
    address.count = 1;
}

static void on_speed(const dcc_address_t *a, const dcc_speed_t *s)
{
    (void)a;
    if (s->step == DCC_SPEED_ESTOP)
        motor_emergency_stop();
    else
        motor_set(s->step, s->steps, s->forward);
}

static void on_functions(const dcc_address_t *a, uint8_t first, uint8_t count, uint8_t states)
{
    (void)a;
    for (uint8_t i = 0; i < count; i++)
        output_set(first + i, (states >> i) & 1);
}

static bool on_cv_read(uint16_t cv, uint8_t *value)
{
    if (!cv_exists(cv))
        return false;
    *value = cv_load(cv);
    return true;
}

static bool on_cv_write(uint16_t cv, uint8_t value)
{
    if (!cv_exists(cv))
        return false;
    cv_store(cv, value);
    if (cv == 1 || cv == 17 || cv == 18 || cv == 29) {
        load_address();
        dcc_set_addresses(&dcc, &address, 1);
    }
    return true;
}

static void on_reset(void)
{
    motor_emergency_stop();
    outputs_off();
}

static const dcc_hooks_t hooks = {
    .reset     = on_reset,
    .cv_read   = on_cv_read,
    .cv_write  = on_cv_write,
    .speed     = on_speed,
    .functions = on_functions,
};

static const dcc_config_t config = {
    .hooks           = &hooks,
    .addresses       = &address,
    .address_count   = 1,
    .manufacturer_id = 13,                  /* 13 = public domain / DIY */
    .options         = DCC_OPT_RAILCOM_CH1 | DCC_OPT_RAILCOM_CH2,
    .input_pin       = DCC_PIN(D, 2),
    .railcom_pin     = DCC_PIN(A, 0),
    .ack_pin         = DCC_PIN(D, 4),       /* load for the ACK pulse */
    .ack_pin2        = DCC_PIN_NONE,
    .capture_timer   = 0,                   /* TCB0 */
    .railcom_timer   = 1,                   /* TCB1 */
    .event_channel   = 2,                   /* 2 or 3 for ports C and D */
};

DCC_CAPTURE_ISR(TCB0_INT_vect, dcc)
DCC_RAILCOM_ISR(TCB1_INT_vect, dcc)

int main(void)
{
    load_address();
    if (dcc_init(&dcc, &config) != DCC_OK)
        for (;;) { }
    sei();
    for (;;) {
        dcc_process(&dcc);                  /* calls the hooks */
        /* motor control, light effects, ... */
    }
}
```

## Quick start: accessory decoder

One decoder with four turnouts (addresses 10–13) and one signal (address 50):

```c
#include "dcc.h"

extern void coil_pulse(uint8_t turnout, uint8_t output);
extern void coil_off(uint8_t turnout, uint8_t output);
extern void signal_show(uint8_t aspect);

static const dcc_address_t addresses[] = {
    { .number = 10, .count = 4, .kind = DCC_ADDR_ACCESSORY },
    { .number = 50, .count = 1, .kind = DCC_ADDR_ACCESSORY_EXT },
};

static void on_accessory(const dcc_address_t *a, uint16_t number, uint8_t output, bool on)
{
    uint8_t turnout = (uint8_t)(number - a->number);    /* 0..3 */

    if (on)
        coil_pulse(turnout, output);
    else
        coil_off(turnout, output);
}

static void on_aspect(const dcc_address_t *a, uint16_t number, uint8_t aspect)
{
    (void)a; (void)number;
    signal_show(aspect);
}

static const dcc_hooks_t hooks = {
    .accessory = on_accessory,
    .aspect    = on_aspect,
};
```

Init, interrupts and main loop are the same as for the vehicle decoder. To report turnout positions by RailCom, see `accessory_status` below.

## Version

`dcc.h` contains the version of the library as preprocessor constants:

| Constant | Value in 0.0.1 | Use |
|---|---|---|
| `DCC_VERSION_MAJOR`, `_MINOR`, `_PATCH` | `0`, `0`, `1` | single numbers |
| `DCC_VERSION` | `1` | comparisons |
| `DCC_VERSION_NUMBER(major, minor, patch)` | | value to compare with |
| `DCC_VERSION_STRING` | `"0.0.1"` | text |

```c
#if DCC_VERSION < DCC_VERSION_NUMBER(0, 0, 1)
#error "libDCC 0.0.1 or newer is needed"
#endif
```

This is the version of the library. CV 7 is the version of your firmware and stays yours.

## Header

```c
#ifndef DCC_H
#define DCC_H

#include <stdbool.h>
#include <stdint.h>

/* ---- Version ---- */

#define DCC_VERSION_MAJOR 0
#define DCC_VERSION_MINOR 0
#define DCC_VERSION_PATCH 1
/* also DCC_VERSION, DCC_VERSION_NUMBER() and DCC_VERSION_STRING, see above */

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
    bool (*packet)(const uint8_t *data, uint8_t length);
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

/* ---- Functions ---- */

typedef struct dcc dcc_t;    /* complete type in the real header     */

dcc_result_t dcc_init(dcc_t *dcc, const dcc_config_t *config);
void         dcc_process(dcc_t *dcc);
dcc_result_t dcc_set_addresses(dcc_t *dcc, const dcc_address_t *addresses, uint8_t count);
void         dcc_set_options(dcc_t *dcc, uint8_t options);
bool         dcc_railcom_dyn(dcc_t *dcc, uint8_t index, uint8_t value);
void         dcc_stop(dcc_t *dcc);

/* Without interrupts, for example in a bootloader */
void         dcc_poll(dcc_t *dcc);
bool         dcc_edge_poll(dcc_t *dcc, uint16_t *ticks);

/* ---- Interrupt connection ---- */

void dcc_isr_capture(dcc_t *dcc);
void dcc_isr_railcom(dcc_t *dcc);

#define DCC_CAPTURE_ISR(vector, object)  ISR(vector) { dcc_isr_capture(&(object)); }
#define DCC_RAILCOM_ISR(vector, object)  ISR(vector) { dcc_isr_railcom(&(object)); }

#endif
```

## Interrupts and main loop

**In the interrupts (hardware):** measuring edges, decoding and storing packets, sending RailCom data, and timing the ACK (acknowledge, a short current pulse).

**In the main loop (your code):** `dcc_process()` takes the stored packets and calls your hooks. **All** hooks run there, without exception.

So your hooks may take some time, for example to write EEPROM (memory that keeps its content without power), and need no protection against interrupts from the library. Call `dcc_process()` only from the main loop.

Limits for your code:

- Call `dcc_process()` at least every 10 ms. If the packet buffer is full, new packets are dropped; the command station repeats most commands.
- In service mode, `cv_write` must return within about 80 ms, because the ACK must be finished within 100 ms. `cv_read` should return within a few milliseconds, because its window is 50 ms.

## Hooks

`a` points to the matching address entry and is valid only during the call. It is `NULL` for a broadcast to all decoders.

### All libraries

| Hook | Called when | What you do |
|---|---|---|
| `reset` | reset packet received | emergency stop, outputs to power-on state |
| `service_mode` | programming mode entered or left | switch all loads off and release the ACK pins (no PWM); restore on exit |
| `cv_read` | a CV value is needed | store the value and return true; false if the CV does not exist |
| `cv_write` | a CV is to be written | save the value and return true; false if refused |
| `packet` | any valid packet, also for other addresses | return true to stop further processing; normally false |
| `update_request` | start sequence of MDU (Multi Decoder Update, ZIMO's firmware update protocol); compile option | check ID and serial number, call `dcc_stop()`, jump to the bootloader |

### Vehicle and function decoder (libDCCv)

| Hook | Notes |
|---|---|
| `speed` | 14, 28 and 126 steps in one format; function decoders use only `forward` |
| `functions` | F0–F68 in groups; bit 0 of `states` is function `first` |
| `binary_state` | number 0 means all states from 29 up |
| `analog` | channel 1 is volume |
| `consist` | station sets a consist address, 0 ends it; you update the address list |

### Accessory decoder (libDCCa)

| Hook | Notes |
|---|---|
| `accessory` | `output` 0 = diverging/left/stop, 1 = straight/right/go; `on` = activate or deactivate |
| `aspect` | extended accessory, 0–255; 0 is stop for signals |

Pulse duration, blinking and dimming are up to your application.

**`accessory_status`** in the configuration points to an array of yours with one byte per address, in the order of your address list. The interrupt sends the matching byte as the RailCom STAT1 (accessory status) reply. For the example above, the array has five bytes: turnouts 10–13, then signal 50. Update a byte whenever the state changes. If the pointer is `NULL`, a plain ACK is sent.

## ACK pulse

In service mode the library switches `ack_pin` high for 6 ms to confirm a command. Connect a load there that draws at least 60 mA, or use a motor output. With a motor, set `ack_pin2` to the other direction's pin: the library then alternates between both, so the vehicle hardly moves.

### Repeated commands

Command stations repeat speed and function commands all the time. `speed`, `functions`, `accessory` and `aspect` are called for **every** packet, so setting the same state twice must do no harm. `cv_write` is called only once per command, after the library has received the two identical packets the standard requires.

## CVs

- CV numbers are the usual ones, 1–1024.
- You only implement byte read and byte write. The library handles bit access, verify, the short form for CV 17/18, the ACK pulse and the RailCom reply using these two hooks.
- After a write on the main track, the library calls `cv_read` and sends that value back by RailCom.
- **Exception:** reading the manufacturer ID (CV 8, and CV 107/108 for extended IDs) is answered from `manufacturer_id`. Writing CV 8 calls `cv_write`, so you can do a factory reset.
- CV 7 (version), 28 and 29 are yours too. After changes in CV 28 or 29, call `dcc_set_options()`.
- CV 17 and 18 arrive as two separate `cv_write` calls. If a station writes them singly, a mixed address applies in between; keep the first value back until the second arrives if that matters to you.
- CV 31/32 pages: the library passes on the CV number (257–512); you select the page.

ZIMO compatibility is therefore a matter of your CV table. See [vehicle.c](../examples/vehicle.c) and [accessory.c](../examples/accessory.c) for the ZIMO CV numbers and defaults.

## Addresses

- The library copies the address list, but only keeps a pointer to the configuration and the hook table, so those two must stay valid.
- It copies the list, so you can change or discard yours afterwards. It holds up to `DCC_MAX_ADDRESSES` entries (build option, default 4); a range such as turnouts 10–13 needs only one.
- `dcc_set_addresses()` may be called from a hook. The new list applies after the reply to the current command has been sent. Invalid lists return an error and the old one stays active.
- Accessory addresses are the numbers shown to users: 1 is DCC address 4, as RCN-213 (a standard of the manufacturers' association RailCommunity) defines.
- A consist is an additional entry with kind `DCC_ADDR_CONSIST_SHORT` or `_LONG`. The library then ignores CV commands for it. Reversing the direction is up to you.

```c
static dcc_address_t list[2];     /* [0] own address, [1] consist */

static void on_consist(const dcc_address_t *a, uint8_t address, bool reversed)
{
    (void)a;
    cv_store(19, (uint8_t)(address | (reversed ? 0x80 : 0)));
    list[1].number = address;
    list[1].count  = 1;
    list[1].kind   = DCC_ADDR_CONSIST_SHORT;
    dcc_set_addresses(&dcc, list, address ? 2 : 1);
}
```

## Functions

| Function | Purpose |
|---|---|
| `dcc_init` | checks the configuration, sets up pins, timers and UART (serial interface, sends the RailCom data) |
| `dcc_process` | calls the hooks for received packets |
| `dcc_set_addresses` | replaces the address list |
| `dcc_set_options` | changes RailCom and speed step options |
| `dcc_railcom_dyn` | queues a dynamic value for RailCom (ID 7), such as speed or load; false if the queue is full |
| `dcc_stop` | releases interrupts, timers and UART, for example before the bootloader starts |
| `dcc_poll` | replaces the capture interrupt; call at least every 50 µs, otherwise the current packet is lost |
| `dcc_edge_poll` | returns the raw time between two edges, for your own protocol such as MDU; use instead of `dcc_poll` |

RailCom needs no code from you: address, ACK and CV replies are sent automatically if the options are set.

## Bootloader (AVR DD)

`libDCCv_boot` and the others use the same header, without interrupts. Without the options `DCC_BOOT_CV` and `DCC_BOOT_RAILCOM` they ignore the address list and pass every valid packet to the `packet` hook. `reset` is called too; the speed, function and accessory hooks are not.

```c
static bool on_packet(const uint8_t *data, uint8_t length)
{
    return update_handle(data, length);     /* your update code */
}

static const dcc_hooks_t boot_hooks = { .packet = on_packet };

void boot_loop(void)
{
    for (;;) {
        dcc_poll(&dcc);
        dcc_process(&dcc);
    }
}
```

## Where the hook table is stored

The hook table is a `const` struct with 13 pointers, 26 bytes. Where it ends up depends on the chip:

| Chip | Location | Reason |
|---|---|---|
| ATmega8515, 8535, 328PB, 1284P | RAM | These chips cannot read flash like normal memory, so the compiler copies `const` data to RAM at startup. |
| ATmega4809, AVR16DD, AVR32DD | flash | The whole flash is also visible in the data address space. |
| AVR64DD | RAM | Project decision, see below. |

Measured with Microchip AVR-GCC 15.1.0 (toolchain 4.0.0): 26 bytes, at the locations listed.

### AVR64DD in detail

The AVR64DD has 64 KB flash, but only one 32 KB block is visible in the data address space at a time, selected by the register field `FLMAP` (flash mapping). `const` data could therefore stay in flash (option A) or be copied to RAM (option B).

**This project uses option B**, for the application and the bootloader:

- The build sets `-mrodata-in-ram`. The hook table takes 26 of 8192 bytes RAM.
- `FLMAP` does not matter, so nothing special is needed when switching between bootloader and application.
- With the installed device pack (AVR-Dx 2.6.303), option A has no effect anyway: in a test with `-mno-rodata-in-ram` the table still ended up in RAM. The option is set explicitly so that a later pack or compiler does not change the behaviour.
- The setting applies to your whole program. Put large tables of your own, such as CV defaults or speed curves, in flash with `PROGMEM` or `__flash`. The library does the same with its tables.

## Pins and timers

| | Input | Vectors for the two macros |
|---|---|---|
| ATmega8515, 8535 | INT0, INT1, ICP1 | `INT0_vect`, `INT1_vect` or `TIMER1_CAPT_vect`; `TIMER1_COMPA_vect` |
| ATmega328PB, 1284P | the same and all pin-change pins | also `PCINTn_vect` |
| ATmega4809, AVR DD | any port pin, with ZCD only PC2 | `TCBn_INT_vect` for both |

- Prefer ICP1 on classic AVR: its timer stores the exact edge time. The other pins are measured in the interrupt, so other interrupts disturb them.
- Classic AVR: the library uses timer 1 completely.
- 4809 and DD: the event channel must match the port of the input pin: 0 or 1 for ports A and B, 2 or 3 for C and D, 4 or 5 for E and F. With the zero-cross input any channel from 0 to 5 works.
- `railcom_pin` must be a UART TX pin, and `DCC_PIN_NONE` in a build without RailCom. The same applies to `ack_pin` in a build without ACK.

## Details and limits

**Hooks**

- `packet` gets the whole packet including the checksum byte.
- `reset` is not called during service mode, because switching off the outputs could end the ACK pulse.

**CV access**

- Service mode supports direct, register and paged mode.
- If a CV does not exist, a byte verify gets no ACK. A bit verify is always confirmed, as RCN-214 recommends.
- Bit writes to CV 8 are refused. With an extended manufacturer ID, CV 107 and 108 are read-only.
- On the main track, broadcast CV writes are ignored. Short forms exist for CV 17/18, 19/20, 23, 24 and 31/32. The extended commands (XPOM) are not supported.
- RailCom first confirms a read with ACK and sends the value with a later packet. A missing CV gives ACK and NACK.

**RailCom**

- No channel 2 reply to a consist address, since several decoders share it.
- `DCC_OPT_RAILCOM_CH1_AUTO`: channel 1 stops after 8 packets to the decoder and returns after 650 packets to others, about 5 seconds.
- `dcc_railcom_dyn` holds up to 3 values.
- If there is no cutout, nothing is sent. The ZCD libraries cannot detect this.
- Accessory decoders do not send service requests in channel 1.

**Not implemented:** hard reset command, advanced addressing command, time and system commands, target speed and special operating modes (RCN-212 commands 0x3B and 0x3E), automatic logon (RCN-218). Use the `packet` hook if you need one.

**Timing**

- On 4809 and DD the timer overflows after about 5.5 ms at 24 MHz. A stretched zero close to a multiple of that can be misread; the packet is then dropped.
- With RailCom and `dcc_poll()`, poll much more often than every 50 µs. Late replies are skipped.

## ATmega8515 and 8535

These always use the reduced version: short and long address, speed, F0–F12, basic accessory commands, service mode and programming on the main. The hooks `consist`, `aspect`, `binary_state` and `analog` are never called there, and consist and extended accessory addresses give `DCC_ERR_ADDRESS`. RailCom is the build option `DCC_MINIMAL_RAILCOM`.

## Decided

- Hardware work is done in interrupts; all hooks run in the main loop.
- Vehicle and function decoders share one library, `libDCCv`.
- One decoder per chip, so hooks get no user pointer.
- `const` data on AVR64DD is kept in RAM (option B).
