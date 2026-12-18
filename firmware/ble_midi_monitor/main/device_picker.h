#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define MAX_DEVICES 32

typedef struct {
    uint8_t type;
    uint8_t bytes[6];
} device_id_t;

typedef struct {
    device_id_t id;
    int8_t rssi;
    char name[32];
    bool complete_name;
    bool connectable;
    bool midi_service;
} device_t;

typedef struct {
    device_t devices[MAX_DEVICES];
    size_t count, visible;
    bool full;
} device_picker_t;

// An active scan may report the name and service in separate packets.
void picker_observe(device_picker_t *p, device_id_t id, int8_t rssi,
                    bool connectable, bool midi_service, const uint8_t *name,
                    size_t name_len, bool complete_name);
// Freeze ordering once per scan. "All" only reveals additional rows.
void picker_finish(device_picker_t *p);
const device_t *picker_find(const device_picker_t *p, device_id_t id);
const device_t *picker_select(const device_picker_t *p, unsigned number);
