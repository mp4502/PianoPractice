#pragma once

#include "metronome.h"
#include "esp_err.h"

esp_err_t audio_init(void);
// Non-blocking updates from the UI/BLE host task. Safe even if audio_init failed.
void audio_metronome_set(const metro_config_t *cfg);
void audio_chime(bool focus_done);
