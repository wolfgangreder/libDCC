# libDCC

libDCC turns an AVR microcontroller into a decoder for DCC (Digital Command Control), the digital track signal of model railways. It receives the track signal, picks out the commands for your addresses and calls functions in your firmware: set the speed, switch a light, throw a turnout. It is written in C11 and follows the RailCommunity standards (RCN).

**Version 0.0.1, beta.** The decoding is tested on the PC with simulated track signals, and all libraries build for all devices below. **Nothing has been tested on hardware yet**, see [Not verified](#not-verified).

## Features

- **Vehicle and function decoders:** short, long and consist addresses, 14, 28 and 126 speed steps, F0–F68, binary states, analog functions
- **Accessory decoders:** turnouts (basic) and signals (extended accessory commands)
- **CV access** (configuration variables, the decoder's settings): service mode on the programming track with ACK pulse, and programming on the main
- **RailCom**, the feedback from the decoder to the command station: address, CV values, accessory status and dynamic values such as speed
- **Bootloader versions** for AVR DD, under 1 KB flash
- **Input** through a port pin, or on AVR DD through the zero-cross detector

The library stores no CVs and drives no motor or lights. CV layout and outputs are up to your firmware. What is not supported is listed in [API.md](doc/API.md#details-and-limits).

## How it works

Interrupts measure the signal, decode packets and send RailCom data. Your main loop calls `dcc_process()`, which calls your functions ("hooks"). Hooks never run in an interrupt, so they may take some time.

A decoder for address 3 on an AVR DD that switches a light on PD6 with F0:

```c
#include "dcc.h"

static dcc_t dcc;
static const dcc_address_t address = { .number = 3, .count = 1, .kind = DCC_ADDR_SHORT };

static void on_functions(const dcc_address_t *a, uint8_t first, uint8_t count, uint8_t states)
{
    (void)a; (void)count;
    if (first == 0) {                       /* bit 0 is F0 */
        if (states & 1)
            PORTD.OUTSET = PIN6_bm;
        else
            PORTD.OUTCLR = PIN6_bm;
    }
}

static const dcc_hooks_t hooks = { .functions = on_functions };

static const dcc_config_t config = {
    .hooks           = &hooks,
    .addresses       = &address,
    .address_count   = 1,
    .manufacturer_id = 13,                  /* public domain and DIY */
    .input_pin       = DCC_PIN(D, 5),       /* track signal, through an input circuit */
    .railcom_pin     = DCC_PIN_NONE,
    .ack_pin         = DCC_PIN_NONE,
    .ack_pin2        = DCC_PIN_NONE,
    .capture_timer   = 0,                   /* TCB0 */
    .railcom_timer   = 1,                   /* TCB1 */
    .event_channel   = 2,                   /* 2 or 3 for ports C and D */
};

DCC_CAPTURE_ISR(TCB0_INT_vect, dcc)
DCC_RAILCOM_ISR(TCB1_INT_vect, dcc)

int main(void)
{
    /* first set the clock to the F_CPU the library was built with */
    PORTD.DIRSET = PIN6_bm;
    if (dcc_init(&dcc, &config) != DCC_OK)
        for (;;) { }
    sei();
    for (;;)
        dcc_process(&dcc);                  /* at least every 10 ms */
}
```

More: [integration guide](doc/INTEGRATION.md) · [API description](doc/API.md) · [examples](#examples) · [glossary](doc/GLOSSARY.md) · [standards and data sheets](doc/README.md)

## Libraries

Link exactly one. All use the header `dcc.h`.

| | Normal input | Zero crossing (AVR DD) |
|---|---|---|
| Vehicle and function | `libDCCv` | `libDCCvc` |
| Accessory | `libDCCa` | `libDCCac` |
| Bootloader (AVR DD) | `libDCCv_boot`, `libDCCa_boot` | `libDCCvc_boot`, `libDCCac_boot` |

## Devices and size

Size of the library in bytes inside the examples, with AVR-GCC 15.1.0 and `-Os`. RAM is the size of `dcc_t`; the stack is not included.

| Device | Clock in presets | Vehicle flash | Accessory flash | RAM |
|---|---|---|---|---|
| ATmega8515 | 16 MHz | 3966 | 3474 | 91 |
| ATmega8535 | 16 MHz | 3920 | 3428 | 91 |
| ATmega328PB | 16 MHz | 6476 | 5290 | 153 |
| ATmega1284P | 16 MHz | 6416 | 5230 | 153 |
| ATmega4809 | 16 MHz | 6191 | 5002 | 152 |
| AVR16/32/64DD14/20/28/32 | 24 MHz | about 6190 | about 5000 | 152 |
| same, `_boot` | 24 MHz | 892 (ZCD: 884) | same | 38 |

- ATmega8515 and 8535 have a reduced command set and no RailCom by default, see [API.md](doc/API.md#atmega8515-and-8535).
- The `_boot` size is for the default options. With CV access, ACK (acknowledge pulse) and RailCom switched on it grows to about 5 KB and 113 bytes RAM.

## Build

Needs CMake 3.21 or newer, Ninja, Python 3, Microchip's AVR-GCC and the device packs ATmega_DFP and AVR-Dx_DFP. Default folders are `/opt/microchip/avr8-gnu-toolchain` and `~/.mchp_packs/Microchip`; the environment variables `AVR_TOOLCHAIN` and `AVR_PACKS` change them.

Without a local toolchain, use the [Docker image](docker/README.md); the GitHub workflow does the same.

```sh
cmake --preset avr64dd32 && cmake --build --preset avr64dd32   # one device
scripts/build-all.sh                                           # all devices, checks sizes
cmake --preset host && cmake --build --preset host && ctest --preset host   # PC tests, need only a PC compiler
scripts/bench.py                                               # interrupt run times
```

[hwtest](hwtest/README.md) contains two test programs for an ATmega8535 with an oscilloscope; the preset `atmega8535` builds them.

The clock is compiled into the library. For another clock add `-DAVR_F_CPU=20000000` to the first command.

| Option (`-D...=ON`) | Effect |
|---|---|
| `DCC_MAX_ADDRESSES=n` | entries in the address list, default 4, bootloader 1 |
| `DCC_ENABLE_UPDATE` | recognises the start sequence of ZIMO's update protocol MDU |
| `DCC_MINIMAL_RAILCOM` | RailCom on ATmega8515/8535 |
| `DCC_BOOT_CV`, `DCC_BOOT_ACK`, `DCC_BOOT_RAILCOM` | more features in the bootloader libraries |

## Use in your firmware

With CMake, add libDCC as a subfolder and link the library you need:

```cmake
add_subdirectory(libDCC EXCLUDE_FROM_ALL)
target_link_libraries(my_decoder PRIVATE DCCv)
```

Without CMake, add the files in `src/` to your project or link the finished library. **[Integration guide](doc/INTEGRATION.md)**: all three ways step by step, what your firmware must provide, which timers and pins are used, and common errors.

## Examples

| File | Shows |
|---|---|
| [vehicle.c](examples/vehicle.c) | CV numbers of the ZIMO MS/MN decoders: addresses, speed curve, function mapping (CV 33–46, 61, 400–428, 430–507, 800–823), reset with CV 8 = 8 |
| [accessory.c](examples/accessory.c) | two turnouts and a signal, CVs as in the ZIMO MX820, CV 513 and up mirrored to 1 and up |
| [bootloader.c](examples/bootloader.c) | polling loop for a bootloader on AVR DD |
| [cv_store.c](examples/cv_store.c) | CVs in EEPROM |

The functions that drive motor, lights and coils are empty. The pins are in [board.h](examples/board.h).

## Zero-cross input (libDCCvc, libDCCac)

AVR DD has a zero-cross detector (ZCD) that can replace the input circuit.

- The input is always **PC2**; any other pin gives `DCC_ERR_PIN`. `event_channel` can be 0 to 5.
- R1 and R2 raise the switching threshold to about 4 V track voltage, clear of noise.
- During the RailCom cutout the ZCD is off, from the end of the packet until 490 µs later. The library therefore cannot notice a missing cutout, and the RailCom transmitter must tolerate track voltage, as RCN-217 requires anyway.
- In service mode and with RailCom switched off, the ZCD stays on.

```
Track J ──┬──[R1 82k]──┬───────── PC2 (ZCD input)
          │            ├──[R2 22k]── GND
          │            └──|>|── VDD   (D5 Schottky, for 3.3 V supply)
          │
          └── ~ ┌────────┐ + ──┬── regulator ── VDD
                │ bridge │    [C]
Track K ───── ~ └────────┘ − ──┴── GND

UART TX ──[RailCom current source, RCN-217 fig. 2]── track
```

D5 is needed because the ZCD holds the pin voltage only while it is on. When it is off, 24 V on the track give about 5 V at PC2. The values are calculated and not tested.

## Timing

Calculated from the compiled code for an ATmega1284P at 16 MHz with four addresses, without interrupt entry and exit:

| Step | Time | Available |
|---|---|---|
| one edge | 15 µs | 52 µs |
| last edge of a packet | 25 µs | 52 µs |
| prepare RailCom channel 1 | 25 µs | 40 µs |
| address match and channel 2 | 53 µs | 97 µs |

Other interrupts of your program add to this and should stay below about 10 µs. With RailCom use at least 16 MHz.

## Not verified

These need hardware and an oscilloscope or logic analyser:

- edge capture on each device, especially the event channels on the ATmega4809
- RailCom timing and signal, ACK pulse
- the zero-cross circuit and its threshold
- `examples/bootloader.c` as a real bootloader, including the jump to the application

MPLAB project files (`.mplab.json`) are not included.

## Version

libDCC uses [semantic versioning](https://semver.org). The version is set only in [dcc.h](include/dcc.h) and available there as preprocessor constants, see [API.md](doc/API.md#version).

- **0.x.y (beta):** a new minor version may change the API, a new patch version only fixes errors.
- **From 1.0.0:** API changes need a new major version, additions a new minor version.
- The size of `dcc_t` can change with any version, so always rebuild your program together with the library.

Changes are listed in [CHANGELOG.md](CHANGELOG.md).

## License

Apache-2.0, see [LICENSE](LICENSE).
