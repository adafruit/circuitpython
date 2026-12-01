// This file is part of the CircuitPython project: https://circuitpython.org
//
// SPDX-FileCopyrightText: Copyright (c) 2018 Scott Shawcroft for Adafruit Industries
//
// SPDX-License-Identifier: MIT

#include "supervisor/shared/translate/translate.h"
#include "py/qstr.h"

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#ifndef NO_QSTR
#include "genhdr/compressed_translations.generated.h"
#endif

#include "py/misc.h"
#include "py/mpprint.h"
#include "supervisor/shared/serial.h"

void serial_write_compressed(mp_rom_error_text_t compressed) {
    mp_printf(MP_PYTHON_PRINTER, "%S", compressed);
}

extern const uint8_t translation_blob[];

static void get_word(int n, const uint8_t **pos, const uint8_t **end) {
    int len = minlen;
    int i = 0;
    *pos = words;
    while (wlencount[i] <= n) {
        n -= wlencount[i];
        *pos += len * wlencount[i];
        i++;
        len++;
    }
    *pos += len * n;
    *end = *pos + len;
}

// Where the decoded bytes go. With out == NULL they are only counted.
typedef struct {
    char *out;
    size_t len;
    uint8_t last;
} sink_t;

static void put_byte(sink_t *s, unsigned c) {
    if (s->out) {
        s->out[s->len] = c;
    }
    s->len++;
    s->last = c;
}

// UTF-8 encode a code point from the Basic Multilingual Plane (U+0000 to U+FFFF).
static void put_char(sink_t *s, unsigned u) {
    if (u >= 0x80) {
        if (u >= 0x800) {
            put_byte(s, 0xe0 | (u >> 12));
            put_byte(s, 0x80 | ((u >> 6) & 0x3f));
        } else {
            put_byte(s, 0xc0 | (u >> 6));
        }
        u = 0x80 | (u & 0x3f);
    }
    put_byte(s, u);
}

static void put_symbol(sink_t *s, unsigned u) {
    if (word_start <= u && u <= word_end) {
        const uint8_t *pos, *end;
        get_word(u - word_start, &pos, &end);
        // entries in the words table do not contain words themselves, so
        // this adds at most 1 level of recursive call
        for (; pos < end; pos++) {
            put_symbol(s, *pos);
        }
        return;
    }
    // alphabet_size is a compile-time constant; the test folds away when it is 0.
    if (alphabet_size > 0 && u >= 0x80 && u < 0x80 + alphabet_size) {
        u = alphabet[u - 0x80];
    }
    put_char(s, u);
}

// The Huffman table used for the next symbol depends on the class of the last
// byte written. Classifying the last byte is the same as classifying the last
// code point: every byte of a multi-byte UTF-8 sequence is >= 0x80.
// This must match base_class() in py/maketranslationdata.py.
static translation_class_t base_class(uint8_t last) {
    if (last == ' ') {
        return CLASS_START_OR_SPACE;
    }
    if (last >= 'a' && last <= 'z') {
        return CLASS_LOWER;
    }
    if (last >= 'A' && last <= 'Z') {
        return CLASS_UPPER;
    }
    if (last >= '0' && last <= '9') {
        return CLASS_DIGIT;
    }
    if (last == '%') {
        return CLASS_PERCENT;
    }
    if (last >= 0x80) {
        return CLASS_NON_ASCII;
    }
    return CLASS_OTHER;
}

typedef struct {
    const uint8_t *ptr;
    uint8_t bit;
} bitstream_state_t;

static bool next_bit(bitstream_state_t *st) {
    bool r = *st->ptr & st->bit;
    st->bit >>= 1;
    if (!st->bit) {
        st->bit = 0x80;
        st->ptr++;
    }
    return r;
}

static int get_nbits(bitstream_state_t *st, int n) {
    int r = 0;
    while (n--) {
        r = (r << 1) | next_bit(st);
    }
    return r;
}

// Decode message number `compressed` (1-based) into out, or only count its
// bytes when out is NULL. Returns the length without the trailing NUL.
//
// Each blob entry is a size byte, then that many bytes of Huffman-coded
// symbols. The uncompressed length is not stored, so the end of the message
// is marked another way: the generator fills the unused bits of the last byte
// with the first bits of a code that is longer than those bits. When the
// decoder reaches them, it reads a symbol that runs past the end of the data
// (into the next entry, or the zero bytes after the blob). That symbol is not
// part of the message, so it is dropped and decoding stops. A symbol that
// ends exactly at the end of the data is still part of the message.
//
// Callers that need the length first call this with out == NULL, so a
// message is decoded twice.
static size_t decode(mp_rom_error_text_t compressed, char *out) {
    const uint8_t *p = translation_blob;
    for (size_t n = (uintptr_t)compressed; --n;) {
        p += *p + 1;
    }
    const uint8_t *end = p + 1 + *p;
    bitstream_state_t b = {
        .ptr = p + 1,
        .bit = 0x80,
    };
    // The start of a string is classed like a space.
    sink_t s = { .out = out, .len = 0, .last = ' ' };

    while (b.ptr < end) {
        uint8_t cls = class_map[base_class(s.last)];
        const uint8_t *len_row = lengths + cls * LENGTHS_ROW;

        uint32_t bits = 0;
        uint8_t bit_length = 0;
        uint32_t max_code = len_row[0];
        uint32_t searched_length = len_row[0];
        while (true) {
            bits = (bits << 1) | next_bit(&b);
            bit_length += 1;
            if (max_code > 0 && bits < max_code) {
                break;
            }
            max_code = (max_code << 1) + len_row[bit_length];
            searched_length += len_row[bit_length];
        }
        unsigned v = values[values_offset[cls] + searched_length + bits - max_code];
        unsigned extra_bits = 0;
        if (v == SYMBOL_QSTR) {
            extra_bits = translation_qstr_bits;
        } else if (rare_index_count > 0 && v == SYMBOL_RARE_INDEX) {
            extra_bits = rare_index_bits;
        } else if (rare_raw_count > 0 && v == SYMBOL_RARE_RAW) {
            extra_bits = 16;
        }
        unsigned extra = get_nbits(&b, extra_bits);
        if (b.ptr + (b.bit != 0x80) > end) {
            // This symbol started in the padding and ended past the data.
            break;
        }
        if (v == SYMBOL_QSTR) {
            size_t l;
            const byte *d = qstr_data(extra, &l);
            while (l--) {
                put_byte(&s, *d++);
            }
        } else if (rare_index_count > 0 && v == SYMBOL_RARE_INDEX) {
            // A non-ASCII character outside the dense alphabet, by table index.
            put_char(&s, rare_chars[extra]);
        } else if (rare_raw_count > 0 && v == SYMBOL_RARE_RAW) {
            // A non-ASCII character used only once, as a raw code point.
            put_char(&s, extra);
        } else {
            put_symbol(&s, v);
        }
    }
    if (out) {
        out[s.len] = 0;
    }
    return s.len;
}

uint16_t decompress_length(mp_rom_error_text_t compressed) {
    return decode(compressed, NULL) + 1;
}

char *decompress(mp_rom_error_text_t compressed, char *decompressed) {
    decode(compressed, decompressed);
    return decompressed;
}

#if CIRCUITPY_TRANSLATE_OBJECT == 1
#include "supervisor/shared/translate/translate_impl.h"
#endif
