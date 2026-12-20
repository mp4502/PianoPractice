#pragma once

#include "lesson.h"

enum { GUIDE_NO_ERROR = -1 };

typedef struct {
    uint32_t index, total;         // zero-based cursor, total signifies completion
    uint32_t errors, error_groups;
    uint16_t first_error_measure;
    uint16_t matched;             // bit i = already accepted notes[i] of the current group
    uint8_t wrong[STEP_NOTES];    // distinct wrong pitches in the latest attempt
    uint8_t wrong_count;
    bool unfolded; // show the sounding register without an octave line
    score_step_t target;
} guide_view_t;

typedef struct {
    const lesson_t *lesson;
    guide_view_t view;
    uint32_t first, wrong_ms;
    bool missed;
} guide_t;

void guide_begin(guide_t *g, const lesson_t *lesson);
void guide_toggle_octaves(guide_t *g);
// Start at the first onset of the given group’s measure and stop at its end.
bool guide_measure(guide_t *g, const lesson_t *lesson, uint32_t group);
// Only a new Note On with positive velocity belongs here. Returns true when
// the target, accepted pitches or displayed error changed.
bool guide_press_at(guide_t *g, uint8_t pitch, uint32_t ms);
// A caller without timing treats each press as a separate attempt.
static inline bool guide_press(guide_t *g, uint8_t pitch)
{
    return guide_press_at(g, pitch, g->wrong_ms + CHORD_WINDOW_MS + 1u);
}

static inline int guide_wrong(const guide_view_t *v)
{
    return v->wrong_count ? v->wrong[v->wrong_count - 1] : GUIDE_NO_ERROR;
}
// Keep completed groups and the error count, discard a partial chord after input loss.
void guide_interrupt(guide_t *g);
