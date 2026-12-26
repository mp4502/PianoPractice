#pragma once

#include "ble_midi.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum {
    MIDI_MON_MAX_BYTES = 12,
    MIDI_MON_ROWS = 3,
};

typedef struct {
    uint32_t seq;
    uint32_t rx_ms;
    uint16_t raw_len;
    uint8_t raw[MIDI_MON_MAX_BYTES];
    bool valid;
    uint8_t event_count;
    midi_event_t first;
} midi_mon_entry_t;

typedef struct {
    uint32_t packets;
    uint32_t errors;
    bool paused;
    uint8_t count;
    midi_mon_entry_t rows[MIDI_MON_ROWS]; // [0] is the newest captured packet
} midi_mon_view_t;

void midi_mon_reset(midi_mon_view_t *m);
void midi_mon_toggle_pause(midi_mon_view_t *m);
void midi_mon_decode_entry(midi_mon_entry_t *out, const uint8_t *data, size_t len, uint32_t rx_ms);
void midi_mon_push_entry(midi_mon_view_t *m, const midi_mon_entry_t *entry);
void midi_mon_record_packet(midi_mon_view_t *m, const uint8_t *data, size_t len, uint32_t rx_ms);
void midi_mon_format_hex(char *out, size_t cap, const midi_mon_entry_t *e, unsigned max_bytes);
void midi_mon_format_summary(char *out, size_t cap, const midi_mon_entry_t *e);
