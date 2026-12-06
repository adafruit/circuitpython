// This file is part of the CircuitPython project: https://circuitpython.org
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Vladimir Smitka
//
// SPDX-License-Identifier: MIT

#include "smp_crypto.h"

#include <stdbool.h>
#include <string.h>

#include "shared-module/aesio/aes.h"

// AES takes its key and block most significant byte first: SMP's values are turned around on the
// way in and out, as Zephyr's bt_encrypt_le() does.
static void _reverse(uint8_t *out, const uint8_t *in, size_t len) {
    for (size_t i = 0; i < len; i++) {
        out[i] = in[len - 1 - i];
    }
}

void smp_e(const uint8_t key[16], const uint8_t data[16], uint8_t out[16]) {
    uint8_t k[16], block[16];
    _reverse(k, key, 16);
    _reverse(block, data, 16);
    struct AES_ctx ctx;
    AES_init_ctx(&ctx, k, AES_KEYLEN128);
    AES_ECB_encrypt(&ctx, block);
    _reverse(out, block, 16);
}

static void _xor(uint8_t out[16], const uint8_t a[16], const uint8_t b[16]) {
    for (int i = 0; i < 16; i++) {
        out[i] = a[i] ^ b[i];
    }
}

void smp_c1(const uint8_t k[16], const uint8_t r[16], const uint8_t preq[7], const uint8_t prsp[7],
    uint8_t iat, const uint8_t ia[6], uint8_t rat, const uint8_t ra[6], uint8_t out[16]) {
    // p1 = prsp || preq || rat || iat, p2 = padding || ia || ra (most significant first).
    uint8_t p1[16], p2[16] = { 0 }, t[16];
    p1[0] = iat;
    p1[1] = rat;
    memcpy(p1 + 2, preq, 7);
    memcpy(p1 + 9, prsp, 7);
    memcpy(p2, ra, 6);
    memcpy(p2 + 6, ia, 6);
    // c1 = e(k, e(k, r XOR p1) XOR p2)
    _xor(t, r, p1);
    smp_e(k, t, t);
    _xor(t, t, p2);
    smp_e(k, t, out);
}

void smp_s1(const uint8_t k[16], const uint8_t r1[16], const uint8_t r2[16], uint8_t out[16]) {
    // r' = r1' || r2': the least significant halves, r1's on top.
    uint8_t r[16];
    memcpy(r, r2, 8);
    memcpy(r + 8, r1, 8);
    smp_e(k, r, out);
}

void smp_ah(const uint8_t irk[16], const uint8_t r[3], uint8_t out[3]) {
    // ah = e(k, padding || r) mod 2^24
    uint8_t t[16] = { 0 };
    memcpy(t, r, 3);
    smp_e(irk, t, t);
    memcpy(out, t, 3);
}

// ---- LE Secure Connections (Core Vol 3 Part H 2.2.5-2.2.8) ----

void smp_aes_cmac(const uint8_t key[16], const uint8_t *msg, size_t len, uint8_t out[16]) {
    // RFC 4493: the subkeys K1, K2 from L = AES(key, 0), the last block padded with K2 if short.
    struct AES_ctx ctx;
    AES_init_ctx(&ctx, key, AES_KEYLEN128);
    uint8_t k[16] = { 0 };
    AES_ECB_encrypt(&ctx, k);
    const size_t blocks = len == 0 ? 1 : (len + 15) / 16;
    const bool whole = len > 0 && len % 16 == 0;
    for (int n = whole ? 1 : 2; n > 0; n--) {
        const uint8_t carry = k[0] & 0x80;
        for (int i = 0; i < 15; i++) {
            k[i] = (uint8_t)(k[i] << 1 | k[i + 1] >> 7);
        }
        k[15] = (uint8_t)(k[15] << 1) ^ (carry ? 0x87 : 0);
    }
    uint8_t x[16] = { 0 };
    for (size_t b = 0; b < blocks; b++) {
        const size_t at = b * 16, n = len - at < 16 ? len - at : 16;
        for (size_t i = 0; i < 16; i++) {
            uint8_t m = i < n ? msg[at + i] : i == n ? 0x80 : 0;
            x[i] ^= b + 1 == blocks ? m ^ k[i] : m;
        }
        AES_ECB_encrypt(&ctx, x);
    }
    memcpy(out, x, 16);
}

// AES-CMAC of a key and message given least significant byte first, as SMP's values are.
static void _cmac_le(const uint8_t key[16], const uint8_t *msg, size_t len, uint8_t out[16]) {
    uint8_t k[16], m[65], mac[16];
    _reverse(k, key, 16);
    _reverse(m, msg, len);
    smp_aes_cmac(k, m, len, mac);
    _reverse(out, mac, 16);
}

void smp_f4(const uint8_t u[32], const uint8_t v[32], const uint8_t x[16], uint8_t z, uint8_t out[16]) {
    // U || V || Z, most significant first.
    uint8_t m[65];
    m[0] = z;
    memcpy(m + 1, v, 32);
    memcpy(m + 33, u, 32);
    _cmac_le(x, m, sizeof(m), out);
}

void smp_f5(const uint8_t w[32], const uint8_t n1[16], const uint8_t n2[16], const uint8_t a1[7],
    const uint8_t a2[7], uint8_t mackey[16], uint8_t ltk[16]) {
    static const uint8_t salt[16] = {
        0xbe, 0x83, 0x60, 0x5a, 0xdb, 0x0b, 0x37, 0x60, 0x38, 0xa5, 0xf5, 0xaa, 0x91, 0x83, 0x88, 0x6c
    };
    uint8_t t[16], m[53];
    _cmac_le(salt, w, 32, t);
    // Counter || "btle" || N1 || N2 || A1 || A2 || 256, most significant first.
    m[0] = 0x00;
    m[1] = 0x01;
    memcpy(m + 2, a2, 7);
    memcpy(m + 9, a1, 7);
    memcpy(m + 16, n2, 16);
    memcpy(m + 32, n1, 16);
    memcpy(m + 48, "eltb", 4);
    m[52] = 0;
    _cmac_le(t, m, sizeof(m), mackey);
    m[52] = 1;
    _cmac_le(t, m, sizeof(m), ltk);
}

void smp_f6(const uint8_t w[16], const uint8_t n1[16], const uint8_t n2[16], const uint8_t r[16],
    const uint8_t iocap[3], const uint8_t a1[7], const uint8_t a2[7], uint8_t out[16]) {
    // N1 || N2 || R || IOcap || A1 || A2, most significant first.
    uint8_t m[65];
    memcpy(m, a2, 7);
    memcpy(m + 7, a1, 7);
    memcpy(m + 14, iocap, 3);
    memcpy(m + 17, r, 16);
    memcpy(m + 33, n2, 16);
    memcpy(m + 49, n1, 16);
    _cmac_le(w, m, sizeof(m), out);
}
