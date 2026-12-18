#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* One MIDI 1.0 channel message, with its original BLE timestamp (0..8191 ms). */
typedef struct {
    uint16_t timestamp_ms;
    uint8_t status;
    uint8_t data1;
    uint8_t data2;
} midi_event_t;

typedef void (*midi_handler_t)(const midi_event_t *event, void *context);

/* Decode one complete GATT notification. Events are delivered synchronously.
 * A malformed tail returns false without emitting a partial channel message. */
bool ble_midi_decode(const uint8_t *packet, size_t size, midi_handler_t emit, void *context);
void midi_format(char *line, size_t capacity, const midi_event_t *event);
