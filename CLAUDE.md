# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

libDCC is a C11 DCC decoder library (model railway track protocol) for AVR microcontrollers. It is beta: tested on the PC only, not yet on hardware. `doc/API.md` describes the API and all decided behaviour and limits, `doc/GLOSSARY.md` the abbreviations. `plan/PLAN.md` (local, git-ignored) holds the design decisions agreed with the user.

## Commands

```sh
# PC tests (simulated hardware, ASan/UBSan)
cmake --preset host && cmake --build --preset host && ctest --preset host
ctest --preset host -R '^vehicle$'      # one test program
build/host/test/vehicle                 # same, prints failed checks with file:line

# AVR: one device; presets are named after the chip
cmake --preset avr64dd32 && cmake --build --preset avr64dd32

# All 17 devices in parallel (a few seconds). Fails on any warning or if a _boot
# library exceeds 1024 bytes flash / 64 bytes RAM. Logs: build/<device>.log
scripts/build-all.sh [-DOPTION=ON ...] [device ...]

# Interrupt run times against their limits; needs the atmega1284p build
python3 scripts/bench.py
```

- There is no way to select a single test function inside a test program. There is no linter; warnings count as errors in `build-all.sh`.
- The toolchain is Microchip AVR-GCC in `/opt/microchip/avr8-gnu-toolchain`, device packs in `~/.mchp_packs/Microchip`; override with the environment variables `AVR_TOOLCHAIN` and `AVR_PACKS`.
- CI builds in the Docker image from `docker/Dockerfile` (same toolchain and packs, published on Docker Hub). The workflow uses the tag `latest`; a changed image also gets a new version tag, see `docker/README.md`.
- `CMakePresets.json` is generated: edit and run `scripts/make-presets.py`.
- `doc/download.sh` fetches the standards (RCN, German), ZIMO manuals and data sheets into `doc/pdf/`.
- After changes in `src/`, run the PC tests, `build-all.sh` and `bench.py`.

## Architecture

**One source, many libraries.** All libraries compile the same `src/*.c`; macros select the content:

- `DCC_LIB_VEHICLE` or `DCC_LIB_ACCESSORY` (exactly one), `DCC_ZCD` for zero-cross input: private to the library build.
- `DCC_BOOT`, `DCC_BOOT_*`, `DCC_MINIMAL_RAILCOM`, `DCC_ENABLE_UPDATE`, `DCC_MAX_ADDRESSES`: these change the size of `dcc_t`, so library and application must agree. `dcc_init` is therefore a macro whose symbol name encodes the profile, and a mismatch is a linker error. A new option that changes `dcc_t` must go into that name.
- `include/dcc.h` turns them into `DCC_HAS_CV`, `DCC_HAS_ACK`, `DCC_HAS_RAILCOM` and so on; the sources test only those. ATmega8515/8535 always get `DCC_MINIMAL`.

**Interrupt side and main loop side.** `dcc_t` belongs to the caller; the library has no global state, heap or interrupt vectors.

- Interrupts (`dcc_core.c`): edge → bit → packet → ring of slots in `dcc_t`. A second timer runs the step machine in `dcc_timer_event()`, for the RailCom reply after a packet or the ACK pulse.
- Main loop (`dcc_process.c`): takes slots and calls the user's hooks, with CV access in `dcc_cv.c` and commands in `dcc_vehicle.c` / `dcc_accessory.c`. **Every hook runs here, never in an interrupt.**
- Data that crosses the two sides uses `volatile`, `hal_barrier()` or `HAL_ATOMIC`. A new address list is written to the inactive of two lists and marked `pending`; it takes effect only after the open RailCom reply is delivered.

**RailCom timing is tight.** Between 40 and 80 µs after the packet only channel 1 is prepared (`dcc_railcom_prepare`). Address match and channel 2 (`dcc_railcom_reply`) run after channel 1 is sent. Do not move work forward; `bench.py` checks this.

**Hardware layers** are static inline headers with the same functions, chosen in `dcc_internal.h`: `hal_classic.h` (8515, 8535, 328PB, 1284P: Timer1), `hal_modern.h` (4809, AVR DD: event system and TCB), `hal_host.h` (PC tests, driven by `test/sim.c`). A change to the HAL interface touches all three.

**Tests.** `test/CMakeLists.txt` compiles the three test files with different macro sets into ten programs, so tests need `#if` for features a profile lacks. `sim.c` generates track signals and records UART bytes and ACK pulses.

**Hardware tests.** `hwtest/` holds two ATmega8535 programs (vehicle, accessory) with diagnosis pins and a trace bus for an MSO2014, built by the preset `atmega8535` with their own RailCom libraries. `hwtest/auto/run.py` plays test cases (`cases/*.toml`) with an AFG3021B and MSO2014 and writes protocols; `--simulate` runs the real firmware in the core model `scripts/avrcore.py`, `selftest.py` checks the script. Event numbers in `diag.h` and `capture.py` must agree. `scripts/make-release.py` needs PASS protocols from real hardware. `diag.c` reads private members of `dcc_t` (`read`, `write`, `bit`). The vehicle program nearly fills the 8 KB flash.

## Rules of this project

- The library stores no CVs; reads and writes go to hooks. The exception is the manufacturer ID (CV 8, 107, 108), answered from the configuration.
- The version is set only in `include/dcc.h` (`DCC_VERSION_*`); CMake reads it from there. Semantic versioning; record changes in `CHANGELOG.md`.
- `const` data goes to RAM on classic AVR and AVR64DD (`-mrodata-in-ram`, a project decision), so tables need `PROGMEM`.
- The `_boot` size limit applies to the default options only; with all `DCC_BOOT_*` options on, "TOO BIG" is expected.
- The size table in `README.md` and the header listing in `doc/API.md` are maintained by hand.
