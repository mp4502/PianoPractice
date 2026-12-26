#pragma once

#include "catalog.h"
#include "practice_log.h"
#include <stdbool.h>

typedef struct {
    char ssid[20];
    char password[16];
    char address[16];
} transfer_info_t;

typedef struct {
    void (*snapshot)(practice_log_t *out);
    void (*sync_time)(int year, int month, int day, int hour, int min, int sec);
} transfer_log_hooks_t;

void transfer_set_log_hooks(transfer_log_hooks_t hooks);

// Start a temporary Wi-Fi access point and local HTTP upload page.
// The catalog stays owned by the SD card task until transfer_stop returns.
bool transfer_start(catalog_t *catalog, transfer_info_t *out);
void transfer_stop(void);
