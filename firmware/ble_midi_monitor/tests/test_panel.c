#include "panel.h"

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
    panel_view_t v = {.kind = VIEW_SCAN, .first_note = -1};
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
    v.first_note = 60;
    assert(panel_tap(&v, 60, 99) == ACT_NONE && panel_tap(&v, 50, 180) == ACT_SCAN);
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

int main(int argc, char **argv)
{
    preview = argc == 2 && strcmp(argv[1], "--render") == 0;
    test_held_finger();
    test_screens();
    if (!preview) {
        puts("Panel tests passed");
    }
}
