# Test programs for real hardware, ATmega8535 only. See README.md.
# They use their own libraries, always with RailCom.
set(DCC_MINIMAL_RAILCOM ON)
dcc_library(DCCv_hwtest VEHICLE)
dcc_library(DCCa_hwtest ACCESSORY)
string(REPLACE avr-size avr-objcopy _objcopy ${AVR_SIZE})

function(dcc_hwtest name library)
  add_executable(hwtest_${name} ${name}/main.c diag.c ../examples/cv_store.c)
  target_link_libraries(hwtest_${name} PRIVATE ${library})
  target_compile_options(hwtest_${name} PRIVATE -Wall -Wextra -Os -ffunction-sections -fdata-sections)
  set_target_properties(hwtest_${name} PROPERTIES SUFFIX .elf)
  add_custom_command(TARGET hwtest_${name} POST_BUILD
    COMMAND ${_objcopy} -O ihex -j .text -j .data $<TARGET_FILE:hwtest_${name}> hwtest_${name}.hex
    COMMAND ${AVR_SIZE} $<TARGET_FILE:hwtest_${name}>
    BYPRODUCTS hwtest_${name}.hex)
endfunction()

dcc_hwtest(vehicle   DCCv_hwtest)
dcc_hwtest(accessory DCCa_hwtest)
