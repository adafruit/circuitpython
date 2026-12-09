// This file is part of the CircuitPython project: https://circuitpython.org
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Vladimir Smitka
//
// SPDX-License-Identifier: MIT

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Command-line options, parsed in desktop_main.c.
typedef struct {
    const char *drive_path;     // CIRCUITPY: a directory or a FAT image, absolute
    const char *start_dir;      // the working directory at start; VfsPosix changes it
    size_t drive_size;          // bytes, used only when the image is created
    const char *nvm_path;       // --nvm: microcontroller.nvm's file, absolute; default the drive's path + .nvm
    size_t ram_size;            // bytes of RAM for the port heap
    size_t heap_limit;          // --profile: what the VM's heap may grow to, 0 = no limit
    const char *profile;        // --profile: its name
    size_t sockets;             // --sockets, --profile: how many the program may open, 0 = no limit
    int debug_port;             // --debug: the debug adapter's TCP port, 0 = none
    const char *exe_dir;        // the program's own directory, where debugadapter.py lives
    const char *board_name;     // --board: "virtual" (default), "ft232h", "mcp2221", "mcp2222" or "gpiochip"
    const char *trace_bus;      // --trace: the file the trace is written to, or NULL
    const char *uart_path;      // --uart: the host serial port behind board.TX and board.RX, or NULL
    const char *ble;            // --ble: a serial port with a Bluetooth controller, "off", or NULL (virtual)
    const char *ble_log;        // --ble-log: the btsnoop file of the HCI, or NULL
    const char *ble_bonds_path; // --ble-bonds: the bond store's file, absolute; default the drive's path + .bonds
    const char *ble_workflow;   // --ble-workflow: "on", "discover", "off", or NULL (the board file's, else off)
    const char *mdns;           // --mdns: "on", "off", or NULL (the board file's, else on)
    const char *code;           // --code: the file on the drive run in place of code.py, or NULL
    const char *gpiochip;       // --gpiochip: the GPIO chip of --board gpiochip
    int i2c_bus;                // --i2c-bus: its /dev/i2c-N
    const char *spidev;         // --spidev: its spidev device
    const char *board_files[8]; // --board-file, read in order: pin names, NeoPixel layouts, parts
    int board_file_count;
    const char *neopixel[8];    // --neopixel NAME=LAYOUT, as given
    int neopixel_count;
    int api_port;               // --api: the control API's port, 0 = any free one, -1 = off
    const char *api_host;       // --api-host: the address it listens on, NULL = 127.0.0.1
    const char *web_host;       // --web-host: the web workflow's address, NULL = 127.0.0.1
    bool host_files;            // --host-files: Python reaches files outside the drive
    const char *lib_path;       // --lib: libraries imported after /lib, read-only; absolute, or NULL
    bool fast_time;             // --fast-time: sleeps return at once and move the program's clock on
    bool audio_capture;         // --audio-capture: record what the audio outputs play from the start
    const char *record;         // --record: the video file, or NULL
    const char *record_display; // --record-display: the display recorded, NULL = DISPLAY
    int record_fps;             // --record-fps, 0 = 30
    int record_scale;           // --record-scale, 0 = whole pixels to about 480 high
    const char *ffmpeg;         // --ffmpeg: the ffmpeg program, NULL = CIRCUITPY_FFMPEG, else PATH's
    const char *python;         // --python: for I2C models, NULL = CIRCUITPY_PYTHON, else PATH's
    char **argv;                // reset re-executes the process with these
} desktop_options_t;

extern desktop_options_t desktop_options;

// The board chosen at run time (desktop_board.c): its board module table and its pin backend.
bool desktop_board_select(const char *name);
// sys.platform as a real board names it (a board file's [board] platform).
bool desktop_set_platform(const char *name);
// os.uname().machine as a real board names it (a board file's [board] machine).
bool desktop_set_machine(const char *name);
// The display's size as the real board has it (a board file's [board] display, "240x240");
// settings.toml's CIRCUITPY_DISPLAY_WIDTH and _HEIGHT still win.
bool desktop_set_display(const char *size);
extern int desktop_display_width;
extern int desktop_display_height;
extern bool desktop_display_sized;     // a board file gave the size
// A board file's [board] display = "epaper ...": board.DISPLAY is an EPaperDisplay on a fourwire
// bus of the virtual board (boards/desktop/board.c), as the real board's board.c makes it, and
// not the window.
typedef struct {
    bool on;
    uint8_t sck, mosi, cs, dc, reset, busy;
    bool grayscale;
    uint16_t rotation;
    float seconds_per_frame;
} desktop_board_epaper_t;
extern desktop_board_epaper_t desktop_board_epaper;
const char *desktop_board_names(void);
// --board-file and --neopixel on the chosen board (board_file.c); false: the cause is printed.
bool board_file_apply(void);
// --list-boards: every board and whether its adapter is plugged in, one per line, tab-separated.
void desktop_board_list(void);
// --list-usb VID:PID:INTERFACE: one "path serial" line per serial port found; the exit status.
int desktop_list_usb(const char *spec);
// The serial port busio.UART opens: --uart, else on --board mcp2221 or mcp2222 the chip's own;
// NULL = none.
const char *desktop_uart_path(void);

// The VM's part of the main thread's stack, set up in desktop_main.c.
extern uint8_t *desktop_stack_bottom;
extern uint8_t *desktop_stack_top;

// The process generations since the fresh start ride along a reset in this variable.
#define DESKTOP_RESTARTS_ENV "CIRCUITPY_DESKTOP_RESTARTS"

// The process was restarted by reset_cpu() rather than started fresh.
extern bool desktop_was_reset;

// Whether the caller runs on the VM thread (the main thread), where the pins' USB device may be used.
bool desktop_on_vm_thread(void);

// The file a picture named by Python or a panel line goes to: a relative path in the start
// directory, without "..", ending in one of exts (".png", ...). NULL when it is fine, else why not.
// --host-files takes any path, as before 1.0.
const char *desktop_picture_path(const char *given, const char *const *exts, char *out, size_t cap);

// Interrupts (interrupts.c): the timer thread, its lock, and waking the VM out of idle.
bool desktop_interrupts_init(void);
void desktop_irq_disable(void);
void desktop_irq_enable(void);
void desktop_wake_vm(void);

// Run the workflow's background poll after ms, from a timer interrupt.
void desktop_request_workflow_poll(uint32_t ms);

// Block until something wakes the VM (desktop_wake_vm) or timeout_ms passes (-1 = no timeout).
void desktop_wait_for_interrupt(int timeout_ms);

// Fast time: the sleep skipped so far, which the program's clock is ahead of the host's by;
// skipping, on the VM thread, runs the background tasks once.
uint64_t desktop_skipped_ns(void);
void desktop_skip_ns(uint64_t ns);
// The program's clock: the host's monotonic clock plus the skipped sleep, in ns.
uint64_t desktop_program_ns(void);
// The VM's background tasks run again at this program time (desktop_program_ns), however long the
// program itself waits; in fast time the clock's jumps stop there.
void desktop_wake_at(uint64_t program_ns);
// The host's monotonic clock in ms, for what paces itself to a person watching.
uint64_t desktop_host_ms(void);
void desktop_host_sleep_ms(unsigned ms);
// The program's wall time in seconds: the host's plus the skipped sleep.
int64_t desktop_program_time(void);

// The gamepad's buttons (host/gamepad.c); a board file puts each on a pin or behind a shift register.
enum {
    DESKTOP_BUTTON_UP, DESKTOP_BUTTON_DOWN, DESKTOP_BUTTON_LEFT, DESKTOP_BUTTON_RIGHT,
    DESKTOP_BUTTON_A, DESKTOP_BUTTON_B, DESKTOP_BUTTON_X, DESKTOP_BUTTON_Y,
    DESKTOP_BUTTON_START, DESKTOP_BUTTON_SELECT, DESKTOP_BUTTON_L, DESKTOP_BUTTON_R, DESKTOP_BUTTON_MENU,
    DESKTOP_BUTTON_COUNT
};

// Watch the CIRCUITPY directory and auto-reload when the host changes a file in it; once.
void desktop_watch_start(const char *root);
// For each system's watcher (platform/*/watch.c): a host change seen, its thread started.
void desktop_watch_changed(void);
void desktop_watch_thread(void *(*main)(void *), void *arg);

// Bytes of the port heap in use: what is allocated outside the VM's heap (supervisor/port.c).
size_t desktop_port_ram_used(void);

void desktop_serial_restore(void);
__attribute__((noreturn)) void desktop_power_off(int status);
