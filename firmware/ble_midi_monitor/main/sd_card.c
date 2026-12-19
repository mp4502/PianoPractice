// Waveshare ESP32-S3-Touch-ePaper-1.54 V2, 11_FactoryProgram:
// components/port_bsp/{epaper_config.h,port_sdcard.cpp}.
#include "sd_card.h"

#include "driver/sdmmc_host.h"
#include "esp_vfs_fat.h"

static sdmmc_card_t *card;

esp_err_t sd_card_mount(void)
{
    if (card) return ESP_ERR_INVALID_STATE;

    // One data line, independent of the e-paper SPI bus. Keep the default
    // 20 MHz ceiling and leave the unused lines disconnected.
    const sdmmc_host_t host = SDMMC_HOST_DEFAULT();
    const sdmmc_slot_config_t slot = {
        .width = 1,
        .clk = GPIO_NUM_39, .cmd = GPIO_NUM_41, .d0 = GPIO_NUM_40,
        .d1 = GPIO_NUM_NC, .d2 = GPIO_NUM_NC, .d3 = GPIO_NUM_NC,
        .d4 = GPIO_NUM_NC, .d5 = GPIO_NUM_NC, .d6 = GPIO_NUM_NC, .d7 = GPIO_NUM_NC,
        .cd = SDMMC_SLOT_NO_CD, .wp = SDMMC_SLOT_NO_WP,
    };
    const esp_vfs_fat_mount_config_t config = {
        .format_if_mount_failed = false,
        .max_files = 3,
        .disk_status_check_enable = true,
    };
    sdmmc_card_t *mounted = NULL;
    esp_err_t rc = esp_vfs_fat_sdmmc_mount(SD_MOUNT_PATH, &host, &slot, &config, &mounted);
    if (rc == ESP_OK) card = mounted;
    return rc;
}

esp_err_t sd_card_unmount(void)
{
    if (!card) return ESP_OK;
    // IDF releases the card before returning the VFS unregister result.
    esp_err_t rc = esp_vfs_fat_sdcard_unmount(SD_MOUNT_PATH, card);
    card = NULL;
    return rc;
}
