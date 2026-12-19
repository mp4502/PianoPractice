#include "live_refresh.h"

#include <string.h>

enum { STABLE_MS = 100, MAX_WAIT_MS = 400, MIN_INTERVAL_MS = 650 };

static bool same_picture(const live_snapshot_t *a, const live_snapshot_t *b)
{
    // Releasing a chord leaves its notes on the screen. Ignore held and unused slots.
    return a->count == b->count && a->total == b->total && a->sustain == b->sustain &&
           !memcmp(a->notes, b->notes, a->count);
}

void live_refresh_reset(live_refresh_t *r, const live_snapshot_t *drawn, int64_t now_ms)
{
    *r = (live_refresh_t){.drawn = *drawn, .drawn_ms = now_ms};
}

bool live_refresh_due(live_refresh_t *r, const live_snapshot_t *current, int64_t now_ms)
{
    if (same_picture(&r->drawn, current)) {
        r->waiting = false;
        return false;
    }
    if (!r->waiting) {
        r->first_change_ms = now_ms;
    }
    if (!r->waiting || !same_picture(&r->candidate, current)) {
        r->waiting = true;
        r->candidate = *current;
        r->latest_change_ms = now_ms;
    }

    // Gather staggered chord notes, but don't wait indefinitely during a run.
    if (now_ms - r->latest_change_ms < STABLE_MS &&
        now_ms - r->first_change_ms < MAX_WAIT_MS) {
        return false;
    }
    bool first_attack = !r->drawn.count && current->count;
    if (!first_attack && now_ms - r->drawn_ms < MIN_INTERVAL_MS) {
        return false;
    }
    live_refresh_reset(r, current, now_ms);
    return true;
}
