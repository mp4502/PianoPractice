#pragma once

#include "host/ble_hs.h"
#include "relay.h"

// The piano we discover and the MIDI peripheral we publish use the same
// Bluetooth MIDI service and I/O characteristic, with different handles.
extern const ble_uuid128_t midi_service, midi_io;
int ble_relay_init(void);
