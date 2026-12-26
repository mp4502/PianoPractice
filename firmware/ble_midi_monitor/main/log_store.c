#include "log_store.h"
#include "esp_log.h"
#include "nvs.h"

static const char *TAG = "log_store";
static const char *NAMESPACE = "piano_log";
static const char *KEY = "daily_v1";

void log_store_load(practice_log_t *log)
{
    practice_log_init(log, LOG_DEFAULT_DAY, false);
    nvs_handle_t h;
    if (nvs_open(NAMESPACE, NVS_READONLY, &h) != ESP_OK) return;
    uint8_t buf[LOG_PACK_BYTES];
    size_t len = sizeof(buf);
    esp_err_t rc = nvs_get_blob(h, KEY, buf, &len);
    nvs_close(h);
    if (rc == ESP_OK && practice_log_unpack(log, buf, len)) return;
    if (rc != ESP_ERR_NVS_NOT_FOUND) {
        ESP_LOGW(TAG, "Ignoring invalid stored log (%s)", esp_err_to_name(rc));
    }
}

void log_store_save(const practice_log_t *log)
{
    uint8_t buf[LOG_PACK_BYTES];
    size_t len = practice_log_pack(log, buf);
    nvs_handle_t h;
    if (nvs_open(NAMESPACE, NVS_READWRITE, &h) != ESP_OK) return;
    esp_err_t rc = nvs_set_blob(h, KEY, buf, len);
    if (rc == ESP_OK) rc = nvs_commit(h);
    nvs_close(h);
    if (rc != ESP_OK) {
        ESP_LOGW(TAG, "Save failed: %s", esp_err_to_name(rc));
    }
}
