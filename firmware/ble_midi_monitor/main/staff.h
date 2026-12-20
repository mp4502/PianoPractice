#pragma once
#include "live_notes.h"
#include "guide.h"

enum { ACC_FLAT=-1, ACC_NATURAL=0, ACC_SHARP=1, ACC_NONE=2 };
typedef struct {
    int x, y;
    int accidental;
    bool upper;
} staff_pitch_t;

// Positive signs are above the staff (8va, 15ma), negative below (8vb, 15mb).
// They change only the written position. The sounding pitch remains unchanged.
typedef struct {
    int octaves, y;
} octave_mark_t;

enum { STAFF_UPPER = 1, STAFF_LOWER = 2, STAFF_BOTH = 3 };
typedef struct {
    unsigned visible;
    octave_mark_t upper_mark, lower_mark;
    int gap;       // staff line spacing, pixels
    int upper_y, lower_y; // y of the top line in each row
    uint8_t clefs;
    int8_t fifths[2];
    staff_pitch_t pitch[STEP_NOTES];
} staff_layout_t;

staff_layout_t staff_layout(const live_snapshot_t *group, bool plain);
void staff_draw(uint8_t *pixels, const live_snapshot_t *group, bool plain);
void pitch_name(char out[6], uint8_t midi);
void spelled_name(char out[6], uint8_t midi, int alter);
staff_layout_t staff_target_layout(const score_step_t *step, bool plain);
void staff_target(uint8_t *pixels, const score_step_t *step, uint16_t matched, bool plain);

// One shared grand staff. Accepted notes are hollow on each side.
enum { COMPARE_DIVIDER = 113 };
typedef struct {
    staff_layout_t expected, actual;
    uint16_t matched; // bits in the sorted actual column
    score_step_t played;
} staff_comparison_t;
staff_comparison_t staff_compare_layout(const guide_view_t *v, bool plain);
score_step_t staff_compare(uint8_t *pixels, const guide_view_t *v, bool plain);
