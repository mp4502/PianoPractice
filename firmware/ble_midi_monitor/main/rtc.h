#pragma once

#include <stdbool.h>
#include "esp_err.h"

esp_err_t pcf_rtc_init(void);
// Read calendar date from the onboard PCF85063 RTC. Returns false if the
// chip is absent or its oscillator-stop flag indicates unsynced time.
bool pcf_rtc_read_date(int *year, int *month, int *day);
// Program local date/time into the PCF85063 and clear its OS flag.
bool pcf_rtc_write_datetime(int year, int month, int day, int hour, int min, int sec);
