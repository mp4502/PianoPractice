#pragma once

#include "ble_midi.h"

typedef struct {
    uint8_t notes[8];  // Ascending. For larger groups keep the four lowest and four highest.
    uint8_t count;     // Entries in notes[].
    uint8_t total;     // Distinct pitches before clipping.
    bool held;         // False when showing the last attack after all notes have ended.
    bool sustain;      // At least one channel has its damper pedal down.
} live_snapshot_t;

// Each pitch has one bit per MIDI channel. A zero initializer starts a new session.
typedef struct {
    uint16_t pressed[128];
    uint16_t sounding[128];
    uint16_t pedals;
    live_snapshot_t last_attack;
} live_notes_t;

void live_notes_reset(live_notes_t *state);
void live_notes_apply(live_notes_t *state, const midi_event_t *event);
live_snapshot_t live_notes_snapshot(const live_notes_t *state);
