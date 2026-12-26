#include "midi_monitor.h"

#include <stdio.h>
#include <string.h>

static void capture_event(const midi_event_t *event, void *context)
{
    midi_mon_entry_t *e = context;
    if (e->event_count == 0) {
        e->first = *event;
    }
    if (e->event_count < 255) {
        ++e->event_count;
    }
}

void midi_mon_reset(midi_mon_view_t *m)
{
    memset(m, 0, sizeof(*m));
}

void midi_mon_toggle_pause(midi_mon_view_t *m)
{
    m->paused = !m->paused;
}

void midi_mon_decode_entry(midi_mon_entry_t *out, const uint8_t *data, size_t len, uint32_t rx_ms)
{
    memset(out, 0, sizeof(*out));
    out->rx_ms = rx_ms;
    out->raw_len = len > 65535u ? 65535u : (uint16_t)len;
    size_t copy = len < MIDI_MON_MAX_BYTES ? len : MIDI_MON_MAX_BYTES;
    if (data && copy) {
        memcpy(out->raw, data, copy);
    }
    out->valid = ble_midi_decode(data, len, capture_event, out);
}

void midi_mon_push_entry(midi_mon_view_t *m, const midi_mon_entry_t *entry)
{
    if (m->paused) {
        return;
    }
    ++m->packets;
    if (!entry->valid) {
        ++m->errors;
    }
    for (unsigned i = MIDI_MON_ROWS - 1; i > 0; --i) {
        m->rows[i] = m->rows[i - 1];
    }
    m->rows[0] = *entry;
    m->rows[0].seq = m->packets;
    if (m->count < MIDI_MON_ROWS) {
        ++m->count;
    }
}

void midi_mon_record_packet(midi_mon_view_t *m, const uint8_t *data, size_t len, uint32_t rx_ms)
{
    if (m->paused) {
        return;
    }
    midi_mon_entry_t entry;
    midi_mon_decode_entry(&entry, data, len, rx_ms);
    midi_mon_push_entry(m, &entry);
}

void midi_mon_format_hex(char *out, size_t cap, const midi_mon_entry_t *e, unsigned max_bytes)
{
    if (!cap) {
        return;
    }
    out[0] = '\0';
    unsigned stored = (unsigned)e->raw_len < (unsigned)MIDI_MON_MAX_BYTES
                      ? (unsigned)e->raw_len : (unsigned)MIDI_MON_MAX_BYTES;
    unsigned show = stored < max_bytes ? stored : max_bytes;
    size_t used = 0;
    for (unsigned i = 0; i < show && used + 3 < cap; ++i) {
        int n = snprintf(out + used, cap - used, i ? " %02X" : "%02X", (unsigned)e->raw[i]);
        if (n < 0 || (size_t)n >= cap - used) {
            used = cap - 1;
            break;
        }
        used += (size_t)n;
    }
    if ((unsigned)e->raw_len > show && used + 2 < cap) {
        snprintf(out + used, cap - used, "..");
    }
}

static void note_label(char buf[6], uint8_t midi)
{
    static const char *const names[12] = {
        "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"
    };
    snprintf(buf, 6, "%s%d", names[midi % 12u], (int)(midi / 12u) - 1);
}

void midi_mon_format_summary(char *out, size_t cap, const midi_mon_entry_t *e)
{
    if (!cap) {
        return;
    }
    if (!e->valid) {
        snprintf(out, cap, "BAD PKT (%uB)", (unsigned)e->raw_len);
        return;
    }
    if (e->event_count == 0) {
        if (e->raw_len >= 3 && e->raw[2] == 0xfe) {
            snprintf(out, cap, "ACTIVE SENSE");
        } else if (e->raw_len >= 3 && e->raw[2] == 0xf8) {
            snprintf(out, cap, "CLOCK F8");
        } else if (e->raw_len >= 3 && e->raw[2] == 0xf0) {
            snprintf(out, cap, "SYSEX (%uB)", (unsigned)e->raw_len);
        } else {
            snprintf(out, cap, "SYS/RT (%uB)", (unsigned)e->raw_len);
        }
        return;
    }

    const midi_event_t *ev = &e->first;
    unsigned ch = 1u + (ev->status & 0x0fu);
    unsigned type = ev->status & 0xf0u;
    char body[40];
    char note[6];
    switch (type) {
    case 0x80:
    case 0x90:
        note_label(note, ev->data1);
        snprintf(body, sizeof(body), "%s %s %u v%u",
                 (type == 0x90 && ev->data2 > 0) ? "ON" : "OFF",
                 note, (unsigned)ev->data1, (unsigned)ev->data2);
        break;
    case 0xb0:
        snprintf(body, sizeof(body), "CC%u=%u", (unsigned)ev->data1, (unsigned)ev->data2);
        break;
    case 0xa0:
        note_label(note, ev->data1);
        snprintf(body, sizeof(body), "KP %s=%u", note, (unsigned)ev->data2);
        break;
    case 0xc0:
        snprintf(body, sizeof(body), "PC %u", (unsigned)ev->data1);
        break;
    case 0xd0:
        snprintf(body, sizeof(body), "AT %u", (unsigned)ev->data1);
        break;
    default:
        snprintf(body, sizeof(body), "PB %u", ((unsigned)ev->data2 << 7) | ev->data1);
        break;
    }

    if (e->event_count > 1) {
        snprintf(out, cap, "%s +%u c%u", body, (unsigned)(e->event_count - 1u), ch);
    } else {
        snprintf(out, cap, "%s c%u t%u", body, ch, (unsigned)ev->timestamp_ms);
    }
}
