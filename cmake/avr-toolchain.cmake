# Microchip AVR-GCC with device packs.
#
# Set with -D or in a preset:
#   AVR_MCU        device, e.g. avr64dd32
#   AVR_F_CPU      clock in Hz (fixed in the library)
#   AVR_TOOLCHAIN  folder of the toolchain (or environment variable)
#   AVR_PACKS      folder with ATmega_DFP and AVR-Dx_DFP (or environment variable)

set(CMAKE_SYSTEM_NAME Generic)
set(CMAKE_SYSTEM_PROCESSOR avr)

if(NOT AVR_TOOLCHAIN)
  if(DEFINED ENV{AVR_TOOLCHAIN})
    set(AVR_TOOLCHAIN $ENV{AVR_TOOLCHAIN})
  else()
    set(AVR_TOOLCHAIN /opt/microchip/avr8-gnu-toolchain)
  endif()
endif()
if(NOT AVR_PACKS)
  if(DEFINED ENV{AVR_PACKS})
    set(AVR_PACKS $ENV{AVR_PACKS})
  else()
    set(AVR_PACKS $ENV{HOME}/.mchp_packs/Microchip)
  endif()
endif()
set(CMAKE_TRY_COMPILE_PLATFORM_VARIABLES AVR_MCU AVR_F_CPU AVR_TOOLCHAIN AVR_PACKS)

if(NOT AVR_MCU OR NOT AVR_F_CPU)
  message(FATAL_ERROR "set AVR_MCU and AVR_F_CPU, or use a preset")
endif()

if(AVR_MCU MATCHES "^avr")
  set(_pack AVR-Dx_DFP)
else()
  set(_pack ATmega_DFP)
endif()
# newest installed version that knows the device
file(GLOB _dirs ${AVR_PACKS}/${_pack}/*/gcc/dev/${AVR_MCU})
if(NOT _dirs)
  message(FATAL_ERROR "no ${_pack} with ${AVR_MCU} in ${AVR_PACKS}")
endif()
list(SORT _dirs COMPARE NATURAL)
list(GET _dirs -1 _dev)
get_filename_component(_root ${_dev}/../../.. ABSOLUTE)

set(CMAKE_C_COMPILER ${AVR_TOOLCHAIN}/bin/avr-gcc)
set(CMAKE_AR         ${AVR_TOOLCHAIN}/bin/avr-ar CACHE FILEPATH "")
set(CMAKE_RANLIB     ${AVR_TOOLCHAIN}/bin/avr-ranlib CACHE FILEPATH "")
set(AVR_SIZE         ${AVR_TOOLCHAIN}/bin/avr-size)
set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)

set(_flags "-mmcu=${AVR_MCU} -B${_dev} -isystem ${_root}/include -DF_CPU=${AVR_F_CPU}UL -mrelax")
# Project decision: constant data on AVR64DD stays in RAM, see doc/API.md
if(AVR_MCU MATCHES "^avr64dd")
  string(APPEND _flags " -mrodata-in-ram")
endif()
set(CMAKE_C_FLAGS_INIT "${_flags}")
set(CMAKE_C_FLAGS_RELEASE_INIT "-Os")
set(CMAKE_EXE_LINKER_FLAGS_INIT "-Wl,--gc-sections")

set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
