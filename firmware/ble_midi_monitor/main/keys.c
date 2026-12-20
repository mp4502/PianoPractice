#include "keys.h"

typedef struct {
    live_notes_t *notes;
    attacks_t *attacks;
    midi_handler_t debug;
    void *context;
} decoder_t;

static void collect(const midi_event_t *e, void *context)
{
    decoder_t *d = context;
    live_notes_apply(d->notes, e);
    if (d->debug) d->debug(e, d->context);
    if ((e->status & 0xf0) == 0x90 && e->data2 > 0) {
        unsigned i = d->attacks->count++;
        if (i < MAX_ATTACKS) {
            d->attacks->pitch[i] = e->data1;
            d->attacks->ticks[i] = e->timestamp_ms;
        }
    }
}

bool keys_decode(live_notes_t *notes, attacks_t *attacks, const uint8_t *data, size_t len,
                 midi_handler_t debug, void *context)
{
    decoder_t decoder = {notes, attacks, debug, context};
    attacks->count = 0;
    if (!ble_midi_decode(data, len, collect, &decoder) || attacks->count > MAX_ATTACKS) {
        live_notes_reset(notes);
        attacks->count = 0;
        return false;
    }
    return true;
}

key_press_t keys_press(const attacks_t *a, unsigned i, uint32_t take, uint32_t rx_ms)
{
    // Reconstruct relative timing inside one notification across the 13-bit wrap.
    unsigned age = (a->ticks[a->count-1] - a->ticks[i]) & 0x1fff;
    return (key_press_t){.take = take, .ms = rx_ms - age, .pitch = a->pitch[i]};
}
