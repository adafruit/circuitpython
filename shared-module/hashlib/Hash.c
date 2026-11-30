// This file is part of the CircuitPython project: https://circuitpython.org
//
// SPDX-FileCopyrightText: Copyright (c) 2022 Scott Shawcroft for Adafruit Industries
//
// SPDX-License-Identifier: MIT

#include "shared-bindings/hashlib/Hash.h"
#include "shared-module/hashlib/__init__.h"

#include "psa/crypto.h"

bool common_hal_hashlib_hash_deinited(hashlib_hash_obj_t *self) {
    return self->hash_alg == 0;
}

mp_obj_t common_hal_hashlib_hash_deinit(mp_obj_t self_in) {
    hashlib_hash_obj_t *self = MP_OBJ_TO_PTR(self_in);
    if (!common_hal_hashlib_hash_deinited(self)) {
        psa_hash_abort(&self->hash_op);
        self->hash_alg = 0;
    }
    return mp_const_none;
}

void common_hal_hashlib_hash_update(hashlib_hash_obj_t *self, const uint8_t *data, size_t datalen) {
    psa_hash_update(&self->hash_op, data, datalen);
}

void common_hal_hashlib_hash_digest(hashlib_hash_obj_t *self, uint8_t *data, size_t datalen) {
    if (datalen < common_hal_hashlib_hash_get_digest_size(self)) {
        return;
    }
    // Clone the operation so we can continue to update or get digest again.
    psa_hash_operation_t clone = PSA_HASH_OPERATION_INIT;
    psa_hash_clone(&self->hash_op, &clone);
    size_t hash_len;
    psa_hash_finish(&clone, data, datalen, &hash_len);
}

size_t common_hal_hashlib_hash_get_digest_size(hashlib_hash_obj_t *self) {
    return PSA_HASH_LENGTH(self->hash_alg);
}
