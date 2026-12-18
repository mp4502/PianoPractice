#include "device_picker.h"

#include <stdlib.h>
#include <string.h>
#include <strings.h>

static bool same_id(device_id_t a, device_id_t b)
{
    return a.type == b.type && memcmp(a.bytes, b.bytes, sizeof(a.bytes)) == 0;
}

const device_t *picker_find(const device_picker_t *p, device_id_t id)
{
    for (size_t i = 0; i < p->count; ++i) {
        if (same_id(p->devices[i].id, id)) {
            return &p->devices[i];
        }
    }
    return NULL;
}

const device_t *picker_select(const device_picker_t *p, unsigned number)
{
    return number && number <= p->visible ? &p->devices[number - 1] : NULL;
}

// Names are hints only. The GATT service is checked after connecting.
static int priority(const device_t *d)
{
    if (d->midi_service) {
        return 3;
    }
    for (const char *s = d->name; *s; ++s) {
        if (strncasecmp(s, "midi", 4) == 0) {
            return 2;
        }
    }
    return d->name[0] ? 1 : 0;
}

static int compare_devices(const void *a, const void *b)
{
    const device_t *x = a, *y = b;
    int diff = priority(y) - priority(x);
    return diff ? diff : y->rssi - x->rssi;
}

void picker_observe(device_picker_t *p, device_id_t id, int8_t rssi,
                    bool connectable, bool midi_service, const uint8_t *name,
                    size_t name_len, bool complete_name)
{
    size_t i = 0;
    while (i < p->count && !same_id(p->devices[i].id, id)) {
        ++i;
    }
    device_t d = i < p->count ? p->devices[i] : (device_t){.id = id};
    d.rssi = rssi;
    d.connectable |= connectable;
    d.midi_service |= midi_service;
    if (name && name_len && (complete_name || !d.complete_name)) {
        if (name_len >= sizeof(d.name)) {
            name_len = sizeof(d.name) - 1;
        }
        for (size_t j = 0; j < name_len; ++j) {
            // Never allow a remote name to inject log lines or terminal escapes.
            d.name[j] = name[j] < 32 || name[j] == 127 ? '?' : (char)name[j];
        }
        d.name[name_len] = '\0';
        d.complete_name = complete_name;
    }

    if (i == MAX_DEVICES) {
        // A crowded room must not hide a later MIDI advertisement behind phones.
        p->full = true;
        i = 0;
        for (size_t j = 1; j < p->count; ++j) {
            if (compare_devices(&p->devices[j], &p->devices[i]) > 0) {
                i = j;
            }
        }
        if (compare_devices(&d, &p->devices[i]) >= 0) {
            return;
        }
    } else if (i == p->count) {
        ++p->count;
    }
    p->devices[i] = d;
}

void picker_finish(device_picker_t *p)
{
    size_t n = 0;
    for (size_t i = 0; i < p->count; ++i) {
        if (p->devices[i].connectable) {
            p->devices[n++] = p->devices[i];
        }
    }
    p->count = n;
    qsort(p->devices, n, sizeof(device_t), compare_devices);
    p->visible = 0;
    while (p->visible < n && priority(&p->devices[p->visible]) >= 2) {
        ++p->visible;
    }
}
