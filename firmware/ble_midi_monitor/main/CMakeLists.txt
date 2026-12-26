idf_component_register(SRCS "transfer.c" "score_store.c" "main.c" "ble_midi.c" "midi_monitor.c" "device_picker.c" "board.c" "panel.c"
                            "relay.c" "relay_packet.c" "ble_relay.c"
                            "keys.c" "guide.c" "browse.c" "metronome.c" "pomodoro.c" "practice_log.c"
                            "rtc.c" "log_store.c" "audio.c" "flow.c" "lesson.c" "card_score.c"
                            "catalog.c" "sd_card.c" "staff.c" "live_notes.c" "live_refresh.c"
                       EMBED_TXTFILES "transfer.html" "transfer.js" "../../../compare.js" "../../../score.js"
                       INCLUDE_DIRS "."
                       PRIV_REQUIRES bt nvs_flash esp_timer esp_driver_gpio esp_driver_spi esp_driver_i2c
                                     esp_driver_i2s fatfs esp_driver_sdmmc sdmmc esp_psram
                                     esp_http_server esp_wifi esp_netif esp_event esp_hw_support)
