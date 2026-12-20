#pragma once

#include "catalog.h"

// Maximum spread from the first attack of a chord.
enum { CHORD_WINDOW_MS = 68 };

typedef struct {
    card_score_t score;
    score_step_t steps[];
} lesson_t;

typedef enum {
    LESSON_OK, LESSON_CHANGED, LESSON_NO_MEMORY, LESSON_IO_ERROR
} lesson_status_t;

// The worker transfers ownership of *out on success. The caller frees it.
lesson_status_t lesson_load(const char *directory, const catalog_entry_t *entry, lesson_t **out);
