#pragma once
#include "catalog.h"

typedef enum {
    STORE_OK, STORE_INVALID, STORE_DUPLICATE, STORE_FULL, STORE_IO_ERROR
} store_status_t;

// The HTTP server has sole access to the mounted card for this session.
// There is no client-specified path and no overwrite or delete operation.
bool score_store_full(const catalog_t *library);
store_status_t score_store_add(const char *directory, catalog_t *library,
                               const uint8_t *data, size_t size);
