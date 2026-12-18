#include "ble_midi.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

typedef struct {
    midi_event_t events[32];
    size_t n;
} trace_t;

static void collect(const midi_event_t *event, void *context)
{
    trace_t *t = context;
    assert(t->n < sizeof(t->events) / sizeof(t->events[0]));
    assert(event->data1 < 128 && event->data2 < 128);
    assert(event->timestamp_ms < 8192);
    t->events[t->n++] = *event;
}

static void check_line(const midi_event_t *event, const char *expected)
{
    char line[96];
    midi_format(line, sizeof(line), event);
    puts(line);
    assert(strcmp(line, expected) == 0);
}

static void test_notes(void)
{
    // Middle C, 500 ms between Note On and Note Off.
    const uint8_t on[] = {0x87, 0xe8, 0x90, 60, 82};
    const uint8_t off[] = {0x8b, 0xdc, 0x80, 60, 64};
    const uint8_t zero[] = {0x80, 0x81, 0x9f, 61, 0};
    trace_t t = {0};
    assert(ble_midi_decode(on, sizeof(on), collect, &t));
    assert(ble_midi_decode(off, sizeof(off), collect, &t));
    assert(ble_midi_decode(zero, sizeof(zero), collect, &t));
    assert(t.n == 3);
    check_line(&t.events[0], "ble=1000 ch=1 NOTE_ON  C4 note=60 velocity=82");
    check_line(&t.events[1], "ble=1500 ch=1 NOTE_OFF C4 note=60 velocity=64");
    check_line(&t.events[2], "ble=1 ch=16 NOTE_OFF C#4 note=61 velocity=0");
}

static void test_chord_and_pedal(void)
{
    // Running status both without and with a fresh timestamp; Active Sensing
    // does not cancel it. Low 7 bits and the full 13-bit timestamp wrap.
    const uint8_t bytes[] = {
        0xbf, 0xfe, 0x90, 60, 80, 64, 75, 0xff, 0xfe, 0x80, 67, 85,
        0x82, 0xb1, 64, 127, 0x83, 64, 63,
    };
    trace_t t = {0};
    assert(ble_midi_decode(bytes, sizeof(bytes), collect, &t));
    assert(t.n == 5);
    assert(t.events[0].timestamp_ms == 8190 && t.events[0].data1 == 60);
    assert(t.events[1].timestamp_ms == 8190 && t.events[1].data1 == 64);
    assert(t.events[2].timestamp_ms == 0 && t.events[2].data1 == 67);
    check_line(&t.events[3], "ble=2 ch=2 CC 64 value=127 SUSTAIN_ON");
    check_line(&t.events[4], "ble=3 ch=2 CC 64 value=63 SUSTAIN_OFF");

    const uint8_t wrap[] = {0x81, 0xff, 0xc1, 3, 0x80, 0x91, 72, 77};
    t.n = 0;
    assert(ble_midi_decode(wrap, sizeof(wrap), collect, &t));
    assert(t.n == 2 && t.events[0].timestamp_ms == 255 && t.events[1].timestamp_ms == 256);
    assert(t.events[1].data1 == 72);
}

static void test_system_data(void)
{
    const uint8_t first[] = {0x80, 0x80, 0xf8, 0x81, 0xf0, 0x41, 60, 100};
    const uint8_t second[] = {
        0x80, 5, 0, 0x82, 0xfe, 10, 0x83, 0xf7, 0x84, 0xf2, 2, 1, 0x85, 0xc0, 2,
        0x86, 0xd0, 24, 0x87, 0xe0, 0, 64, 0x88, 0x90, 21, 50
    };
    trace_t t = {0};
    assert(ble_midi_decode(first, sizeof(first), collect, &t) && !t.n);
    assert(ble_midi_decode(second, sizeof(second), collect, &t));
    assert(t.n == 4 && t.events[0].status == 0xc0 && t.events[1].status == 0xd0);
    check_line(&t.events[2], "ble=7 ch=1 PITCH_BEND value=8192");
    check_line(&t.events[3], "ble=8 ch=1 NOTE_ON  A0 note=21 velocity=50");
}

static void test_bad_data(void)
{
    trace_t t = {0};
    uint8_t note[] = {0x80, 0x80, 0x90, 60, 80};
    for (size_t i = 0; i < sizeof(note); ++i) {
        assert(!ble_midi_decode(note, i, collect, &t));
    }
    const uint8_t bad_head[] = {0x10, 0x80, 0x90, 61, 80};
    const uint8_t bad_data[] = {0x80, 0x80, 0x90, 61, 0x90};
    const uint8_t no_status[] = {0x80, 0x80, 60, 80};
    assert(!ble_midi_decode(bad_head, sizeof(bad_head), collect, &t));
    assert(!ble_midi_decode(bad_data, sizeof(bad_data), collect, &t));
    assert(!ble_midi_decode(no_status, sizeof(no_status), collect, &t));
    assert(t.n == 0);
    assert(ble_midi_decode(note, sizeof(note), collect, &t));
    assert(t.n == 1);
    // Running status cannot cross packet boundaries. A truncated last message
    // doesn't invalidate complete notes that already reached the callback.
    assert(!ble_midi_decode(no_status, sizeof(no_status), collect, &t));
    const uint8_t partial[] = {0x80, 0x80, 0x90, 64, 65, 0x81, 0x80, 64};
    assert(!ble_midi_decode(partial, sizeof(partial), collect, &t));
    assert(t.n == 2 && t.events[1].data1 == 64 && t.events[1].data2 == 65);
}

int main(void)
{
    test_notes();
    test_chord_and_pedal();
    test_system_data();
    test_bad_data();
    puts("BLE MIDI tests passed");
}
