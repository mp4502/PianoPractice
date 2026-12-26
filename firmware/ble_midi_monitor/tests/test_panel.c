#include "panel.h"
#include "staff.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static bool preview;

static void test_held_finger(void)
{
    touch_gate_t gate = {0};
    panel_view_t v = {.generation = 1, .kind = VIEW_LIST, .visible = 4, .total = 4};
    assert(panel_contact(&gate, &v, 1, 33, 62) == ACT_NONE);
    assert(panel_contact(&gate, &v, 0, 0, 0) == ACT_NONE);
    assert(panel_contact(&gate, &v, 0, 0, 0) == ACT_NONE);
    assert(panel_contact(&gate, &v, 1, 162, 173) == ACT_NEXT);
    assert(panel_contact(&gate, &v, 1, 162, 173) == ACT_NONE);
    ++v.generation;
    ++v.page;
    assert(panel_contact(&gate, &v, 1, 33, 62) == ACT_NONE);
    assert(panel_contact(&gate, &v, 0, 0, 0) == ACT_NONE);
    assert(panel_contact(&gate, &v, -1, 0, 0) == ACT_NONE);
    assert(panel_contact(&gate, &v, 0, 0, 0) == ACT_NONE);
    assert(panel_contact(&gate, &v, 1, 33, 62) == ACT_NONE);
    assert(panel_contact(&gate, &v, 0, 0, 0) == ACT_NONE);
    assert(panel_contact(&gate, &v, 0, 0, 0) == ACT_NONE);
    assert(panel_contact(&gate, &v, 1, 33, 62) == 3);
}

static void check_frame(const panel_view_t *v)
{
    uint8_t buf[PANEL_BYTES + 2];
    memset(buf, 0x75, sizeof(buf));
    panel_render(v, buf + 1);
    assert(buf[0] == 0x75 && buf[PANEL_BYTES + 1] == 0x75);
    size_t ink = 0;
    for (size_t i = 1; i <= PANEL_BYTES; ++i) {
        ink += buf[i] != 0xff;
    }
    assert(ink > 150 && ink < PANEL_BYTES - 100);
    if (preview) {
        assert(fwrite(buf + 1, 1, PANEL_BYTES, stdout) == PANEL_BYTES);
    }
}

static void test_screens(void)
{
    panel_view_t v = {.kind = VIEW_SCAN, .auto_open = true};
    assert(panel_tap(&v, 18, 177) == ACT_NONE);
    check_frame(&v);

    v.kind = VIEW_LIST;
    v.row[0] = (device_t){.name = "FP-30X MIDI", .id.bytes = {0xa2, 0x8c, 0x4d},
                          .rssi = -43, .midi_service = true};
    v.row[1] = (device_t){.name = "Studio Keys", .id.bytes = {0x0f, 0x33, 0x56},
                          .rssi = -71, .midi_service = true};
    v.visible = 3;
    v.total = 5;
    assert(panel_tap(&v, 10, 25) == ACT_NONE);
    assert(panel_tap(&v, 90, 18) == ACT_POMO);
    assert(panel_tap(&v, 115, 18) == ACT_METRONOME);
    assert(panel_tap(&v, 160, 18) == ACT_CATALOG);
    assert(panel_tap(&v, 22, 70) == 1 && panel_tap(&v, 188, 132) == 2);
    assert(panel_tap(&v, 35, 176) == ACT_SCAN);
    assert(panel_tap(&v, 100, 176) == ACT_FILTER);
    assert(panel_tap(&v, 170, 176) == ACT_NEXT);
    assert(panel_tap(&v, 200, 100) == ACT_NONE && panel_tap(&v, 10, 200) == ACT_NONE);
    check_frame(&v);
    v.page = 1;
    assert(panel_tap(&v, 5, 53) == 3 && panel_tap(&v, 5, 105) == ACT_NONE);
    assert(panel_tap(&v, 185, 175) == ACT_NEXT);
    v.page = 0;

    v.kind = VIEW_CONNECT;
    assert(panel_tap(&v, 50, 150) == ACT_NONE && panel_tap(&v, 120, 165) == ACT_SCAN);
    check_frame(&v);
    v.kind = VIEW_READY;
    check_frame(&v);
    assert(panel_tap(&v, 50, 18) == ACT_MIDI_MON);
    assert(panel_tap(&v, 100, 18) == ACT_POMO);
    assert(panel_tap(&v, 60, 99) == ACT_NONE && panel_tap(&v, 50, 180) == ACT_SCAN);
    assert(panel_tap(&v, 150, 180) == ACT_PRACTICE);
    v.kind = VIEW_STAFF;
    v.live = (live_snapshot_t){.notes = {60}, .total = 1, .count = 1};
    assert(panel_tap(&v, 35, 15) == ACT_BACK && panel_tap(&v, 172, 15) == ACT_PLAIN);
    assert(panel_tap(&v, 100, 15) == ACT_NONE && panel_tap(&v, 170, 100) == ACT_NONE);
    check_frame(&v);
    v.kind = VIEW_ERROR;
    v.reason = "此设备没有 MIDI 服务";
    strcpy(v.row[0].name, "Studio Audio");
    assert(panel_tap(&v, 18, 174) == ACT_SCAN && panel_tap(&v, 184, 171) == ACT_BACK);
    check_frame(&v);
    v.kind = VIEW_LIST;
    v.visible = 0;
    assert(panel_tap(&v, 42, 60) == ACT_NONE && panel_tap(&v, 162, 180) == ACT_FILTER);
    check_frame(&v);
    v.visible = v.total = 1;
    v.all = true;
    v.row[0].midi_service = false;
    strcpy(v.row[0].name, "Another Digital Keyboard 123");
    assert(panel_tap(&v, 35, 118) == ACT_NONE);
    check_frame(&v);
    v.all = false;
    v.row[0].name[0] = 0;
    assert(panel_tap(&v, 194, 180) == ACT_SCAN);
    check_frame(&v);
    v.kind = VIEW_REJOIN;
    check_frame(&v);
    v.kind = VIEW_CLOSING;
    check_frame(&v);
    v.kind = VIEW_TOUCH_ERROR;
    check_frame(&v);
}

static void test_relay(void)
{
    panel_view_t v = {.kind = VIEW_READY, .connected = true, .auto_open = true};
    strcpy(v.row[0].name, "FP-30X MIDI");
    const relay_state_t states[] = {
        RELAY_OFF, RELAY_WAITING, RELAY_PAIRING, RELAY_ACTIVE, RELAY_ERROR
    };
    uint8_t frames[sizeof(states)/sizeof(states[0])][PANEL_BYTES];
    for (unsigned i = 0; i < sizeof(states)/sizeof(states[0]); ++i) {
        v.relay = states[i];
        assert(panel_tap(&v, 129, 18) == ACT_POMO);
        assert(panel_tap(&v, 130, 18) == ACT_RELAY_TOGGLE);
        assert(panel_tap(&v, 199, 35) == ACT_RELAY_TOGGLE);
        assert(panel_tap(&v, 164, 36) == ACT_NONE);
        assert(panel_tap(&v, 150, 180) == ACT_PRACTICE);
        check_frame(&v);
        panel_render(&v, frames[i]);
        for (unsigned j = 0; j < i; ++j) {
            assert(memcmp(frames[i], frames[j], PANEL_BYTES) != 0);
        }
    }
    v.kind = VIEW_MIDI_MON;
    v.relay = RELAY_WAITING;
    assert(panel_tap(&v, 129, 18) == ACT_NONE);
    assert(panel_tap(&v, 165, 18) == ACT_RELAY_TOGGLE);
    assert(panel_tap(&v, 165, 36) == ACT_NONE);
    check_frame(&v);
    v.relay = RELAY_ACTIVE;
    midi_mon_toggle_pause(&v.mon);
    assert(panel_tap(&v, 165, 18) == ACT_RELAY_TOGGLE);
    assert(panel_tap(&v, 100, 175) == ACT_MON_PAUSE);
    check_frame(&v);
    v.connected = false;
    v.relay = RELAY_OFF;
    assert(panel_tap(&v, 165, 18) == ACT_NONE);
    check_frame(&v);
}

static void test_practice(void)
{
    panel_view_t v = {.kind = VIEW_STAFF};
    check_frame(&v);
    v.live = (live_snapshot_t){.notes = {66}, .count = 1, .total = 1};
    check_frame(&v);
    v.live = (live_snapshot_t){.notes = {48,60,64,67}, .count = 4, .total = 4};
    check_frame(&v);
    v.live = (live_snapshot_t){.notes = {50,62,66,69}, .count = 4, .total = 4, .sustain = true};
    check_frame(&v);
    v.kind = VIEW_PLAIN;
    assert(panel_tap(&v, 0, 0) == ACT_PLAIN && panel_tap(&v, 199, 199) == ACT_PLAIN);
    check_frame(&v);
    v.live = (live_snapshot_t){.notes = {48,60,64,67}, .count = 4, .total = 4};
    check_frame(&v);
    v.kind = VIEW_STAFF;
    v.live = (live_snapshot_t){.notes = {21,108}, .count = 2, .total = 2};
    check_frame(&v);
    v.live = (live_snapshot_t){.notes = {58,59,60,61,62,63,64,65}, .count = 8, .total = 8};
    check_frame(&v);
    v.live = (live_snapshot_t){.notes = {37,39,42,46,61,63,66,70}, .count = 8, .total = 12};
    check_frame(&v);
    v.live = (live_snapshot_t){.notes = {0,1,2,3,124,125,126,127}, .count = 8, .total = 128};
    check_frame(&v);
    v.live = (live_snapshot_t){.notes = {48,64}, .count = 2, .total = 2};
    check_frame(&v);
    v.kind = VIEW_PLAIN;
    check_frame(&v);
}

static void test_staff(void)
{
    live_snapshot_t group = {.notes = {43,50,57,60,64,66,67,77}, .count = 8, .total = 8};
    staff_layout_t s = staff_layout(&group, false);
    assert(!s.pitch[2].upper && s.pitch[3].upper);
    assert(s.pitch[0].y == s.lower_y + 4*s.gap);    // G2
    assert(s.pitch[1].y == s.lower_y + 2*s.gap);    // D3
    assert(s.pitch[2].y == s.lower_y);              // A3
    assert(s.pitch[3].y == s.upper_y + 5*s.gap);  // C4, first ledger line below
    assert(s.pitch[4].y == s.upper_y + 4*s.gap);  // E4
    assert(s.pitch[5].accidental == ACC_SHARP && s.pitch[5].y == s.upper_y + 7*s.gap/2);
    assert(s.pitch[6].y == s.upper_y + 3*s.gap);  // G4
    assert(s.pitch[7].y == s.upper_y);            // F5
    char name[6];
    pitch_name(name, 1);
    assert(strcmp(name, "C#-1") == 0);
    pitch_name(name, 60);
    assert(strcmp(name, "C4") == 0);
    pitch_name(name, 108);
    assert(strcmp(name, "C8") == 0);

    for (int plain = 0; plain < 2; ++plain) {
        for (int key = 0; key < 128; ++key) {
            group = (live_snapshot_t){.notes = {key}, .count = 1, .total = 1};
            s = staff_layout(&group, plain);
            assert(s.pitch[0].upper == (key >= 60));
            assert(s.pitch[0].y >= (plain ? 2 : 31) && s.pitch[0].y <= (plain ? 197 : 162));
            uint8_t pixels[PANEL_BYTES + 2];
            memset(pixels, 0xff, sizeof(pixels));
            staff_draw(pixels + 1, &group, plain);
            int offset = s.pitch[0].y * PANEL_WIDTH + s.pitch[0].x;
            assert(!(pixels[1 + offset / 8] & (0x80 >> (offset % 8))));
            assert(pixels[0] == 0xff && pixels[PANEL_BYTES + 1] == 0xff);
        }
    }
}

static void test_catalog(void)
{
    panel_view_t v = {.kind = VIEW_LIST};
    assert(panel_tap(&v, 160, 18) == ACT_CATALOG);
    v.kind = VIEW_READY;
    assert(panel_tap(&v, 82, 175) == ACT_CATALOG);
    v.kind = VIEW_READING;
    assert(panel_tap(&v, 50, 70) == ACT_NONE && panel_tap(&v, 110, 175) == ACT_BACK);
    check_frame(&v);
    v.kind = VIEW_CATALOG;
    v.visible = 3;
    v.scores[0] = (card_score_t){.title="晨光练习曲 单手版", .bpm=80, .measures=4, .groups=16};
    v.scores[1] = (card_score_t){.title="晨光练习曲 双手版", .bpm=80, .measures=4, .groups=16};
    check_frame(&v);
    assert(panel_tap(&v, 120, 78) == 1 && panel_tap(&v, 170, 175) == ACT_NEXT);
    v.page = 1;
    v.scores[0] = (card_score_t){.title="五指练习", .bpm=60, .measures=2, .groups=8};
    check_frame(&v);
    v.page = 0;
    v.skipped = 1;
    v.visible = 1;
    check_frame(&v);
    assert(panel_tap(&v, 180, 177) == ACT_CATALOG);
    v.truncated = true;
    v.visible = 32;
    v.scores[0] = (card_score_t){.title="A very long piece title that must be shortened", .bpm=300, .measures=1500, .groups=12345};
    check_frame(&v);
    // Different kana titles must not both render as question marks.
    uint8_t a[PANEL_BYTES], b[PANEL_BYTES];
    v.scores[0] = (card_score_t){.title="そら", .pickup=true, .bpm=84, .measures=3, .groups=9};
    panel_render(&v,a);
    strcpy(v.scores[0].title,"??");
    panel_render(&v,b);
    assert(memcmp(a,b,sizeof(a)));
    strcpy(v.scores[0].title,"ソラ");
    panel_render(&v,a);
    assert(memcmp(a,b,sizeof(a)));
    v = (panel_view_t){.kind = VIEW_CATALOG};
    for (int status = CATALOG_NO_CARD; status <= CATALOG_IO_ERROR; ++status) {
        v.catalog_status = status;
        assert(panel_tap(&v, 152, 167) == ACT_CATALOG && panel_tap(&v, 46, 167) == ACT_BACK);
        check_frame(&v);
    }
}

static void test_lesson(void)
{
    panel_view_t v = {.kind = VIEW_LESSON};
    v.scores[0] = (card_score_t){.title="晨光练习曲 双手版", .bpm=80, .measures=4, .groups=16};
    v.guide = (guide_view_t){.total = 16,
        .target = {.measure = 1, .beat = 1, .notes = {48,60}, .upper = 2, .count = 2}};
    assert(panel_tap(&v, 123, 18) == ACT_MIDI_MON);
    assert(panel_tap(&v, 120, 176) == ACT_CHOOSE_DEVICE);
    assert(panel_tap(&v, 35, 126) == ACT_BROWSE);
    assert(panel_tap(&v, 100, 126) == ACT_METRONOME);
    assert(panel_tap(&v, 165, 126) == ACT_POMO);
    check_frame(&v);
    v.connected = true;
    assert(panel_tap(&v, 120, 176) == ACT_START);
    check_frame(&v);
    v.kind = VIEW_GUIDE;
    assert(panel_tap(&v, 90, 120) == ACT_NONE);
    assert(panel_tap(&v, 19, 15) == ACT_BACK && panel_tap(&v, 155, 20) == ACT_PLAIN);
    check_frame(&v);
    v.guide.wrong_count = 1;
    v.guide.wrong[0] = 62;
    check_frame(&v);
    v.guide.matched = 1;
    v.guide.wrong_count = 0;
    check_frame(&v);
    v.guide.wrong_count = 1;
    v.guide.wrong[0] = 66;
    check_frame(&v);
    v.kind = VIEW_GUIDE_PLAIN;
    assert(panel_tap(&v, 6, 4) == ACT_PLAIN);
    check_frame(&v);
    v.kind = VIEW_LESSON;
    v.paused = true;
    v.guide.index = 6;
    v.guide.target.measure = 2;
    v.guide.errors = 2;
    v.guide.error_groups = 1;
    v.guide.first_error_measure = 1;
    assert(panel_tap(&v, 26, 176) == ACT_BACK && panel_tap(&v, 94, 176) == ACT_RESTART);
    assert(panel_tap(&v, 151, 176) == ACT_START);
    check_frame(&v);
    v.kind = VIEW_FINISHED;
    v.guide.index = 16;
    assert(panel_tap(&v, 92, 176) == ACT_RESTART && panel_tap(&v, 146, 176) == ACT_FLOW);
    check_frame(&v);
    v.guide.errors = 0;
    check_frame(&v);

    v.kind = VIEW_GUIDE;
    v.guide.index = 8;
    v.guide.wrong_count = 0;
    v.guide.target = (score_step_t){.measure = 3, .count = 2, .notes = {57,64}, .upper = 1};
    staff_layout_t s = staff_target_layout(&v.guide.target, false);
    assert(s.pitch[0].upper && !s.pitch[1].upper && s.pitch[0].y < s.pitch[1].y);
    check_frame(&v);
    v.guide.target = (score_step_t){.measure = 4, .count = 10, .upper = 0x3e0,
        .notes = {37,39,42,44,46,61,63,66,68,70}};
    check_frame(&v);
}

static void test_transfer(void)
{
    panel_view_t v = {.kind = VIEW_CATALOG};
    assert(panel_tap(&v, 135, 3) == ACT_NONE);
    assert(panel_tap(&v, 145, 20) == ACT_TRANSFER);
    v.catalog_status = CATALOG_NO_FOLDER;
    assert(panel_tap(&v, 160, 18) == ACT_TRANSFER);
    v.kind = VIEW_TRANSFER_START;
    assert(panel_tap(&v, 150, 181) == ACT_BACK);
    check_frame(&v);
    v.kind = VIEW_TRANSFER;
    v.transfer = (transfer_info_t){"Piano-3A7C", "J7WHN6T94KPG", "192.168.4.1"};
    assert(panel_tap(&v, 85, 120) == ACT_NONE && panel_tap(&v, 8, 152) == ACT_BACK);
    check_frame(&v);
    v.kind = VIEW_TRANSFER_ERROR;
    v.reason = "请检查 SD 卡";
    assert(panel_tap(&v, 34, 186) == ACT_BACK && panel_tap(&v, 131, 177) == ACT_TRANSFER);
    check_frame(&v);
}

static void test_flow(void)
{
    panel_view_t v = {.kind = VIEW_LESSON, .connected = true};
    assert(panel_tap(&v, 11, 188) == ACT_BACK);
    assert(panel_tap(&v, 105, 180) == ACT_START);
    assert(panel_tap(&v, 170, 171) == ACT_FLOW);
    v.scores[0] = (card_score_t){.title="晨光练习曲 双手版", .bpm=80, .measures=4, .groups=16};
    v.kind = VIEW_FLOW;
    assert(panel_tap(&v, 53, 180) == ACT_BACK && panel_tap(&v, 75, 171) == ACT_END);
    assert(panel_tap(&v, 54, 131) == ACT_NONE);
    check_frame(&v);
    v.kind = VIEW_MATCHING;
    assert(panel_tap(&v, 112, 178) == ACT_NONE);
    check_frame(&v);
    v.kind = VIEW_REPORT;
    v.flow.summary = (flow_summary_t){.wrong=1, .missing=1, .extra=1, .expected=16, .played=17};
    assert(panel_tap(&v, 165, 176) == ACT_DETAILS && panel_tap(&v, 95, 174) == ACT_FLOW);
    check_frame(&v);
    v.kind = VIEW_ISSUE;
    v.flow.measure = 1;
    v.flow.beat = 3;
    v.flow.issue = (flow_issue_t){.group=2, .want=64, .got=66};
    assert(panel_tap(&v, 31, 15) == ACT_BACK && panel_tap(&v, 108, 55) == ACT_NONE);
    assert(panel_tap(&v, 11, 185) == ACT_PREV && panel_tap(&v, 182, 165) == ACT_NEXT);
    assert(panel_tap(&v, 91, 180) == ACT_DRILL);
    check_frame(&v);
    v.flow.cursor = 1;
    v.flow.measure = 2;
    v.flow.beat = 1;
    v.flow.issue = (flow_issue_t){.group=4, .want=45, .got=FLOW_NO_NOTE};
    check_frame(&v);
    v.flow.cursor = 2;
    v.flow.measure = 4;
    v.flow.beat = 4;
    v.flow.issue = (flow_issue_t){.group=15, .want=FLOW_NO_NOTE, .got=61, .position=1};
    check_frame(&v);
    v.flow.summary = (flow_summary_t){.expected=16, .played=16, .wrong=1};
    v.flow.cursor = 0;
    v.flow.issue = (flow_issue_t){.group=2, .want=64, .got=66};
    v.flow.measure = 10;
    v.flow.beat = 2.5f;
    assert(panel_tap(&v, 166, 181) == ACT_DRILL && panel_tap(&v, 65, 170) == ACT_BACK);
    v.connected = false;
    assert(panel_tap(&v, 166, 181) == ACT_CHOOSE_DEVICE);
    check_frame(&v);
    v.kind = VIEW_REPORT;
    v.flow.summary.wrong = 0;
    assert(panel_tap(&v, 180, 181) == ACT_CHOOSE_DEVICE);
    v.connected = true;
    assert(panel_tap(&v, 180, 181) == ACT_FLOW && panel_tap(&v, 42, 179) == ACT_BACK);
    check_frame(&v);
    v.kind = VIEW_FINISHED;
    v.drill = true;
    v.guide = (guide_view_t){.total=4, .index=4};
    assert(panel_tap(&v, 40, 170) == ACT_BACK);
    check_frame(&v);
}

static void check_comparison(const guide_view_t *v, bool plain)
{
    staff_comparison_t pair = staff_compare_layout(v, plain);
    int gap = pair.actual.gap;
    assert(pair.expected.gap == gap && gap >= 3);
    assert(pair.expected.upper_y == pair.actual.upper_y);
    assert(pair.expected.lower_y == pair.actual.lower_y);
    for (int right = 0; right < 2; ++right) {
        unsigned count = right ? pair.played.count : v->target.count;
        const staff_layout_t *s = right ? &pair.actual : &pair.expected;
        for (unsigned i = 0; i < count; ++i) {
            staff_pitch_t p = s->pitch[i];
            assert(p.y - gap - 1 >= (plain ? 2 : 31));
            assert(p.y + gap + 1 <= (plain ? 197 : 162));
            assert(p.x + gap + 1 < (right ? 194 : COMPARE_DIVIDER));
            assert(p.x - gap - 1 > (right ? COMPARE_DIVIDER : 10));
        }
    }
}

static void test_comparison(void)
{
    panel_view_t v = {.kind=VIEW_GUIDE, .connected=true};
    guide_view_t *g = &v.guide;
    *g = (guide_view_t){.index=1, .total=16,
        .target={.measure=1, .beat=2, .notes={62}, .count=1, .upper=1}};
    check_frame(&v);
    g->index = 0;
    g->target = (score_step_t){.measure=1, .beat=1, .notes={60}, .count=1, .upper=1};
    g->wrong_count = 1;
    for (unsigned i = 0; i < 128; ++i) {
        if (i == 60) continue;
        g->wrong[0] = i;
        check_comparison(g, false);
        check_comparison(g, true);
    }
    g->wrong[0] = 59;
    staff_comparison_t p = staff_compare_layout(g, false);
    assert(p.actual.pitch[0].upper && p.actual.pitch[0].y > p.expected.pitch[0].y);
    g->wrong[0] = 61;
    p = staff_compare_layout(g, false);
    assert(p.expected.pitch[0].y == p.actual.pitch[0].y);
    assert(p.expected.pitch[0].accidental == ACC_NONE && p.actual.pitch[0].accidental == ACC_SHARP);
    check_frame(&v);
    g->wrong[0] = 72;
    p = staff_compare_layout(g, false);
    assert(p.expected.pitch[0].y - p.actual.pitch[0].y == 7*p.actual.gap/2);
    check_frame(&v);
    g->target = (score_step_t){.measure=1, .beat=1, .notes={48,60}, .count=2, .upper=2};
    g->wrong_count = 2;
    g->wrong[0] = 66;
    g->wrong[1] = 50;
    p = staff_compare_layout(g, false);
    assert(!p.matched && p.played.count == 2 && p.played.upper == 2);
    assert(p.played.notes[0] == 50 && p.played.notes[1] == 66);
    check_frame(&v);
    g->matched = 2;
    g->wrong_count = 1;
    g->wrong[0] = 47;
    p = staff_compare_layout(g, false);
    assert(p.matched == 2 && p.played.notes[0] == 47 && !p.actual.pitch[0].upper);
    assert(p.expected.pitch[1].y == p.actual.pitch[1].y);
    check_frame(&v);
    g->target = (score_step_t){.measure=4, .count=10, .upper=0x3e0,
        .notes={39,42,44,46,49,63,66,68,70,73}};
    g->matched = 0x1ef;
    g->wrong_count = 2;
    g->wrong[0] = 47;
    g->wrong[1] = 71;
    check_comparison(g, false);
    check_comparison(g, true);
    check_frame(&v);
    // A high chord in a single part uses the idle staff's space. The
    // cross-staff comparison must still show both clefs if the error is low.
    *g = (guide_view_t){.total=2,
        .target={.measure=1, .count=2, .notes={91,95}, .upper=3},
        .wrong_count=1, .wrong={93}, .matched=1};
    p = staff_compare_layout(g, false);
    assert(p.expected.visible == STAFF_UPPER && p.actual.visible == STAFF_UPPER);
    assert(p.expected.gap == 10 && p.expected.pitch[0].y == p.actual.pitch[0].y);
    assert(p.expected.upper_mark.octaves == 1 && p.actual.upper_mark.octaves == 1);
    assert(p.expected.pitch[1].y == p.expected.upper_y - 3*p.expected.gap/2);
    assert(p.expected.pitch[0].y == p.expected.upper_y - p.expected.gap/2);
    check_comparison(g, false);
    g->wrong[0] = 38;
    p = staff_compare_layout(g, false);
    assert(p.expected.visible == STAFF_BOTH && p.actual.visible == STAFF_BOTH);
    check_comparison(g, true);
    g->target = (score_step_t){.measure=1, .count=2, .notes={21,23}};
    g->wrong[0] = 24;
    p = staff_compare_layout(g, false);
    assert(p.actual.visible == STAFF_LOWER);
    check_comparison(g, false);
    // A deliberately impossible hand crossing plus the MIDI range limits.
    *g = (guide_view_t){.total=1,
        .target={.measure=1, .count=4, .notes={21,22,107,108}, .upper=5},
        .wrong_count=6, .wrong={0,9,59,60,120,127}};
    check_comparison(g, false);
    check_comparison(g, true);
    check_frame(&v);
}

static bool black(const uint8_t *image, int x, int y)
{
    assert(x >= 0 && x < PANEL_WIDTH && y >= 0 && y < PANEL_WIDTH);
    return !(image[(y*PANEL_WIDTH + x)/8] & (0x80 >> (x%8)));
}

static void test_source_notation(void)
{
    // Same written B4 in the centre of two G staves. The upper hand
    // actually plays B5, even though it needs no automatic octave shift.
    panel_view_t v = {.kind=VIEW_GUIDE, .connected=true, .guide={.total=2,
        .target={.measure=1, .count=2, .notes={71,83}, .upper=2,
                 .clefs=LOWER_G, .fifths={2,2}, .octaves={1,0}, .planned=true}}};
    score_step_t *step = &v.guide.target;
    assert(panel_tap(&v,111,98)==ACT_OCTAVES);
    for (int plain=0; plain<=1; ++plain) {
        staff_layout_t s = staff_target_layout(step,plain);
        assert(s.visible==STAFF_BOTH && s.clefs==LOWER_G);
        assert(s.upper_mark.octaves==1 && !s.lower_mark.octaves);
        assert(s.pitch[0].y==s.lower_y+2*s.gap && s.pitch[1].y==s.upper_y+2*s.gap);
        uint8_t image[PANEL_BYTES];
        memset(image,255,sizeof image);
        staff_target(image,step,0,plain);
        for (int dy=0;dy<4*s.gap;dy++) for (int x=10;x<15+4*s.gap;x++)
            assert(black(image,x,s.upper_y+dy)==black(image,x,s.lower_y+dy));
    }
    check_frame(&v);
    // A key-signature F# has no local sharp. A wrongly played F must have
    // a natural at the very same position and must not remove the 8va.
    *step=(score_step_t){.measure=2,.count=1,.notes={78},.upper=1,.fifths={2,2},
                         .octaves={1,0},.planned=true};
    v.guide.wrong_count=1;
    v.guide.wrong[0]=77;
    staff_comparison_t c=staff_compare_layout(&v.guide,false);
    assert(c.expected.upper_mark.octaves==1 && c.actual.upper_mark.octaves==1);
    assert(c.expected.pitch[0].y==c.actual.pitch[0].y);
    assert(c.expected.pitch[0].accidental==ACC_NONE && c.actual.pitch[0].accidental==ACC_NATURAL);
    check_frame(&v);
    step->courtesy=1;
    assert(staff_target_layout(step,false).pitch[0].accidental==ACC_SHARP);
    v.guide.matched=1;
    c=staff_compare_layout(&v.guide,false);
    assert(c.expected.pitch[0].accidental==ACC_SHARP && c.actual.pitch[1].accidental==ACC_SHARP);
    v.guide.matched=0;
    *step=(score_step_t){.measure=0,.beat=4.5f,.count=1,.notes={88},.upper=1,.courtesy=1};
    assert(staff_target_layout(step,false).visible==STAFF_UPPER);
    assert(staff_target_layout(step,false).pitch[0].accidental==ACC_NATURAL);
    *step=(score_step_t){.measure=3,.count=1,.notes={88},.upper=1,.planned=true};
    assert(staff_target_layout(step,false).upper_mark.octaves==0);
    *step=(score_step_t){.measure=4,.count=1,.notes={70},.upper=1,.flats=1};
    staff_layout_t flat=staff_target_layout(step,false);
    assert(flat.pitch[0].y==flat.upper_y+2*flat.gap);
    assert(flat.pitch[0].accidental==ACC_FLAT);
    step->fifths[0]=-1;
    assert(staff_target_layout(step,false).pitch[0].accidental==ACC_NONE);
    char name[6];
    spelled_name(name,70,-1);assert(!strcmp(name,"Bb4"));
    spelled_name(name,60,1);assert(!strcmp(name,"B#3"));
    spelled_name(name,59,-1);assert(!strcmp(name,"Cb4"));
}

static void test_octave_lines(void)
{
    // A one-octave marking moves a whole chord by seven diatonic steps,
    // without changing the displayed pitch names or the comparison scale.
    panel_view_t v = {.kind=VIEW_GUIDE, .connected=true,
        .guide={.total=3, .target={.measure=1,.count=2,.notes={91,95},.upper=3}}};
    score_step_t *target = &v.guide.target;
    uint8_t pixels[PANEL_BYTES];
    for (int plain=0; plain<=1; ++plain) {
        staff_layout_t s = staff_target_layout(target, plain);
        assert(s.upper_mark.octaves == 1 && !s.lower_mark.octaves);
        assert(s.visible == STAFF_UPPER && s.pitch[1].y < s.pitch[0].y);
        assert(s.upper_mark.y >= (plain ? 2 : 31));
        assert(s.upper_mark.y + 14 < s.pitch[1].y);
        memset(pixels, 255, sizeof pixels);
        staff_target(pixels, target, 0, plain);
        int y = s.upper_mark.y + 2;
        assert(black(pixels,165,y) && black(pixels,165,y+7));
        assert(black(pixels,156,y) && !black(pixels,159,y)); // dash and gap
        assert(black(pixels,s.pitch[0].x-8,s.upper_y-s.gap));
        assert(target->notes[0] == 91 && target->notes[1] == 95);
    }
    check_frame(&v);
    v.guide.wrong_count = 1;
    v.guide.wrong[0] = 79; // G5 instead of G6
    staff_comparison_t p = staff_compare_layout(&v.guide, false);
    assert(p.expected.upper_mark.octaves == 1 && p.actual.upper_mark.octaves == 1);
    assert(p.actual.pitch[0].y-p.expected.pitch[0].y == 7*p.expected.gap/2);
    check_frame(&v);
    v.kind = VIEW_GUIDE_PLAIN;
    check_frame(&v);
    v.kind = VIEW_GUIDE;
    v.guide.wrong_count = 0;
    *target = (score_step_t){.measure=2,.count=2,.notes={21,24}};
    staff_layout_t low = staff_target_layout(target,false);
    assert(low.visible == STAFF_LOWER && low.lower_mark.octaves == -1);
    assert(low.lower_mark.y > low.pitch[0].y && low.lower_mark.y+14 <= 163);
    check_frame(&v);
    *target = (score_step_t){.measure=3,.count=2,.notes={38,108},.upper=2};
    staff_layout_t both = staff_target_layout(target,false);
    assert(both.upper_mark.octaves == 2 && both.lower_mark.octaves == 0);
    assert(both.visible == STAFF_BOTH);
    check_frame(&v);
    *target = (score_step_t){.measure=3,.count=2,.notes={60,91},.upper=3};
    assert(staff_target_layout(target,false).upper_mark.octaves == 0);
    *target = (score_step_t){.measure=3,.count=1,.notes={78},.upper=1,.grace=true};
    check_frame(&v);
    // This crossed score plus the full incoming MIDI range reaches the
    // minimum gap. A marking may never push a pitch into the captions.
    v.guide = (guide_view_t){.total=1,
        .target={.measure=1,.count=8,.upper=13,.notes={32,39,41,48,71,88,98,101}},
        .matched=3, .wrong_count=8, .wrong={1,11,18,27,55,74,82,127}};
    check_comparison(&v.guide,false);
    check_comparison(&v.guide,true);
}

static void test_tuplet_hints(void)
{
    panel_view_t v = {.kind=VIEW_GUIDE,.connected=true,.guide={.total=3,
        .target={.measure=1,.beat=1,.count=2,.upper=2,.notes={48,60}}}};
    uint8_t normal[PANEL_BYTES],marked[PANEL_BYTES];
    panel_render(&v,normal);
    v.guide.target.actual=3;
    v.guide.target.normal=2;
    panel_render(&v,marked);
    assert(memcmp(normal,marked,PANEL_BYTES));
    assert(!memcmp(normal,marked,25*163)); // the two written pitches never move
    v.guide.matched=1; panel_render(&v,marked);
    v.guide.target.actual=0; panel_render(&v,normal);
    assert(!memcmp(normal,marked,PANEL_BYTES)); // pending notes take priority
    v.guide.matched=0;
    v.guide.target.value=32;
    v.guide.target.value_staff=1;
    panel_render(&v,normal);
    v.guide.target.dots=2;
    v.guide.target.value=4;
    panel_render(&v,marked);
    assert(memcmp(normal,marked,PANEL_BYTES));
    assert(!memcmp(normal,marked,25*163));
    v=(panel_view_t){.kind=VIEW_ISSUE,.connected=true,.flow={.summary.wrong=1,
        .issue={.want=62,.got=63},.measure=1,.beat=4.0f/3,.has_issue=true}};
    panel_render(&v,marked);
    v.flow.beat=1.33203125f;
    panel_render(&v,normal);
    assert(memcmp(normal,marked,PANEL_BYTES));
}

static void test_browse_and_metronome(void)
{
    panel_view_t v = {.kind = VIEW_BROWSE};
    v.scores[0] = (card_score_t){.title = "晨光练习曲 双手版", .bpm = 80, .measures = 4, .groups = 16};
    v.metro = (metro_config_t){.bpm = 80, .beats = 4, .unit = 4, .accent = true};
    v.browse = (browse_view_t){
        .index = 2, .total = 16, .measure_pos = 0, .measure_count = 4,
        .target = {.measure = 1, .beat = 3, .count = 2, .notes = {48, 64}, .upper = 2},
    };
    assert(panel_tap(&v, 20, 15) == ACT_BACK);
    assert(panel_tap(&v, 98, 15) == ACT_JUMP);
    assert(panel_tap(&v, 172, 15) == ACT_METRONOME);
    assert(panel_tap(&v, 20, 180) == ACT_PREV);
    assert(panel_tap(&v, 100, 180) == ACT_PLAIN);
    assert(panel_tap(&v, 176, 180) == ACT_NEXT);
    check_frame(&v);

    v.metro.running = true;
    check_frame(&v);

    v.kind = VIEW_BROWSE_PLAIN;
    assert(panel_tap(&v, 20, 100) == ACT_PREV);
    assert(panel_tap(&v, 100, 100) == ACT_PLAIN);
    assert(panel_tap(&v, 180, 100) == ACT_NEXT);
    check_frame(&v);

    v.kind = VIEW_JUMP;
    v.jump = (browse_jump_t){.measure = 2, .pos = 1, .count = 4, .group = 4};
    assert(panel_tap(&v, 20, 120) == ACT_STEP_M5);
    assert(panel_tap(&v, 70, 120) == ACT_STEP_M1);
    assert(panel_tap(&v, 120, 120) == ACT_STEP_P1);
    assert(panel_tap(&v, 175, 120) == ACT_STEP_P5);
    assert(panel_tap(&v, 40, 175) == ACT_BACK);
    assert(panel_tap(&v, 140, 175) == ACT_CONFIRM);
    check_frame(&v);

    v.kind = VIEW_METRONOME;
    v.metro_has_song = true;
    assert(panel_tap(&v, 160, 16) == ACT_METRO_METER);
    assert(panel_tap(&v, 20, 120) == ACT_STEP_M5);
    assert(panel_tap(&v, 70, 120) == ACT_STEP_M1);
    assert(panel_tap(&v, 120, 120) == ACT_STEP_P1);
    assert(panel_tap(&v, 175, 120) == ACT_STEP_P5);
    assert(panel_tap(&v, 40, 175) == ACT_BACK);
    assert(panel_tap(&v, 140, 175) == ACT_METRO_TOGGLE);
    check_frame(&v);

    v.metro_has_song = false;
    v.metro.running = false;
    v.metro.beats = 1;
    v.metro.accent = false;
    check_frame(&v);

    // Pomodoro & GitHub-style 5-level heatmap screens.
    practice_log_t log;
    practice_log_init(&log, practice_log_date_to_day(2026, 12, 24), true);
    static const uint16_t demo[14] = {35, 20, 65, 0, 12, 45, 70, 25, 0, 10, 50, 30, 80, 15};
    for (unsigned i = 0; i < HEATMAP_DAYS; ++i) {
        log.minutes[i] = demo[(i * 3u + i / 7u) % 14u];
        log.total_minutes += log.minutes[i];
    }
    log.minutes[0] = 35; log.minutes[1] = 50; log.minutes[2] = 25; log.minutes[3] = 75;
    log.pomodoros_today = 2;

    v.kind = VIEW_POMO;
    v.pomo = (pomo_view_t){.phase = POMO_IDLE, .focus_min = 25, .break_min = 5, .remaining_sec = 1500};
    v.heatmap = heatmap_view_from_log(&log);
    assert(panel_tap(&v, 160, 16) == ACT_HEATMAP);
    assert(panel_tap(&v, 50, 120) == ACT_STEP_M5);
    assert(panel_tap(&v, 150, 120) == ACT_STEP_P5);
    assert(panel_tap(&v, 40, 175) == ACT_BACK);
    assert(panel_tap(&v, 140, 175) == ACT_POMO_TOGGLE);
    check_frame(&v);

    v.pomo.phase = POMO_FOCUS;
    v.pomo.running = true;
    v.pomo.remaining_sec = 18 * 60 + 42;
    assert(panel_tap(&v, 100, 120) == ACT_POMO_STOP);
    check_frame(&v);

    v.kind = VIEW_HEATMAP;
    assert(panel_tap(&v, 25, 16) == ACT_BACK);
    assert(panel_tap(&v, 100, 100) == ACT_NONE);
    check_frame(&v);

    // MIDI raw data test monitor screen.
    v.kind = VIEW_MIDI_MON;
    v.connected = true;
    midi_mon_reset(&v.mon);
    assert(panel_tap(&v, 30, 175) == ACT_BACK);
    assert(panel_tap(&v, 100, 175) == ACT_MON_PAUSE);
    assert(panel_tap(&v, 165, 175) == ACT_MON_CLEAR);
    assert(panel_tap(&v, 100, 90) == ACT_NONE);
    check_frame(&v);
    const uint8_t pkt1[] = {0x87, 0xe8, 0x90, 60, 82};
    const uint8_t pkt2[] = {0x80, 0x82, 0xb0, 64, 127};
    const uint8_t pkt3[] = {0x80, 0x85, 0x90, 60, 80, 64, 75, 67, 70};
    midi_mon_record_packet(&v.mon, pkt1, sizeof(pkt1), 100);
    midi_mon_record_packet(&v.mon, pkt2, sizeof(pkt2), 200);
    midi_mon_record_packet(&v.mon, pkt3, sizeof(pkt3), 300);
    check_frame(&v);
    midi_mon_toggle_pause(&v.mon);
    check_frame(&v);
}

int main(int argc, char **argv)
{
    preview = argc == 2 && strcmp(argv[1], "--render") == 0;
    test_held_finger();
    test_screens();
    test_practice();
    test_staff();
    test_catalog();
    test_lesson();
    test_transfer();
    test_flow();
    test_comparison();
    test_octave_lines();
    test_source_notation();
    test_tuplet_hints();
    test_browse_and_metronome();
    test_relay();
    if (!preview) {
        puts("Panel tests passed");
    }
}
