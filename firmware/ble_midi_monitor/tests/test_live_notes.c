#include "live_notes.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static void send(live_notes_t *state, uint8_t status, uint8_t a, uint8_t b)
{
    const midi_event_t event = {.status = status, .data1 = a, .data2 = b};
    live_notes_apply(state, &event);
}

static void check(const live_notes_t *state, bool held, bool sustain, unsigned total,
                  const uint8_t *pitches)
{
    live_snapshot_t s = live_notes_snapshot(state);
    assert(s.held == held && s.sustain == sustain && s.total == total);
    assert(s.count == (total > 8 ? 8 : total));
    assert(!s.count || !memcmp(s.notes, pitches, s.count));
}

static void test_chord_and_legato(void)
{
    live_notes_t s = {0};
    check(&s, false, false, 0, NULL);
    send(&s, 0x90, 60, 80);
    send(&s, 0x90, 64, 75);
    check(&s, true, false, 2, (uint8_t[]){60, 64});
    send(&s, 0x80, 60, 64);
    check(&s, true, false, 1, (uint8_t[]){64});
    send(&s, 0x90, 64, 0);
    check(&s, false, false, 2, (uint8_t[]){60, 64});

    // Attack a third note after releasing just one of the first two.
    send(&s, 0x90, 60, 80);
    send(&s, 0x90, 64, 75);
    send(&s, 0x80, 60, 0);
    send(&s, 0x90, 48, 90);
    check(&s, true, false, 2, (uint8_t[]){48, 64});
    send(&s, 0x80, 64, 0);
    send(&s, 0x80, 48, 0);
    check(&s, false, false, 2, (uint8_t[]){48, 64});
}

static void test_channels_and_pedals(void)
{
    live_notes_t s = {0};
    send(&s, 0xbf, 64, 64);
    check(&s, false, true, 0, NULL);
    send(&s, 0x9f, 60, 80);
    send(&s, 0x90, 60, 80);
    send(&s, 0x90, 72, 80);
    check(&s, true, true, 2, (uint8_t[]){60, 72});
    send(&s, 0x9f, 60, 0);
    send(&s, 0x80, 60, 0);
    send(&s, 0x80, 72, 0);
    check(&s, true, true, 1, (uint8_t[]){60});
    send(&s, 0xb0, 64, 127);
    send(&s, 0xbf, 64, 63);
    check(&s, false, true, 2, (uint8_t[]){60, 72});

    // Re-strike a sustained pitch and keep its physical key down on pedal up.
    send(&s, 0x90, 61, 70);
    send(&s, 0x80, 61, 0);
    send(&s, 0x90, 62, 85);
    check(&s, true, true, 2, (uint8_t[]){61, 62});
    send(&s, 0x80, 62, 0);
    send(&s, 0x90, 61, 90);
    send(&s, 0xb0, 64, 0);
    check(&s, true, false, 1, (uint8_t[]){61});
    send(&s, 0x80, 61, 0);
    check(&s, false, false, 2, (uint8_t[]){61, 62});
}

static void test_channel_controls(void)
{
    live_notes_t s = {0};
    send(&s, 0xb0, 64, 127);
    send(&s, 0x90, 48, 90);
    send(&s, 0x91, 72, 85);
    send(&s, 0xb0, 123, 0);
    check(&s, true, true, 2, (uint8_t[]){48, 72});
    send(&s, 0x90, 50, 77);
    send(&s, 0xb0, 121, 0);
    check(&s, true, false, 2, (uint8_t[]){50, 72});
    send(&s, 0xb0, 64, 127);
    send(&s, 0xb0, 120, 0);
    check(&s, true, true, 1, (uint8_t[]){72});
    send(&s, 0xb1, 123, 0);
    check(&s, false, true, 3, (uint8_t[]){48, 50, 72});
    send(&s, 0x90, 74, 80);
    check(&s, true, true, 1, (uint8_t[]){74});
    live_notes_reset(&s);
    check(&s, false, false, 0, NULL);
}

static void test_range_and_clipping(void)
{
    live_notes_t s = {0};
    send(&s, 0x90, 128, 30);
    send(&s, 0x90, 42, 255);
    send(&s, 0x80, 42, 64);
    send(&s, 0x90, 33, 0);
    send(&s, 0xb0, 7, 100);
    send(&s, 0xe0, 0, 64);
    check(&s, false, false, 0, NULL);
    for (int p = 127; p >= 0; --p) {
        send(&s, 0x90, p, 127);
    }
    const uint8_t clipped[] = {0, 1, 2, 3, 124, 125, 126, 127};
    check(&s, true, false, 128, clipped);
    for (int p = 4; p < 124; ++p) {
        send(&s, 0x80, p, 0);
    }
    check(&s, true, false, 8, clipped);
    send(&s, 0x90, 65, 70);
    check(&s, true, false, 9, clipped);
    send(&s, 0xb0, 123, 0);
    check(&s, false, false, 9, clipped);
}

int main(void)
{
    test_chord_and_legato();
    test_channels_and_pedals();
    test_channel_controls();
    test_range_and_clipping();
    puts("Live note tests passed");
}
