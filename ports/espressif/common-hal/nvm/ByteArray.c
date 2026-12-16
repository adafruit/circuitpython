// This file is part of the CircuitPython project: https://circuitpython.org
//
// SPDX-FileCopyrightText: Copyright (c) 2020 microDev
//
// SPDX-License-Identifier: MIT

#include <string.h>

#include "common-hal/nvm/ByteArray.h"
#include "shared-bindings/nvm/ByteArray.h"
#include "bindings/espidf/__init__.h"

#include "py/runtime.h"
#include "py/gc.h"
#include "nvs_flash.h"

uint32_t common_hal_nvm_bytearray_get_length(const nvm_bytearray_obj_t *self) {
    return self->len;
}

static void get_nvs_handle(nvs_handle_t *nvs_handle) {
    // Initialize NVS
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        // NVS partition was truncated and needs to be erased
        // Retry nvs_flash_init
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }
    ESP_ERROR_CHECK(err);

    // Open NVS handle
    if (nvs_open("CPY", NVS_READWRITE, nvs_handle) != ESP_OK) {
        mp_raise_RuntimeError(MP_ERROR_TEXT("NVS Error"));
    }
}

// Get a copy of the nvm data, zero-filled to at least CIRCUITPY_INTERNAL_NVM_SIZE bytes since
// the stored blob may be shorter. If found is not NULL, it is set to whether a blob is stored.
static esp_err_t get_bytes(nvs_handle_t handle, uint8_t **buf_out, bool *found) {
    size_t size = 0;
    esp_err_t result = nvs_get_blob(handle, "data", NULL, &size);
    bool present = result == ESP_OK;
    if (!present && result != ESP_ERR_NVS_NOT_FOUND) {
        *buf_out = NULL;
        return result;
    }
    size_t alloc_size = size > CIRCUITPY_INTERNAL_NVM_SIZE ? size : CIRCUITPY_INTERNAL_NVM_SIZE;
    uint8_t *buf = m_malloc_without_collect(alloc_size);
    memset(buf, 0, alloc_size);
    result = ESP_OK;
    if (present) {
        result = nvs_get_blob(handle, "data", buf, &size);
    }
    if (found != NULL) {
        *found = present;
    }
    *buf_out = buf;
    return result;
}

bool common_hal_nvm_bytearray_set_bytes(const nvm_bytearray_obj_t *self,
    uint32_t start_index, uint8_t *values, uint32_t len) {

    // start nvs
    nvs_handle_t handle;
    get_nvs_handle(&handle);

    // get from flash
    uint8_t *buf = NULL;
    bool found = false;
    esp_err_t result = get_bytes(handle, &buf, &found);
    if (result != ESP_OK) {
        gc_free(buf);
        nvs_close(handle);
        raise_esp_error(result);
    }

    // make our modification
    memcpy(buf + start_index, values, len);

    if (!found) {
        // first write: erase old data, including 6.3.x incompatible data
        result = nvs_erase_all(handle);
        if (result != ESP_OK) {
            gc_free(buf);
            nvs_close(handle);
            raise_esp_error(result);
        }
    }

    // store only up to the last nonzero byte; get_bytes() zero-fills the rest on read, and a
    // small blob leaves room for NVS to keep two copies
    size_t stored_len = CIRCUITPY_INTERNAL_NVM_SIZE;
    while (stored_len > 1 && buf[stored_len - 1] == 0) {
        stored_len--;
    }

    // replace in place: NVS keeps the old copy until the new one is written, so a power loss
    // leaves the old or the new contents
    result = nvs_set_blob(handle, "data", buf, stored_len);
    if (result == ESP_ERR_NVS_NOT_ENOUGH_SPACE && found) {
        // two copies don't fit (most of nvm is in use): erase first, which is not power-loss safe
        result = nvs_erase_all(handle);
        if (result == ESP_OK) {
            result = nvs_set_blob(handle, "data", buf, stored_len);
        }
    }
    if (result != ESP_OK) {
        gc_free(buf);
        nvs_close(handle);
        raise_esp_error(result);
    }

    result = nvs_commit(handle);
    if (result != ESP_OK) {
        gc_free(buf);
        nvs_close(handle);
        raise_esp_error(result);
    }

    // close nvs
    gc_free(buf);
    nvs_close(handle);
    return true;
}

void common_hal_nvm_bytearray_get_bytes(const nvm_bytearray_obj_t *self,
    uint32_t start_index, uint32_t len, uint8_t *values) {

    // start nvs
    nvs_handle_t handle;
    get_nvs_handle(&handle);

    // get from flash
    uint8_t *buf;
    esp_err_t result = get_bytes(handle, &buf, NULL);
    if (result != ESP_OK) {
        gc_free(buf);
        nvs_close(handle);
        raise_esp_error(result);
    }

    // copy the subset of data requested
    memcpy(values, buf + start_index, len);

    // close nvs
    gc_free(buf);
    nvs_close(handle);
}
