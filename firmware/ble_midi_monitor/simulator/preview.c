// Browser adapter for the portable firmware modules. No GPIO, networking or
// filesystem access. The display, touch hit areas and grading come from main/.
#define _GNU_SOURCE
#include "panel.h"
#include "staff.h"
#include <stdlib.h>
#include <string.h>

#define EXPORT(name) __attribute__((export_name(name)))
enum { SLOTS = 4 };
static uint8_t input[CARD_SCORE_MAX_BYTES], pixels[PANEL_BYTES];
static lesson_t *library[SLOTS];
static unsigned selected, count, page, cursor;
static guide_t guide;
static flow_t *recording;
static panel_view_t view;

EXPORT("input") uint8_t *input_data(void) { return input; }

EXPORT("choose") void choose(unsigned slot)
{
    if (slot >= count) return;
    selected = slot;
    flow_free(recording);
    recording = NULL;
    guide_begin(&guide, library[slot]);
    view = (panel_view_t){.kind = VIEW_LESSON, .connected = true};
    cursor = 0;
    page = slot/ROWS;
}

EXPORT("load") int load(unsigned slot, size_t size)
{
    if (slot >= SLOTS || slot > count) return 0;
    card_score_t score;
    if (!card_score_validate(input, size, &score)) return 0;
    FILE *file = fmemopen(input, size, "r");
    if (!file) return 0;
    lesson_t *next = malloc(sizeof(*next) + score.groups*sizeof(score_step_t));
    bool valid = next && card_score_decode(file, &next->score, next->steps, score.groups);
    fclose(file);
    if (!valid) {
        free(next);
        return 0;
    }
    free(library[slot]);
    library[slot] = next;
    if (slot == count) ++count;
    choose(slot);
    return 1;
}

static void failed(flow_status_t status)
{
    choose(selected);
    view.reason = status == FLOW_EMPTY ? "未收到按键 请再试" :
                  status == FLOW_TOO_LONG ? "连弹过长 请分段" : "内存不足 请缩短曲谱";
}

static void begin_guide(bool restart)
{
    if (restart) {
        if (view.drill) guide_measure(&guide, library[selected], flow_view(recording, cursor).issue.group);
        else {
            unsigned first = guide.first;
            guide_begin(&guide, library[selected]);
            guide.first = first;
            guide.view.total -= first;
            guide.view.target = library[selected]->steps[first];
        }
    }
    view.kind = VIEW_GUIDE;
    view.reason = NULL;
    view.paused = false;
}

// Optional browser-side score navigation. This starts a fresh practice
// range. Never send synthetic note presses for skipped material.
EXPORT("beginAt") int begin_at(unsigned group)
{
    const lesson_t *lesson = library[selected];
    if (!lesson || group >= lesson->score.groups || view.kind == VIEW_FLOW) return 0;
    choose(selected);
    guide.first = group;
    begin_guide(true);
    return 1;
}

EXPORT("press") void press(unsigned note, uint32_t ms)
{
    if (note > 127) return;
    if (view.kind == VIEW_FLOW) {
        flow_status_t rc = flow_press(recording, note, ms);
        if (rc != FLOW_OK) failed(rc);
    } else if (view.kind == VIEW_GUIDE || view.kind == VIEW_GUIDE_PLAIN) {
        guide_press_at(&guide, note, ms);
        if (guide.view.index == guide.view.total) view.kind = VIEW_FINISHED;
    }
}

EXPORT("tap") int tap(unsigned x, unsigned y)
{
    int cmd = panel_tap(&view, x, y);
    if (!cmd) return 0;
    if (view.kind == VIEW_CATALOG) {
        if (cmd == ACT_TRANSFER) return 2; // ask browser for a local file
        if (cmd == ACT_BACK) choose(selected);
        else if (cmd == ACT_NEXT) page = (page+1) % ((count+ROWS-1)/ROWS);
        else if (cmd > 0) choose((unsigned)cmd-1);
        else if (cmd == ACT_CATALOG) page = 0;
    } else if (cmd == ACT_FLOW) {
        choose(selected);
        flow_status_t rc = flow_begin(library[selected], &recording);
        if (rc == FLOW_OK) view.kind = VIEW_FLOW;
        else failed(rc);
    } else if (view.kind == VIEW_FLOW) {
        if (cmd == ACT_BACK) choose(selected);
        else if (cmd == ACT_END) {
            flow_status_t rc = flow_compare(recording);
            if (rc == FLOW_OK) view.kind = VIEW_REPORT;
            else failed(rc);
        }
    } else if (view.kind == VIEW_REPORT) {
        if (cmd == ACT_BACK) choose(selected);
        else if (cmd == ACT_DETAILS && flow_view(recording, cursor).has_issue) view.kind = VIEW_ISSUE;
    } else if (view.kind == VIEW_ISSUE) {
        if (cmd == ACT_BACK) view.kind = VIEW_REPORT;
        else if (cmd == ACT_DRILL) {
            view.drill = true;
            begin_guide(true);
        } else {
            const flow_summary_t *s = &view.flow.summary;
            unsigned n = s->wrong + s->missing + s->extra;
            cursor = (cursor + (cmd == ACT_NEXT ? 1 : n-1)) % n;
        }
    } else if (view.kind == VIEW_GUIDE || view.kind == VIEW_GUIDE_PLAIN) {
        if (cmd == ACT_PLAIN) view.kind = view.kind == VIEW_GUIDE ? VIEW_GUIDE_PLAIN : VIEW_GUIDE;
        else if (cmd == ACT_OCTAVES) guide_toggle_octaves(&guide);
        else if (cmd == ACT_BACK) {
            view.kind = VIEW_LESSON;
            view.paused = true;
        }
    } else if (cmd == ACT_BACK) {
        if (view.drill) {
            view.drill = view.paused = false;
            view.kind = VIEW_ISSUE;
        } else view.kind = VIEW_CATALOG;
    } else if (cmd == ACT_RESTART || cmd == ACT_START) begin_guide(cmd == ACT_RESTART);
    return 1;
}

EXPORT("frame") uint8_t *frame(void)
{
    if (view.kind == VIEW_CATALOG) {
        view.page = page;
        view.visible = count;
        for (unsigned i = 0; i < ROWS && page*ROWS+i < count; ++i) {
            view.scores[i] = library[page*ROWS+i]->score;
        }
    } else {
        view.scores[0] = library[selected]->score;
        if (view.kind == VIEW_REPORT || view.kind == VIEW_ISSUE) view.flow = flow_view(recording, cursor);
        else view.guide = guide.view;
    }
    panel_render(&view, pixels);
    return pixels;
}

// Only numeric data and fixed UI strings cross this boundary. Score titles
// are rendered as plain text on the JS side.
EXPORT("state") const char *state(void)
{
    static char json[512];
    const char *mode = "lesson";
    if (view.kind == VIEW_CATALOG) mode = "catalog";
    if (view.kind == VIEW_GUIDE || view.kind == VIEW_GUIDE_PLAIN) mode = "guide";
    if (view.kind == VIEW_LESSON && view.paused) mode = "paused";
    if (view.kind == VIEW_FINISHED) mode = "finished";
    if (view.kind == VIEW_FLOW) mode = "flow";
    if (view.kind == VIEW_REPORT) mode = "report";
    if (view.kind == VIEW_ISSUE) mode = "issue";
    flow_view_t info = recording ? flow_view(recording, cursor) : (flow_view_t){0};
    const guide_view_t *g = &guide.view;
    int upper = 0, lower = 0;
    if (view.kind == VIEW_GUIDE || view.kind == VIEW_GUIDE_PLAIN) {
        bool plain = view.kind == VIEW_GUIDE_PLAIN;
        staff_layout_t layout = g->wrong_count ? staff_compare_layout(g, plain).expected
                                               : staff_target_layout(&g->target, plain);
        upper = layout.upper_mark.octaves;
        lower = layout.lower_mark.octaves;
    }
    char mistakes[STEP_NOTES * 4 + 1] = {0};
    for (unsigned i = 0; i < g->wrong_count; ++i) {
        size_t used = strlen(mistakes);
        snprintf(mistakes + used, sizeof(mistakes) - used, "%s%u", i ? "," : "", (unsigned)g->wrong[i]);
    }
    snprintf(json, sizeof(json),
             "{\"mode\":\"%s\",\"song\":%u,\"plain\":%d,\"drill\":%d,\"index\":%u,\"total\":%u,"
             "\"at\":%u,\"matched\":%u,\"wrong\":%d,\"mistakes\":[%s],\"octaves\":[%d,%d],\"unfolded\":%d,\"errors\":%u,\"cursor\":%u,\"group\":%u,"
             "\"want\":%u,\"got\":%u,\"position\":%d,\"changes\":%u,\"played\":%u,\"error\":\"%s\"}",
             mode, selected, view.kind==VIEW_GUIDE_PLAIN, view.drill, (unsigned)g->index,
             (unsigned)g->total, (unsigned)(guide.first+g->index), g->matched, guide_wrong(g), mistakes, upper, lower, g->unfolded,
             (unsigned)g->errors, cursor, info.issue.group, info.issue.want, info.issue.got,
             info.issue.position, (unsigned)(info.summary.wrong+info.summary.missing+info.summary.extra),
             info.summary.played, view.reason ? view.reason : "");
    return json;
}
