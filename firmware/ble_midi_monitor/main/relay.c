#include <string.h>
#include "relay_transport.h"
#include "ble_midi.h"
#include "relay_packet.h"

enum {
    NO_PC = UINT16_MAX, WINDOW_MS = RELAY_WINDOW_SECONDS * 1000,
    DRAIN_MS = 160, RELEASE_RETRY_MS = 400, MAX_SEND_FAILURES = 8
};

static struct {
    relay_state_t state;
    uint16_t pc;
    bool encrypted, subscribed;
    uint32_t since;
    // Remember only messages actually accepted by the outgoing transport.
    // A screen snapshot can't release an individual key in a large chord.
    uint16_t keys[128], pedals[3], timestamp;
    unsigned send_failures;
    bool recover;
} session = {.pc = NO_PC};

static const uint8_t controllers[] = {64, 66, 67};

relay_state_t relay_state(void)
{
    return session.state;
}

void relay_reset(void)
{
    memset(&session, 0, sizeof(session));
    session.pc = NO_PC;
}

void relay_start(uint8_t addr_type, uint32_t now)
{
    if (session.pc != NO_PC || session.state == RELAY_WAITING) return;
    relay_reset();
    session.since = now;
    session.state = relay_advertise(addr_type) ? RELAY_WAITING : RELAY_ERROR;
}

void relay_advertising_ended(bool timeout)
{
    if (session.state == RELAY_WAITING) session.state = timeout ? RELAY_OFF : RELAY_ERROR;
}

bool relay_connected(uint16_t conn, uint32_t now)
{
    if (session.state != RELAY_WAITING || conn == NO_PC) return false;
    if (now - session.since >= WINDOW_MS) {
        session.state = RELAY_OFF;
        return false;
    }
    session.pc = conn;
    session.state = RELAY_PAIRING;
    return true;
}

bool relay_pairing(uint16_t conn)
{
    return session.state == RELAY_PAIRING && session.pc == conn;
}

static bool current_peer(uint16_t conn, uint32_t now)
{
    if (session.pc != conn) return false;
    // A late CCCD restore or encryption event can arrive before the next UI poll.
    if (session.state == RELAY_PAIRING && now - session.since >= WINDOW_MS) relay_stop(now);
    return session.state == RELAY_PAIRING || session.state == RELAY_ACTIVE;
}

void relay_security(uint16_t conn, bool encrypted, uint32_t now)
{
    if (conn == session.pc && !encrypted) session.recover = false;
    if (!current_peer(conn, now)) return;
    session.encrypted = encrypted;
    if (!encrypted) {
        session.state = RELAY_ERROR;
        session.since = now;
        relay_disconnect(conn);
    } else if (session.subscribed) {
        session.state = RELAY_ACTIVE;
    }
}

void relay_subscribed(uint16_t conn, bool enabled, uint32_t now)
{
    if (conn == session.pc && !enabled) session.recover = false;
    if (!current_peer(conn, now)) return;
    session.subscribed = enabled;
    if (enabled && session.encrypted) {
        session.state = RELAY_ACTIVE;
    } else if (session.state == RELAY_ACTIVE) {
        // A MIDI client may close and reopen its port without dropping BLE.
        session.state = RELAY_PAIRING;
        session.since = now;
        session.recover = true;
    }
}

void relay_disconnected(uint16_t conn)
{
    if (conn != session.pc || conn == NO_PC) return;
    bool failed = session.state != RELAY_OFF;
    relay_reset();
    if (failed) session.state = RELAY_ERROR;
}

static void remember(const midi_event_t *e, void *arg)
{
    uint16_t bit = 1u << (e->status & 15);
    uint8_t type = e->status & 0xf0, key = e->data1;
    session.timestamp = e->timestamp_ms;
    if (type == 0x90 && e->data2) {
        session.keys[key] |= bit;
    } else if (type == 0x80 || type == 0x90) {
        session.keys[key] &= ~bit;
    } else if (type == 0xb0) {
        for (unsigned i = 0; i < sizeof(controllers); ++i) {
            if (key == 121 || (key == controllers[i] && !e->data2)) session.pedals[i] &= ~bit;
            else if (key == controllers[i]) session.pedals[i] |= bit;
        }
        if (key == 120 || key == 123) {
            for (unsigned p = 0; p < 128; ++p) session.keys[p] &= ~bit;
        }
    }
    (void)arg;
}

static bool deliver(const uint8_t *data, size_t len, void *ctx)
{
    if (!relay_notify(session.pc, data, len)) {
        ++session.send_failures;
        return false;
    }
    session.send_failures = 0;
    return ble_midi_decode(data, len, remember, ctx);
}

void relay_forward(const uint8_t *data, size_t len)
{
    if (session.state != RELAY_ACTIVE || session.recover) return;
    // Never block the piano waiting for outgoing buffers. If a notification
    // is lost, release existing notes before accepting any more attacks.
    if (!relay_packet(data, len, relay_payload_size(session.pc), deliver, NULL)) session.recover = true;
}

// Reuse the last piano timestamp. Explicit Note Off is understood by web
// clients that don't implement All Notes Off. Each flush is bounded, even
// for a corrupt stream with thousands of unreleased keys across channels.
static bool release_held(void)
{
    uint8_t data[17] = {0x80 | (session.timestamp >> 7)};
    size_t n = 1;
    unsigned packets = 0;
    for (unsigned i = 0; i < 128 + sizeof(controllers); ++i) {
        bool pedal = i >= 128;
        uint16_t mask = pedal ? session.pedals[i-128] : session.keys[i];
        for (unsigned ch = 0; mask; ++ch, mask >>= 1) {
            if (!(mask & 1)) continue;
            data[n++] = 0x80 | (session.timestamp & 0x7f);
            data[n++] = (pedal ? 0xb0 : 0x80) | ch;
            data[n++] = pedal ? controllers[i-128] : i;
            data[n++] = 0;
            if (n == sizeof(data) || data[0] == 0x80) {
                if (!deliver(data, n, NULL) || ++packets == 4) return false;
                n = 1;
            }
        }
    }
    return n == 1 || deliver(data, n, NULL);
}

void relay_stop(uint32_t now)
{
    if (session.state == RELAY_WAITING) relay_cancel_advertising();
    if (session.pc == NO_PC) {
        relay_reset();
        return;
    }
    if (session.state == RELAY_OFF) return;
    bool active = session.state == RELAY_ACTIVE;
    session.state = RELAY_OFF;
    session.since = now;
    session.recover = active && !release_held();
    if (!active) relay_disconnect(session.pc);
}

void relay_poll(uint32_t now)
{
    uint32_t age = now - session.since;
    if ((session.state == RELAY_WAITING || session.state == RELAY_PAIRING) && age >= WINDOW_MS) {
        relay_stop(now);
    } else if (session.state == RELAY_ACTIVE && session.send_failures >= MAX_SEND_FAILURES) {
        // A persistently blocked port must not leave the UI claiming success.
        session.state = RELAY_ERROR;
        session.recover = false;
        session.since = now;
        relay_disconnect(session.pc);
    } else if (session.state == RELAY_ACTIVE && session.recover) {
        session.recover = !release_held();
    } else if ((session.state == RELAY_OFF || session.state == RELAY_ERROR) && session.pc != NO_PC) {
        // Let queued releases reach the controller before closing the link.
        if (session.recover && age < RELEASE_RETRY_MS) {
            session.recover = !release_held();
            if (!session.recover) session.since = now;
        } else if (age >= DRAIN_MS) {
            session.since = now;
            relay_disconnect(session.pc);
        }
    }
}
