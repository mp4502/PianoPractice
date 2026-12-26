/* Onboard PCF85063 RTC (I2C 0x51 on GPIO47/48) for Waveshare ESP32-S3-Touch-ePaper-1.54 V2. */
#include "rtc.h"
#include "board.h"
#include "practice_log.h"

#include "driver/i2c_master.h"
#include "esp_log.h"

static const char *TAG = "rtc";
enum { PCF85063_ADDR = 0x51, REG_SECONDS = 0x04 };
static i2c_master_dev_handle_t dev;

static uint8_t from_bcd(uint8_t b)
{
    return (uint8_t)(((b >> 4) * 10u) + (b & 0x0fu));
}

static uint8_t to_bcd(int v)
{
    return (uint8_t)(((v / 10) << 4) | (v % 10));
}

esp_err_t pcf_rtc_init(void)
{
    if (dev) return ESP_OK;
    esp_err_t rc = board_i2c_init();
    if (rc != ESP_OK) return rc;
    i2c_master_bus_handle_t bus = board_i2c_bus();
    if (!bus) return ESP_ERR_INVALID_STATE;
    rc = i2c_master_probe(bus, PCF85063_ADDR, 50);
    if (rc != ESP_OK) {
        ESP_LOGW(TAG, "PCF85063 probe: %s", esp_err_to_name(rc));
        return rc;
    }
    const i2c_device_config_t cfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = PCF85063_ADDR,
        .scl_speed_hz = 100000,
    };
    return i2c_master_bus_add_device(bus, &cfg, &dev);
}

bool pcf_rtc_read_date(int *year, int *month, int *day)
{
    if (!dev) return false;
    uint8_t reg = REG_SECONDS, buf[7] = {0};
    if (i2c_master_transmit_receive(dev, &reg, 1, buf, sizeof(buf), 50) != ESP_OK) {
        return false;
    }
    if (buf[0] & 0x80u) return false; // oscillator-stop flag: clock not yet set
    int d = from_bcd(buf[3] & 0x3fu);
    int m = from_bcd(buf[5] & 0x1fu);
    int y = 2000 + from_bcd(buf[6]);
    if (y < 2024 || y > 2099 || m < 1 || m > 12 || d < 1 || d > 31) return false;
    if (year) *year = y;
    if (month) *month = m;
    if (day) *day = d;
    return true;
}

bool pcf_rtc_write_datetime(int year, int month, int day, int hour, int min, int sec)
{
    if (!dev || year < 2024 || year > 2099 || month < 1 || month > 12 ||
        day < 1 || day > 31 || hour < 0 || hour > 23 || min < 0 || min > 59 ||
        sec < 0 || sec > 59) {
        return false;
    }
    uint32_t d = practice_log_date_to_day(year, month, day);
    uint8_t wday = (uint8_t)practice_log_weekday(d);
    uint8_t payload[8] = {
        REG_SECONDS,
        (uint8_t)(to_bcd(sec) & 0x7fu), // clear OS bit
        to_bcd(min),
        to_bcd(hour),
        to_bcd(day),
        wday,
        to_bcd(month),
        to_bcd(year - 2000),
    };
    return i2c_master_transmit(dev, payload, sizeof(payload), 50) == ESP_OK;
}
