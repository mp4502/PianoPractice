#pragma once

#include "lesson.h"

enum { GUIDE_NO_ERROR = -1 };

typedef struct {
    uint32_t index, total;         // zero-based cursor, total signifies completion
    uint32_t errors, error_groups;
    uint16_t first_error_measure;
    uint16_t matched;             // bit i = already accepted notes[i] of the current group
    int16_t wrong;                // MIDI pitch, or GUIDE_NO_ERROR
    score_step_t target;
} guide_view_t;

typedef struct {
    const lesson_t *lesson;
    guide_view_t view;
    uint32_t first;
    bool missed;
} guide_t;

void guide_begin(guide_t *g, const lesson_t *lesson);
// Start at the first onset of the given group’s measure and stop at its end.
bool guide_measure(guide_t *g, const lesson_t *lesson, uint32_t group);
// Only a new Note On with positive velocity belongs here. Returns true when
// the target, accepted pitches or displayed error changed.
bool guide_press(guide_t *g, uint8_t pitch);
// Keep completed groups and the error count, discard a partial chord after input loss.
void guide_interrupt(guide_t *g);
