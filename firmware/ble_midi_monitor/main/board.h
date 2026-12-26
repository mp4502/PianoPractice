#pragma once

#include "panel.h"
#include "driver/i2c_master.h"
#include "esp_err.h"

esp_err_t board_power_on(void);
void board_poll_power(void);
esp_err_t board_i2c_init(void);
i2c_master_bus_handle_t board_i2c_bus(void);
void board_audio_power(bool on);
void board_audio_amp(bool on);
esp_err_t board_touch_init(void);
// Returns 1 for a single contact, 0 for a release, -1 for invalid input.
int board_touch_read(unsigned *x, unsigned *y);
esp_err_t board_display_init(void);
esp_err_t board_present(const uint8_t frame[PANEL_BYTES]);
