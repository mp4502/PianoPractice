#pragma once
#include "guide.h"
#include "browse.h"
#include "metronome.h"
#include "pomodoro.h"
#include "flow.h"
#include "transfer.h"
#include "device_picker.h"
#include "live_notes.h"
#include "midi_monitor.h"
#include "relay_state.h"

enum { PANEL_WIDTH = 200, PANEL_HEIGHT = 200, PANEL_BYTES = 5000, ROWS = 2 };
enum { HEATMAP_WEEKS = 12, HEATMAP_DAYS = HEATMAP_WEEKS * 7 };

typedef struct {
    uint32_t today_day;
    uint32_t total_minutes;
    uint16_t today_minutes;
    uint16_t streak;
    uint16_t pomodoros_today;
    bool time_synced;
    uint8_t levels[HEATMAP_DAYS]; // [0] = today, [k] = k days ago (0..4)
} heatmap_view_t;

static inline heatmap_view_t heatmap_view_from_log(const practice_log_t *log)
{
    heatmap_view_t h = {
        .today_day = log->today_day,
        .total_minutes = log->total_minutes,
        .today_minutes = log->minutes[0],
        .streak = practice_log_streak(log),
        .pomodoros_today = log->pomodoros_today,
        .time_synced = log->time_synced,
    };
    for (unsigned i = 0; i < HEATMAP_DAYS; ++i) {
        h.levels[i] = practice_log_level(practice_log_day_minutes(log, i));
    }
    return h;
}

typedef enum {
    VIEW_SCAN, VIEW_REJOIN, VIEW_LIST, VIEW_CONNECT, VIEW_READY, VIEW_ERROR,
    VIEW_CLOSING, VIEW_TOUCH_ERROR, VIEW_STAFF, VIEW_PLAIN,
    VIEW_READING, VIEW_CATALOG, VIEW_OPENING, VIEW_LESSON_ERROR, VIEW_LESSON,
    VIEW_GUIDE, VIEW_GUIDE_PLAIN, VIEW_FINISHED,
    VIEW_BROWSE, VIEW_BROWSE_PLAIN, VIEW_JUMP, VIEW_METRONOME,
    VIEW_POMO, VIEW_HEATMAP, VIEW_MIDI_MON,
    VIEW_TRANSFER_START, VIEW_TRANSFER, VIEW_TRANSFER_ERROR,
    VIEW_FLOW, VIEW_MATCHING, VIEW_REPORT, VIEW_ISSUE
} view_kind_t;

typedef struct {
    uint32_t generation;
    view_kind_t kind;
    union {
        device_t row[ROWS];
        card_score_t scores[ROWS];
        transfer_info_t transfer;
    };
    catalog_status_t catalog_status;
    unsigned skipped;
    bool truncated;
    unsigned page, total, visible;
    bool all;
    bool auto_open;
    live_snapshot_t live;
    bool connected, paused, drill;
    relay_state_t relay;
    metro_config_t metro;
    bool metro_has_song;
    browse_jump_t jump;
    pomo_view_t pomo;
    heatmap_view_t heatmap;
    union {
        guide_view_t guide;
        browse_view_t browse;
        flow_view_t flow;
        midi_mon_view_t mon;
    };
    const char *reason;     // Only static strings cross the task boundary.
} panel_view_t;

enum { ACT_NONE = 0, ACT_SCAN = -1, ACT_FILTER = -2, ACT_NEXT = -3,
       ACT_BACK = -4, ACT_PRACTICE = -5, ACT_PLAIN = -6, ACT_CATALOG = -7,
       ACT_START = -8, ACT_RESTART = -9, ACT_CHOOSE_DEVICE = -10, ACT_TRANSFER = -11,
       ACT_FLOW = -12, ACT_END = -13, ACT_DETAILS = -14, ACT_PREV = -15, ACT_DRILL = -16,
       ACT_OCTAVES = -17, ACT_BROWSE = -18, ACT_METRONOME = -19, ACT_JUMP = -20,
       ACT_METRO_TOGGLE = -21, ACT_METRO_METER = -22,
       ACT_STEP_M5 = -23, ACT_STEP_M1 = -24, ACT_STEP_P1 = -25, ACT_STEP_P5 = -26,
       ACT_CONFIRM = -27, ACT_POMO = -28, ACT_HEATMAP = -29,
       ACT_POMO_TOGGLE = -30, ACT_POMO_STOP = -31,
       ACT_MIDI_MON = -32, ACT_MON_PAUSE = -33, ACT_MON_CLEAR = -34,
       ACT_RELAY_TOGGLE = -35 };
typedef struct {
    uint32_t generation;
    int action;             // positive = one-based index in the displayed list
} panel_input_t;

typedef struct {
    uint32_t generation;
    unsigned releases;
} touch_gate_t;

void panel_render(const panel_view_t *v, uint8_t pixels[PANEL_BYTES]);
int panel_tap(const panel_view_t *v, unsigned x, unsigned y);
int panel_contact(touch_gate_t *gate, const panel_view_t *view,
                  int contact, unsigned x, unsigned y);
