#pragma once

#include "relay.h"

// Single downstream connection. The platform adapter and the host tests
// implement the same nonblocking operations.
bool relay_advertise(uint8_t addr_type);
void relay_cancel_advertising(void);
void relay_disconnect(uint16_t conn);
size_t relay_payload_size(uint16_t conn);
bool relay_notify(uint16_t conn, const uint8_t *data, size_t len);

// Events from the peripheral GAP callback only. A connection handle of 0
// is valid. Uplink notifications enter separately via relay_forward().
void relay_advertising_ended(bool timeout);
bool relay_connected(uint16_t conn, uint32_t now);
bool relay_pairing(uint16_t conn);
void relay_security(uint16_t conn, bool encrypted, uint32_t now);
void relay_subscribed(uint16_t conn, bool enabled, uint32_t now);
void relay_disconnected(uint16_t conn);
