#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "relay_state.h"

// Called only on the NimBLE host task. No dependency on the display queue,
// the MIDI monitor (which can pause), or which practice mode is running.
relay_state_t relay_state(void);
void relay_start(uint8_t addr_type, uint32_t now);
void relay_stop(uint32_t now);
void relay_reset(void);
void relay_poll(uint32_t now);
void relay_forward(const uint8_t *data, size_t len);
