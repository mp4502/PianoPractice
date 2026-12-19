#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

enum { CARD_SCORE_MAX_BYTES = 512 * 1024 };

typedef struct {
    char title[97];
    uint16_t bpm, measures;
    uint32_t groups;
} card_score_t;

// Reads one version 1 score from the current position, leaving file ownership to the caller.
bool card_score_read(FILE *file, card_score_t *out);
