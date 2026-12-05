# The Pico bridge (see README.md). PICO_BOARD is pico, pico_w, pico2 or pico2_w; PICO_SDK_PATH
# names the Pico SDK: the repository's own (ports/raspberrypi/sdk) with PICO_TINYUSB_PATH (and on
# W boards PICO_CYW43_DRIVER_PATH, PICO_LWIP_PATH) pointing at its submodules, or any Pico SDK 2.x.
cmake_minimum_required(VERSION 3.13)
set(PICO_BOARD pico CACHE STRING "")
include($ENV{PICO_SDK_PATH}/external/pico_sdk_import.cmake)
project(pico_bridge C CXX ASM)
pico_sdk_init()

if(PICO_BOARD STREQUAL "pico")
    set(PB_BOARD 0)
elseif(PICO_BOARD STREQUAL "pico_w")
    set(PB_BOARD 1)
elseif(PICO_BOARD STREQUAL "pico2")
    set(PB_BOARD 2)
elseif(PICO_BOARD STREQUAL "pico2_w")
    set(PB_BOARD 3)
else()
    message(FATAL_ERROR "PICO_BOARD ${PICO_BOARD}: expected pico, pico_w, pico2 or pico2_w")
endif()

add_executable(pico_bridge main.c usb_descriptors.c gpio.c i2c.c spi.c frame.c)
target_include_directories(pico_bridge PRIVATE ${CMAKE_CURRENT_LIST_DIR})
target_compile_definitions(pico_bridge PRIVATE PB_BOARD=${PB_BOARD})
target_link_libraries(pico_bridge pico_stdlib pico_unique_id hardware_i2c hardware_spi tinyusb_device tinyusb_board)
pico_add_extra_outputs(pico_bridge)
