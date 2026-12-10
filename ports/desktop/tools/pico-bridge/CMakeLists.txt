# The Pico bridge (see docs/real-pins.md). PICO_BOARD is pico, pico_w, pico2 or pico2_w; PICO_SDK_PATH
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

add_executable(pico_bridge main.c usb_descriptors.c gpio.c i2c.c spi.c frame.c adc.c pwm.c neopixel.c
    uart.c edges.c encoder.c pulse.c onewire.c counter.c spi_z.c
    ${CMAKE_CURRENT_LIST_DIR}/../../../../lib/uzlib/tinflate.c)
pico_generate_pio_header(pico_bridge ${CMAKE_CURRENT_LIST_DIR}/ws2812.pio)
target_include_directories(pico_bridge PRIVATE ${CMAKE_CURRENT_LIST_DIR} ${CMAKE_CURRENT_LIST_DIR}/../../../../lib/uzlib)
target_compile_definitions(pico_bridge PRIVATE PB_BOARD=${PB_BOARD})
target_link_libraries(pico_bridge pico_stdlib pico_unique_id hardware_i2c hardware_spi hardware_dma pico_multicore hardware_adc hardware_pwm hardware_pio hardware_uart tinyusb_device tinyusb_board)

# W boards: Bluetooth on CDC 1, through the raspberrypi port's own CYW43 HCI module.
if(PB_BOARD EQUAL 1 OR PB_BOARD EQUAL 3)
    set(CYW43_HCI ${CMAKE_CURRENT_LIST_DIR}/../../../raspberrypi/common-hal/_bleio)
    target_sources(pico_bridge PRIVATE ble.c ${CYW43_HCI}/cyw43_hci.c)
    target_include_directories(pico_bridge PRIVATE ${CYW43_HCI})
    target_compile_definitions(pico_bridge PRIVATE PB_HAS_BLE=1 CYW43_ENABLE_BLUETOOTH=1 CYW43_LWIP=0)
    target_link_libraries(pico_bridge pico_cyw43_arch_poll cybt_shared_bus)
endif()

pico_add_extra_outputs(pico_bridge)
