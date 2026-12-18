#include "device_picker.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static device_id_t address(uint8_t x)
{
    return (device_id_t){.bytes = {x, 2, 3, 4, 5, 6}};
}

static void add(device_picker_t *p, device_id_t id, int8_t rssi,
                bool midi, const char *name)
{
    picker_observe(p, id, rssi, true, midi, (const uint8_t *)name, strlen(name), true);
}

static void test_scan_response(void)
{
    device_picker_t p = {0};
    // A keyboard may send its service and its name in different packets.
    picker_observe(&p, address(1), -60, true, true, NULL, 0, false);
    const uint8_t full_name[] = {'K','e','y','s'};
    picker_observe(&p, address(1), -45, false, false, full_name, 4, true);
    picker_observe(&p, address(1), -42, true, false, full_name, 2, false);
    // Scan response alone does not prove that we can connect.
    picker_observe(&p, address(2), -60, false, true, full_name, 4, true);
    picker_observe(&p, address(3), -61, false, true, NULL, 0, false);
    add(&p, address(3), -61, false, "Keyboard");
    assert(!picker_select(&p, 1));
    picker_finish(&p);
    assert(p.visible == 2 && p.count == 2);
    const device_t *first = picker_select(&p, 1);
    assert(first->midi_service && first->rssi == -42 && strcmp(first->name, "Keys") == 0);
    assert(!picker_find(&p, address(2)));
    assert(picker_select(&p, 2)->midi_service);
}

static void test_filter_and_select(void)
{
    device_picker_t p = {0};
    add(&p, address(1), -42, false, "FP-30X MIDI");
    add(&p, address(2), -20, false, "FP-30X Audio");
    add(&p, address(3), -40, true, "Studio Keys");
    add(&p, address(4), -51, true, "Studio Keys");
    add(&p, address(5), -44, false, "pocket midi");
    add(&p, address(6), -75, true, "");
    device_id_t random = address(3);
    random.type = 1;
    add(&p, random, -33, false, "MIDI Pad");
    picker_finish(&p);
    assert(p.visible == 6 && p.count == 7);
    assert(!picker_select(&p, 0) && !picker_select(&p, 7));
    assert(picker_select(&p, 1)->id.bytes[0] == 3);
    assert(picker_select(&p, 2)->id.bytes[0] == 4);
    assert(!picker_select(&p, 3)->name[0]);
    assert(picker_select(&p, 4) == picker_find(&p, random));
    assert(picker_select(&p, 1) != picker_find(&p, random));
    p.visible = p.count;
    assert(picker_select(&p, 7)->id.bytes[0] == 2);
    assert(!picker_select(&p, 8));
    assert(picker_select(&p, 1)->id.bytes[0] == 3);
    device_id_t last = picker_select(&p, 2)->id;
    p = (device_picker_t){0};
    add(&p, address(3), -15, true, "Studio Keys");
    picker_finish(&p);
    assert(!picker_find(&p, last)); // Same name, different address.
    assert(!picker_select(&p, 2));
}

static void test_bounds(void)
{
    device_picker_t p = {0};
    picker_finish(&p);
    assert(p.count == 0 && !picker_select(&p, 1));
    for (unsigned i = 0; i < MAX_DEVICES; ++i) {
        add(&p, address(i), -23, false, "Other");
    }
    add(&p, address(77), -80, true, "Keys\n\x1b[0m a long name that needs truncation");
    picker_finish(&p);
    assert(p.full && p.count == MAX_DEVICES && p.visible == 1);
    const device_t *d = picker_select(&p, 1);
    assert(d->id.bytes[0] == 77 && strlen(d->name) == sizeof(d->name) - 1);
    assert(!strchr(d->name, '\n') && !strchr(d->name, '\x1b'));
}

int main(void)
{
    test_scan_response();
    test_filter_and_select();
    test_bounds();
    puts("Device picker tests passed");
}
