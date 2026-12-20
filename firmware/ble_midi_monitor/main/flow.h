#pragma once
#include "lesson.h"

// Intentionally match the per-onset grading used by compare.js.
enum { FLOW_NO_NOTE = 255, FLOW_MAX_GROUPS = 5000,
       FLOW_MAX_CELLS = 5000000 };

typedef struct flow flow_t;
typedef enum { FLOW_OK, FLOW_EMPTY, FLOW_TOO_LONG, FLOW_MEMORY } flow_status_t;
typedef struct {
    uint32_t wrong, missing, extra;
    uint16_t expected, played;
} flow_summary_t;

typedef struct {
    uint16_t group;          // zero-based anchor within the original lesson
    uint8_t want, got;       // FLOW_NO_NOTE marks a missing side
    int8_t position;         // -1 before, +1 after, 0 on the anchor
} flow_issue_t;

typedef struct {
    flow_summary_t summary;
    uint32_t cursor;
    flow_issue_t issue;
    uint16_t measure;
    float beat;
    bool grace, has_issue; // a valid issue can be in the pickup (measure zero)
    int8_t want_alter;
} flow_view_t;

// A recording owns its reference copy. It is safe to leave the screen or
// release the loaded lesson while a background comparison runs.
flow_status_t flow_begin(const lesson_t *lesson, flow_t **out);
flow_status_t flow_press(flow_t *f, uint8_t pitch, uint32_t ms);
flow_status_t flow_compare(flow_t *f);
flow_view_t flow_view(const flow_t *f, uint32_t cursor);
void flow_free(flow_t *f);
