#include "midi_monitor.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static void test_capture_and_format(void)
{
    midi_mon_view_t mon;
    midi_mon_reset(&mon);
    assert(mon.count == 0 && mon.packets == 0 && mon.errors == 0 && !mon.paused);

    const uint8_t note_on[] = {0x87, 0xe8, 0x90, 60, 82};
    midi_mon_record_packet(&mon, note_on, sizeof(note_on), 1000);
    assert(mon.packets == 1 && mon.errors == 0 && mon.count == 1);
    assert(mon.rows[0].seq == 1 && mon.rows[0].raw_len == 5 && mon.rows[0].valid);
    assert(mon.rows[0].event_count == 1);

    char hex[40], summary[64];
    midi_mon_format_hex(hex, sizeof(hex), &mon.rows[0], 7);
    midi_mon_format_summary(summary, sizeof(summary), &mon.rows[0]);
    assert(strcmp(hex, "87 E8 90 3C 52") == 0);
    assert(strcmp(summary, "ON C4 60 v82 c1 t1000") == 0);

    // Multi-event running-status packet
    const uint8_t chord[] = {0x80, 0x85, 0x90, 60, 80, 64, 75, 67, 70};
    midi_mon_record_packet(&mon, chord, sizeof(chord), 1200);
    assert(mon.packets == 2 && mon.count == 2);
    assert(mon.rows[0].event_count == 3);
    midi_mon_format_hex(hex, sizeof(hex), &mon.rows[0], 7);
    midi_mon_format_summary(summary, sizeof(summary), &mon.rows[0]);
    assert(strcmp(hex, "80 85 90 3C 50 40 4B..") == 0);
    assert(strcmp(summary, "ON C4 60 v80 +2 c1") == 0);

    // Control Change (sustain pedal)
    const uint8_t cc[] = {0x80, 0x82, 0xb1, 64, 127};
    midi_mon_record_packet(&mon, cc, sizeof(cc), 1300);
    assert(mon.packets == 3 && mon.count == 3);
    midi_mon_format_summary(summary, sizeof(summary), &mon.rows[0]);
    assert(strcmp(summary, "CC64=127 c2 t2") == 0);

    // Malformed packet shifts out the oldest row (keeping 3 rows)
    const uint8_t bad[] = {0x10, 0x80, 0x90, 60, 80};
    midi_mon_record_packet(&mon, bad, sizeof(bad), 1400);
    assert(mon.packets == 4 && mon.errors == 1 && mon.count == 3);
    assert(mon.rows[0].seq == 4 && !mon.rows[0].valid);
    assert(mon.rows[2].seq == 2);
    midi_mon_format_summary(summary, sizeof(summary), &mon.rows[0]);
    assert(strcmp(summary, "BAD PKT (5B)") == 0);

    // Active sensing (realtime, 0 channel events, still valid)
    const uint8_t sense[] = {0x80, 0x80, 0xfe};
    midi_mon_record_packet(&mon, sense, sizeof(sense), 1500);
    assert(mon.packets == 5 && mon.errors == 1);
    midi_mon_format_summary(summary, sizeof(summary), &mon.rows[0]);
    assert(strcmp(summary, "ACTIVE SENSE") == 0);

    // Pause ignores incoming packets
    midi_mon_toggle_pause(&mon);
    assert(mon.paused);
    midi_mon_record_packet(&mon, note_on, sizeof(note_on), 1600);
    assert(mon.packets == 5 && mon.rows[0].seq == 5);

    // Reset clears history and unpauses
    midi_mon_reset(&mon);
    assert(mon.packets == 0 && mon.errors == 0 && mon.count == 0 && !mon.paused);
}

int main(void)
{
    test_capture_and_format();
    puts("MIDI monitor tests passed");
}
