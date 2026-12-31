# Using libDCC in a firmware project

There are three ways. All give the same result.

| Way | Suitable for |
|---|---|
| [CMake](#1-cmake) (recommended) | projects that use CMake; options and include paths are set automatically |
| [Source files](#2-source-files) | MPLAB X, Makefiles and other build systems |
| [Finished library](#3-finished-library) | when the library should not be compiled with the project |

First get the code, for example as a Git submodule in your project:

```sh
git submodule add https://github.com/wolfgangreder/libDCC libDCC
```

## 1. CMake

`CMakeLists.txt` of your firmware:

```cmake
cmake_minimum_required(VERSION 3.21)
project(my_decoder LANGUAGES C)

set(DCC_MAX_ADDRESSES 2 CACHE STRING "")             # library options, if needed
add_subdirectory(libDCC EXCLUDE_FROM_ALL)

add_executable(my_decoder main.c)
target_compile_options(my_decoder PRIVATE -Os -Wall)
target_link_libraries(my_decoder PRIVATE DCCv)
set_target_properties(my_decoder PROPERTIES SUFFIX .elf)

add_custom_command(TARGET my_decoder POST_BUILD
  COMMAND ${CMAKE_OBJCOPY} -O ihex -R .eeprom $<TARGET_FILE:my_decoder> my_decoder.hex)
```

Build with the toolchain file of libDCC:

```sh
cmake -B build -G Ninja --toolchain libDCC/cmake/avr-toolchain.cmake \
      -DAVR_MCU=avr64dd32 -DAVR_F_CPU=24000000
cmake --build build
```

- The target name is the library name without `lib`: `DCCv`, `DCCa`, `DCCvc`, `DCCac`, and with `_boot` for bootloaders.
- `EXCLUDE_FROM_ALL` builds only the library you link. Examples and tests are not built.
- The toolchain file sets device and `F_CPU` for your code and the library. With your own toolchain file, set `CMAKE_SYSTEM_PROCESSOR` to `avr`, put `-mmcu` and `-DF_CPU` into `CMAKE_C_FLAGS_INIT`, and define `AVR_MCU`; without `AVR_MCU` the libraries for AVR DD are missing.

## 2. Source files

1. Add all files `libDCC/src/*.c` to your project. Parts that are not needed compile to nothing.
2. Add `libDCC/include` to the include path.
3. Define these macros for the **whole project**:

| Macro | When |
|---|---|
| `DCC_LIB_VEHICLE` or `DCC_LIB_ACCESSORY` | always exactly one |
| `F_CPU` | always, clock in Hz, for example `24000000UL` |
| `DCC_ZCD` | zero-cross input, AVR DD only |
| `DCC_BOOT` | bootloader version, AVR DD only |
| `DCC_MAX_ADDRESSES=n` and other [options](../README.md#build) | if needed |

4. Compile as C11 or newer with GNU extensions (`-std=gnu11`) and with `-Os -ffunction-sections -fdata-sections`. Link with `-Wl,--gc-sections`.
5. On AVR64DD also add `-mrodata-in-ram`, see [API.md](API.md#avr64dd-in-detail).

As a single command:

```sh
avr-gcc -mmcu=avr64dd32 -DF_CPU=24000000UL -DDCC_LIB_VEHICLE -mrodata-in-ram \
        -Os -ffunction-sections -fdata-sections -Wl,--gc-sections \
        -IlibDCC/include main.c libDCC/src/*.c -o my_decoder.elf
```

Depending on the installation, `-B` and `-isystem` for the device pack are needed too.

## 3. Finished library

Build it in the libDCC folder with the clock of your firmware:

```sh
cmake --preset avr64dd32 -DAVR_F_CPU=24000000
cmake --build --preset avr64dd32
```

Then use `include/dcc.h` and `build/avr64dd32/libDCCv.a`:

```sh
avr-gcc ... -IlibDCC/include main.c -LlibDCC/build/avr64dd32 -lDCCv
```

- Put `-lDCCv` after your source files.
- A library fits only the device it was built for.
- Use the same options as for the library, and `-DDCC_BOOT` for `_boot` libraries.
- **`F_CPU` must be the same as well. This is not checked**; with a different value nothing is decoded or RailCom has the wrong speed.

## What your firmware must provide

1. **Clock.** Set the real clock to `F_CPU` before `dcc_init()`. With RailCom use at least 16 MHz; on classic AVR it must also be a multiple of 2 MHz. If 250 kbaud are impossible you get `DCC_ERR_CLOCK`.
2. **Hooks and configuration.** `dcc_config_t` and `dcc_hooks_t` must stay valid while the library runs, so make them `static` or global.
3. **Interrupts.** Connect them once, in one C file, with `DCC_CAPTURE_ISR` and `DCC_RAILCOM_ISR`. The vectors are listed in [API.md](API.md#pins-and-timers). Call `sei()` after `dcc_init()`.
4. **Main loop.** Call `dcc_process()` at least every 10 ms.
5. **CV storage.** You can copy [cv_store.c](../examples/cv_store.c), which keeps CVs in EEPROM.

Check the result of `dcc_init()`: it reports unsuitable pins, timers, clocks and addresses.

## What the library uses

| | ATmega8515, 8535, 328PB, 1284P | ATmega4809, AVR DD |
|---|---|---|
| Timers | timer 1 completely, so also its PWM outputs | one TCB of your choice, a second one for RailCom or ACK |
| Events | | one event channel that [fits the port](API.md#pins-and-timers) |
| UART | the one of `railcom_pin`, only with RailCom | the same |
| Pins | input, RailCom and ACK as configured | the same; zero-cross input always PC2 |

Everything else is free for motor PWM, lights and measurements.

Keep your own interrupts below about 10 µs, and do not switch interrupts off for longer. Otherwise edges or RailCom replies are lost. Flash and RAM needs are in the [README](../README.md#devices-and-size).

## Check the version

```c
#include "dcc.h"

#if DCC_VERSION < DCC_VERSION_NUMBER(0, 0, 1)
#error "libDCC 0.0.1 or newer is needed"
#endif
```

During beta (0.x.y) a new minor version may change the API, so stay on a fixed version and read the [changelog](../CHANGELOG.md) before updating.

## If something goes wrong

| Symptom | Cause |
|---|---|
| `undefined reference to dcc_init_...` | options differ between program and library, or `-lDCC...` comes before your files or is missing |
| `define DCC_LIB_VEHICLE or DCC_LIB_ACCESSORY` | the macro is missing or both are set (source files) |
| `device not supported` | wrong `-mmcu`, or a device the library does not support, such as AVR DA/DB |
| `DCC_ERR_PIN` | pin unsuitable; or `railcom_pin`/`ack_pin` set in a build without that feature: use `DCC_PIN_NONE`; or the event channel does not fit the port |
| `DCC_ERR_TIMER` | the same TCB used twice, or not present on this device |
| no hook is called | `sei()` missing, wrong interrupt vector, or `F_CPU` differs from the real clock |
