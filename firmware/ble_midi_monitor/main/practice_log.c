#include "practice_log.h"
#include <string.h>

enum { LOG_MAGIC = 0x504C4F47u, LOG_VERSION = 1u }; // "PLOG"

// Howard Hinnant's civil-from-days / days-from-civil shifted to 2000-01-01 = 0.
static int64_t days_from_civil(int y, unsigned m, unsigned d)
{
    y -= m <= 2;
    int era = (y >= 0 ? y : y - 399) / 400;
    unsigned yoe = (unsigned)(y - era * 400);
    unsigned doy = (153u * (m + (m > 2 ? -3u : 9u)) + 2u) / 5u + d - 1u;
    unsigned doe = yoe * 365u + yoe / 4u - yoe / 100u + doy;
    return (int64_t)era * 146097 + (int64_t)doe - 719468;
}

uint32_t practice_log_date_to_day(int year, int month, int day)
{
    if (year < 2000 || year > 2099 || month < 1 || month > 12 || day < 1 || day > 31) {
        return LOG_DEFAULT_DAY;
    }
    int64_t epoch2000 = days_from_civil(2000, 1, 1); // 10957
    int64_t value = days_from_civil(year, (unsigned)month, (unsigned)day) - epoch2000;
    return value < 0 ? 0u : (uint32_t)value;
}

void practice_log_day_to_date(uint32_t day, int *year, int *month, int *day_out)
{
    int64_t z = (int64_t)day + 10957 + 719468;
    int64_t era = (z >= 0 ? z : z - 146096) / 146097;
    unsigned doe = (unsigned)(z - era * 146097);
    unsigned yoe = (doe - doe / 1460u + doe / 36524u - doe / 146096u) / 365u;
    int y = (int)yoe + (int)(era * 400);
    unsigned doy = doe - (365u * yoe + yoe / 4u - yoe / 100u);
    unsigned mp = (5u * doy + 2u) / 153u;
    unsigned d = doy - (153u * mp + 2u) / 5u + 1u;
    unsigned m = mp + (mp < 10u ? 3u : -9u);
    y += (m <= 2u);
    if (year) *year = y;
    if (month) *month = (int)m;
    if (day_out) *day_out = (int)d;
}

unsigned practice_log_weekday(uint32_t day)
{
    // 2000-01-01 (day 0) was Saturday = 6.
    return (unsigned)((day + 6u) % 7u);
}

void practice_log_init(practice_log_t *log, uint32_t day, bool synced)
{
    memset(log, 0, sizeof(*log));
    log->today_day = day;
    log->time_synced = synced;
}

bool practice_log_set_day(practice_log_t *log, uint32_t day, bool synced)
{
    if (!log->time_synced && synced) {
        // First real clock sync: re-anchor unsynced sessions to today without losing data.
        bool changed = log->today_day != day || !log->time_synced;
        log->today_day = day;
        log->time_synced = true;
        return changed;
    }
    if (synced) log->time_synced = true;
    if (day <= log->today_day) return false;
    uint32_t delta = day - log->today_day;
    if (delta >= LOG_DAYS) {
        memset(log->minutes, 0, sizeof(log->minutes));
    } else {
        memmove(log->minutes + delta, log->minutes, (LOG_DAYS - delta) * sizeof(uint16_t));
        memset(log->minutes, 0, delta * sizeof(uint16_t));
    }
    log->today_day = day;
    log->pomodoros_today = 0;
    return true;
}

bool practice_log_add_seconds(practice_log_t *log, uint32_t seconds)
{
    if (!seconds) return false;
    uint32_t total = (uint32_t)log->pending_sec + seconds;
    uint32_t add_min = total / 60u;
    log->pending_sec = (uint16_t)(total % 60u);
    if (!add_min) return false;
    uint32_t cur = log->minutes[0];
    uint32_t next = cur + add_min;
    if (next > LOG_MAX_DAY_MIN) next = LOG_MAX_DAY_MIN;
    uint32_t committed = next - cur;
    log->minutes[0] = (uint16_t)next;
    log->total_minutes += committed;
    return committed > 0;
}

void practice_log_add_pomodoro(practice_log_t *log)
{
    if (log->pomodoros_today < 999) ++log->pomodoros_today;
}

uint16_t practice_log_day_minutes(const practice_log_t *log, uint32_t days_ago)
{
    return days_ago < LOG_DAYS ? log->minutes[days_ago] : 0;
}

uint32_t practice_log_window_minutes(const practice_log_t *log, uint32_t days)
{
    if (days > LOG_DAYS) days = LOG_DAYS;
    uint32_t sum = 0;
    for (uint32_t i = 0; i < days; ++i) sum += log->minutes[i];
    return sum;
}

uint16_t practice_log_streak(const practice_log_t *log)
{
    // Count consecutive practiced days up to today, or up to yesterday if today is still 0.
    uint32_t start = log->minutes[0] > 0 ? 0u : 1u;
    uint16_t streak = 0;
    for (uint32_t i = start; i < LOG_DAYS && log->minutes[i] > 0; ++i) {
        ++streak;
    }
    return streak;
}

uint8_t practice_log_level(uint16_t mins)
{
    if (mins == 0) return 0;
    if (mins < 15) return 1;
    if (mins < 30) return 2;
    if (mins < 60) return 3;
    return 4;
}

static void put_u16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)(v & 0xffu);
    p[1] = (uint8_t)(v >> 8);
}

static void put_u32(uint8_t *p, uint32_t v)
{
    put_u16(p, (uint16_t)(v & 0xffffu));
    put_u16(p + 2, (uint16_t)(v >> 16));
}

static uint16_t get_u16(const uint8_t *p)
{
    return (uint16_t)p[0] | ((uint16_t)p[1] << 8);
}

static uint32_t get_u32(const uint8_t *p)
{
    return (uint32_t)get_u16(p) | ((uint32_t)get_u16(p + 2) << 16);
}

size_t practice_log_pack(const practice_log_t *log, uint8_t out[LOG_PACK_BYTES])
{
    put_u32(out + 0, LOG_MAGIC);
    put_u16(out + 4, LOG_VERSION);
    put_u16(out + 6, log->time_synced ? 1u : 0u);
    put_u32(out + 8, log->today_day);
    put_u32(out + 12, log->total_minutes);
    put_u16(out + 16, log->pending_sec);
    put_u16(out + 18, log->pomodoros_today);
    for (unsigned i = 0; i < LOG_DAYS; ++i) {
        put_u16(out + 20 + i * 2u, log->minutes[i]);
    }
    return LOG_PACK_BYTES;
}

bool practice_log_unpack(practice_log_t *log, const uint8_t *data, size_t len)
{
    if (!data || len != LOG_PACK_BYTES) return false;
    if (get_u32(data + 0) != LOG_MAGIC || get_u16(data + 4) != LOG_VERSION) return false;
    practice_log_t next = {
        .time_synced = get_u16(data + 6) != 0,
        .today_day = get_u32(data + 8),
        .total_minutes = get_u32(data + 12),
        .pending_sec = get_u16(data + 16),
        .pomodoros_today = get_u16(data + 18),
    };
    if (next.pending_sec >= 60) next.pending_sec = 0;
    for (unsigned i = 0; i < LOG_DAYS; ++i) {
        uint16_t m = get_u16(data + 20 + i * 2u);
        next.minutes[i] = m > LOG_MAX_DAY_MIN ? LOG_MAX_DAY_MIN : m;
    }
    *log = next;
    return true;
}
