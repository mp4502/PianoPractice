#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "relay_transport.h"
#include "keys.h"

// Simulated PC. Handle zero is intentional, and handle 1 must never receive a
// notification or termination request (it belongs to the piano).
enum { PC = 0, PIANO = 1, WINDOW = RELAY_WINDOW_SECONDS * 1000 };
static struct {
    bool fail_adv, busy;
    unsigned advertised, cancelled, disconnected, packets, fail_at;
    size_t count;
    midi_event_t events[512];
} pc;

static const uint8_t chord[] = {
    0x81, 0x80, 0x90, 60, 80, 64, 90, 67, 92, 0x82, 0xb0, 64, 127,
    0x83, 0x92, 60, 97, 0x84, 0xb2, 66, 80, 67, 11
};

bool relay_advertise(uint8_t addr)
{
    assert(addr == 1);
    ++pc.advertised;
    return !pc.fail_adv;
}

void relay_cancel_advertising(void) { ++pc.cancelled; }

void relay_disconnect(uint16_t conn)
{
    assert(conn == PC);
    ++pc.disconnected;
}

size_t relay_payload_size(uint16_t conn)
{
    assert(conn == PC);
    return 20;
}

static void collect(const midi_event_t *e, void *arg)
{
    (void)arg;
    assert(pc.count < sizeof(pc.events) / sizeof(pc.events[0]));
    pc.events[pc.count++] = *e;
}

bool relay_notify(uint16_t conn, const uint8_t *data, size_t len)
{
    assert(conn == PC && len <= 20);
    if (pc.busy || ++pc.packets == pc.fail_at) return false;
    assert(ble_midi_decode(data, len, collect, NULL));
    return true;
}

static void check(unsigned i, uint8_t status, uint8_t key, uint8_t velocity)
{
    assert(i < pc.count);
    assert(pc.events[i].status == status);
    assert(pc.events[i].data1 == key);
    assert(pc.events[i].data2 == velocity);
}

static void reset(void)
{
    relay_reset();
    memset(&pc, 0, sizeof(pc));
    assert(relay_state() == RELAY_OFF);
}

static void pair(void)
{
    reset();
    relay_start(1, 0);
    assert(relay_connected(PC, 20));
    assert(relay_pairing(PC));
    relay_security(PC, true, 30);
    relay_forward(chord, sizeof(chord));
    assert(!pc.count);
    relay_subscribed(PC, true, 40);
    assert(relay_state() == RELAY_ACTIVE);
}

static void test_window(void)
{
    reset();
    relay_forward(chord, sizeof(chord));
    assert(!pc.count && !pc.advertised);
    pc.fail_adv = true;
    relay_start(1, 1);
    assert(relay_state() == RELAY_ERROR);
    pc.fail_adv = false;
    uint32_t start = UINT32_MAX - 500;
    relay_start(1, start);
    relay_start(1, start);
    assert(pc.advertised == 2 && relay_state() == RELAY_WAITING);
    relay_poll(start + WINDOW - 1);
    assert(relay_state() == RELAY_WAITING);
    relay_poll(start + WINDOW);
    assert(relay_state() == RELAY_OFF && pc.cancelled == 1);
    assert(!relay_connected(PC, start + WINDOW + 1));
    relay_start(1, 0);
    relay_advertising_ended(true);
    assert(relay_state() == RELAY_OFF);
    relay_start(1, 0);
    relay_stop(1);
    assert(!relay_connected(PC, 2) && pc.cancelled == 2);
    relay_start(1, 0);
    assert(relay_connected(PC, 500));
    relay_security(PC, true, 600);
    relay_subscribed(PC, true, WINDOW);
    assert(relay_state() == RELAY_OFF && pc.disconnected == 1);
    relay_forward(chord, sizeof(chord));
    assert(!pc.count);
}

static void test_permissions(void)
{
    reset();
    relay_start(1, 0);
    assert(relay_connected(PC, 10));
    // A bonded peer can restore its CCCD before the encryption callback.
    relay_subscribed(PC, true, 11);
    relay_security(PIANO, true, 12);
    relay_subscribed(PIANO, true, 13);
    relay_disconnected(PIANO);
    relay_forward(chord, sizeof(chord));
    assert(!pc.count && relay_pairing(PC) && !relay_pairing(PIANO));
    relay_security(PC, false, 14);
    assert(pc.disconnected == 1 && relay_state() == RELAY_ERROR);
    relay_poll(214); // retry a failed termination
    assert(pc.disconnected == 2);
    relay_disconnected(PC);
    relay_start(1, 220);
    assert(relay_connected(PC, 230));
    relay_subscribed(PC, true, 235);
    relay_security(PC, true, 240);
    assert(relay_state() == RELAY_ACTIVE);
    relay_poll(3 * WINDOW);
    assert(relay_state() == RELAY_ACTIVE);
    relay_forward(chord, sizeof(chord));
    assert(pc.count == 7);
    relay_disconnected(PC);
    assert(relay_state() == RELAY_ERROR);
    relay_forward(chord, sizeof(chord));
    assert(pc.count == 7);
    relay_start(1, 4 * WINDOW);
    assert(relay_connected(PC, 4 * WINDOW + 1));
    relay_security(PC, true, 4 * WINDOW + 2);
    relay_forward(chord, sizeof(chord));
    assert(pc.count == 7); // same handle, no stale subscription
}

static void test_parallel_input_and_stop(void)
{
    pair();
    live_notes_t notes = {0};
    attacks_t a;
    assert(keys_decode(&notes, &a, chord, sizeof(chord), NULL, NULL));
    relay_forward(chord, sizeof(chord));
    assert(a.count == 4 && notes.pedals == 1 && notes.pressed[60] == 5);
    assert(pc.count == 7 && pc.packets == 2);
    check(0, 0x90, 60, 80);
    check(4, 0x92, 60, 97);
    const uint8_t off[] = {0x81, 0x90, 0x90, 64, 0, 0x91, 0x80, 67, 25};
    relay_forward(off, sizeof(off));
    assert(pc.count == 9);
    check(7, 0x90, 64, 0);
    check(8, 0x80, 67, 25);
    // User stops or changes piano. No retained key should follow the new piano.
    relay_stop(100);
    relay_forward(chord, sizeof(chord));
    assert(relay_state() == RELAY_OFF && !pc.disconnected && pc.count == 14);
    check(9, 0x80, 60, 0);
    check(10, 0x82, 60, 0);
    check(11, 0xb0, 64, 0);
    check(12, 0xb2, 66, 0);
    check(13, 0xb2, 67, 0);
    relay_poll(300);
    assert(pc.disconnected == 1);
    relay_disconnected(PC);
    assert(relay_state() == RELAY_OFF);
    assert(notes.pressed[60] == 5); // PC cleanup is not fed back to local practice
}

static void test_congestion(void)
{
    pair();
    pc.fail_at = 2;
    relay_forward(chord, sizeof(chord));
    assert(pc.count == 4); // first packet was already accepted
    pc.busy = true;
    relay_poll(100);
    relay_forward(chord, sizeof(chord));
    assert(pc.count == 4);
    pc.busy = false;
    relay_poll(140);
    assert(pc.count == 8);
    check(4, 0x80, 60, 0);
    check(7, 0xb0, 64, 0);
    relay_forward(chord, sizeof(chord));
    assert(pc.count == 15);
    relay_subscribed(PC, false, 175);
    relay_forward(chord, sizeof(chord));
    relay_poll(210);
    assert(pc.count == 15);
    relay_subscribed(PC, true, 230);
    relay_poll(250);
    assert(pc.count == 22 && relay_state() == RELAY_ACTIVE);
    pc.busy = true;
    relay_stop(300);
    relay_poll(750);
    assert(pc.disconnected == 1);

    // A transport that never accepts the pending Note Off must remain
    // isolated from local scoring and allow a fresh connection afterwards.
    pair();
    relay_forward(chord, sizeof(chord));
    pc.busy = true;
    const uint8_t off[] = {0x81, 0x90, 0x80, 60, 0};
    relay_forward(off, sizeof(off));
    for (unsigned i = 1; i <= 8; ++i) relay_poll(100 + i * 40);
    assert(relay_state() == RELAY_ERROR && pc.disconnected == 1);
    relay_disconnected(PC);
    relay_start(1, 500);
    assert(relay_state() == RELAY_WAITING);
}

static void test_drain(void)
{
    pair();
    // Header 0x80 requires one notification per event for BlueZ. Draining is
    // spread over several polls and resumes exactly where the send failed.
    uint8_t notes[] = {0x80, 0x92, 0x9f, 50, 80, 51, 80, 52, 80, 53, 80, 54, 80, 55, 80};
    relay_forward(notes, sizeof(notes));
    assert(pc.count == 6);
    pc.fail_at = 8;
    relay_stop(100);
    assert(pc.count == 7);
    relay_poll(140);
    assert(pc.count == 11);
    relay_poll(180);
    assert(pc.count == 12);
    for (unsigned i = 0; i < 6; ++i) check(6 + i, 0x8f, 50 + i, 0);
    relay_poll(300);
    assert(!pc.disconnected);
    relay_poll(340);
    assert(pc.disconnected == 1);
}

int main(void)
{
    test_window();
    test_permissions();
    test_parallel_input_and_stop();
    test_congestion();
    test_drain();
    puts("BLE MIDI relay session tests passed");
    return 0;
}
