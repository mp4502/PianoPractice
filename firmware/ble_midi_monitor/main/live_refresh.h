#pragma once

#include "live_notes.h"

typedef struct {
    live_snapshot_t drawn;
    live_snapshot_t candidate;
    int64_t drawn_ms;
    int64_t first_change_ms;
    int64_t latest_change_ms;
    bool waiting;
} live_refresh_t;

// Use a monotonic millisecond clock. Reset after drawing a new page.
void live_refresh_reset(live_refresh_t *r, const live_snapshot_t *drawn, int64_t now_ms);

// A true result commits the latest snapshot. The caller should draw it now.
bool live_refresh_due(live_refresh_t *r, const live_snapshot_t *current, int64_t now_ms);
