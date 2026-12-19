#include "live_notes.h"

#include <string.h>

void live_notes_reset(live_notes_t *state)
{
    memset(state, 0, sizeof(*state));
}

static live_snapshot_t sounding_notes(const live_notes_t *state)
{
    live_snapshot_t out = {0};
    for (unsigned pitch = 0; pitch < 128; ++pitch) {
        if (!state->sounding[pitch]) {
            continue;
        }
        ++out.total;
        if (out.count == sizeof(out.notes)) {
            // Keep the bass unchanged and slide the upper four pitches.
            memmove(out.notes + 4, out.notes + 5, 3);
            out.notes[7] = pitch;
        } else {
            out.notes[out.count++] = pitch;
        }
    }
    return out;
}

live_snapshot_t live_notes_snapshot(const live_notes_t *state)
{
    live_snapshot_t out = sounding_notes(state);
    if (out.count) {
        out.held = true;
    } else {
        out = state->last_attack;
    }
    out.sustain = state->pedals != 0;
    return out;
}

static void control_change(live_notes_t *state, uint16_t channel, uint8_t cc, uint8_t value)
{
    if (cc == 64 && value >= 64) {
        state->pedals |= channel;
        return;
    }
    if (cc == 64 || cc == 121) {
        // Pedal up or Reset All Controllers. Physically held keys still sound.
        state->pedals &= ~channel;
    } else if (cc != 120 && cc != 123) {
        return;
    }
    for (unsigned p = 0; p < 128; ++p) {
        if (cc == 120 || cc == 123) {
            state->pressed[p] &= ~channel;
        }
        // All Sound Off overrides sustain. All Notes Off acts like releasing keys.
        if (cc == 120 || !((state->pressed[p] | state->pedals) & channel)) {
            state->sounding[p] &= ~channel;
        }
    }
}

void live_notes_apply(live_notes_t *state, const midi_event_t *event)
{
    const uint16_t channel = 1u << (event->status & 15);
    const uint8_t type = event->status & 0xf0;
    const uint8_t key = event->data1;
    if (key >= 128 || event->data2 >= 128) {
        return;
    }
    if (type == 0x90 && event->data2) {
        state->pressed[key] |= channel;
        state->sounding[key] |= channel;
        // Preserve the attack even if every key goes up before the next refresh.
        state->last_attack = sounding_notes(state);
    } else if (type == 0x80 || type == 0x90) {
        state->pressed[key] &= ~channel;
        if (!(state->pedals & channel)) {
            state->sounding[key] &= ~channel;
        }
    } else if (type == 0xb0) {
        control_change(state, channel, key, event->data2);
    }
}
