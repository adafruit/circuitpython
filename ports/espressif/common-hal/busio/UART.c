// This file is part of the CircuitPython project: https://circuitpython.org
//
// SPDX-FileCopyrightText: Copyright (c) 2020 Scott Shawcroft for Adafruit Industries LLC
//
// SPDX-License-Identifier: MIT

#include "shared-bindings/microcontroller/__init__.h"
#include "shared-bindings/microcontroller/Pin.h"
#include "shared-bindings/busio/UART.h"
#include "bindings/espidf/__init__.h"

#include "driver/uart.h"

#if CIRCUITPY_BUSIO_UART_BREAK_FRAMES
#include <string.h>
#include "esp_attr.h"
#include "esp_heap_caps.h"
#include "esp_intr_alloc.h"
#include "hal/uart_ll.h"
#include "hal/uart_periph.h"
#endif

#include "mpconfigport.h"
#include "shared/readline/readline.h"
#include "shared/runtime/interrupt_char.h"
#include "py/gc.h"
#include "py/mperrno.h"
#include "py/runtime.h"
#include "py/stream.h"
#include "supervisor/light_sleep.h"
#include "supervisor/port.h"
#include "supervisor/shared/tick.h"

static void uart_event_task(void *param) {
    busio_uart_obj_t *self = param;
    uart_event_t event;
    while (true) {
        if (xQueueReceive(self->event_queue, &event, portMAX_DELAY)) {
            switch (event.type) {
                case UART_BREAK:
                case UART_PATTERN_DET:
                    // When the console uart receives CTRL+C or BREAK, wake the main task and schedule a keyboard interrupt
                    if (self->is_console) {
                        port_wake_main_task();
                        if (mp_interrupt_char == CHAR_CTRL_C) {
                            uart_flush(self->uart_num);
                            mp_sched_keyboard_interrupt();
                        }
                    }
                    break;
                case UART_DATA:
                    // When the console uart receives any key, wake the main task
                    if (self->is_console) {
                        port_wake_main_task();
                    }
                    break;
                default:
                    break;
            }
        }
    }
}

#if CIRCUITPY_BUSIO_UART_BREAK_FRAMES
// Frame reception: a second handler on the UART interrupt, which runs before the
// one of the IDF driver. It takes all received bytes out of the FIFO and ends a
// frame at every break, so the driver never sees them. The IDF event queue can't
// be used for this, because it does not say where in the data the break was.

#define FRAME_INTERRUPTS (UART_INTR_RXFIFO_FULL | UART_INTR_RXFIFO_TOUT | \
    UART_INTR_BRK_DET | UART_INTR_RXFIFO_OVF)

struct busio_uart_frames {
    portMUX_TYPE lock;
    uart_dev_t *hw;
    intr_handle_t intr_handle;
    uint8_t *filling;
    uint8_t *complete;
    uint32_t capacity;
    uint32_t filling_len;
    uint32_t complete_len;
    bool complete_unread;
    // False until the first break: what came before is only part of a frame.
    bool synced;
    // Bytes were lost, so don't deliver the current frame.
    bool discard;
    // The current frame did not fit into the buffer.
    bool truncated;
};

static void uart_frame_isr(void *arg) {
    busio_uart_frames_t *frames = arg;
    uart_dev_t *hw = frames->hw;
    uint32_t status = uart_ll_get_intsts_mask(hw) & FRAME_INTERRUPTS;
    if (status == 0) {
        return;
    }

    portENTER_CRITICAL_ISR(&frames->lock);
    uint32_t available;
    while ((available = uart_ll_get_rxfifo_len(hw)) > 0) {
        uint8_t chunk[32];
        uint32_t count = MIN(available, sizeof(chunk));
        uart_ll_read_rxfifo(hw, chunk, count);
        uint32_t room = frames->capacity - frames->filling_len;
        if (count > room) {
            frames->truncated = true;
        }
        memcpy(frames->filling + frames->filling_len, chunk, MIN(count, room));
        frames->filling_len += MIN(count, room);
    }

    if (status & UART_INTR_RXFIFO_OVF) {
        uart_ll_rxfifo_rst(hw);
        frames->discard = true;
    }

    if (status & UART_INTR_BRK_DET) {
        if (frames->synced && !frames->discard) {
            uint8_t *swap = frames->complete;
            frames->complete = frames->filling;
            frames->filling = swap;
            uint32_t length = frames->filling_len;
            // The break itself is received as a 0x00 byte, which is not part of
            // the frame. A truncated frame has already lost it.
            if (!frames->truncated && length > 0 && frames->complete[length - 1] == 0) {
                length--;
            }
            // The buffer has one byte more than asked for, to hold the break.
            frames->complete_len = MIN(length, frames->capacity - 1);
            frames->complete_unread = true;
        }
        frames->synced = true;
        frames->discard = false;
        frames->truncated = false;
        frames->filling_len = 0;
    }

    uart_ll_clr_intsts_mask(hw, status);
    portEXIT_CRITICAL_ISR(&frames->lock);
}

static void frames_free(busio_uart_frames_t *frames) {
    heap_caps_free(frames->filling);
    heap_caps_free(frames->complete);
    heap_caps_free(frames);
}

static void frames_start(busio_uart_obj_t *self) {
    // The interrupt handler can't use PSRAM safely, so allocate internal RAM.
    const uint32_t caps = MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT;
    busio_uart_frames_t *frames = heap_caps_calloc(1, sizeof(*frames), caps);
    if (frames != NULL) {
        frames->capacity = self->receiver_buffer_size + 1;
        frames->filling = heap_caps_malloc(frames->capacity, caps);
        frames->complete = heap_caps_malloc(frames->capacity, caps);
    }
    if (frames == NULL || frames->filling == NULL || frames->complete == NULL) {
        if (frames != NULL) {
            frames_free(frames);
        }
        mp_raise_espidf_MemoryError();
    }
    portMUX_INITIALIZE(&frames->lock);
    frames->hw = UART_LL_GET_HW(self->uart_num);

    // Same source and same core as the driver, so this shares its interrupt and
    // is called first.
    esp_err_t result = esp_intr_alloc_intrstatus(uart_periph_signal[self->uart_num].irq,
        ESP_INTR_FLAG_SHARED, (uint32_t)uart_ll_get_intr_status_reg(frames->hw),
        FRAME_INTERRUPTS, uart_frame_isr, frames, &frames->intr_handle);
    if (result != ESP_OK) {
        frames_free(frames);
        CHECK_ESP_RESULT(result);
    }
    self->frames = frames;
    uart_enable_intr_mask(self->uart_num, FRAME_INTERRUPTS);
}

static void frames_reset(busio_uart_frames_t *frames) {
    portENTER_CRITICAL(&frames->lock);
    frames->filling_len = 0;
    frames->complete_unread = false;
    frames->synced = false;
    frames->discard = false;
    frames->truncated = false;
    portEXIT_CRITICAL(&frames->lock);
}

mp_int_t common_hal_busio_uart_read_break_frame(busio_uart_obj_t *self, uint8_t *data, size_t len) {
    if (self->rx_pin == NULL) {
        mp_raise_ValueError_varg(MP_ERROR_TEXT("No %q pin"), MP_QSTR_rx);
    }
    if (self->is_console) {
        mp_raise_NotImplementedError(NULL);
    }
    if (self->frames == NULL) {
        frames_start(self);
    }
    busio_uart_frames_t *frames = self->frames;
    mp_int_t result = -1;
    portENTER_CRITICAL(&frames->lock);
    if (frames->complete_unread) {
        result = MIN(len, frames->complete_len);
        memcpy(data, frames->complete, result);
        frames->complete_unread = false;
    }
    portEXIT_CRITICAL(&frames->lock);
    return result;
}
#endif // CIRCUITPY_BUSIO_UART_BREAK_FRAMES

void common_hal_busio_uart_construct(busio_uart_obj_t *self,
    const mcu_pin_obj_t *tx, const mcu_pin_obj_t *rx,
    const mcu_pin_obj_t *rts, const mcu_pin_obj_t *cts,
    const mcu_pin_obj_t *rs485_dir, bool rs485_invert,
    uint32_t baudrate, uint8_t bits, busio_uart_parity_t parity, uint8_t stop,
    mp_float_t timeout, uint16_t receiver_buffer_size, byte *receiver_buffer,
    bool sigint_enabled) {

    mp_arg_validate_int_max(bits, 8, MP_QSTR_bytes);

    bool have_tx = tx != NULL;
    bool have_rx = rx != NULL;
    bool have_rts = rts != NULL;
    bool have_cts = cts != NULL;

    uart_config_t uart_config = {0};
    bool have_rs485_dir = rs485_dir != NULL;

    // shared-bindings checks that TX and RX are not both None, so we don't need to check here.

    // Filter for sane settings for RS485
    if (have_rs485_dir) {
        if (have_rts || have_cts) {
            mp_raise_ValueError(MP_ERROR_TEXT("Cannot specify RTS or CTS in RS485 mode"));
        }
    } else if (rs485_invert) {
        mp_raise_ValueError(MP_ERROR_TEXT("RS485 inversion specified when not in RS485 mode"));
    }

    self->timeout_ms = timeout * 1000;

    self->uart_num = UART_NUM_MAX;

    // ESP32-C6 and ESP32-P4 both have a single LP (low power) UART, which is
    // limited in what it can do and which pins it can use. Ignore it for now.
    // Its UART number is higher than the numbers for the regular ("HP", high-power) UARTs.

    // SOC_UART_LP_NUM is not defined for chips without an LP UART.
    #if defined(SOC_UART_LP_NUM) && (SOC_UART_LP_NUM >= 1)
    #define UART_LIMIT LP_UART_NUM_0
    #else
    #define UART_LIMIT UART_NUM_MAX
    #endif

    for (uart_port_t num = 0; num < UART_LIMIT; num++) {
        // The IDF log console usually runs on the ROM's UART code, so no driver is installed on
        // it and uart_is_driver_installed() can't see it. Skip it explicitly: uart_set_pin()
        // below would move the console onto our pins, and its log output would then share our
        // wire, which corrupts both the logs and the data. CircuitPython builds that own the
        // console UART (CIRCUITPY_CONSOLE_UART) allocate it through this function, so only
        // reserve the IDF console's UART when it isn't ours.
        #if !CIRCUITPY_CONSOLE_UART && defined(CONFIG_ESP_CONSOLE_UART) && CONFIG_ESP_CONSOLE_UART
        if (num == (uart_port_t)CONFIG_ESP_CONSOLE_UART_NUM) {
            continue;
        }
        #endif
        if (!uart_is_driver_installed(num)) {
            self->uart_num = num;
            break;
        }
    }
    if (self->uart_num == UART_NUM_MAX) {
        mp_raise_ValueError(MP_ERROR_TEXT("All UART peripherals are in use"));
    }

    uart_mode_t mode = UART_MODE_UART;
    uart_config.flow_ctrl = UART_HW_FLOWCTRL_DISABLE;
    if (have_rs485_dir) {
        mode = UART_MODE_RS485_HALF_DUPLEX;
        if (!rs485_invert) {
            // This one is not in the set
            uart_set_line_inverse(self->uart_num, UART_SIGNAL_DTR_INV);
        }
    } else if (have_rts && have_cts) {
        uart_config.flow_ctrl = UART_HW_FLOWCTRL_CTS_RTS;
    } else if (have_rts) {
        uart_config.flow_ctrl = UART_HW_FLOWCTRL_RTS;
    } else if (have_cts) {
        uart_config.flow_ctrl = UART_HW_FLOWCTRL_CTS;
    }

    if (receiver_buffer_size <= UART_HW_FIFO_LEN(self->uart_num)) {
        receiver_buffer_size = UART_HW_FIFO_LEN(self->uart_num) + 8;
    }

    uart_config.rx_flow_ctrl_thresh = UART_HW_FIFO_LEN(self->uart_num) - 8;
    int intr_flags = 0;
    #if CIRCUITPY_BUSIO_UART_BREAK_FRAMES
    // Lets read_break_frame() add its handler later.
    intr_flags = ESP_INTR_FLAG_SHARED;
    self->receiver_buffer_size = receiver_buffer_size;
    self->frames = NULL;
    #endif

    // Install the driver before we change the settings.
    if (uart_driver_install(self->uart_num, receiver_buffer_size, 0, 20, &self->event_queue, intr_flags) != ESP_OK) {
        mp_raise_RuntimeError(MP_ERROR_TEXT("UART init"));
    }
    if (uart_set_mode(self->uart_num, mode) != ESP_OK) {
        uart_driver_delete(self->uart_num);
        mp_raise_RuntimeError(MP_ERROR_TEXT("UART init"));
    }
    // IDF interrupts at 120 of the 128 FIFO bytes, which leaves 8 byte times (40 us at 2 Mbaud)
    // before bytes are dropped. Half the FIFO gives 320 us at 2 Mbaud.
    uart_set_rx_full_threshold(self->uart_num, UART_HW_FIFO_LEN(self->uart_num) / 2);

    // On the console uart, enable pattern detection to look for CTRL+C
    #if CIRCUITPY_CONSOLE_UART
    if (rx == CIRCUITPY_CONSOLE_UART_RX) {
        self->is_console = true;
        uart_enable_pattern_det_baud_intr(self->uart_num, CHAR_CTRL_C, 1, 1, 0, 0);
    }
    #endif

    // Start a task to listen for uart events
    if (xTaskCreatePinnedToCore(
        uart_event_task,
        "uart_event_task",
        configMINIMAL_STACK_SIZE + 512,
        self,
        CONFIG_PTHREAD_TASK_PRIO_DEFAULT,
        &self->event_task,
        xPortGetCoreID()) != pdPASS) {
        uart_driver_delete(self->uart_num);
        mp_raise_espidf_MemoryError();
    }
    // uart_set_hw_flow_ctrl(self->uart_num, uart_config.flow_control, uart_config.rx_flow_ctrl_thresh);

    // Set baud rate
    // common_hal_busio_uart_set_baudrate(self, baudrate);
    uart_config.baud_rate = baudrate;

    uart_config.data_bits = UART_DATA_8_BITS;
    switch (bits) {
        // Shared bindings prevents data < 7 bits.
        // case 5:
        //     uart_config.data_bits = UART_DATA_5_BITS;
        //     break;
        // case 6:
        //     uart_config.data_bits = UART_DATA_6_BITS;
        //     break;
        case 7:
            uart_config.data_bits = UART_DATA_7_BITS;
            break;
        case 8:
            uart_config.data_bits = UART_DATA_8_BITS;
            break;
        default:
            // Won't hit this because shared-bindings limits to 7-9 bits. We error on 9 above.
            break;
    }
    // uart_set_word_length(self->uart_num, uart_config.data_bits);

    uart_config.parity = UART_PARITY_DISABLE;
    switch (parity) {
        case BUSIO_UART_PARITY_NONE:
            uart_config.parity = UART_PARITY_DISABLE;
            break;
        case BUSIO_UART_PARITY_EVEN:
            uart_config.parity = UART_PARITY_EVEN;
            break;
        case BUSIO_UART_PARITY_ODD:
            uart_config.parity = UART_PARITY_ODD;
            break;
        default:
            // Won't reach here because the input is an enum that is completely handled.
            break;
    }
    // uart_set_parity(self->uart_num, uart_config.parity);

    // Stop is 1 or 2 always.
    uart_config.stop_bits = UART_STOP_BITS_1;
    if (stop == 2) {
        uart_config.stop_bits = UART_STOP_BITS_2;
    }
    // uart_set_stop_bits(self->uart_num, stop_bits);
    uart_config.source_clk = UART_SCLK_DEFAULT;

    // config all in one?
    if (uart_param_config(self->uart_num, &uart_config) != ESP_OK) {
        vTaskDelete(self->event_task);
        uart_driver_delete(self->uart_num);
        mp_raise_RuntimeError(MP_ERROR_TEXT("UART init"));
    }

    self->tx_pin = NULL;
    self->rx_pin = NULL;
    self->rts_pin = NULL;
    self->cts_pin = NULL;
    int tx_num = -1;
    int rx_num = -1;
    int rts_num = -1;
    int cts_num = -1;

    if (have_tx) {
        claim_pin(tx);
        self->tx_pin = tx;
        tx_num = tx->number;
    }

    if (have_rx) {
        claim_pin(rx);
        self->rx_pin = rx;
        rx_num = rx->number;
        // Incoming data is lost in light sleep. The console may lose some, so that it
        // doesn't always keep us awake.
        if (!self->is_console) {
            light_sleep_block();
        }
    }

    if (have_rts) {
        claim_pin(rts);
        self->rts_pin = rts;
        rts_num = rts->number;
    }

    if (have_cts) {
        claim_pin(cts);
        self->cts_pin = cts;
        cts_num = cts->number;
    }

    if (have_rs485_dir) {
        claim_pin(rs485_dir);
        // RTS is used for RS485 direction.
        self->rts_pin = rs485_dir;
        rts_num = rs485_dir->number;
    }

    if (uart_set_pin(self->uart_num, tx_num, rx_num, rts_num, cts_num) != ESP_OK) {
        // Uninstall driver and clean up.
        common_hal_busio_uart_deinit(self);
        raise_ValueError_invalid_pins();
    }

    if (have_rx) {
        // On ESP32-C3 and ESP32-S3 (at least),  a junk byte with zero or more consecutive 1's can be
        // generated, even if the pin is pulled high (normal UART resting state) to begin with.
        // Wait one byte time, but at least 1 msec, and clear the input buffer to discard it.
        mp_hal_delay_ms(1 + (1000 * (bits + stop)) / baudrate);
        common_hal_busio_uart_clear_rx_buffer(self);
    }
}

bool common_hal_busio_uart_deinited(busio_uart_obj_t *self) {
    return self->rx_pin == NULL && self->tx_pin == NULL;
}

void common_hal_busio_uart_deinit(busio_uart_obj_t *self) {
    if (common_hal_busio_uart_deinited(self)) {
        return;
    }
    vTaskDelete(self->event_task);
    #if CIRCUITPY_BUSIO_UART_BREAK_FRAMES
    if (self->frames != NULL) {
        esp_intr_free(self->frames->intr_handle);
        frames_free(self->frames);
        self->frames = NULL;
    }
    #endif
    uart_driver_delete(self->uart_num);
    if (self->rx_pin != NULL && !self->is_console) {
        light_sleep_unblock();
    }

    common_hal_reset_pin(self->rx_pin);
    common_hal_reset_pin(self->tx_pin);
    common_hal_reset_pin(self->rts_pin);
    common_hal_reset_pin(self->cts_pin);
    self->rx_pin = NULL;
    self->tx_pin = NULL;
    self->cts_pin = NULL;
    self->rts_pin = NULL;
}

// Read characters.
size_t common_hal_busio_uart_read(busio_uart_obj_t *self, uint8_t *data, size_t len, int *errcode) {
    if (self->rx_pin == NULL) {
        mp_raise_ValueError_varg(MP_ERROR_TEXT("No %q pin"), MP_QSTR_rx);
    }
    if (len == 0) {
        // Nothing to read.
        return 0;
    }

    size_t total_read = 0;
    uint64_t start_ticks = supervisor_ticks_ms64();

    // Busy-wait until timeout or until we've read enough chars.
    while (supervisor_ticks_ms64() - start_ticks <= self->timeout_ms) {
        // Read as many chars as we can right now, up to len.
        size_t num_read = uart_read_bytes(self->uart_num, data, len, 0);
        if (num_read < 0) {
            break;
        }

        // Advance pointer in data buffer, and decrease how many chars left to read.
        data += num_read;
        len -= num_read;
        total_read += num_read;
        if (len == 0) {
            // Don't need to read any more: data buf is full.
            break;
        }
        if (num_read > 0) {
            // Reset the timeout on every character read.
            start_ticks = supervisor_ticks_ms64();
        }
        RUN_BACKGROUND_TASKS;
        // Allow user to break out of a timeout with a KeyboardInterrupt.
        if (mp_hal_is_interrupted()) {
            break;
        }
        // If we are zero timeout, make sure we don't loop again (in the event
        // we read in under 1ms)
        if (self->timeout_ms == 0) {
            break;
        }
    }

    if (total_read == 0) {
        *errcode = EAGAIN;
        return MP_STREAM_ERROR;
    }

    return total_read;
}

// Write characters.
size_t common_hal_busio_uart_write(busio_uart_obj_t *self, const uint8_t *data, size_t len, int *errcode) {
    if (self->tx_pin == NULL) {
        mp_raise_ValueError_varg(MP_ERROR_TEXT("No %q pin"), MP_QSTR_tx);
    }

    size_t left_to_write = len;
    while (left_to_write > 0) {
        int count = uart_tx_chars(self->uart_num, (const char *)data, left_to_write);
        if (count < 0) {
            *errcode = MP_EAGAIN;
            return MP_STREAM_ERROR;
        }
        left_to_write -= count;
        data += count;
        RUN_BACKGROUND_TASKS;
        // Allow user to break out of a write blocked by flow control.
        if (mp_hal_is_interrupted()) {
            break;
        }
    }
    while (uart_wait_tx_done(self->uart_num, 0) == ESP_ERR_TIMEOUT && !mp_hal_is_interrupted()) {
        RUN_BACKGROUND_TASKS;
    }

    return len - left_to_write;
}

uint32_t common_hal_busio_uart_get_baudrate(busio_uart_obj_t *self) {
    uint32_t baudrate;
    uart_get_baudrate(self->uart_num, &baudrate);
    return baudrate;
}

void common_hal_busio_uart_set_baudrate(busio_uart_obj_t *self, uint32_t baudrate) {
    if (baudrate > UART_BITRATE_MAX ||
        uart_set_baudrate(self->uart_num, baudrate) != ESP_OK) {
        mp_arg_error_invalid(MP_QSTR_baudrate);
    }
}

mp_float_t common_hal_busio_uart_get_timeout(busio_uart_obj_t *self) {
    return (mp_float_t)(self->timeout_ms / 1000.0f);
}

void common_hal_busio_uart_set_timeout(busio_uart_obj_t *self, mp_float_t timeout) {
    self->timeout_ms = timeout * 1000;
}

uint32_t common_hal_busio_uart_rx_characters_available(busio_uart_obj_t *self) {
    size_t count;
    uart_get_buffered_data_len(self->uart_num, &count);
    return count;
}

void common_hal_busio_uart_clear_rx_buffer(busio_uart_obj_t *self) {
    uart_flush(self->uart_num);
    #if CIRCUITPY_BUSIO_UART_BREAK_FRAMES
    if (self->frames != NULL) {
        frames_reset(self->frames);
    }
    #endif
}

// True if there are no characters still to be written.
bool common_hal_busio_uart_ready_to_tx(busio_uart_obj_t *self) {
    if (self->tx_pin == NULL) {
        return false;
    }
    return uart_wait_tx_done(self->uart_num, 0) != ESP_ERR_TIMEOUT;
}
