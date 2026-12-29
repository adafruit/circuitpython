// This file is part of the CircuitPython project: https://circuitpython.org
//
// SPDX-FileCopyrightText: Copyright (c) 2024 Cooper Dalrymple
//
// SPDX-License-Identifier: MIT
#pragma once

#include "py/obj.h"

#include "shared-bindings/audiofilters/Distortion.h"
#include "shared-module/audiocore/__init__.h"
#include "shared-module/synthio/block.h"

typedef enum {
    DISTORTION_MODE_CLIP,
    DISTORTION_MODE_LOFI,
    DISTORTION_MODE_OVERDRIVE,
    DISTORTION_MODE_WAVESHAPE,
} audiofilters_distortion_mode;

// What the anti-aliasing keeps of the previous sample of a channel
typedef struct {
    mp_float_t distortion_input;
    mp_float_t distortion_previous; // the integral at distortion_input for CLIP, else the output
    mp_float_t clip_input;
    mp_float_t clip_integral;
    int32_t dry; // the unprocessed sample, for the mix
} audiofilters_distortion_antialias_t;

extern const mp_obj_type_t audiofilters_distortion_type;

typedef struct {
    audiosample_base_t base;
    synthio_block_slot_t drive;
    synthio_block_slot_t pre_gain;
    synthio_block_slot_t post_gain;
    audiofilters_distortion_mode mode;
    bool soft_clip;
    bool antialias;
    audiofilters_distortion_antialias_t antialias_state[2];
    mp_float_t antialias_drive; // the CLIP drive that antialias_state was computed with
    bool antialias_restart; // antialias_state is out of date: start again from the next sample
    synthio_block_slot_t mix;

    int8_t *buffer[2];
    uint8_t last_buf_idx;
    uint32_t buffer_len; // max buffer in bytes

    uint8_t *sample_remaining_buffer;
    uint32_t sample_buffer_length;

    bool loop;
    bool more_data;

    mp_obj_t sample;
} audiofilters_distortion_obj_t;

void audiofilters_distortion_reset_buffer(audiofilters_distortion_obj_t *self,
    bool single_channel_output,
    uint8_t channel);

audioio_get_buffer_result_t audiofilters_distortion_get_buffer(audiofilters_distortion_obj_t *self,
    bool single_channel_output, uint8_t channel,
    uint8_t **buffer, uint32_t *buffer_length);
