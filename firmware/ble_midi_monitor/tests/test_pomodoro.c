#include "pomodoro.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static void test_calendar(void)
{
    assert(practice_log_date_to_day(2000, 1, 1) == 0);
    assert(practice_log_weekday(0) == 6); // 2000-01-01 was Saturday

    uint32_t d = practice_log_date_to_day(2026, 12, 24);
    int y = 0, m = 0, day = 0;
    practice_log_day_to_date(d, &y, &m, &day);
    assert(y == 2026 && m == 12 && day == 24);
    assert(practice_log_weekday(d) == 4); // 2026-12-24 is Thursday

    // Leap day round-trip.
    uint32_t leap = practice_log_date_to_day(2024, 2, 29);
    practice_log_day_to_date(leap, &y, &m, &day);
    assert(y == 2024 && m == 2 && day == 29);
    assert(practice_log_date_to_day(2024, 3, 1) == leap + 1);
}

static void test_log_and_pack(void)
{
    practice_log_t log;
    practice_log_init(&log, LOG_DEFAULT_DAY, false);
    assert(!practice_log_add_seconds(&log, 45));
    assert(practice_log_add_seconds(&log, 20)); // 65s -> 1 min + 5s pending
    assert(log.minutes[0] == 1 && log.pending_sec == 5 && log.total_minutes == 1);

    // First real clock sync preserves unsynced minutes on the real day.
    uint32_t real_day = practice_log_date_to_day(2026, 12, 20);
    assert(practice_log_set_day(&log, real_day, true));
    assert(log.time_synced && log.today_day == real_day && log.minutes[0] == 1);

    // Advance 2 days: old day shifts to index 2.
    assert(practice_log_set_day(&log, real_day + 2, true));
    assert(log.minutes[0] == 0 && log.minutes[1] == 0 && log.minutes[2] == 1);
    assert(practice_log_streak(&log) == 0); // yesterday (index 1) was 0

    // Practice on day +1? Simulate 3 consecutive days.
    log.minutes[2] = 15;
    log.minutes[1] = 30;
    assert(practice_log_streak(&log) == 2); // today is 0, counts yesterday + day before
    practice_log_add_seconds(&log, 60 * 60);
    assert(log.minutes[0] == 60 && practice_log_streak(&log) == 3);

    // GitHub 5-level intensity thresholds.
    assert(practice_log_level(0) == 0);
    assert(practice_log_level(1) == 1 && practice_log_level(14) == 1);
    assert(practice_log_level(15) == 2 && practice_log_level(29) == 2);
    assert(practice_log_level(30) == 3 && practice_log_level(59) == 3);
    assert(practice_log_level(60) == 4 && practice_log_level(180) == 4);

    // Binary pack / unpack round-trip.
    practice_log_add_pomodoro(&log);
    uint8_t blob[LOG_PACK_BYTES];
    assert(practice_log_pack(&log, blob) == LOG_PACK_BYTES);
    practice_log_t restored;
    assert(practice_log_unpack(&restored, blob, sizeof(blob)));
    assert(restored.today_day == log.today_day);
    assert(restored.total_minutes == log.total_minutes);
    assert(restored.pomodoros_today == 1);
    assert(restored.minutes[0] == 60 && restored.minutes[1] == 30 && restored.minutes[2] == 15);
    blob[0] ^= 0xff;
    assert(!practice_log_unpack(&restored, blob, sizeof(blob)));
}

static void test_pomodoro_cycle(void)
{
    practice_log_t log;
    practice_log_init(&log, practice_log_date_to_day(2026, 12, 24), true);
    pomo_t p;
    pomo_init(&p);
    assert(p.view.phase == POMO_IDLE && p.view.focus_min == 25);
    pomo_adjust_focus(&p, -20); // 5 min minimum
    assert(p.view.focus_min == 5 && p.view.remaining_sec == 300);
    pomo_adjust_focus(&p, -10);
    assert(p.view.focus_min == 5);

    uint32_t t = 1000;
    pomo_toggle(&p, t);
    assert(p.view.phase == POMO_FOCUS && p.view.running);

    unsigned focus_done = 0, break_done = 0;
    for (int i = 0; i < 300; ++i) {
        t += 1000;
        unsigned ev = pomo_tick(&p, t, &log);
        if (ev & POMO_EVT_FOCUS_DONE) ++focus_done;
    }
    assert(focus_done == 1);
    assert(log.minutes[0] == 5 && log.pomodoros_today == 1);
    assert(p.view.phase == POMO_BREAK && p.view.running && p.view.remaining_sec == 300);

    // Pause during break does not advance time.
    pomo_toggle(&p, t);
    assert(!p.view.running);
    assert(pomo_tick(&p, t + 4000, &log) == POMO_EVT_NONE);
    assert(p.view.remaining_sec == 300);

    // Resume and finish break; break minutes do NOT add to practice log.
    pomo_toggle(&p, t + 4000);
    t += 4000;
    for (int i = 0; i < 300; ++i) {
        t += 1000;
        unsigned ev = pomo_tick(&p, t, &log);
        if (ev & POMO_EVT_BREAK_DONE) ++break_done;
    }
    assert(break_done == 1);
    assert(p.view.phase == POMO_IDLE && !p.view.running);
    assert(log.minutes[0] == 5);
}

int main(void)
{
    test_calendar();
    test_log_and_pack();
    test_pomodoro_cycle();
    puts("Pomodoro and practice log tests passed");
}
