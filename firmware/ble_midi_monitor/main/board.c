/* Waveshare ESP32-S3-Touch-ePaper-1.54 V2. Pinout and panel waveform data:
 * waveshareteam/ESP32-S3-ePaper-1.54, ESP-IDF/V2/11_FactoryProgram,
 * components/port_bsp/{epaper_config.h,port_display.cpp,port_power.cpp}.
 */
#include "board.h"

#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "driver/spi_master.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

enum {
    HOLD = 17, POWER_KEY = 18, AUDIO_OFF = 42, PA_CTRL = 46, EPD_POWER_N = 6,
    EPD_RST = 9, EPD_DC = 10, EPD_CS = 11, EPD_BUSY = 8, SCLK = 12, MOSI = 13,
    TOUCH_RESET = 7, SDA = 47, SCL = 48, FT6336 = 0x38,
};

static spi_device_handle_t display;
static i2c_master_bus_handle_t i2c_bus;
static i2c_master_dev_handle_t touch;
static unsigned refreshes;

#define TRY(op) do { esp_err_t status_ = (op); if (status_ != ESP_OK) return status_; } while (0)
#define PIN(n) (1ULL << (n))

static void pause_ms(unsigned ms)
{
    vTaskDelay(pdMS_TO_TICKS(ms));
}

esp_err_t board_power_on(void)
{
    // Latch the battery supply first. Wait for the initial PWR release
    // before accepting a long press to release this latch.
    TRY(gpio_set_level(HOLD, 1));
    TRY(gpio_set_direction(HOLD, GPIO_MODE_OUTPUT));
    const gpio_config_t out = {
        .pin_bit_mask = PIN(AUDIO_OFF) | PIN(PA_CTRL) | PIN(EPD_POWER_N)
                        | PIN(TOUCH_RESET) | PIN(EPD_DC) | PIN(EPD_RST),
        .mode = GPIO_MODE_OUTPUT,
    };
    const gpio_config_t in = {
        .pin_bit_mask = PIN(EPD_BUSY) | PIN(POWER_KEY),
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
    };
    TRY(gpio_config(&out));
    TRY(gpio_config(&in));
    TRY(gpio_set_level(PA_CTRL, 0));
    TRY(gpio_set_level(AUDIO_OFF, 1));
    TRY(gpio_set_level(EPD_POWER_N, 0));
    TRY(gpio_set_level(EPD_RST, 1));
    return gpio_set_level(TOUCH_RESET, 1);
}

void board_audio_power(bool on)
{
    gpio_set_level(AUDIO_OFF, on ? 0 : 1);
}

void board_audio_amp(bool on)
{
    gpio_set_level(PA_CTRL, on ? 1 : 0);
}

void board_poll_power(void)
{
    static bool released;
    static int64_t down_since;
    if (gpio_get_level(POWER_KEY)) {
        released = true;
        down_since = 0;
    } else if (released) {
        int64_t now = esp_timer_get_time();
        if (!down_since) {
            down_since = now;
        } else if (now - down_since >= 2000000) {
            gpio_set_level(HOLD, 0);
            released = false;
        }
    }
}

esp_err_t board_i2c_init(void)
{
    if (i2c_bus) return ESP_OK;
    const i2c_master_bus_config_t config = {
        .i2c_port = I2C_NUM_0, .sda_io_num = SDA, .scl_io_num = SCL,
        .clk_source = I2C_CLK_SRC_DEFAULT, .glitch_ignore_cnt = 7,
        .flags.enable_internal_pullup = true,
    };
    return i2c_new_master_bus(&config, &i2c_bus);
}

i2c_master_bus_handle_t board_i2c_bus(void)
{
    return i2c_bus;
}

esp_err_t board_touch_init(void)
{
    TRY(board_i2c_init());
    pause_ms(100);
    TRY(gpio_set_level(TOUCH_RESET, 0));
    pause_ms(100);
    TRY(gpio_set_level(TOUCH_RESET, 1));
    pause_ms(100);
    const i2c_device_config_t dev = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7, .device_address = FT6336, .scl_speed_hz = 400000,
    };
    TRY(i2c_master_probe(i2c_bus, FT6336, 100));
    return i2c_master_bus_add_device(i2c_bus, &dev, &touch);
}

int board_touch_read(unsigned *x, unsigned *y)
{
    uint8_t reg = 0x02, data[5];
    if (i2c_master_transmit_receive(touch, &reg, 1, data, sizeof(data), 40) != ESP_OK) {
        return -1;
    }
    unsigned contacts = data[0] & 15;
    if (!contacts) {
        return 0;
    }
    if (contacts != 1 || (data[1] >> 6) == 1) {
        return -1;
    }
    *x = ((data[1] & 15) << 8) | data[2];
    *y = ((data[3] & 15) << 8) | data[4];
    return *x < PANEL_WIDTH && *y < PANEL_HEIGHT ? 1 : -1;
}

esp_err_t board_display_init(void)
{
    const spi_bus_config_t bus = {
        .mosi_io_num = MOSI, .miso_io_num = -1, .sclk_io_num = SCLK,
        .quadwp_io_num = -1, .quadhd_io_num = -1, .max_transfer_sz = PANEL_BYTES,
    };
    const spi_device_interface_config_t dev = {
        .clock_speed_hz = 10000000, .mode = 0, .spics_io_num = EPD_CS, .queue_size = 1,
    };
    TRY(spi_bus_initialize(SPI2_HOST, &bus, SPI_DMA_CH_AUTO));
    return spi_bus_add_device(SPI2_HOST, &dev, &display);
}

static esp_err_t transfer(int dc, const uint8_t *buf, size_t count)
{
    TRY(gpio_set_level(EPD_DC, dc));
    spi_transaction_t tx = {.length = 8 * count, .tx_buffer = buf};
    return spi_device_polling_transmit(display, &tx);
}

static esp_err_t write_reg(uint8_t cmd, const uint8_t *data, size_t n)
{
    TRY(transfer(0, &cmd, 1));
    return n ? transfer(1, data, n) : ESP_OK;
}

#define REG(cmd, ...) write_reg(cmd, (const uint8_t[]){__VA_ARGS__}, sizeof((uint8_t[]){__VA_ARGS__}))

static esp_err_t idle(void)
{
    int64_t deadline = esp_timer_get_time() + 6000000;
    pause_ms(10);
    while (gpio_get_level(EPD_BUSY)) {
        if (esp_timer_get_time() > deadline) {
            return ESP_ERR_TIMEOUT;
        }
        pause_ms(10);
    }
    return ESP_OK;
}

static esp_err_t activate(uint8_t mode)
{
    TRY(REG(0x22, mode));
    TRY(write_reg(0x20, NULL, 0));
    return idle();
}

// Transition patterns for this specific 200 x 200 panel. Unused phases are zero.
static esp_err_t waveform(bool partial)
{
    uint8_t lut[153] = {0};
    for (unsigned i = 144; i < 150; ++i) {
        lut[i] = 0x22;
    }
    if (partial) {
        lut[1] = lut[24] = lut[25] = 0x40;
        lut[12] = lut[13] = lut[37] = 0x80;
        lut[60] = 15;
        lut[67] = lut[68] = 1;
    } else {
        for (unsigned i = 0; i < 4; ++i) {
            lut[i * 12] = i % 2 ? 0x40 : 0x80;
            lut[i * 12 + 1] = 0x48;
            lut[i * 12 + 2] = i % 2 ? 0x80 : 0x40;
        }
        lut[60] = lut[74] = 10;
        lut[67] = lut[70] = 8;
        lut[68] = lut[71] = 1;
        lut[73] = 2;
    }
    TRY(write_reg(0x32, lut, sizeof(lut)));
    TRY(idle());
    TRY(REG(0x3f, partial ? 0x02 : 0x22));
    TRY(REG(0x03, 0x17));
    TRY(REG(0x04, 0x41, partial ? 0xb0 : 0, 0x32));
    return REG(0x2c, partial ? 0x28 : 0x20);
}

static esp_err_t origin(void)
{
    TRY(REG(0x4e, 0));
    return REG(0x4f, 199, 0);
}

static esp_err_t setup_waveform(bool partial)
{
    TRY(gpio_set_level(EPD_RST, 1));
    pause_ms(50);
    TRY(gpio_set_level(EPD_RST, 0));
    pause_ms(20);
    TRY(gpio_set_level(EPD_RST, 1));
    pause_ms(50);
    TRY(idle());
    if (partial) {
        TRY(waveform(true));
        TRY(REG(0x37, 0,0,0,0,0,0x40,0,0,0,0));
        TRY(REG(0x3c, 0x80));
        TRY(activate(0xc0));
    } else {
        TRY(write_reg(0x12, NULL, 0));
        TRY(idle());
        TRY(REG(0x01, 199, 0, 1));
        TRY(REG(0x3c, 1));
        TRY(REG(0x18, 0x80));
        TRY(activate(0xb1));
        TRY(waveform(false));
    }
    // Pixels are packed MSB first, X advances and the gate address decreases.
    TRY(REG(0x11, 1));
    TRY(REG(0x44, 0, 24));
    return REG(0x45, 199, 0, 0, 0);
}

esp_err_t board_present(const uint8_t frame[PANEL_BYTES])
{
    unsigned index = refreshes;
    refreshes = 0; // Any error forces a full initialization at the next attempt.
    if (index < 2) {
        TRY(setup_waveform(index == 1));
    }
    TRY(origin());
    TRY(write_reg(0x24, frame, PANEL_BYTES));
    if (index == 0) {
        TRY(origin());
        TRY(write_reg(0x26, frame, PANEL_BYTES));
    }
    TRY(activate(index ? 0xcf : 0xc7));
    refreshes = (index + 1) % 9;
    return ESP_OK;
}
