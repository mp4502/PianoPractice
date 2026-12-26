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
static browse_t browser;
static uint16_t jump_pos;
static metro_config_t metro;
static view_kind_t metro_return, pomo_return, mon_return;
static bool metro_has_song;
static pomo_t pomo;
static practice_log_t practice_log;
static midi_mon_view_t midi_mon;
static bool log_ready;
static bool connected = true;
static uint32_t sim_now_ms;
static flow_t *recording;
static panel_view_t view;

EXPORT("input") uint8_t *input_data(void) { return input; }

static void ensure_log(void)
{
    if (!log_ready) {
        practice_log_init(&practice_log, LOG_DEFAULT_DAY, false);
        pomo_init(&pomo);
        log_ready = true;
    }
}

static void stop_metro(void)
{
    metro.running = false;
}

EXPORT("setDay") void set_day(int year, int month, int day)
{
    ensure_log();
    uint32_t d = practice_log_date_to_day(year, month, day);
    practice_log_set_day(&practice_log, d, true);
}

EXPORT("seedDemoLog") void seed_demo_log(void)
{
    ensure_log();
    // Deterministic realistic 84-day practice distribution spanning levels 0..4.
    static const uint16_t pattern[14] = {35, 20, 65, 0, 12, 45, 70, 25, 0, 10, 50, 30, 80, 15};
    practice_log.total_minutes = 0;
    practice_log.pomodoros_today = 2;
    for (unsigned i = 0; i < HEATMAP_DAYS; ++i) {
        uint16_t m = pattern[(i * 3u + i / 7u) % 14u];
        if (i == 0) m = 35;
        if (i == 1) m = 50;
        if (i == 2) m = 25;
        if (i == 3) m = 75;
        practice_log.minutes[i] = m;
        practice_log.total_minutes += m;
    }
}

EXPORT("addMinutes") void add_minutes(unsigned mins)
{
    ensure_log();
    practice_log_add_seconds(&practice_log, mins * 60u);
}

EXPORT("tick") unsigned tick(uint32_t ms)
{
    ensure_log();
    sim_now_ms = ms;
    return pomo_tick(&pomo, ms, &practice_log);
}

EXPORT("choose") void choose(unsigned slot)
{
    ensure_log();
    if (slot >= count) return;
    selected = slot;
    flow_free(recording);
    recording = NULL;
    guide_begin(&guide, library[slot]);
    browse_begin(&browser, library[slot]);
    metro_init(&metro, library[slot]->score.bpm,
               library[slot]->steps[0].beats, library[slot]->steps[0].unit);
    metro_has_song = true;
    metro_return = VIEW_LESSON;
    pomo_return = VIEW_LESSON;
    mon_return = VIEW_LESSON;
    jump_pos = 0;
    view = (panel_view_t){.kind = VIEW_LESSON, .connected = connected, .relay = view.relay};
    cursor = 0;
    page = slot/ROWS;
}

EXPORT("setConnected") void set_connected(int on)
{
    connected = on != 0;
    view.connected = connected;
    if (!connected) view.relay = RELAY_OFF;
    if (!connected && (view.kind == VIEW_GUIDE || view.kind == VIEW_GUIDE_PLAIN ||
                       view.kind == VIEW_FLOW)) {
        view.kind = VIEW_LESSON;
        view.paused = false;
    }
}

EXPORT("load") int load(unsigned slot, size_t size)
{
    ensure_log();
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
    stop_metro();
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
    sim_now_ms = ms;
    if (note > 127 || !connected) return;
    uint16_t t = (uint16_t)(ms & 0x1fffu);
    uint8_t pkt[5] = {
        (uint8_t)(0x80u | ((t >> 7) & 0x3fu)),
        (uint8_t)(0x80u | (t & 0x7fu)),
        0x90u, (uint8_t)note, 80u
    };
    midi_mon_record_packet(&midi_mon, pkt, sizeof(pkt), ms);
    if (view.kind == VIEW_FLOW) {
        flow_status_t rc = flow_press(recording, note, ms);
        if (rc != FLOW_OK) failed(rc);
    } else if (view.kind == VIEW_GUIDE || view.kind == VIEW_GUIDE_PLAIN) {
        guide_press_at(&guide, note, ms);
        if (guide.view.index == guide.view.total) view.kind = VIEW_FINISHED;
    }
}

EXPORT("rawPacket") void raw_packet(size_t size, uint32_t ms)
{
    sim_now_ms = ms;
    if (size > sizeof(input)) size = sizeof(input);
    midi_mon_record_packet(&midi_mon, input, size, ms);
}

EXPORT("tap") int tap(unsigned x, unsigned y)
{
    ensure_log();
    int cmd = panel_tap(&view, x, y);
    if (!cmd) return 0;
    if (view.kind == VIEW_HEATMAP) {
        if (cmd == ACT_BACK) view.kind = VIEW_POMO;
        return 1;
    }
    if (view.kind == VIEW_MIDI_MON) {
        if (cmd == ACT_BACK) view.kind = mon_return;
        else if (cmd == ACT_MON_PAUSE) midi_mon_toggle_pause(&midi_mon);
        else if (cmd == ACT_MON_CLEAR) midi_mon_reset(&midi_mon);
        // The offline preview simulates a computer subscribing immediately.
        else if (cmd == ACT_RELAY_TOGGLE) view.relay = view.relay == RELAY_ACTIVE ? RELAY_OFF : RELAY_ACTIVE;
        return 1;
    }
    if (view.kind == VIEW_POMO) {
        if (cmd == ACT_BACK) view.kind = pomo_return;
        else if (cmd == ACT_HEATMAP) view.kind = VIEW_HEATMAP;
        else if (cmd == ACT_POMO_TOGGLE) pomo_toggle(&pomo, sim_now_ms);
        else if (cmd == ACT_POMO_STOP) pomo_stop(&pomo);
        else if (cmd == ACT_STEP_M5 || cmd == ACT_STEP_P5) {
            pomo_adjust_focus(&pomo, cmd == ACT_STEP_M5 ? -5 : 5);
        }
        return 1;
    }
    if (view.kind == VIEW_METRONOME) {
        if (cmd == ACT_BACK) {
            view.kind = metro_return;
        } else if (cmd == ACT_METRO_TOGGLE) {
            metro.running = !metro.running;
        } else if (cmd == ACT_METRO_METER) {
            metro_cycle_meter(&metro);
        } else if (cmd == ACT_STEP_M5 || cmd == ACT_STEP_M1 ||
                   cmd == ACT_STEP_P1 || cmd == ACT_STEP_P5) {
            int delta = cmd == ACT_STEP_M5 ? -5 : cmd == ACT_STEP_M1 ? -1 :
                        cmd == ACT_STEP_P1 ? 1 : 5;
            metro_adjust_bpm(&metro, delta);
        }
        return 1;
    }
    if (view.kind == VIEW_JUMP) {
        if (cmd == ACT_BACK) {
            view.kind = VIEW_BROWSE;
        } else if (cmd == ACT_CONFIRM) {
            browse_jump_apply(&browser, jump_pos);
            view.kind = VIEW_BROWSE;
        } else if (cmd == ACT_STEP_M5 || cmd == ACT_STEP_M1 ||
                   cmd == ACT_STEP_P1 || cmd == ACT_STEP_P5) {
            int delta = cmd == ACT_STEP_M5 ? -5 : cmd == ACT_STEP_M1 ? -1 :
                        cmd == ACT_STEP_P1 ? 1 : 5;
            jump_pos = browse_jump_step(&browser, jump_pos, delta).pos;
        }
        return 1;
    }
    if (view.kind == VIEW_BROWSE || view.kind == VIEW_BROWSE_PLAIN) {
        if (cmd == ACT_BACK) view.kind = VIEW_LESSON;
        else if (cmd == ACT_PLAIN) view.kind = view.kind == VIEW_BROWSE ? VIEW_BROWSE_PLAIN : VIEW_BROWSE;
        else if (cmd == ACT_OCTAVES) browse_toggle_octaves(&browser);
        else if (cmd == ACT_JUMP) {
            jump_pos = browser.view.measure_pos;
            view.kind = VIEW_JUMP;
        } else if (cmd == ACT_METRONOME) {
            metro_return = VIEW_BROWSE;
            metro_has_song = true;
            view.kind = VIEW_METRONOME;
        } else if (cmd == ACT_PREV || cmd == ACT_NEXT) {
            browse_step(&browser, cmd == ACT_NEXT ? 1 : -1);
        }
        return 1;
    }
    if (view.kind == VIEW_CATALOG) {
        if (cmd == ACT_TRANSFER) return 2; // ask browser for a local file
        if (cmd == ACT_BACK) choose(selected);
        else if (cmd == ACT_NEXT) page = (page+1) % ((count+ROWS-1)/ROWS);
        else if (cmd > 0) choose((unsigned)cmd-1);
        else if (cmd == ACT_CATALOG) page = 0;
    } else if (cmd == ACT_CHOOSE_DEVICE) {
        connected = true;
        view.connected = true;
    } else if (cmd == ACT_BROWSE) {
        view.kind = VIEW_BROWSE;
    } else if (cmd == ACT_METRONOME) {
        metro_return = VIEW_LESSON;
        metro_has_song = true;
        view.kind = VIEW_METRONOME;
    } else if (cmd == ACT_POMO) {
        pomo_return = VIEW_LESSON;
        view.kind = VIEW_POMO;
    } else if (cmd == ACT_MIDI_MON) {
        mon_return = VIEW_LESSON;
        view.kind = VIEW_MIDI_MON;
    } else if (cmd == ACT_FLOW) {
        choose(selected);
        stop_metro();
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
        } else {
            stop_metro();
            view.kind = VIEW_CATALOG;
        }
    } else if (cmd == ACT_RESTART || cmd == ACT_START) begin_guide(cmd == ACT_RESTART);
    return 1;
}

EXPORT("frame") uint8_t *frame(void)
{
    ensure_log();
    view.connected = connected;
    view.metro = metro;
    view.metro_has_song = metro_has_song;
    view.pomo = pomo.view;
    view.heatmap = heatmap_view_from_log(&practice_log);
    if (view.kind == VIEW_CATALOG) {
        view.page = page;
        view.visible = count;
        for (unsigned i = 0; i < ROWS && page*ROWS+i < count; ++i) {
            view.scores[i] = library[page*ROWS+i]->score;
        }
    } else {
        view.scores[0] = library[selected]->score;
        if (view.kind == VIEW_REPORT || view.kind == VIEW_ISSUE) view.flow = flow_view(recording, cursor);
        else if (view.kind == VIEW_MIDI_MON) view.mon = midi_mon;
        else if (view.kind == VIEW_BROWSE || view.kind == VIEW_BROWSE_PLAIN || view.kind == VIEW_JUMP) {
            view.browse = browser.view;
            view.jump = browse_jump_at(&browser, jump_pos);
        } else view.guide = guide.view;
    }
    panel_render(&view, pixels);
    return pixels;
}

// Only numeric data and fixed UI strings cross this boundary. Score titles
// are rendered as plain text on the JS side.
EXPORT("state") const char *state(void)
{
    ensure_log();
    static char json[1024];
    const char *mode = "lesson";
    if (view.kind == VIEW_CATALOG) mode = "catalog";
    if (view.kind == VIEW_GUIDE || view.kind == VIEW_GUIDE_PLAIN) mode = "guide";
    if (view.kind == VIEW_BROWSE || view.kind == VIEW_BROWSE_PLAIN) mode = "browse";
    if (view.kind == VIEW_JUMP) mode = "jump";
    if (view.kind == VIEW_METRONOME) mode = "metronome";
    if (view.kind == VIEW_POMO) mode = "pomo";
    if (view.kind == VIEW_HEATMAP) mode = "heatmap";
    if (view.kind == VIEW_MIDI_MON) mode = "midi_mon";
    if (view.kind == VIEW_LESSON && view.paused) mode = "paused";
    if (view.kind == VIEW_FINISHED) mode = "finished";
    if (view.kind == VIEW_FLOW) mode = "flow";
    if (view.kind == VIEW_REPORT) mode = "report";
    if (view.kind == VIEW_ISSUE) mode = "issue";
    flow_view_t info = recording ? flow_view(recording, cursor) : (flow_view_t){0};
    const guide_view_t *g = &guide.view;
    const browse_view_t *b = &browser.view;
    browse_jump_t j = browse_jump_at(&browser, jump_pos);
    bool is_browse = view.kind == VIEW_BROWSE || view.kind == VIEW_BROWSE_PLAIN;
    int upper = 0, lower = 0;
    if (view.kind == VIEW_GUIDE || view.kind == VIEW_GUIDE_PLAIN) {
        bool plain = view.kind == VIEW_GUIDE_PLAIN;
        staff_layout_t layout = g->wrong_count ? staff_compare_layout(g, plain).expected
                                               : staff_target_layout(&g->target, plain);
        upper = layout.upper_mark.octaves;
        lower = layout.lower_mark.octaves;
    } else if (is_browse) {
        bool plain = view.kind == VIEW_BROWSE_PLAIN;
        staff_layout_t layout = staff_target_layout(&b->target, plain);
        upper = layout.upper_mark.octaves;
        lower = layout.lower_mark.octaves;
    }
    char mistakes[STEP_NOTES * 4 + 1] = {0};
    for (unsigned i = 0; i < g->wrong_count; ++i) {
        size_t used = strlen(mistakes);
        snprintf(mistakes + used, sizeof(mistakes) - used, "%s%u", i ? "," : "", (unsigned)g->wrong[i]);
    }
    unsigned index = is_browse ? (unsigned)b->index : (unsigned)g->index;
    unsigned total = is_browse ? (unsigned)b->total : (unsigned)g->total;
    unsigned at = is_browse ? (unsigned)b->index : (unsigned)(guide.first + g->index);
    int plain = view.kind == VIEW_GUIDE_PLAIN || view.kind == VIEW_BROWSE_PLAIN;
    int unfolded = is_browse ? b->unfolded : g->unfolded;
    snprintf(json, sizeof(json),
             "{\"mode\":\"%s\",\"song\":%u,\"connected\":%d,\"plain\":%d,\"drill\":%d,"
             "\"index\":%u,\"total\":%u,\"at\":%u,\"matched\":%u,\"wrong\":%d,\"mistakes\":[%s],"
             "\"octaves\":[%d,%d],\"unfolded\":%d,\"errors\":%u,\"cursor\":%u,\"group\":%u,"
             "\"want\":%u,\"got\":%u,\"position\":%d,\"changes\":%u,\"played\":%u,"
             "\"jump\":{\"measure\":%u,\"pos\":%u,\"count\":%u,\"group\":%u},"
             "\"metro\":{\"running\":%d,\"bpm\":%u,\"beats\":%u,\"unit\":%u,\"accent\":%d},"
             "\"pomo\":{\"phase\":%d,\"running\":%d,\"focus\":%u,\"rem\":%u},"
             "\"log\":{\"todayMin\":%u,\"totalMin\":%u,\"streak\":%u,\"pomos\":%u},"
             "\"mon\":{\"packets\":%u,\"errors\":%u,\"paused\":%d,\"count\":%u,\"relay\":%d},"
             "\"error\":\"%s\"}",
             mode, selected, connected ? 1 : 0, plain, view.drill,
             index, total, at, g->matched, guide_wrong(g), mistakes,
             upper, lower, unfolded, (unsigned)g->errors, cursor, info.issue.group,
             info.issue.want, info.issue.got, info.issue.position,
             (unsigned)(info.summary.wrong+info.summary.missing+info.summary.extra),
             info.summary.played,
             (unsigned)j.measure, (unsigned)j.pos, (unsigned)j.count, (unsigned)j.group,
             metro.running ? 1 : 0, (unsigned)metro.bpm, (unsigned)metro.beats,
             (unsigned)metro.unit, metro.accent ? 1 : 0,
             (int)pomo.view.phase, pomo.view.running ? 1 : 0,
             (unsigned)pomo.view.focus_min, (unsigned)pomo.view.remaining_sec,
             (unsigned)practice_log.minutes[0], (unsigned)practice_log.total_minutes,
             (unsigned)practice_log_streak(&practice_log), (unsigned)practice_log.pomodoros_today,
             (unsigned)midi_mon.packets, (unsigned)midi_mon.errors,
             midi_mon.paused ? 1 : 0, (unsigned)midi_mon.count, view.relay == RELAY_ACTIVE,
             view.reason ? view.reason : "");
    return json;
}
