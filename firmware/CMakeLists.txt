# SPDX-License-Identifier: MIT

cmake_minimum_required(VERSION 3.30...4.4)
project(weact_la2_own_firmware LANGUAGES C ASM)

set(CMAKE_C_STANDARD 17)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

set(WEACT_LA2_SLOT 0 CACHE STRING "Slot of analyzer that firmware is built for: 0, 1 or 2")
set_property(CACHE WEACT_LA2_SLOT PROPERTY STRINGS 0 1 2)
if(NOT WEACT_LA2_SLOT MATCHES "^[012]$")
  message(FATAL_ERROR "WEACT_LA2_SLOT is \"${WEACT_LA2_SLOT}\": analyzer has slots 0, 1 and 2")
endif()

set(linker_script ${CMAKE_CURRENT_SOURCE_DIR}/firmware.ld)
set(target_flags -march=rv32imac_zicsr_zifencei -mabi=ilp32)

add_executable(own_firmware
    src/startup.S
    src/chip.c
    src/commands.c
    src/led.c
    src/led_pattern.c
    src/main.c
    src/sampler.c
    src/stream.c
    src/usb2_device.c
    src/usb3_device.c
    src/usb_descriptors.c
    src/usb_link.c
    src/usb_requests.c
)
set_target_properties(own_firmware PROPERTIES SUFFIX .elf LINK_DEPENDS ${linker_script})
target_include_directories(own_firmware PRIVATE ../protocol)
# WHY: -fshort-enums: C17 cannot name the type of an enum; without it the enums in structs take 4 bytes instead of 1.
target_compile_options(own_firmware PRIVATE ${target_flags} -O2 -ffunction-sections -fdata-sections -ffreestanding
    -fshort-enums -Wall -Wextra -Wpedantic -Werror)
target_link_options(own_firmware PRIVATE ${target_flags} -nostartfiles -nostdlib -Wl,--gc-sections
    -Wl,--fatal-warnings -Wl,--no-warn-rwx-segments
    -Wl,--defsym=firmware_slot=${WEACT_LA2_SLOT} -T ${linker_script})
target_link_libraries(own_firmware PRIVATE c gcc)

set(image ${CMAKE_BINARY_DIR}/own_firmware_slot${WEACT_LA2_SLOT}.bin)
set(images_of_all_slots ${CMAKE_BINARY_DIR}/own_firmware_slot0.bin ${CMAKE_BINARY_DIR}/own_firmware_slot1.bin
    ${CMAKE_BINARY_DIR}/own_firmware_slot2.bin)
add_custom_command(TARGET own_firmware POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E rm -f ${images_of_all_slots}
    COMMAND ${CMAKE_OBJCOPY} -O binary $<TARGET_FILE:own_firmware> ${image}
    BYPRODUCTS ${image}
    VERBATIM)
