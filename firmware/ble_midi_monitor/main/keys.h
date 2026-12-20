#pragma once
#include "live_notes.h"

// A 512 byte ATT value cannot contain more than 255 two-byte running-status attacks.
enum { MAX_ATTACKS = 255 };

typedef struct {
    uint32_t take, ms;
    uint8_t pitch;
} key_press_t;

typedef struct {
    uint16_t ticks[MAX_ATTACKS];
    uint8_t pitch[MAX_ATTACKS];
    unsigned count;
} attacks_t;

// Keep the entire ordered batch until the packet has passed validation.
// Live display snapshots alone lose short releases and repeated pitches.
bool keys_decode(live_notes_t *notes, attacks_t *attacks, const uint8_t *data, size_t len,
                 midi_handler_t debug, void *context);
key_press_t keys_press(const attacks_t *attacks, unsigned index, uint32_t take, uint32_t rx_ms);
