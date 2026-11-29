// This file is part of the CircuitPython project: https://circuitpython.org
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Vladimir Smitka
//
// SPDX-License-Identifier: MIT

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// --record: a video of what one display shows, on the program's clock (so --fast-time gives the
// program's time, not the host's), with what the audio outputs play; ffmpeg encodes it.

// From main(), after the options: false, with the cause printed, when there is no ffmpeg or no
// such display.
bool record_start(void);
bool record_on(void);
// On the VM thread: the display looked at for the frame due now. now: the clock is about to jump
// or the VM to idle, so what it shows is taken at this time.
void record_task(bool now);
// What an audio output (source) plays from program_ns on: count samples, channels interleaved.
void record_audio(const void *source, uint64_t program_ns, uint32_t rate, uint8_t channels,
    const int16_t *samples, size_t count);
// No output will play anything before program_ns any more: the sound up to it is final.
void record_audio_settled(uint64_t program_ns);
// The video finished (ffmpeg run once more to add the sound); once, from any thread. faulted: from
// a fault, where only the pipe is closed and the parts stay.
void record_finish(bool faulted);
