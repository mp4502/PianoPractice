idf_component_register(SRCS "main.c" "ble_midi.c" "device_picker.c" "board.c" "panel.c"
                            "keys.c" "guide.c" "lesson.c" "card_score.c" "catalog.c" "sd_card.c"
                            "staff.c" "live_notes.c" "live_refresh.c"
                       INCLUDE_DIRS "."
                       PRIV_REQUIRES bt nvs_flash esp_timer esp_driver_gpio esp_driver_spi esp_driver_i2c
                                     fatfs esp_driver_sdmmc sdmmc esp_psram)
