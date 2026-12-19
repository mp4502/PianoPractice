#include "live_refresh.h"

#include <assert.h>
#include <stdio.h>

static live_snapshot_t single(uint8_t pitch)
{
    return (live_snapshot_t){.notes = {pitch}, .count = 1, .total = 1, .held = true};
}

static void test_first_chord(void)
{
    live_refresh_t r;
    live_snapshot_t empty = {0};
    live_snapshot_t v = single(60);
    live_refresh_reset(&r, &empty, 0);
    assert(!live_refresh_due(&r, &v, 40));
    v.notes[1] = 64;
    v.count = v.total = 2;
    assert(!live_refresh_due(&r, &v, 80));
    v.notes[2] = 67;
    v.count = v.total = 3;
    assert(!live_refresh_due(&r, &v, 120));
    v.held = false;
    assert(!live_refresh_due(&r, &v, 160));
    assert(!live_refresh_due(&r, &v, 219));
    assert(live_refresh_due(&r, &v, 220));
    assert(r.drawn.count == 3 && r.drawn.notes[2] == 67);

    // Another attack and release of the same chord produces no visible change.
    v.held = true;
    v.notes[7] = 127;
    assert(!live_refresh_due(&r, &v, 940));
    v.held = false;
    assert(!live_refresh_due(&r, &v, 2000));
}

static void test_fast_run(void)
{
    live_refresh_t r;
    live_snapshot_t empty = {0};
    live_refresh_reset(&r, &empty, 0);
    // Changes every poll. Force the latest pitch after 400 ms of activity.
    for (int i = 0; i < 27; ++i) {
        live_snapshot_t v = single(48 + i);
        assert(live_refresh_due(&r, &v, i * 40) == (i == 10));
    }
    assert(r.drawn.notes[0] == 58);
    // The next 400 ms deadline passed, but the display still needs 650 ms.
    live_snapshot_t v = single(76);
    assert(!live_refresh_due(&r, &v, 1049));
    assert(live_refresh_due(&r, &v, 1050));
    assert(r.drawn.notes[0] == 76);
    assert(!live_refresh_due(&r, &v, 2000));
}

static void test_cancel_and_reset(void)
{
    live_refresh_t r;
    live_snapshot_t c = single(60), d = single(62), e = single(64);
    live_refresh_reset(&r, &c, 0);
    assert(!live_refresh_due(&r, &d, 40));
    assert(!live_refresh_due(&r, &d, 600));
    assert(!live_refresh_due(&r, &c, 640));
    assert(!live_refresh_due(&r, &d, 680));
    assert(!live_refresh_due(&r, &d, 779));
    assert(live_refresh_due(&r, &d, 780));
    assert(!live_refresh_due(&r, &e, 840));

    // Page change discards pending work and anchors a new refresh interval.
    live_refresh_reset(&r, &c, 1300);
    assert(!live_refresh_due(&r, &c, 1500));
    assert(!live_refresh_due(&r, &e, 1840));
    assert(!live_refresh_due(&r, &e, 1949));
    assert(live_refresh_due(&r, &e, 1950));
}

static void test_pedal_and_overflow_indicator(void)
{
    live_refresh_t r;
    const int64_t base = INT64_C(5000000000);
    live_snapshot_t v = {0};
    live_refresh_reset(&r, &v, base);
    v.sustain = true;
    assert(!live_refresh_due(&r, &v, base + 40));
    assert(!live_refresh_due(&r, &v, base + 649));
    assert(live_refresh_due(&r, &v, base + 650));
    v.sustain = false;
    assert(!live_refresh_due(&r, &v, base + 730));
    assert(live_refresh_due(&r, &v, base + 1300));

    v = (live_snapshot_t){.notes = {0, 1, 2, 3, 124, 125, 126, 127}, .count = 8, .total = 9};
    live_refresh_reset(&r, &v, base + 1500);
    ++v.total;
    assert(!live_refresh_due(&r, &v, base + 2200));
    assert(live_refresh_due(&r, &v, base + 2300));
}

int main(void)
{
    test_first_chord();
    test_fast_run();
    test_cancel_and_reset();
    test_pedal_and_overflow_indicator();
    puts("Live refresh tests passed");
}
