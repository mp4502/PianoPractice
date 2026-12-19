#include "ble_midi.h"
#include "live_notes.h"
#include "live_refresh.h"
#include "panel.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static void receive(const midi_event_t *event, void *context)
{
    live_notes_apply(context, event);
}

int main(void)
{
    // A complete two-staff chord is played and released before the first refresh.
    const uint8_t stroke[] = {
        0x80, 0x80, 0x91, 50, 65, 0x83, 0x90, 69, 72, 62, 85, 66, 80,
        0xa1, 0x80, 62, 60, 69, 72, 66, 70, 0xaf, 0x91, 50, 0,
    };
    live_notes_t notes = {0};
    live_refresh_t refresh = {0};
    assert(ble_midi_decode(stroke, sizeof(stroke), receive, &notes));
    live_snapshot_t group = live_notes_snapshot(&notes);
    assert(!group.held && !group.sustain && group.count == 4);
    assert(!live_refresh_due(&refresh, &group, 40));
    assert(live_refresh_due(&refresh, &group, 160));

    uint8_t actual[PANEL_BYTES], expected[PANEL_BYTES];
    panel_view_t view = {.kind = VIEW_STAFF, .live = refresh.drawn};
    panel_render(&view, actual);
    view.live = (live_snapshot_t){.notes = {50,62,66,69}, .count = 4, .total = 4};
    panel_render(&view, expected);
    assert(!memcmp(actual, expected, PANEL_BYTES));

    // A new pedal-held note replaces the retained chord. Realtime traffic is ignored.
    const uint8_t pedal[] = {
        0x81, 0x85, 0xb0, 64, 127, 0x86, 0x90, 60, 90,
        0x87, 0xfe, 0x88, 60, 0,
    };
    assert(ble_midi_decode(pedal, sizeof(pedal), receive, &notes));
    group = live_notes_snapshot(&notes);
    assert(group.held && group.sustain && group.count == 1 && group.notes[0] == 60);
    assert(!live_refresh_due(&refresh, &group, 200));
    assert(!live_refresh_due(&refresh, &group, 809));
    assert(live_refresh_due(&refresh, &group, 810));
    view.live = group;
    panel_render(&view, actual);
    assert(memcmp(actual, expected, PANEL_BYTES));

    // Releasing the pedal changes the status, but the plain score remains identical.
    view.kind = VIEW_PLAIN;
    panel_render(&view, expected);
    const uint8_t up[] = {0x88, 0x80, 0xb0, 64, 0};
    assert(ble_midi_decode(up, sizeof(up), receive, &notes));
    view.live = live_notes_snapshot(&notes);
    assert(!view.live.held && !view.live.sustain);
    panel_render(&view, actual);
    assert(!memcmp(actual, expected, PANEL_BYTES));

    live_notes_reset(&notes);
    view.live = live_notes_snapshot(&notes);
    assert(view.live.count == 0);
    panel_render(&view, actual);
    assert(memcmp(actual, expected, PANEL_BYTES));
    puts("BLE MIDI to e-paper tests passed");
}
