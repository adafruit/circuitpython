# This file is part of the CircuitPython project: https://circuitpython.org
#
# SPDX-FileCopyrightText: Copyright (c) 2026 Vladimir Smitka
#
# SPDX-License-Identifier: MIT

# CircuitPython as a program on a computer: the supervisor, the VM and the CIRCUITPY drive (a
# directory or a FAT image file) run in one process, with stdin/stdout as the serial console.

BOARD ?= desktop
CROSS_COMPILE ?=

# MEASURE=1 builds the program that measures RAM use as a board has it (32-bit, see measure.h);
# MEASURE=samd21 has that chip's settings.
MEASURE ?= 0

# LVGL=1: displayio on CircuitPython's LVGL core (CIRCUITPY_DISPLAYIO_LVGL), experimental.
LVGL ?= 0
ifeq ($(LVGL),1)
ifeq (,$(wildcard ../../lib/lvgl/lvgl.h))
$(error LVGL=1 needs lib/lvgl: git -C ../.. submodule update --init --depth 1 lib/lvgl)
endif
CIRCUITPY_DISPLAYIO_LVGL = 1
BUILD_VARIANT = -lvgl
endif

# The build directory is named by the system the program is for.
ifneq (,$(findstring mingw,$(CROSS_COMPILE))$(findstring Windows_NT,$(OS)))
BUILD ?= build-windows$(BUILD_VARIANT)
else ifeq ($(shell uname -s),Darwin)
BUILD ?= build-macos$(BUILD_VARIANT)
else
BUILD ?= build-linux$(BUILD_VARIANT)
endif

# The version comes from CircuitPython's own tags (numbers), never from the port's release tags
# (desktop-v*), which git describe would otherwise find first. Not --first-parent: upstream comes
# into the lab by merges, and its newer tags are on their second parents.
ifeq ($(CP_VERSION),)
CP_VERSION := $(shell git describe --dirty --tags --match "[0-9]*" 2>/dev/null)
endif
ifneq ($(CP_VERSION),)
export CP_VERSION
endif

include ../../py/circuitpy_mkenv.mk

INC += \
	-I. \
	-I../.. \
	-I../../lib/mp-readline \
	-I$(BUILD) \
	-I$(BUILD)/genhdr \
	-I./boards/$(BOARD) \
	-Ihost \
	-Ihardware \
	-Itools/pico-bridge \
	-Ivirtual

SRC_C += \
	background.c \
	bindings/lab/__init__.c \
	bindings/usb_hid/__init__.c \
	bindings/usb_midi/__init__.c \
	board_file.c \
	desktop_board.c \
	desktop_main.c \
	desktop_pins.c \
	desktop_watch.c \
	interrupts.c \
	mphalport.c \
	hardware/gpiochip.c \
	hardware/mcp2221.c \
	hardware/mcp2222.c \
	hardware/mpsse.c \
	hardware/mpsse_i2c.c \
	hardware/mpsse_spi.c \
	hardware/pico.c \
	tools/pico-bridge/frame.c \
	hardware/usb_host.c \
	host/after_run.c \
	host/audio_capture.c \
	host/api_json.c \
	host/api_ring.c \
	host/ble_host.c \
	host/ble_watch.c \
	host/bus_trace.c \
	host/control_api.c \
	host/measure.c \
	host/debug_hook.c \
	host/fault.c \
	host/gamepad.c \
	host/heap_walk.c \
	host/host_net.c \
	host/i2c_model.c \
	host/mdns_host.c \
	host/net_fault.c \
	host/panel.c \
	host/panel_control.c \
	host/playbook.c \
	host/png_write.c \
	host/record.c \
	host/strlcpy.c \
	virtual/airlift.c \
	virtual/airlift_net.c \
	virtual/ble_controller.c \
	virtual/board_parts.c \
	virtual/display_auto.c \
	virtual/epaper_virtual.c \
	virtual/i2c_virtual.c \
	virtual/midi_in.c \
	virtual/neopixel_emu.c \
	virtual/onewire_virtual.c \
	virtual/parts.c \
	virtual/rgbmatrix_virtual.c \
	virtual/sdcard_virtual.c \
	virtual/spi_virtual.c \
	virtual/touch.c \
	virtual/vdisplay.c \
	boards/$(BOARD)/board.c \
	boards/$(BOARD)/pins.c \
	boards/$(BOARD)/ft232h_pins.c \
	boards/$(BOARD)/mcp2221_pins.c \
	boards/$(BOARD)/mcp2222_pins.c \
	boards/$(BOARD)/gpiochip_pins.c \
	boards/$(BOARD)/pico_pins.c \
	shared/runtime/gchelper_generic.c

# A cross build for Windows: make CROSS_COMPILE=x86_64-w64-mingw32- SDL_DIR=.../SDL2-2.x/x86_64-w64-mingw32
# (A native build in an MSYS2 MinGW shell takes the same path; it has not been tried.)
ifneq (,$(findstring mingw,$(CROSS_COMPILE))$(findstring Windows_NT,$(OS)))
WINDOWS = 1
EXE = .exe
endif

# A native build on a Mac; a Windows cross build there stays a Windows one.
ifeq ($(WINDOWS)$(shell uname -s),Darwin)
MACOS = 1
endif

# What differs between the systems: platform/windows/ or platform/posix/ (Linux and macOS),
# each implementing the headers the rest of the port includes. On macOS a file of platform/macos/
# takes the place of the posix one of its name.
ifeq ($(WINDOWS),1)
PLATFORM = windows
else
PLATFORM = posix
endif
INC += -Iplatform -Iplatform/$(PLATFORM)
ifeq ($(MACOS),1)
MACOS_C = $(sort $(wildcard platform/macos/*.c))
SRC_C += $(MACOS_C) $(filter-out $(MACOS_C:platform/macos/%=platform/posix/%),$(sort $(wildcard platform/posix/*.c)))
else
SRC_C += $(sort $(wildcard platform/$(PLATFORM)/*.c))
endif

# The virtual buses' device models (virtual/i2c/, the SPI display names): CIRCUITPY_VIRTUAL_DEVICES
ifeq ($(CIRCUITPY_VIRTUAL_DEVICES),1)
SRC_C += $(sort $(wildcard virtual/i2c/*.c))
endif
CFLAGS += -DCIRCUITPY_VIRTUAL_DEVICES=$(CIRCUITPY_VIRTUAL_DEVICES)

ifeq ($(CIRCUITPY_SDL),1)
ifeq ($(WINDOWS),1)
# The port has its own main(); SDL's console build needs neither SDL_main nor -mwindows.
SDL_CFLAGS ?= -I$(SDL_DIR)/include/SDL2 -DSDL_MAIN_HANDLED
SDL_LIBS ?= -L$(SDL_DIR)/lib -lSDL2
else ifneq ($(SDL_FRAMEWORK_DIR),)
# macOS with SDL's own SDL2.framework from SDL_FRAMEWORK_DIR, found beside the program or there.
SDL_CFLAGS ?= -F$(SDL_FRAMEWORK_DIR) -I$(SDL_FRAMEWORK_DIR)/SDL2.framework/Headers
SDL_LIBS ?= -F$(SDL_FRAMEWORK_DIR) -framework SDL2 -Wl,-rpath,@executable_path -Wl,-rpath,$(SDL_FRAMEWORK_DIR)
else ifeq ($(MACOS),1)
SDL_CFLAGS ?= $(shell sdl2-config --cflags)
SDL_LIBS ?= $(shell sdl2-config --libs)
else
SDL_CFLAGS ?= $(shell sdl2-config --cflags)
SDL_LIBS ?= $(shell pkg-config --exists sdl2 && pkg-config --libs sdl2 || echo -l:libSDL2-2.0.so.0)
endif
SRC_C += \
	bindings/sdl/__init__.c \
	bindings/sdl/Framebuffer.c \
	common-hal/sdl/Framebuffer.c \
	host/sdl_host.c
INC += $(SDL_CFLAGS)
endif

# picodvi, the raspberrypi port's: a DVI output as a display of the board panel.
ifeq ($(CIRCUITPY_PICODVI),1)
SRC_C += \
	bindings/picodvi/__init__.c \
	bindings/picodvi/Framebuffer.c \
	common-hal/picodvi/Framebuffer.c
endif

# LVGL is compiled with the program, as on espressif; it is not warning-clean.
ifeq ($(CIRCUITPY_DISPLAYIO_LVGL),1)
INC += -I../../lib/lvgl -I../../lib/lvgl/include -I../../lib/lvgl/src -Ilvgl
CFLAGS += -DLV_CONF_INCLUDE_SIMPLE
LVGL_SRC = $(patsubst $(TOP)/%,%,$(shell find $(TOP)/lib/lvgl/src -name '*.c'))
SRC_MOD += $(LVGL_SRC)
SRC_C += supervisor/lvgl_port.c
$(addprefix $(BUILD)/, $(LVGL_SRC:.c=.o)): CFLAGS += -w
# It calls mp_hal_is_interrupted() without its header, which espressif's headers bring in.
$(BUILD)/shared-module/epaperdisplay/lvgl/EPaperDisplay.o: CFLAGS += -include shared/runtime/interrupt_char.h
endif

ifeq ($(DEBUG),1)
COPT = -O0 -ggdb3
else
COPT = -O2 -g
endif

CFLAGS += $(INC) -Wall -Werror -std=gnu11 $(BASE_CFLAGS) $(COPT)
# ASAN=1 (Linux, in its own BUILD= directory): setjmp's NLR, as ASan's frame spills break the
# assembly one, which the compiler does not know returns twice.
ifeq ($(ASAN),1)
CFLAGS += -fsanitize=address -fno-omit-frame-pointer -DMICROPY_NLR_SETJMP=1
LDFLAGS += -fsanitize=address
endif
# clang (llvm-mingw, macOS) has neither -fsingle-precision-constant nor GCC's inlining parameter;
# the shared code writes its float constants as floats anyway.
ifneq (,$(findstring clang,$(shell $(CC) --version 2>/dev/null)))
CLANG = 1
CFLAGS := $(filter-out -fsingle-precision-constant --param max-inline-insns-single=500 -Wimplicit-fallthrough=2,$(CFLAGS))
# Warning classes clang reads more widely than GCC, which the GCC builds keep checking.
# Older clang (Xcode 15 and older) does not know every one of these, so unknown ones are let pass.
CFLAGS += -Wno-unknown-warning-option -Wno-expansion-to-defined -Wno-unreachable-code -Wno-double-promotion -Wno-literal-conversion \
	-Wno-c23-extensions -Wno-unused-variable -Wno-unused-but-set-variable -Wno-string-plus-int
endif
# devices/ble_hci's headers use __packed, which newlib and macOS define and glibc and MinGW do not;
# spelled as macOS's sys/cdefs.h spells it, so that its definition is the same one again.
CFLAGS += '-D__packed=__attribute__((__packed__))'
ifeq ($(WINDOWS),1)
CFLAGS += -D_WIN32_WINNT=0x0A00
ifneq ($(MEASURE),0)
# Structures laid out as GCC does on ARM.
CFLAGS += -mno-ms-bitfields
endif
else
# A 64-bit time_t and file offsets on a 32-bit Linux too (glibc 2.34+), so dates past 2038 work.
CFLAGS += -D_TIME_BITS=64 -D_FILE_OFFSET_BITS=64
endif
CFLAGS += -D_GNU_SOURCE -fno-common
ifneq ($(MEASURE),0)
CFLAGS += -DCIRCUITPY_MEASURE=1 -DCIRCUITPY_MEASURE_SAMD21=$(if $(filter samd21,$(MEASURE)),1,0)
# Without a frame pointer more stale values stay on the stack, and the collector keeps what they point to.
CFLAGS += -fno-omit-frame-pointer -fno-optimize-sibling-calls
else
CFLAGS += -DCIRCUITPY_MEASURE=0
endif
# On a 32-bit ARM Linux (a Raspberry Pi) the shared audio mixer takes the computer for an MCU: it
# includes CMSIS and uses DSP instructions. An empty cmsis_compiler.h and no DSP keep it plain C.
ifneq ($(filter arm%,$(shell $(CC) -dumpmachine)),)
CFLAGS += -Ihost/arm32 -U__ARM_FEATURE_DSP
endif
# The MP3 decoder names the x86 hosts it has assembly for; any other (a Pi's aarch64) takes its C.
CFLAGS += -DMP3DEC_GENERIC
# The shared code is written for 32-bit MCUs; these warnings fire on a 64-bit host only.
CFLAGS += -Wno-error=cast-align -Wno-cast-align -Wno-error=unused-parameter -Wno-error=sign-compare
# GCC 11's flow analysis flags shared code (lvfontio) that newer compilers accept.
ifneq ($(CLANG),1)
CFLAGS += -Wno-error=maybe-uninitialized
# glibc 2.43's strchr returns const char * for a const argument; this shared file keeps char *.
$(BUILD)/shared-bindings/adafruit_pixelbuf/PixelBuf.o: CFLAGS += -Wno-error=discarded-qualifiers
# The virtual I2C devices compute in doubles, the BME280's compensation as its library does, and
# so does the resistive touchscreen's circuit.
$(patsubst %.c,$(BUILD)/%.o,$(wildcard virtual/i2c/*.c) virtual/touch.c): CFLAGS := $(filter-out -fsingle-precision-constant,$(CFLAGS))
endif

ifeq ($(CIRCUITPY_HOSTNETWORK),1)
SRC_C += \
	bindings/hostnetwork/__init__.c \
	bindings/hostnetwork/HostNetwork.c \
	common-hal/hostnetwork/HostNetwork.c
endif

# TLS: mbedtls 4.x as the RP2 port builds it (see ports/raspberrypi/Makefile for the reasons
# behind the exclusions and the generated PSA wrappers).
ifeq ($(CIRCUITPY_SSL),1)
mbedtls_sources = $(patsubst $(TOP)/%,%,$(filter-out $(2),$(wildcard $(TOP)/$(1)/*.c)))
SRC_MBEDTLS := \
	$(call mbedtls_sources,lib/mbedtls/library,\
		$(TOP)/lib/mbedtls/library/mbedtls_config.c \
		$(TOP)/lib/mbedtls/library/net_sockets.c \
		$(TOP)/lib/mbedtls/library/pkcs7.c) \
	$(call mbedtls_sources,lib/mbedtls/tf-psa-crypto/core,\
		$(TOP)/lib/mbedtls/tf-psa-crypto/core/psa_its_file.c \
		$(TOP)/lib/mbedtls/tf-psa-crypto/core/tf_psa_crypto_config.c) \
	$(call mbedtls_sources,lib/mbedtls/tf-psa-crypto/drivers/builtin/src) \
	$(call mbedtls_sources,lib/mbedtls/tf-psa-crypto/extras) \
	$(call mbedtls_sources,lib/mbedtls/tf-psa-crypto/platform) \
	$(call mbedtls_sources,lib/mbedtls/tf-psa-crypto/utilities)
# p256-m alone, not as a PSA driver: P-256 without the heap for BLE's LE Secure Connections
# (host/ble_host.c). Its guard is the driver's.
P256M := lib/mbedtls/tf-psa-crypto/drivers/p256-m/p256-m/p256-m.c
SRC_MBEDTLS += $(P256M)
$(BUILD)/$(P256M:.c=.o): CFLAGS += -DMBEDTLS_PSA_P256M_DRIVER_ENABLED
SRC_C += $(SRC_MBEDTLS) lib/mbedtls_config/mbedtls_port.c lib/mbedtls_config/crt_bundle.c
CFLAGS += \
	-isystem $(TOP)/lib/mbedtls/include \
	-isystem $(TOP)/lib/mbedtls/tf-psa-crypto/include \
	-isystem $(TOP)/lib/mbedtls/tf-psa-crypto/drivers/builtin/include \
	-isystem $(TOP)/lib/mbedtls/library \
	-isystem $(TOP)/lib/mbedtls/tf-psa-crypto/core \
	-isystem $(TOP)/lib/mbedtls/tf-psa-crypto/dispatch \
	-isystem $(TOP)/lib/mbedtls/tf-psa-crypto/drivers/builtin/src \
	-isystem $(TOP)/lib/mbedtls/tf-psa-crypto/extras \
	-isystem $(TOP)/lib/mbedtls/tf-psa-crypto/platform \
	-isystem $(TOP)/lib/mbedtls/tf-psa-crypto/utilities \
	-DMBEDTLS_CONFIG_FILE='"$(TOP)/lib/mbedtls_config/mbedtls_config.h"' \
	-DTF_PSA_CRYPTO_CONFIG_FILE='"$(TOP)/lib/mbedtls_config/tf_psa_crypto_config.h"'

$(BUILD)/x509_crt_bundle.S: $(TOP)/lib/certificates/data/roots-full.pem $(TOP)/tools/gen_crt_bundle.py
	$(Q)$(PYTHON) $(TOP)/tools/gen_crt_bundle.py -i $< -o $@ --asm
# Mach-O names its sections otherwise.
ifeq ($(MACOS),1)
	$(Q)sed -i '' 's/^\.section \.rodata\.embedded$$/.const/' $@
endif
ifneq ($(WINDOWS)$(MACOS),)
NOEXECSTACK =
else
NOEXECSTACK = -Wa,--noexecstack
endif
$(BUILD)/x509_crt_bundle.o: $(BUILD)/x509_crt_bundle.S
	$(STEPECHO) "CC $<"
	$(Q)$(CC) $(CFLAGS) $(NOEXECSTACK) -c -o $@ $<
OBJ_MBEDTLS := $(BUILD)/x509_crt_bundle.o

MBEDTLS_GEN := $(BUILD)/tf-psa-crypto
MBEDTLS_WRAPPERS_H := $(MBEDTLS_GEN)/psa_crypto_driver_wrappers.h
MBEDTLS_WRAPPERS_C := $(MBEDTLS_GEN)/psa_crypto_driver_wrappers_no_static.c
$(MBEDTLS_WRAPPERS_C): $(MBEDTLS_WRAPPERS_H)
	@true
$(MBEDTLS_WRAPPERS_H): $(TOP)/lib/mbedtls/tf-psa-crypto/scripts/generate_driver_wrappers.py
	$(STEPECHO) "GEN $@"
	$(Q)mkdir -p $(MBEDTLS_GEN)
	$(Q)PYTHONPATH=$(TOP)/lib/mbedtls/framework/scripts $(PYTHON) $< $(MBEDTLS_GEN)
OBJ_MBEDTLS += $(MBEDTLS_WRAPPERS_C:.c=.o)
CFLAGS += -I$(MBEDTLS_GEN)
$(patsubst %.c,$(BUILD)/%.o,$(SRC_MBEDTLS)) $(OBJ_MBEDTLS): $(MBEDTLS_WRAPPERS_H)
ifeq ($(CLANG),1)
$(patsubst %.c,$(BUILD)/%.o,$(SRC_MBEDTLS)) $(OBJ_MBEDTLS): CFLAGS += \
	-Wno-array-bounds \
	-Wno-undef \
	-Wno-uninitialized-const-pointer
else
$(patsubst %.c,$(BUILD)/%.o,$(SRC_MBEDTLS)) $(OBJ_MBEDTLS): CFLAGS += \
	-Wno-array-bounds \
	-Wno-suggest-attribute=format \
	-Wno-undef \
	-Wno-unused-but-set-variable
endif
endif

# CircuitPython's main() becomes circuitpython_main(); desktop_main.c owns the process entry.
$(BUILD)/main.o: CFLAGS += -Dmain=circuitpython_main

ifeq ($(WINDOWS),1)
# winpthreads linked in, so the program needs no DLL of the toolchain's beside it.
# hid and setupapi are the system's HID support (platform/windows/hid_host.c), iphlpapi its network's
# (platform/windows/host_net.c), present on every Windows.
LIBS = -lm $(shell $(CC) -print-file-name=libwinpthread.a) -lws2_32 -liphlpapi -lbcrypt -lwinmm -lhid -lsetupapi -lcfgmgr32 -ladvapi32 $(SDL_LIBS)
# The VM runs on the main thread, whose stack size is fixed here.
LDFLAGS += -Wl,--stack,8388608
else ifeq ($(MACOS),1)
# CoreServices is FSEvents (platform/macos/watch.c), IOKit the HID devices and the serial ports'
# IDs; libusb-1.0 is loaded at run time.
LIBS = -lm -lpthread $(SDL_LIBS) -framework CoreServices -framework IOKit -framework CoreFoundation
else
# libusb-1.0 is loaded at run time (hardware/usb_host.c), hence -ldl and no -lusb.
LIBS = -lm -lpthread -lrt -ldl $(SDL_LIBS)
endif
# Drops the shared weak defaults this port overrides (and the TLSF calls inside them).
ifeq ($(MACOS),1)
LDFLAGS += -Wl,-dead_strip
else
LDFLAGS += -Wl,--gc-sections
endif

# onewireio: this port's OneWire.c leaves the timing to a backend that has it (the Pico bridge).
ifeq ($(CIRCUITPY_ONEWIREIO),1)
SRC_COMMON_HAL_SHARED_MODULE_EXPANDED := $(filter-out shared-module/onewireio/OneWire.c,$(SRC_COMMON_HAL_SHARED_MODULE_EXPANDED))
SRC_C += common-hal/onewireio/OneWire.c
endif

OBJ += $(PY_O) $(SUPERVISOR_O) $(addprefix $(BUILD)/, $(SRC_C:.c=.o))
OBJ += $(addprefix $(BUILD)/, $(SRC_COMMON_HAL_SHARED_MODULE_EXPANDED:.c=.o))
OBJ += $(addprefix $(BUILD)/, $(SRC_CIRCUITPY_COMMON:.c=.o))
# rgbmatrix draws on the panel (virtual/rgbmatrix_virtual.c) in place of Protomatter's GPIO timing.
SRC_MOD := $(filter-out lib/protomatter/src/core.c,$(SRC_MOD))
OBJ += $(addprefix $(BUILD)/, $(SRC_MOD:.c=.o))
OBJ += $(OBJ_MBEDTLS)

# mbedtls and LVGL have no qstrs, and mbedtls's headers do not take the qstr preprocessing flags.
SRC_QSTR += $(filter-out $(SRC_MBEDTLS),$(SRC_C)) $(SRC_SUPERVISOR) $(SRC_CIRCUITPY_COMMON) \
	$(SRC_COMMON_HAL_SHARED_MODULE_EXPANDED) $(filter-out lib/lvgl/%,$(SRC_MOD))
SRC_QSTR_PREPROCESSOR +=

all: $(BUILD)/circuitpython$(EXE) $(BUILD)/debugadapter.py
ifeq ($(WINDOWS),1)
# The program needs SDL2.dll beside it.
all: $(BUILD)/SDL2.dll
$(BUILD)/SDL2.dll: $(SDL_DIR)/bin/SDL2.dll
	$(Q)cp $< $@
endif

# The debug adapter lives beside the program (see host/debug_hook.c).
$(BUILD)/debugadapter.py: python/debugadapter.py
	$(Q)cp $< $@

# Linux: libraries in the process (SDL, a GPU driver) take libc's printf family, not the VM's
# (shared/libc/printf.c), which knows only MicroPython's formats and asserts on the rest.
ifneq ($(WINDOWS)$(MACOS),1)
$(BUILD)/shared/libc/printf.o: CFLAGS += -fvisibility=hidden
endif

$(BUILD)/circuitpython$(EXE): $(OBJ)
	$(STEPECHO) "LINK $@"
	$(Q)echo $^ > $(BUILD)/firmware.objs
	$(Q)$(CC) -o $@ $(LDFLAGS) @$(BUILD)/firmware.objs $(LIBS)
	$(Q)$(SIZE) $@

include $(TOP)/py/mkrules.mk
