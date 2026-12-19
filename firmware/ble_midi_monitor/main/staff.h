#pragma once
#include "live_notes.h"

typedef struct {
    int x, y;
    bool sharp, treble;
} staff_pitch_t;

typedef struct {
    int gap;       // staff line spacing, pixels
    int treble_y;  // top (F5) line
    int bass_y;    // top (A3) line
    staff_pitch_t pitch[8];
} staff_layout_t;

staff_layout_t staff_layout(const live_snapshot_t *group, bool plain);
void staff_draw(uint8_t *pixels, const live_snapshot_t *group, bool plain);
void pitch_name(char out[6], uint8_t midi);
