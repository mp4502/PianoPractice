#pragma once

#include "esp_err.h"

#define SD_MOUNT_PATH "/sdcard"

// The card task owns the mount. Close all files and directories before
// unmounting, including when a scan fails or is cancelled.
esp_err_t sd_card_mount(void);
esp_err_t sd_card_unmount(void);
