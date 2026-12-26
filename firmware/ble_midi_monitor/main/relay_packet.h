#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* A notification is borrowed for the duration of the call. Return false
 * to stop sending the remaining messages in this input packet. */
typedef bool (*relay_send_t)(const uint8_t *data, size_t len, void *ctx);

/* Forward MIDI channel messages from one complete upstream notification.
 * max_payload is the downstream ATT MTU minus 3 (at least 20 bytes).
 * System messages, including SysEx, are ignored. Invalid input emits nothing.
 * Returns false on invalid input or if the synchronous send callback fails. */
bool relay_packet(const uint8_t *data, size_t len, size_t max_payload,
                  relay_send_t send, void *ctx);
