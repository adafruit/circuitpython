// This file is part of the CircuitPython project: https://circuitpython.org
//
// SPDX-FileCopyrightText: Copyright (c) 2024 Cooper Dalrymple
//
// SPDX-License-Identifier: MIT

#include <stdint.h>
#include "py/obj.h"
#include "py/runtime.h"
#include <math.h>
#include "shared-bindings/audiofilters/Distortion.h"
#include "shared-module/audiofilters/Distortion.h"
#include "shared-bindings/audiocore/__init__.h"

/**
 * Based on Godot's AudioEffectDistortion
 * - https://docs.godotengine.org/en/stable/classes/class_audioeffectdistortion.html
 * - https://github.com/godotengine/godot/blob/master/servers/audio/effects/audio_effect_distortion.cpp
 */

void common_hal_audiofilters_distortion_construct(audiofilters_distortion_obj_t *self,
    mp_obj_t drive, mp_obj_t pre_gain, mp_obj_t post_gain,
    audiofilters_distortion_mode mode, bool soft_clip, bool antialias, mp_obj_t mix,
    uint32_t buffer_size, uint8_t bits_per_sample, bool samples_signed,
    uint8_t channel_count, uint32_t sample_rate) {

    // Basic settings every effect and audio sample has
    // These are the effects values, not the source sample(s)
    self->base.bits_per_sample = bits_per_sample; // Most common is 16, but 8 is also supported in many places
    self->base.samples_signed = samples_signed; // Are the samples we provide signed (common is true)
    self->base.channel_count = channel_count; // Channels can be 1 for mono or 2 for stereo
    self->base.sample_rate = sample_rate; // Sample rate for the effect, this generally needs to match all audio objects
    self->base.single_buffer = false;
    self->base.max_buffer_length = buffer_size;

    // To smooth things out as CircuitPython is doing other tasks most audio objects have a buffer
    // A double buffer is set up here so the audio output can use DMA on buffer 1 while we
    // write to and create buffer 2.
    // This buffer is what is passed to the audio component that plays the effect.
    // Samples are set sequentially. For stereo audio they are passed L/R/L/R/...
    self->buffer_len = buffer_size; // in bytes

    self->buffer[0] = m_malloc_without_collect(self->buffer_len);
    if (self->buffer[0] == NULL) {
        common_hal_audiofilters_distortion_deinit(self);
        m_malloc_fail(self->buffer_len);
    }
    memset(self->buffer[0], 0, self->buffer_len);

    self->buffer[1] = m_malloc_without_collect(self->buffer_len);
    if (self->buffer[1] == NULL) {
        common_hal_audiofilters_distortion_deinit(self);
        m_malloc_fail(self->buffer_len);
    }
    memset(self->buffer[1], 0, self->buffer_len);

    self->last_buf_idx = 1; // Which buffer to use first, toggle between 0 and 1

    // Initialize other values most effects will need.
    self->sample = NULL; // The current playing sample
    self->sample_remaining_buffer = NULL; // Pointer to the start of the sample buffer we have not played
    self->sample_buffer_length = 0; // How many samples do we have left to play (these may be 16 bit!)
    self->loop = false; // When the sample is done do we loop to the start again or stop (e.g. in a wav file)
    self->more_data = false; // Is there still more data to read from the sample or did we finish

    // The below section sets up the effect's starting values.

    synthio_block_assign_slot(drive, &self->drive, MP_QSTR_drive);
    synthio_block_assign_slot(pre_gain, &self->pre_gain, MP_QSTR_pre_gain);
    synthio_block_assign_slot(post_gain, &self->post_gain, MP_QSTR_post_gain);
    synthio_block_assign_slot(mix, &self->mix, MP_QSTR_mix);

    self->mode = mode;
    self->soft_clip = soft_clip;
    self->antialias = antialias;
    memset(self->antialias_state, 0, sizeof(self->antialias_state));
    self->antialias_drive = MICROPY_FLOAT_CONST(0.0);
    self->antialias_restart = true;
}

void common_hal_audiofilters_distortion_deinit(audiofilters_distortion_obj_t *self) {
    audiosample_mark_deinit(&self->base);
    self->buffer[0] = NULL;
    self->buffer[1] = NULL;
}

mp_obj_t common_hal_audiofilters_distortion_get_drive(audiofilters_distortion_obj_t *self) {
    return self->drive.obj;
}

void common_hal_audiofilters_distortion_set_drive(audiofilters_distortion_obj_t *self, mp_obj_t arg) {
    synthio_block_assign_slot(arg, &self->drive, MP_QSTR_drive);
}

mp_obj_t common_hal_audiofilters_distortion_get_pre_gain(audiofilters_distortion_obj_t *self) {
    return self->pre_gain.obj;
}

void common_hal_audiofilters_distortion_set_pre_gain(audiofilters_distortion_obj_t *self, mp_obj_t arg) {
    synthio_block_assign_slot(arg, &self->pre_gain, MP_QSTR_pre_gain);
}

mp_obj_t common_hal_audiofilters_distortion_get_post_gain(audiofilters_distortion_obj_t *self) {
    return self->post_gain.obj;
}

void common_hal_audiofilters_distortion_set_post_gain(audiofilters_distortion_obj_t *self, mp_obj_t arg) {
    synthio_block_assign_slot(arg, &self->post_gain, MP_QSTR_post_gain);
}

audiofilters_distortion_mode common_hal_audiofilters_distortion_get_mode(audiofilters_distortion_obj_t *self) {
    return self->mode;
}

void common_hal_audiofilters_distortion_set_mode(audiofilters_distortion_obj_t *self, audiofilters_distortion_mode arg) {
    if (arg != self->mode) {
        // The state belongs to the old curve, and LOFI does not keep it up to date
        self->antialias_restart = true;
    }
    self->mode = arg;
}

bool common_hal_audiofilters_distortion_get_soft_clip(audiofilters_distortion_obj_t *self) {
    return self->soft_clip;
}

void common_hal_audiofilters_distortion_set_soft_clip(audiofilters_distortion_obj_t *self, bool soft_clip) {
    if (soft_clip != self->soft_clip) {
        // The kept integral belongs to the old clip curve
        self->antialias_restart = true;
    }
    self->soft_clip = soft_clip;
}

bool common_hal_audiofilters_distortion_get_antialias(audiofilters_distortion_obj_t *self) {
    return self->antialias;
}

void common_hal_audiofilters_distortion_set_antialias(audiofilters_distortion_obj_t *self, bool antialias) {
    if (antialias && !self->antialias) {
        self->antialias_restart = true;
    }
    self->antialias = antialias;
}

mp_obj_t common_hal_audiofilters_distortion_get_mix(audiofilters_distortion_obj_t *self) {
    return self->mix.obj;
}

void common_hal_audiofilters_distortion_set_mix(audiofilters_distortion_obj_t *self, mp_obj_t arg) {
    synthio_block_assign_slot(arg, &self->mix, MP_QSTR_mix);
}

void audiofilters_distortion_reset_buffer(audiofilters_distortion_obj_t *self,
    bool single_channel_output,
    uint8_t channel) {

    memset(self->buffer[0], 0, self->buffer_len);
    memset(self->buffer[1], 0, self->buffer_len);
    self->antialias_restart = true;
}

bool common_hal_audiofilters_distortion_get_playing(audiofilters_distortion_obj_t *self) {
    return self->sample != NULL;
}

void common_hal_audiofilters_distortion_play(audiofilters_distortion_obj_t *self, mp_obj_t sample, bool loop) {
    audiosample_must_match(&self->base, sample, false);

    self->sample = sample;
    self->loop = loop;
    self->antialias_restart = true;

    audiosample_reset_buffer(self->sample, false, 0);
    audioio_get_buffer_result_t result = audiosample_get_buffer(self->sample, false, 0, (uint8_t **)&self->sample_remaining_buffer, &self->sample_buffer_length);

    // Track remaining sample length in terms of bytes per sample
    self->sample_buffer_length /= (self->base.bits_per_sample / 8);
    // Store if we have more data in the sample to retrieve
    self->more_data = result == GET_BUFFER_MORE_DATA;

    return;
}

void common_hal_audiofilters_distortion_stop(audiofilters_distortion_obj_t *self) {
    // When the sample is set to stop playing do any cleanup here
    self->sample = NULL;
    return;
}

static mp_float_t db_to_linear(mp_float_t value) {
    return MICROPY_FLOAT_C_FUN(exp)(value * MICROPY_FLOAT_CONST(0.11512925464970228420089957273422));
}

// Anti-aliasing: a sample of the distorted signal is its value at one moment, so the harmonics
// above half of the sample rate fold back into lower frequencies. Instead, each sample can be the
// average of the curve from the previous input to the current one, which is the difference of the
// integral of the curve at the two inputs divided by the difference of the inputs. When the inputs
// are too close for that, or on the first sample after a restart, the value of the curve at the
// current input is used.
static mp_float_t antialias_average(bool restart, mp_float_t input, mp_float_t integral, mp_float_t value,
    mp_float_t *previous_input, mp_float_t *previous_integral) {
    mp_float_t difference = input - *previous_input;
    if (!restart && MICROPY_FLOAT_C_FUN(fabs)(difference) > MICROPY_FLOAT_CONST(0.001) * (MICROPY_FLOAT_C_FUN(fabs)(input) + MICROPY_FLOAT_C_FUN(fabs)(*previous_input))) {
        value = (integral - *previous_integral) / difference;
    }
    *previous_input = input;
    *previous_integral = integral;
    return value;
}

// The raspberrypi port builds with -funswitch-loops. Without this attribute, GCC copies the
// sample loop for each value of antialias, which adds about 500 bytes. Clang does not know it.
#if defined(__GNUC__) && !defined(__clang__)
__attribute__((optimize("no-unswitch-loops")))
#endif
audioio_get_buffer_result_t audiofilters_distortion_get_buffer(audiofilters_distortion_obj_t *self, bool single_channel_output, uint8_t channel,
    uint8_t **buffer, uint32_t *buffer_length) {

    // Switch our buffers to the other buffer
    self->last_buf_idx = !self->last_buf_idx;

    // If we are using 16 bit samples we need a 16 bit pointer, 8 bit needs an 8 bit pointer
    // buffer[] was allocated on the heap, so it is aligned for 16-bit access.
    #pragma GCC diagnostic push
    #pragma GCC diagnostic ignored "-Wcast-align"
    int16_t *word_buffer = (int16_t *)self->buffer[self->last_buf_idx];
    #pragma GCC diagnostic pop
    int8_t *hword_buffer = self->buffer[self->last_buf_idx];
    uint32_t length = self->buffer_len / (self->base.bits_per_sample / 8);

    // Loop over the entire length of our buffer to fill it, this may require several calls to get data from the sample
    while (length != 0) {
        // Check if there is no more sample to play, we will either load more data, reset the sample if loop is on or clear the sample
        if (self->sample_buffer_length == 0) {
            if (!self->more_data) { // The sample has indicated it has no more data to play
                if (self->loop && self->sample) { // If we are supposed to loop reset the sample to the start
                    audiosample_reset_buffer(self->sample, false, 0);
                } else { // If we were not supposed to loop the sample, stop playing it
                    self->sample = NULL;
                }
            }
            if (self->sample) {
                // Load another sample buffer to play
                audioio_get_buffer_result_t result = audiosample_get_buffer(self->sample, false, 0, (uint8_t **)&self->sample_remaining_buffer, &self->sample_buffer_length);
                if (result == GET_BUFFER_ERROR) {
                    self->sample = NULL;
                    self->sample_buffer_length = 0;
                    self->more_data = false;
                } else {
                    // Track length in terms of words.
                    self->sample_buffer_length /= (self->base.bits_per_sample / 8);
                    self->more_data = result == GET_BUFFER_MORE_DATA;
                }
            }
        }

        if (self->sample == NULL) {
            if (self->base.samples_signed) {
                memset(word_buffer, 0, length * (self->base.bits_per_sample / 8));
            } else {
                // For unsigned samples set to the middle which is "quiet"
                if (MP_LIKELY(self->base.bits_per_sample == 16)) {
                    for (uint32_t si = 0; si < length; si++) {
                        word_buffer[si] = (int16_t)0x8000;
                    }
                } else {
                    memset(hword_buffer, 128, length * (self->base.bits_per_sample / 8));
                }
            }

            // tick all block inputs
            shared_bindings_synthio_lfo_tick(self->base.sample_rate, length / self->base.channel_count);
            (void)synthio_block_slot_get(&self->drive);
            (void)synthio_block_slot_get(&self->pre_gain);
            (void)synthio_block_slot_get(&self->post_gain);
            (void)synthio_block_slot_get(&self->mix);

            length = 0;
        } else {
            // we have a sample to play and apply effect
            // Determine how many bytes we can process to our buffer, the less of the sample we have left and our buffer remaining
            uint32_t n = MIN(MIN(self->sample_buffer_length, length), SYNTHIO_MAX_DUR * self->base.channel_count);

            // The source's buffer is aligned, and it is only advanced in whole samples.
            #pragma GCC diagnostic push
            #pragma GCC diagnostic ignored "-Wcast-align"
            int16_t *sample_src = (int16_t *)self->sample_remaining_buffer; // for 16-bit samples
            #pragma GCC diagnostic pop
            int8_t *sample_hsrc = (int8_t *)self->sample_remaining_buffer; // for 8-bit samples

            // get the effect values we need from the BlockInput. These may change at run time so you need to do bounds checking if required
            shared_bindings_synthio_lfo_tick(self->base.sample_rate, n / self->base.channel_count);
            mp_float_t drive = synthio_block_slot_get_limited(&self->drive, MICROPY_FLOAT_CONST(0.0), MICROPY_FLOAT_CONST(1.0));
            mp_float_t pre_gain = db_to_linear(synthio_block_slot_get_limited(&self->pre_gain, MICROPY_FLOAT_CONST(-60.0), MICROPY_FLOAT_CONST(60.0)));
            mp_float_t post_gain = db_to_linear(synthio_block_slot_get_limited(&self->post_gain, MICROPY_FLOAT_CONST(-80.0), MICROPY_FLOAT_CONST(24.0)));
            mp_float_t mix = synthio_block_slot_get_limited(&self->mix, MICROPY_FLOAT_CONST(0.0), MICROPY_FLOAT_CONST(1.0));

            // Modify drive value depending on mode
            uint32_t word_mask = 0;
            if (self->mode == DISTORTION_MODE_CLIP) {
                drive = MICROPY_FLOAT_CONST(1.0001) - drive;
            } else if (self->mode == DISTORTION_MODE_WAVESHAPE) {
                drive = MICROPY_FLOAT_CONST(2.0) * drive / (MICROPY_FLOAT_CONST(1.0001) - drive);
            } else if (self->mode == DISTORTION_MODE_LOFI) {
                word_mask = 0xFFFFFFFF ^ ((1 << (uint32_t)MICROPY_FLOAT_C_FUN(round)(drive * MICROPY_FLOAT_CONST(14.0))) - 1);
            }

            bool antialias = self->antialias && self->mode != DISTORTION_MODE_LOFI;
            mp_float_t integral_scale = MICROPY_FLOAT_CONST(1.0) / (drive + MICROPY_FLOAT_CONST(1.0));

            // When drive changes in CLIP, the integral kept from the previous sample belongs to the
            // old curve: compute it again with the new one. A restart would do too, but an LFO can
            // change drive every buffer. drive is compared with memcmp, as in synthio's Biquad,
            // because -Wfloat-equal forbids ==.
            if (antialias && self->mode == DISTORTION_MODE_CLIP && memcmp(&drive, &self->antialias_drive, sizeof(mp_float_t)) != 0) {
                for (uint8_t c = 0; c < self->base.channel_count; c++) {
                    audiofilters_distortion_antialias_t *state = &self->antialias_state[c];
                    mp_float_t magnitude = MICROPY_FLOAT_C_FUN(fabs)(state->distortion_input);
                    state->distortion_previous = MICROPY_FLOAT_C_FUN(pow)(magnitude, drive) * magnitude * integral_scale;
                }
            }
            self->antialias_drive = drive;

            uint8_t restart_channels = 0;
            if (antialias && self->antialias_restart) {
                // After a reset or a change of curve, the state is out of date. The first sample of
                // each channel is not averaged and its dry sample is not delayed.
                restart_channels = self->base.channel_count;
                self->antialias_restart = false;
            }

            // The shortcut does not keep the anti-aliasing state up to date, so it is not used
            // with antialias: the first sample after mix goes back up would click.
            if (mix <= MICROPY_FLOAT_CONST(0.01) && !antialias) { // if mix is zero pure sample only
                for (uint32_t i = 0; i < n; i++) {
                    if (MP_LIKELY(self->base.bits_per_sample == 16)) {
                        word_buffer[i] = sample_src[i];
                    } else {
                        hword_buffer[i] = sample_hsrc[i];
                    }
                }
            } else {
                for (uint32_t i = 0; i < n; i++) {
                    int32_t sample_word = 0;
                    if (MP_LIKELY(self->base.bits_per_sample == 16)) {
                        sample_word = sample_src[i];
                    } else {
                        if (self->base.samples_signed) {
                            sample_word = sample_hsrc[i];
                        } else {
                            // Be careful here changing from an 8 bit unsigned to signed into a 32-bit signed
                            sample_word = (int8_t)(((uint8_t)sample_hsrc[i]) ^ 0x80);
                        }
                    }

                    audiofilters_distortion_antialias_t *state = &self->antialias_state[i % self->base.channel_count];

                    // Apply pre-gain
                    int32_t word = (int32_t)(sample_word * pre_gain);

                    // Apply bit mask before converting to float
                    if (self->mode == DISTORTION_MODE_LOFI) {
                        word = word & word_mask;
                    }

                    if (self->mode != DISTORTION_MODE_LOFI || self->soft_clip) {
                        // Convert sample to float
                        mp_float_t wordf = word / MICROPY_FLOAT_CONST(32768.0);

                        switch (self->mode) {
                            case DISTORTION_MODE_CLIP: {
                                mp_float_t input = wordf;
                                wordf = MICROPY_FLOAT_C_FUN(pow)(MICROPY_FLOAT_C_FUN(fabs)(wordf), drive);
                                if (word < 0) {
                                    wordf *= MICROPY_FLOAT_CONST(-1.0);
                                }
                                if (antialias) {
                                    // The integral of sign(x) * |x| ^ drive is |x| ^ (drive + 1) / (drive + 1)
                                    mp_float_t integral = wordf * input * integral_scale;
                                    wordf = antialias_average(restart_channels != 0, input, integral, wordf, &state->distortion_input, &state->distortion_previous);
                                }
                            } break;
                            case DISTORTION_MODE_LOFI:
                                break;
                            case DISTORTION_MODE_OVERDRIVE: {
                                wordf *= MICROPY_FLOAT_CONST(0.686306);
                                mp_float_t z = MICROPY_FLOAT_CONST(1.0) + MICROPY_FLOAT_C_FUN(exp)(MICROPY_FLOAT_C_FUN(sqrt)(MICROPY_FLOAT_C_FUN(fabs)(wordf)) * MICROPY_FLOAT_CONST(-0.75));
                                mp_float_t word_exp = MICROPY_FLOAT_C_FUN(exp)(wordf);
                                wordf *= MICROPY_FLOAT_CONST(-1.0);
                                wordf = (word_exp - MICROPY_FLOAT_C_FUN(exp)(wordf * z)) / (word_exp + MICROPY_FLOAT_C_FUN(exp)(wordf));
                            } break;
                            case DISTORTION_MODE_WAVESHAPE: {
                                wordf = (MICROPY_FLOAT_CONST(1.0) + drive) * wordf / (MICROPY_FLOAT_CONST(1.0) + drive * MICROPY_FLOAT_C_FUN(fabs)(wordf));
                            } break;
                        }

                        if (antialias && self->mode != DISTORTION_MODE_CLIP) {
                            // These curves have no simple integral, average the values at both ends
                            mp_float_t value = wordf;
                            if (!restart_channels) {
                                wordf = MICROPY_FLOAT_CONST(0.5) * (wordf + state->distortion_previous);
                            }
                            state->distortion_previous = value;
                        }

                        // Apply post-gain
                        wordf = wordf * post_gain;

                        // Soft clip
                        if (self->soft_clip) {
                            mp_float_t input = wordf;
                            mp_float_t falloff = MICROPY_FLOAT_C_FUN(exp)(-MICROPY_FLOAT_C_FUN(fabs)(wordf));
                            if (wordf > 0) {
                                wordf = MICROPY_FLOAT_CONST(1.0) - falloff;
                            } else {
                                wordf = MICROPY_FLOAT_CONST(-1.0) + falloff;
                            }
                            if (antialias) {
                                // The integral of the soft clip is |x| + exp(-|x|)
                                mp_float_t integral = MICROPY_FLOAT_C_FUN(fabs)(input) + falloff;
                                wordf = antialias_average(restart_channels != 0, input, integral, wordf, &state->clip_input, &state->clip_integral);
                            }
                        } else if (antialias) {
                            // Hard clip here, so that it is averaged as well. Its integral is x * x / 2
                            // up to 1 and |x| - 1 / 2 above.
                            mp_float_t input = wordf;
                            mp_float_t magnitude = MICROPY_FLOAT_C_FUN(fabs)(wordf);
                            mp_float_t integral = magnitude <= MICROPY_FLOAT_CONST(1.0) ? MICROPY_FLOAT_CONST(0.5) * magnitude * magnitude : magnitude - MICROPY_FLOAT_CONST(0.5);
                            wordf = MIN(MAX(wordf, MICROPY_FLOAT_CONST(-1.0)), MICROPY_FLOAT_CONST(1.0));
                            wordf = antialias_average(restart_channels != 0, input, integral, wordf, &state->clip_input, &state->clip_integral);
                        }

                        // Convert sample back to signed integer
                        word = (int32_t)(wordf * MICROPY_FLOAT_CONST(32767.0));
                    } else {
                        // Apply post-gain
                        word = (int32_t)(word * post_gain);
                    }

                    // Hard clip
                    if (!self->soft_clip) {
                        word = MIN(MAX(word, -32767), 32767);
                    }

                    if (antialias) {
                        // The averaging delays the effect by one sample, mix with the same delay
                        int32_t dry = restart_channels ? sample_word : state->dry;
                        state->dry = sample_word;
                        sample_word = dry;
                        if (restart_channels) {
                            restart_channels--;
                        }
                    }

                    if (MP_LIKELY(self->base.bits_per_sample == 16)) {
                        word_buffer[i] = (int16_t)((sample_word * (MICROPY_FLOAT_CONST(1.0) - mix)) + (word * mix));
                        if (!self->base.samples_signed) {
                            word_buffer[i] ^= 0x8000;
                        }
                    } else {
                        int8_t mixed = (int8_t)((sample_word * (MICROPY_FLOAT_CONST(1.0) - mix)) + (word * mix));
                        if (self->base.samples_signed) {
                            hword_buffer[i] = mixed;
                        } else {
                            hword_buffer[i] = (uint8_t)mixed ^ 0x80;
                        }
                    }
                }
            }

            // Update the remaining length and the buffer positions based on how much we wrote into our buffer
            length -= n;
            word_buffer += n;
            hword_buffer += n;
            self->sample_remaining_buffer += (n * (self->base.bits_per_sample / 8));
            self->sample_buffer_length -= n;
        }
    }

    // Finally pass our buffer and length to the calling audio function
    *buffer = (uint8_t *)self->buffer[self->last_buf_idx];
    *buffer_length = self->buffer_len;

    // Distortion always returns more data but some effects may return GET_BUFFER_DONE or GET_BUFFER_ERROR (see audiocore/__init__.h)
    return GET_BUFFER_MORE_DATA;
}
