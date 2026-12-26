#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum {
    LOG_DAYS = 180,          // rolling 180-day window (~6 months)
    LOG_MAX_DAY_MIN = 1440,
    LOG_DEFAULT_DAY = 9497,  // 2026-01-01 (days since 2000-01-01)
    LOG_PACK_BYTES = 20 + LOG_DAYS * 2,
};

typedef struct {
    uint32_t today_day;      // days since 2000-01-01
    uint32_t total_minutes;  // all-time accumulated minutes
    uint16_t pending_sec;    // 0..59 carried toward the next minute
    uint16_t pomodoros_today;
    bool time_synced;
    uint16_t minutes[LOG_DAYS]; // [0] = today, [k] = k days ago
} practice_log_t;

// Civil date helpers (epoch: 2000-01-01 = day 0, Saturday).
uint32_t practice_log_date_to_day(int year, int month, int day);
void practice_log_day_to_date(uint32_t day, int *year, int *month, int *day_out);
// 0 = Sunday, 1 = Monday, ..., 6 = Saturday (matching GitHub's 7 rows).
unsigned practice_log_weekday(uint32_t day);

void practice_log_init(practice_log_t *log, uint32_t day, bool synced);
// Advance or re-anchor today's date. Returns true when state changed.
bool practice_log_set_day(practice_log_t *log, uint32_t day, bool synced);
// Add practiced seconds. Returns true when at least one whole minute was committed.
bool practice_log_add_seconds(practice_log_t *log, uint32_t seconds);
void practice_log_add_pomodoro(practice_log_t *log);

uint16_t practice_log_day_minutes(const practice_log_t *log, uint32_t days_ago);
uint32_t practice_log_window_minutes(const practice_log_t *log, uint32_t days);
uint16_t practice_log_streak(const practice_log_t *log);
// GitHub-style intensity level 0..4 (0=none, 1=1-14m, 2=15-29m, 3=30-59m, 4=60m+).
uint8_t practice_log_level(uint16_t mins);

size_t practice_log_pack(const practice_log_t *log, uint8_t out[LOG_PACK_BYTES]);
bool practice_log_unpack(practice_log_t *log, const uint8_t *data, size_t len);
