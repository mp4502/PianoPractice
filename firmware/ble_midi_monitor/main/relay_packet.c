#include "relay_packet.h"
#include "ble_midi.h"

typedef struct {
    relay_send_t send;
    void *ctx;
    size_t limit, used;
    bool failed;
    uint8_t bytes[244]; // Bound stack usage even with an ATT MTU above 247.
} writer_t;

static void discard(const midi_event_t *event, void *ctx)
{
    (void)event;
    (void)ctx;
}

static void append(const midi_event_t *event, void *ctx)
{
    writer_t *w = ctx;
    if (w->failed) return;

    const uint8_t header = 0x80 | (event->timestamp_ms >> 7);
    const uint8_t type = event->status & 0xf0;
    const size_t length = (type == 0xc0 || type == 0xd0) ? 3 : 4;
    // An omitted system event may have carried the timestamp rollover.
    // Start a new notification whenever the high bits change.
    // BlueZ 5.85 midi_read_raw also treats zero high bits as "no header
    // yet". Keep events in that 128 ms interval individually decodable.
    if (w->used && (header == 0x80 || header != w->bytes[0] || w->used + length > w->limit)) {
        if (!w->send(w->bytes, w->used, w->ctx)) {
            w->failed = true;
            return;
        }
        w->used = 0;
    }
    if (!w->used) w->bytes[w->used++] = header;
    // Expand running status so each notification decodes independently.
    w->bytes[w->used++] = 0x80 | (event->timestamp_ms & 0x7f);
    w->bytes[w->used++] = event->status;
    w->bytes[w->used++] = event->data1;
    if (length == 4) w->bytes[w->used++] = event->data2;
}

bool relay_packet(const uint8_t *data, size_t len, size_t max_payload,
                  relay_send_t send, void *ctx)
{
    // The decoder emits complete messages before detecting a truncated tail.
    // Validate first so even over-MTU inputs are rejected as a unit.
    if (!send || max_payload < 20 || !ble_midi_decode(data, len, discard, NULL)) return false;
    writer_t w = {.send = send, .ctx = ctx, .limit = max_payload};
    if (w.limit > sizeof(w.bytes)) w.limit = sizeof(w.bytes);
    if (!ble_midi_decode(data, len, append, &w) || w.failed) return false;
    return !w.used || send(w.bytes, w.used, ctx);
}
