#include "ble_midi.h"

#include <stdio.h>

bool ble_midi_decode(const uint8_t *p, size_t len, midi_handler_t emit, void *context)
{
    if (!p || !emit || len < 2 || (p[0] & 0xc0) != 0x80) {
        return false;
    }

    // Running status is local to this notification. The only untimed data
    // allowed at the beginning is a continuation of a System Exclusive message.
    uint8_t running = 0;
    uint16_t high = (uint16_t)(p[0] & 0x3f) << 7;
    uint8_t low = 0;
    bool in_sysex = !(p[1] & 0x80);
    size_t i = 1;
    while (i < len) {
        if (in_sysex && !(p[i] & 0x80)) {
            ++i;
            continue;
        }
        uint8_t status = running;
        if (p[i] & 0x80) {
            // A new timestamp can precede a full or a running-status message.
            const uint8_t next_low = p[i++] & 0x7f;
            if (next_low < low) {
                high = (high + 128) & 0x1fff;
            }
            low = next_low;
            if (i == len) {
                return false;
            }
            if (p[i] & 0x80) {
                status = p[i++];
            }
        }
        if (!status) {
            return false;
        }
        if (status >= 0xf8) {
            // Clock and Active Sensing interrupt neither running status nor SysEx.
            continue;
        }
        in_sysex = status == 0xf0;
        if (in_sysex) {
            running = 0;
            continue;
        }

        unsigned count;
        if (status >= 0xf0) {
            running = 0;
            count = status == 0xf2 ? 2 : (status == 0xf1 || status == 0xf3 ? 1 : 0);
        } else {
            running = status;
            const uint8_t type = status & 0xf0;
            count = type == 0xc0 || type == 0xd0 ? 1 : 2;
        }
        if (len - i < count) {
            return false;
        }
        for (unsigned j = 0; j < count; ++j) {
            if (p[i + j] & 0x80) {
                return false;
            }
        }
        if (status < 0xf0) {
            const midi_event_t event = {
                .timestamp_ms = high | low,
                .status = status,
                .data1 = p[i],
                .data2 = count == 2 ? p[i + 1] : 0,
            };
            emit(&event, context);
        }
        i += count;
    }
    return true;
}

void midi_format(char *line, size_t capacity, const midi_event_t *e)
{
    static const char *const names[] = {
        "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"
    };
    const int channel = 1 + (e->status & 15);
    const int type = e->status & 0xf0;
    const int a = e->data1, b = e->data2;
    char detail[60];
    switch (type) {
    case 0x80:
    case 0x90:
        snprintf(detail, sizeof(detail), "%-8s %s%d note=%d velocity=%d",
                 type == 0x90 && b != 0 ? "NOTE_ON" : "NOTE_OFF",
                 names[a % 12], a / 12 - 1, a, b);
        break;
    case 0xb0:
        snprintf(detail, sizeof(detail), "CC %d value=%d%s", a, b,
                 a != 64 ? "" : (b >= 64 ? " SUSTAIN_ON" : " SUSTAIN_OFF"));
        break;
    case 0xa0:
        snprintf(detail, sizeof(detail), "POLY_PRESSURE note=%d value=%d", a, b);
        break;
    case 0xc0:
        snprintf(detail, sizeof(detail), "PROGRAM value=%d", a);
        break;
    case 0xd0:
        snprintf(detail, sizeof(detail), "PRESSURE value=%d", a);
        break;
    default:
        snprintf(detail, sizeof(detail), "PITCH_BEND value=%d", (b << 7) | a);
        break;
    }
    snprintf(line, capacity, "ble=%d ch=%d %s", e->timestamp_ms, channel, detail);
}
