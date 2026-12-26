#pragma once

#define RELAY_NAME "PP-MIDI"
#define RELAY_WINDOW_SECONDS 90

typedef enum {
    RELAY_OFF, RELAY_WAITING, RELAY_PAIRING, RELAY_ACTIVE, RELAY_ERROR
} relay_state_t;
