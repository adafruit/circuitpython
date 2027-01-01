// This file is part of the CircuitPython project: https://circuitpython.org
//
// SPDX-FileCopyrightText: Copyright (c) 2018 Scott Shawcroft for Adafruit Industries
//
// SPDX-License-Identifier: MIT

#include "shared-bindings/audiocore/WaveFile.h"

#include <stdint.h>
#include <string.h>

#include "py/mperrno.h"
#include "py/runtime.h"
#include "py/stream.h"

#include "shared-module/audiocore/WaveFile.h"
#include "shared-bindings/audiocore/__init__.h"

#define WAVE_FORMAT_PCM (1)
#define WAVE_FORMAT_MULAW (7)
#define WAVE_FORMAT_EXTENSIBLE (0xfffe)

struct wave_format_chunk {
    uint16_t audio_format;
    uint16_t num_channels;
    uint32_t sample_rate;
    uint32_t byte_rate;
    uint16_t block_align;
    uint16_t bits_per_sample;
    uint16_t extra_params;
    uint16_t valid_bits_per_sample;
    uint32_t channel_mask;
    uint16_t extended_audio_format;
    uint8_t extended_guid[14];
};

// Read exactly size bytes from the stream or raise OSError on error or EOF.
static void wavefile_read_exactly(mp_obj_t stream, void *buf, size_t size) {
    int errcode = 0;
    mp_uint_t bytes_read = mp_stream_rw(stream, buf, size, &errcode, MP_STREAM_RW_READ);
    if (errcode != 0) {
        mp_raise_OSError(errcode);
    }
    if (bytes_read != size) {
        mp_raise_OSError(MP_EIO);
    }
}

// Seek the stream and raise OSError on failure. Returns the new position.
static mp_off_t wavefile_seek(mp_obj_t stream, mp_off_t offset, int whence) {
    int errcode;
    mp_off_t position = mp_stream_seek(stream, offset, whence, &errcode);
    if (position == (mp_off_t)-1) {
        mp_raise_OSError(errcode);
    }
    return position;
}

// Decode one G.711 u-law byte to a signed 16-bit sample. The byte is stored inverted and holds a
// sign bit, a 3-bit exponent and a 4-bit mantissa. The encoder adds a bias of 0x84 to the magnitude.
static int16_t ulaw_decode(uint8_t ulaw) {
    ulaw = ~ulaw;
    int32_t magnitude = ((((ulaw & 0x0f) << 3) + 0x84) << ((ulaw >> 4) & 0x07)) - 0x84;
    return (ulaw & 0x80) ? -magnitude : magnitude;
}

void common_hal_audioio_wavefile_construct(audioio_wavefile_obj_t *self,
    mp_obj_t file,
    uint8_t *buffer,
    size_t buffer_size) {
    // Make sure the file supports reading and seeking.
    mp_get_stream_raise(file, MP_STREAM_OP_READ | MP_STREAM_OP_IOCTL);

    // Load the wave
    self->file = file;
    uint8_t chunk_header[16];
    wavefile_seek(file, 0, MP_SEEK_SET);
    wavefile_read_exactly(file, chunk_header, 16);
    if (memcmp(chunk_header, "RIFF", 4) != 0 ||
        memcmp(chunk_header + 8, "WAVEfmt ", 8) != 0) {
        mp_arg_error_invalid(MP_QSTR_file);
    }
    uint32_t format_size;
    wavefile_read_exactly(file, &format_size, 4);
    // A PCM format chunk is at least 16 bytes. A shorter one would leave the
    // fields after it uninitialized.
    if (format_size < 16 || format_size > sizeof(struct wave_format_chunk)) {
        mp_raise_ValueError(MP_ERROR_TEXT("Invalid format chunk size"));
    }
    struct wave_format_chunk format;
    wavefile_read_exactly(file, &format, format_size);

    uint16_t audio_format = format.audio_format;
    if (format_size == 40 && audio_format == WAVE_FORMAT_EXTENSIBLE) {
        audio_format = format.extended_audio_format;
    }
    self->ulaw = audio_format == WAVE_FORMAT_MULAW;

    if ((audio_format != WAVE_FORMAT_PCM && !self->ulaw) ||
        format.num_channels < 1 || format.num_channels > 2 ||
        format.sample_rate == 0 ||
        (format.bits_per_sample != 8 && (format.bits_per_sample != 16 || self->ulaw)) ||
        (format_size == 18 && format.extra_params != 0) ||
        (format_size == 40 &&
         (format.audio_format != WAVE_FORMAT_EXTENSIBLE ||
          format.valid_bits_per_sample != format.bits_per_sample))) {
        mp_raise_ValueError(MP_ERROR_TEXT("Format not supported"));
    }
    // Get the sample_rate
    self->base.sample_rate = format.sample_rate;
    self->base.channel_count = format.num_channels;
    self->base.bits_per_sample = self->ulaw ? 16 : format.bits_per_sample;
    self->base.samples_signed = self->base.bits_per_sample > 8;
    self->base.max_buffer_length = 512;
    self->base.single_buffer = false;

    uint8_t chunk_tag[4];
    uint32_t chunk_length;
    bool found_data_chunk = false;

    while (!found_data_chunk) {
        wavefile_read_exactly(file, chunk_tag, 4);
        if (memcmp((uint8_t *)chunk_tag, "data", 4) == 0) {
            found_data_chunk = true;
        }

        wavefile_read_exactly(file, &chunk_length, 4);

        if (!found_data_chunk) {
            // RIFF chunks are padded to an even length, and the pad byte is not
            // counted in chunk_length.
            mp_off_t current_position = wavefile_seek(file, 0, MP_SEEK_CUR);
            wavefile_seek(file, current_position + chunk_length + (chunk_length & 1), MP_SEEK_SET);
        }
    }

    self->file_length = chunk_length;
    self->data_start = wavefile_seek(file, 0, MP_SEEK_CUR);

    // Try to allocate two buffers, one will be loaded from file and the other
    // DMAed to DAC.
    if (buffer_size) {
        // buffer_size is a multiple of 8 (checked by the binding) so each half can be padded in place.
        self->len = buffer_size / 2;
        self->buffer = buffer;
        self->second_buffer = buffer + self->len;
    } else {
        self->len = 256;
        self->buffer = m_malloc_without_collect(self->len);
        if (self->buffer == NULL) {
            common_hal_audioio_wavefile_deinit(self);
            m_malloc_fail(self->len);
        }

        self->second_buffer = m_malloc_without_collect(self->len);
        if (self->second_buffer == NULL) {
            common_hal_audioio_wavefile_deinit(self);
            m_malloc_fail(self->len);
        }
    }
}

void common_hal_audioio_wavefile_deinit(audioio_wavefile_obj_t *self) {
    self->buffer = NULL;
    self->second_buffer = NULL;
    audiosample_mark_deinit(&self->base);
}

void audioio_wavefile_reset_buffer(audioio_wavefile_obj_t *self,
    bool single_channel_output,
    uint8_t channel) {
    if (single_channel_output && channel == 1) {
        return;
    }
    // We don't reset the buffer index in case we're looping and we have an odd number of buffer
    // loads
    self->bytes_remaining = self->file_length;
    wavefile_seek(self->file, self->data_start, MP_SEEK_SET);
    self->read_count = 0;
    self->left_read_count = 0;
    self->right_read_count = 0;
}

audioio_get_buffer_result_t audioio_wavefile_get_buffer(audioio_wavefile_obj_t *self,
    bool single_channel_output,
    uint8_t channel,
    uint8_t **buffer,
    uint32_t *buffer_length) {
    if (!single_channel_output) {
        channel = 0;
    }

    uint32_t channel_read_count = self->left_read_count;
    if (channel == 1) {
        channel_read_count = self->right_read_count;
    }

    bool need_more_data = self->read_count == channel_read_count;

    if (self->bytes_remaining == 0 && need_more_data) {
        *buffer = NULL;
        *buffer_length = 0;
        return GET_BUFFER_DONE;
    }

    if (need_more_data) {
        // Each u-law byte becomes a 16-bit sample, so load half a buffer.
        uint32_t num_bytes_to_load = self->ulaw ? self->len / 2 : self->len;
        if (num_bytes_to_load > self->bytes_remaining) {
            num_bytes_to_load = self->bytes_remaining;
        }
        mp_uint_t length_read;
        if (self->buffer_index % 2 == 1) {
            *buffer = self->second_buffer;
        } else {
            *buffer = self->buffer;
        }
        int errcode = 0;
        // Load u-law data into the second half of the buffer, so that it can be decoded in place.
        uint8_t *load_buffer = self->ulaw ? *buffer + self->len / 2 : *buffer;
        length_read = mp_stream_rw(self->file, load_buffer, num_bytes_to_load, &errcode, MP_STREAM_RW_ONCE);
        if (errcode != 0 || length_read != num_bytes_to_load) {
            return GET_BUFFER_ERROR;
        }
        self->bytes_remaining -= length_read;
        if (self->ulaw) {
            // The output never overtakes the input, because the input starts half a buffer ahead.
            int16_t *samples = (int16_t *)(void *)*buffer;
            for (uint32_t i = 0; i < length_read; i++) {
                samples[i] = ulaw_decode(load_buffer[i]);
            }
            length_read *= sizeof(int16_t);
        }
        // Pad the last buffer to word align it.
        if (self->bytes_remaining == 0 && length_read % sizeof(uint32_t) != 0) {
            uint32_t pad = sizeof(uint32_t) - length_read % sizeof(uint32_t);
            length_read += pad;
            if (self->base.bits_per_sample == 8) {
                for (uint32_t i = 0; i < pad; i++) {
                    ((uint8_t *)(*buffer))[length_read / sizeof(uint8_t) - i - 1] = 0x80;
                }
            } else if (self->base.bits_per_sample == 16) {
                // We know the buffer is aligned because we allocated it onto the heap ourselves.
                #pragma GCC diagnostic push
                #pragma GCC diagnostic ignored "-Wcast-align"
                ((int16_t *)(*buffer))[length_read / sizeof(int16_t) - 1] = 0;
                #pragma GCC diagnostic pop
            }
        }
        *buffer_length = length_read;
        if (self->buffer_index % 2 == 1) {
            self->second_buffer_length = length_read;
        } else {
            self->buffer_length = length_read;
        }
        self->buffer_index += 1;
        self->read_count += 1;
    }

    uint32_t buffers_back = self->read_count - 1 - channel_read_count;
    if ((self->buffer_index - buffers_back) % 2 == 0) {
        *buffer = self->second_buffer;
        *buffer_length = self->second_buffer_length;
    } else {
        *buffer = self->buffer;
        *buffer_length = self->buffer_length;
    }

    if (channel == 0) {
        self->left_read_count += 1;
    } else if (channel == 1) {
        self->right_read_count += 1;
        *buffer = *buffer + self->base.bits_per_sample / 8;
    }

    return self->bytes_remaining == 0 ? GET_BUFFER_DONE : GET_BUFFER_MORE_DATA;
}
