#pragma once

#include "lesson.h"

typedef struct {
    uint32_t index, total;        // zero-based cursor across lesson->steps
    uint16_t measure_pos;         // zero-based ordinal among measures that have onsets
    uint16_t measure_count;       // total distinct measures with onsets
    bool unfolded;                // show sounding register without octave line
    score_step_t target;
} browse_view_t;

typedef struct {
    const lesson_t *lesson;
    browse_view_t view;
} browse_t;

typedef struct {
    uint16_t measure;             // 0 = pickup, otherwise score measure number
    uint16_t pos, count;          // 0-based ordinal among playable measures
    uint32_t group;               // 0-based first onset group in this measure
} browse_jump_t;

void browse_begin(browse_t *b, const lesson_t *lesson);
bool browse_step(browse_t *b, int delta);
void browse_toggle_octaves(browse_t *b);
browse_jump_t browse_jump_at(const browse_t *b, uint16_t pos);
browse_jump_t browse_jump_step(const browse_t *b, uint16_t pos, int delta);
bool browse_jump_apply(browse_t *b, uint16_t pos);
