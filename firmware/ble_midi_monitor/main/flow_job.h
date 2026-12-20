#pragma once
#include "flow.h"

// Ownership moves from the BLE host to the comparison worker and back.
// The id allows a late completion to be discarded after a menu change.
typedef struct {
    flow_t *recording;
    uint32_t id;
    flow_status_t status;
} flow_job_t;
