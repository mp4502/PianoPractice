#pragma once

#include "practice_log.h"
#include <stdbool.h>
#include <stdint.h>

enum {
    POMO_MIN_FOCUS = 5,
    POMO_MAX_FOCUS = 60,
    POMO_DEFAULT_FOCUS = 25,
    POMO_DEFAULT_BREAK = 5,
};

typedef enum {
    POMO_IDLE = 0,
    POMO_FOCUS = 1,
    POMO_BREAK = 2,
} pomo_phase_t;

enum {
    POMO_EVT_NONE = 0,
    POMO_EVT_DISPLAY = 1 << 0,
    POMO_EVT_LOG_DIRTY = 1 << 1,
    POMO_EVT_FOCUS_DONE = 1 << 2,
    POMO_EVT_BREAK_DONE = 1 << 3,
};

typedef struct {
    pomo_phase_t phase;
    uint16_t focus_min;
    uint16_t break_min;
    uint32_t remaining_sec;
    bool running;
} pomo_view_t;

typedef struct {
    pomo_view_t view;
    uint32_t last_ms;
    uint32_t frac_ms;
} pomo_t;

void pomo_init(pomo_t *p);
void pomo_adjust_focus(pomo_t *p, int delta_min);
void pomo_toggle(pomo_t *p, uint32_t now_ms);
// Stop current focus/break session early. Elapsed seconds are already logged incrementally.
void pomo_stop(pomo_t *p);
// Advance timer using monotonic ms. Returns POMO_EVT_* bitmask.
unsigned pomo_tick(pomo_t *p, uint32_t now_ms, practice_log_t *log);
