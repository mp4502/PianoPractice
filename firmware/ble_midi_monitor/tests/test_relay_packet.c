#include "ble_midi.h"
#include "relay_packet.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

typedef struct {
    midi_event_t events[512];
    size_t count, packets, limit, fail_at;
} trace_t;

static void record(const midi_event_t *event, void *ctx)
{
    trace_t *t = ctx;
    assert(t->count < sizeof(t->events) / sizeof(t->events[0]));
    t->events[t->count++] = *event;
}

static bool receive(const uint8_t *data, size_t len, void *ctx)
{
    trace_t *t = ctx;
    assert(len >= 4 && len <= t->limit);
    assert((data[0] & 0xc0) == 0x80 && (data[1] & 0x80));
    assert(data[2] >= 0x80 && data[2] <= 0xef);
    if (++t->packets == t->fail_at) return false;
    size_t before = t->count;
    assert(ble_midi_decode(data, len, record, t));
    assert(t->count > before);
    return true;
}

static void round_trip(const uint8_t *packet, size_t len, size_t expected)
{
    trace_t src = {0};
    assert(ble_midi_decode(packet, len, record, &src));
    assert(src.count == expected);
    const size_t limits[] = {20, 21, 23, 64, 182, 244, 512};
    for (size_t i = 0; i < sizeof(limits) / sizeof(limits[0]); ++i) {
        trace_t dst = {.limit = limits[i]};
        assert(relay_packet(packet, len, dst.limit, receive, &dst));
        assert(dst.count == src.count);
        for (size_t n = 0; n < src.count; ++n) {
            assert(dst.events[n].timestamp_ms == src.events[n].timestamp_ms);
            assert(dst.events[n].status == src.events[n].status);
            assert(dst.events[n].data1 == src.events[n].data1);
            assert(dst.events[n].data2 == src.events[n].data2);
        }
    }
}

static void test_performance(void)
{
    const uint8_t chord[] = {
        0x81, 0x87, 0x90, 60, 82, 64, 78, 67, 91, 72, 103, 0x88, 76, 93,
        0x89, 0xbf, 64, 127, 0x92, 0x80, 60, 52, 64, 63, 67, 64,
        0x93, 0x90, 72, 0, 76, 0, 0x99, 0xbf, 64, 0
    };
    round_trip(chord, sizeof(chord), 12);
    trace_t t = {.limit = 20};
    assert(relay_packet(chord, sizeof(chord), t.limit, receive, &t));
    assert(t.packets == 3);
    assert(t.events[4].status == 0x90 && t.events[4].timestamp_ms == 136);
    assert(t.events[5].status == 0xbf && t.events[5].data2 == 127);
    assert(t.events[11].status == 0xbf && t.events[11].data2 == 0);

    const uint8_t other[] = {
        0x8a, 0x81, 0xc2, 2, 0x82, 0xd3, 5, 0x83, 6,
        0x84, 0xa4, 79, 20, 0x85, 0xe5, 35, 64
    };
    round_trip(other, sizeof(other), 5);
}

static void test_time_and_system(void)
{
    // Active Sensing crosses the 13-bit wrap before the next running-status
    // note. Its low bits alone cannot reconstruct that note's timestamp.
    const uint8_t rollover[] = {
        0xbf, 0x83, 0x9a, 60, 78, 0xff, 0xfe, 0x80, 0xfe, 0x86, 63, 55,
        0xff, 0x8a, 60, 65, 0x80, 63, 61
    };
    round_trip(rollover, sizeof(rollover), 4);
    trace_t t = {.limit = 20};
    assert(relay_packet(rollover, sizeof(rollover), t.limit, receive, &t));
    assert(t.events[0].timestamp_ms == 8067 && t.events[1].timestamp_ms == 6);
    assert(t.events[2].timestamp_ms == 127 && t.events[3].timestamp_ms == 128);
    assert(t.packets == 4); // Two events with header 0x80 must be separate on BlueZ.

    const uint8_t system[] = {0x80, 0x80, 0xf8, 0x81, 0xf0, 60, 100};
    const uint8_t continuation[] = {0x80, 4, 0x82, 0xf7, 0x83, 0x91, 21, 90};
    round_trip(system, sizeof(system), 0);
    round_trip(continuation, sizeof(continuation), 1);
}

static void test_limits_and_errors(void)
{
    // One-byte running messages generate the largest output expansion.
    uint8_t packet[512] = {0x81, 0x80, 0xd0};
    memset(packet + 3, 99, sizeof(packet) - 3);
    round_trip(packet, sizeof(packet), sizeof(packet) - 3);

    trace_t t = {.limit = 20, .fail_at = 2};
    assert(!relay_packet(packet, sizeof(packet), 20, receive, &t));
    assert(t.packets == 2);
    t = (trace_t){.limit = 20, .fail_at = 1};
    assert(!relay_packet(packet, 4, 20, receive, &t));
    assert(t.packets == 1);

    t = (trace_t){.limit = 20};
    assert(!relay_packet(NULL, 5, 20, receive, &t));
    assert(!relay_packet(packet, sizeof(packet), 19, receive, &t));
    assert(!relay_packet(packet, sizeof(packet), 20, NULL, &t));
    packet[sizeof(packet) - 1] = 0x8b; // truncated timestamp after 508 events
    assert(!relay_packet(packet, sizeof(packet), 20, receive, &t));
    assert(!t.packets && !t.count);
}

int main(void)
{
    test_performance();
    test_time_and_system();
    test_limits_and_errors();
    puts("BLE MIDI relay packet tests passed");
}
