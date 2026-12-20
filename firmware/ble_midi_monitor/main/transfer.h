#pragma once
#include "catalog.h"

typedef struct {
    char ssid[16], password[13], address[16];
} transfer_info_t;

// Called only by the SD worker. While active the HTTP task alone owns the
// mounted catalog. Stop joins the server before returning ownership.
bool transfer_start(catalog_t *library, transfer_info_t *out);
void transfer_stop(void);
