cmake_minimum_required(VERSION 3.21)

# The version is set in include/dcc.h only.
set(_header ${CMAKE_CURRENT_SOURCE_DIR}/include/dcc.h)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${_header})
set(_version "")
foreach(_part MAJOR MINOR PATCH)
  file(STRINGS ${_header} _line REGEX "^#define DCC_VERSION_${_part} +[0-9]+$")
  if(NOT _line MATCHES "([0-9]+)$")
    message(FATAL_ERROR "DCC_VERSION_${_part} not found in ${_header}")
  endif()
  list(APPEND _version ${CMAKE_MATCH_1})
endforeach()
list(JOIN _version "." _version)
project(libDCC VERSION ${_version} LANGUAGES C)
message(STATUS "libDCC ${PROJECT_VERSION}")

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_EXTENSIONS ON)
if(PROJECT_IS_TOP_LEVEL AND NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "" FORCE)
endif()

set(DCC_MAX_ADDRESSES "" CACHE STRING "Entries in the address list (empty: 4, bootloader 1)")
option(DCC_ENABLE_UPDATE   "Recognise the MDU start sequence" OFF)
option(DCC_MINIMAL_RAILCOM "ATmega8515/8535: include RailCom" OFF)
option(DCC_BOOT_CV         "Bootloader libraries: service mode and POM CV access" OFF)
option(DCC_BOOT_ACK        "Bootloader libraries: ACK pulse (needs DCC_BOOT_CV)" OFF)
option(DCC_BOOT_RAILCOM    "Bootloader libraries: RailCom replies" OFF)

set(DCC_SOURCES
  src/dcc_core.c src/dcc_address.c src/dcc_railcom.c src/dcc_process.c
  src/dcc_cv.c src/dcc_vehicle.c src/dcc_accessory.c src/dcc_init.c)
list(TRANSFORM DCC_SOURCES PREPEND ${CMAKE_CURRENT_SOURCE_DIR}/)

# dcc_library(<name> VEHICLE|ACCESSORY [ZCD] [BOOT])
function(dcc_library name type)
  cmake_parse_arguments(ARG "ZCD;BOOT" "" "" ${ARGN})
  add_library(${name} STATIC ${DCC_SOURCES})
  target_include_directories(${name} PUBLIC ${CMAKE_CURRENT_FUNCTION_LIST_DIR}/include
                             PRIVATE ${CMAKE_CURRENT_FUNCTION_LIST_DIR}/src)
  target_compile_options(${name} PRIVATE -Wall -Wextra -Os -ffunction-sections -fdata-sections)
  target_compile_definitions(${name} PRIVATE DCC_LIB_${type})
  if(ARG_ZCD)
    target_compile_definitions(${name} PRIVATE DCC_ZCD)
  endif()
  # PUBLIC: these change the size of dcc_t
  if(ARG_BOOT)
    target_compile_definitions(${name} PUBLIC DCC_BOOT
      $<$<BOOL:${DCC_BOOT_CV}>:DCC_BOOT_CV>
      $<$<BOOL:${DCC_BOOT_ACK}>:DCC_BOOT_ACK>
      $<$<BOOL:${DCC_BOOT_RAILCOM}>:DCC_BOOT_RAILCOM>)
    target_compile_options(${name} PRIVATE -mcall-prologues)
  endif()
  target_compile_definitions(${name} PUBLIC
    $<$<BOOL:${DCC_ENABLE_UPDATE}>:DCC_ENABLE_UPDATE>
    $<$<BOOL:${DCC_MINIMAL_RAILCOM}>:DCC_MINIMAL_RAILCOM>)
  if(DCC_MAX_ADDRESSES)
    target_compile_definitions(${name} PUBLIC DCC_MAX_ADDRESSES=${DCC_MAX_ADDRESSES})
  endif()
endfunction()

if(CMAKE_SYSTEM_PROCESSOR STREQUAL "avr")
  dcc_library(DCCv VEHICLE)
  dcc_library(DCCa ACCESSORY)
  if(AVR_MCU MATCHES "^avr(16|32|64)dd")
    dcc_library(DCCvc VEHICLE ZCD)
    dcc_library(DCCac ACCESSORY ZCD)
    dcc_library(DCCv_boot VEHICLE BOOT)
    dcc_library(DCCa_boot ACCESSORY BOOT)
    dcc_library(DCCvc_boot VEHICLE ZCD BOOT)
    dcc_library(DCCac_boot ACCESSORY ZCD BOOT)
  endif()
  if(PROJECT_IS_TOP_LEVEL)
    add_subdirectory(examples)
    if(AVR_MCU STREQUAL "atmega8535")
      add_subdirectory(hwtest)
    endif()
  endif()
elseif(PROJECT_IS_TOP_LEVEL)
  enable_testing()
  add_subdirectory(test)
endif()
