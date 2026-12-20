#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

enum { CARD_SCORE_MAX_BYTES = 512 * 1024, STEP_NOTES = 10 };
enum { UPPER_F = 1, LOWER_G = 2 }; // departures from a G/F grand staff

// One onset. A duplicated pitch across the two staves only needs one key.
// Bit i of upper is set when notes[i] belongs to the score's upper staff.
typedef struct {
    float beat;
    uint16_t measure, upper; // 0 denotes the pickup, otherwise the numbered bar
    uint8_t count, notes[STEP_NOTES];
    bool grace; // separate attack just before the main note at the same beat
    // Notation is independent of the MIDI numbers used by both matchers.
    uint16_t flats, sharps; // spelling overrides, one bit per sorted pitch
    uint8_t clefs;
    int8_t fifths[2], octaves[2]; // upper, lower
    bool planned; // source octave marks for this attack, including explicit zero
    uint16_t courtesy; // repeat a source accidental already implied by the key
    uint8_t beats, unit; // beats per bar and denominator for the recording clock
    uint8_t actual, normal; // optional tuplet hint, not a multiplier on beat
    uint16_t value; // optional written note denominator, e.g. 32 for a 32nd
    uint8_t dots, value_staff; // 0 for the whole attack, 1 upper, 2 lower
} score_step_t;

typedef struct {
    char title[97];
    bool pickup;
    uint16_t bpm, measures; // total records including a possible pickup
    uint32_t groups;
} card_score_t;

// Reads one version 1 score from the current position, leaving file ownership to the caller.
bool card_score_read(FILE *file, card_score_t *out);

// Optionally materialize the ordered onsets of a selected score. Output steps
// are only usable after the entire document has passed validation.
bool card_score_decode(FILE *file, card_score_t *out, score_step_t *steps, uint32_t capacity);

// Apply the same schema to an incoming upload before touching the card.
bool card_score_validate(const uint8_t *data, size_t length, card_score_t *out);
