#pragma once
#include "guide.h"
#include "flow.h"
#include "transfer.h"
#include "device_picker.h"
#include "live_notes.h"

enum { PANEL_WIDTH = 200, PANEL_HEIGHT = 200, PANEL_BYTES = 5000, ROWS = 2 };
typedef enum {
    VIEW_SCAN, VIEW_REJOIN, VIEW_LIST, VIEW_CONNECT, VIEW_READY, VIEW_ERROR,
    VIEW_CLOSING, VIEW_TOUCH_ERROR, VIEW_STAFF, VIEW_PLAIN,
    VIEW_READING, VIEW_CATALOG, VIEW_OPENING, VIEW_LESSON_ERROR, VIEW_LESSON,
    VIEW_GUIDE, VIEW_GUIDE_PLAIN, VIEW_FINISHED,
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
    union {
        guide_view_t guide;
        flow_view_t flow;
    };
    const char *reason;     // Only static strings cross the task boundary.
} panel_view_t;

enum { ACT_NONE = 0, ACT_SCAN = -1, ACT_FILTER = -2, ACT_NEXT = -3,
       ACT_BACK = -4, ACT_PRACTICE = -5, ACT_PLAIN = -6, ACT_CATALOG = -7,
       ACT_START = -8, ACT_RESTART = -9, ACT_CHOOSE_DEVICE = -10, ACT_TRANSFER = -11,
       ACT_FLOW = -12, ACT_END = -13, ACT_DETAILS = -14, ACT_PREV = -15, ACT_DRILL = -16,
       ACT_OCTAVES = -17 };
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
