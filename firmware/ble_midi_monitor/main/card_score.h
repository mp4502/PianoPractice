#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

enum { CARD_SCORE_MAX_BYTES = 512 * 1024, STEP_NOTES = 10 };

// One onset. A duplicated pitch across the two staves only needs one key.
// Bit i of upper is set when notes[i] belongs to the score's upper staff.
typedef struct {
    float beat;
    uint16_t measure, upper;
    uint8_t count, notes[STEP_NOTES];
    bool grace; // separate attack just before the main note at the same beat
} score_step_t;

typedef struct {
    char title[97];
    uint16_t bpm, measures;
    uint32_t groups;
} card_score_t;

// Reads one version 1 score from the current position, leaving file ownership to the caller.
bool card_score_read(FILE *file, card_score_t *out);

// Optionally materialize the ordered onsets of a selected score. Output steps
// are only usable after the entire document has passed validation.
bool card_score_decode(FILE *file, card_score_t *out, score_step_t *steps, uint32_t capacity);

// Apply the same schema to an incoming upload before touching the card.
bool card_score_validate(const uint8_t *data, size_t length, card_score_t *out);
