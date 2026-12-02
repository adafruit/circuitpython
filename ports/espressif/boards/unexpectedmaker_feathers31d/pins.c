// This file is part of the CircuitPython project: https://circuitpython.org
//
// SPDX-FileCopyrightText: Copyright (c) 2020 Scott Shawcroft for Adafruit Industries
//
// SPDX-License-Identifier: MIT

#include "shared-bindings/board/__init__.h"

CIRCUITPY_BOARD_BUS_SINGLETON(stemma_i2c, i2c, 1)

static const mp_rom_map_elem_t board_module_globals_table[] = {
    CIRCUITPYTHON_BOARD_DICT_STANDARD_ITEMS

    {MP_ROM_QSTR(MP_QSTR_IO8), MP_ROM_PTR(&pin_GPIO8)},
    {MP_ROM_QSTR(MP_QSTR_D14), MP_ROM_PTR(&pin_GPIO8)},

    {MP_ROM_QSTR(MP_QSTR_IO9), MP_ROM_PTR(&pin_GPIO9)},
    {MP_ROM_QSTR(MP_QSTR_D15), MP_ROM_PTR(&pin_GPIO9)},

    {MP_ROM_QSTR(MP_QSTR_IO46), MP_ROM_PTR(&pin_GPIO46)},
    {MP_ROM_QSTR(MP_QSTR_A2), MP_ROM_PTR(&pin_GPIO46)},
    {MP_ROM_QSTR(MP_QSTR_D16), MP_ROM_PTR(&pin_GPIO46)},

    {MP_ROM_QSTR(MP_QSTR_IO47), MP_ROM_PTR(&pin_GPIO47)},
    {MP_ROM_QSTR(MP_QSTR_A3), MP_ROM_PTR(&pin_GPIO47)},
    {MP_ROM_QSTR(MP_QSTR_D17), MP_ROM_PTR(&pin_GPIO47)},

    {MP_ROM_QSTR(MP_QSTR_IO48), MP_ROM_PTR(&pin_GPIO48)},
    {MP_ROM_QSTR(MP_QSTR_A4), MP_ROM_PTR(&pin_GPIO48)},
    {MP_ROM_QSTR(MP_QSTR_D18), MP_ROM_PTR(&pin_GPIO48)},

    {MP_ROM_QSTR(MP_QSTR_IO49), MP_ROM_PTR(&pin_GPIO49)},
    {MP_ROM_QSTR(MP_QSTR_A5), MP_ROM_PTR(&pin_GPIO49)},
    {MP_ROM_QSTR(MP_QSTR_D19), MP_ROM_PTR(&pin_GPIO49)},

    {MP_ROM_QSTR(MP_QSTR_IO2), MP_ROM_PTR(&pin_GPIO2)},
    {MP_ROM_QSTR(MP_QSTR_SCK), MP_ROM_PTR(&pin_GPIO2)},
    {MP_ROM_QSTR(MP_QSTR_D25), MP_ROM_PTR(&pin_GPIO2)},

    {MP_ROM_QSTR(MP_QSTR_IO4), MP_ROM_PTR(&pin_GPIO4)},
    {MP_ROM_QSTR(MP_QSTR_MOSI), MP_ROM_PTR(&pin_GPIO4)},
    {MP_ROM_QSTR(MP_QSTR_D24), MP_ROM_PTR(&pin_GPIO4)},

    {MP_ROM_QSTR(MP_QSTR_IO5), MP_ROM_PTR(&pin_GPIO5)},
    {MP_ROM_QSTR(MP_QSTR_MISO), MP_ROM_PTR(&pin_GPIO5)},
    {MP_ROM_QSTR(MP_QSTR_D23), MP_ROM_PTR(&pin_GPIO5)},

    {MP_ROM_QSTR(MP_QSTR_IO59), MP_ROM_PTR(&pin_GPIO59)},
    {MP_ROM_QSTR(MP_QSTR_D0), MP_ROM_PTR(&pin_GPIO59)},
    {MP_ROM_QSTR(MP_QSTR_RX), MP_ROM_PTR(&pin_GPIO59)},

    {MP_ROM_QSTR(MP_QSTR_IO58), MP_ROM_PTR(&pin_GPIO58)},
    {MP_ROM_QSTR(MP_QSTR_D1), MP_ROM_PTR(&pin_GPIO58)},
    {MP_ROM_QSTR(MP_QSTR_TX), MP_ROM_PTR(&pin_GPIO58)},

    {MP_ROM_QSTR(MP_QSTR_SDA), MP_ROM_PTR(&pin_GPIO7)},
    {MP_ROM_QSTR(MP_QSTR_IO7), MP_ROM_PTR(&pin_GPIO7)},
    {MP_ROM_QSTR(MP_QSTR_D21), MP_ROM_PTR(&pin_GPIO7)},

    {MP_ROM_QSTR(MP_QSTR_SCL), MP_ROM_PTR(&pin_GPIO6)},
    {MP_ROM_QSTR(MP_QSTR_IO6), MP_ROM_PTR(&pin_GPIO6)},
    {MP_ROM_QSTR(MP_QSTR_D22), MP_ROM_PTR(&pin_GPIO6)},

    {MP_ROM_QSTR(MP_QSTR_IO19), MP_ROM_PTR(&pin_GPIO19)},
    {MP_ROM_QSTR(MP_QSTR_D5), MP_ROM_PTR(&pin_GPIO19)},

    {MP_ROM_QSTR(MP_QSTR_IO20), MP_ROM_PTR(&pin_GPIO20)},
    {MP_ROM_QSTR(MP_QSTR_D6), MP_ROM_PTR(&pin_GPIO20)},

    {MP_ROM_QSTR(MP_QSTR_IO21), MP_ROM_PTR(&pin_GPIO21)},
    {MP_ROM_QSTR(MP_QSTR_D9), MP_ROM_PTR(&pin_GPIO21)},

    {MP_ROM_QSTR(MP_QSTR_IO22), MP_ROM_PTR(&pin_GPIO22)},
    {MP_ROM_QSTR(MP_QSTR_D10), MP_ROM_PTR(&pin_GPIO22)},

    {MP_ROM_QSTR(MP_QSTR_IO23), MP_ROM_PTR(&pin_GPIO23)},
    {MP_ROM_QSTR(MP_QSTR_D11), MP_ROM_PTR(&pin_GPIO23)},

    {MP_ROM_QSTR(MP_QSTR_IO24), MP_ROM_PTR(&pin_GPIO24)},
    {MP_ROM_QSTR(MP_QSTR_D12), MP_ROM_PTR(&pin_GPIO24)},

    {MP_ROM_QSTR(MP_QSTR_IO25), MP_ROM_PTR(&pin_GPIO25)},
    {MP_ROM_QSTR(MP_QSTR_D13), MP_ROM_PTR(&pin_GPIO25)},

    // Boot button
    {MP_ROM_QSTR(MP_QSTR_IO61), MP_ROM_PTR(&pin_GPIO61)},
    {MP_ROM_QSTR(MP_QSTR_BOOT), MP_ROM_PTR(&pin_GPIO61)},

    // Blue LED
    {MP_ROM_QSTR(MP_QSTR_IO13), MP_ROM_PTR(&pin_GPIO13)},
    {MP_ROM_QSTR(MP_QSTR_LED), MP_ROM_PTR(&pin_GPIO13)},

    // STEMMA QT Vertical Connector I2C IO
    {MP_ROM_QSTR(MP_QSTR_IO15), MP_ROM_PTR(&pin_GPIO15)},
    {MP_ROM_QSTR(MP_QSTR_SCL2), MP_ROM_PTR(&pin_GPIO15)},
    {MP_ROM_QSTR(MP_QSTR_IO16), MP_ROM_PTR(&pin_GPIO16)},
    {MP_ROM_QSTR(MP_QSTR_SDA2), MP_ROM_PTR(&pin_GPIO16)},

    // MAX17048 fuel gauge interrupt
    {MP_ROM_QSTR(MP_QSTR_FG_INT), MP_ROM_PTR(&pin_GPIO1)},

    // 5V present sense pin
    {MP_ROM_QSTR(MP_QSTR_VBUS), MP_ROM_PTR(&pin_GPIO0)},
    {MP_ROM_QSTR(MP_QSTR_VBUS_SENSE), MP_ROM_PTR(&pin_GPIO0)},

    // Neopixel pins
    {MP_ROM_QSTR(MP_QSTR_NEOPIXEL_POWER), MP_ROM_PTR(&pin_GPIO44)},
    {MP_ROM_QSTR(MP_QSTR_NEOPIXEL), MP_ROM_PTR(&pin_GPIO45)},

    // Ambient Light Sensor
    {MP_ROM_QSTR(MP_QSTR_IO43), MP_ROM_PTR(&pin_GPIO43)},
    {MP_ROM_QSTR(MP_QSTR_AMB), MP_ROM_PTR(&pin_GPIO43)},

    // Second LDO Enable control
    {MP_ROM_QSTR(MP_QSTR_LDO2), MP_ROM_PTR(&pin_GPIO44)},
    {MP_ROM_QSTR(MP_QSTR_IO44), MP_ROM_PTR(&pin_GPIO44)},

    // RF antenna switch
    {MP_ROM_QSTR(MP_QSTR_ANT_SWITCH), MP_ROM_PTR(&pin_GPIO50)},

    // USB peripheral switch button
    {MP_ROM_QSTR(MP_QSTR_USB_SW), MP_ROM_PTR(&pin_GPIO40)},

    // I2C
    {MP_ROM_QSTR(MP_QSTR_I2C), MP_ROM_PTR(&board_i2c_obj)},
    {MP_ROM_QSTR(MP_QSTR_STEMMA_I2C), MP_ROM_PTR(&board_i2c_obj)},
    {MP_ROM_QSTR(MP_QSTR_I2C2), MP_ROM_PTR(&board_stemma_i2c_obj)},
    {MP_ROM_QSTR(MP_QSTR_STEMMA_I2C2), MP_ROM_PTR(&board_stemma_i2c_obj)},

    // SPI
    {MP_ROM_QSTR(MP_QSTR_SPI), MP_ROM_PTR(&board_spi_obj)},

    // UART
    {MP_ROM_QSTR(MP_QSTR_UART), MP_ROM_PTR(&board_uart_obj)},
};
MP_DEFINE_CONST_DICT(board_module_globals, board_module_globals_table);
