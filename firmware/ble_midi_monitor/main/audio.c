/* ES8311 + I2S0 metronome and Pomodoro chime output for Waveshare ESP32-S3-Touch-ePaper-1.54 V2.
 * Audio power (GPIO42, active-low) and PA enable (GPIO46, active-high) stay off
 * while idle so battery drain is unchanged when silent.
 */
#include "audio.h"
#include "board.h"

#include <string.h>
#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "driver/i2s_std.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"

static const char *TAG = "audio";

enum {
    I2S_MCLK_PIN = 14,
    I2S_BCLK_PIN = 15,
    I2S_WS_PIN = 38,
    I2S_DOUT_PIN = 45,
    ES8311_ADDR = 0x18,
    AUDIO_CHUNK_FRAMES = 256, // 16 ms at 16 kHz
};

typedef struct {
    enum { AUDIO_CMD_METRO, AUDIO_CMD_CHIME } kind;
    metro_config_t metro;
    bool focus_done;
} audio_cmd_t;

static QueueHandle_t cmd_queue;
static i2s_chan_handle_t tx_chan;
static i2c_master_dev_handle_t codec;

static const int16_t chime_sine[17] = {
    0, 3212, 6393, 9512, 12539, 15446, 18204, 20787,
    23170, 25329, 27245, 28898, 30273, 31356, 32137, 32609, 32767
};

static int32_t eval_sine(uint32_t phase16)
{
    uint32_t idx = (phase16 >> 10) & 63u;
    uint32_t frac = phase16 & 1023u;
    uint32_t pts[2] = {idx, (idx + 1u) & 63u};
    int32_t v[2];
    for (int k = 0; k < 2; ++k) {
        uint32_t q = pts[k] >> 4, p = pts[k] & 15u;
        if (q == 0) v[k] = chime_sine[p];
        else if (q == 1) v[k] = chime_sine[16u - p];
        else if (q == 2) v[k] = -chime_sine[p];
        else v[k] = -chime_sine[16u - p];
    }
    return v[0] + (((v[1] - v[0]) * (int32_t)frac) >> 10);
}

static esp_err_t es8311_write(uint8_t reg, uint8_t val)
{
    uint8_t buf[2] = {reg, val};
    return i2c_master_transmit(codec, buf, sizeof(buf), 50);
}

static esp_err_t es8311_power_up(void)
{
    static const uint8_t seq[][2] = {
        {0x44, 0x08}, {0x44, 0x08},
        {0x01, 0x30}, {0x02, 0x00}, {0x03, 0x10}, {0x16, 0x24},
        {0x04, 0x10}, {0x05, 0x00}, {0x0B, 0x00}, {0x0C, 0x00},
        {0x10, 0x1F}, {0x11, 0x7F},
        {0x00, 0x80}, {0x01, 0x3F}, {0x02, 0x00}, {0x03, 0x10},
        {0x04, 0x10}, {0x05, 0x00}, {0x06, 0x03}, {0x07, 0x00},
        {0x08, 0xFF}, {0x09, 0x0C}, {0x0A, 0x0C}, {0x0D, 0x01},
        {0x0E, 0x02}, {0x12, 0x00}, {0x13, 0x10}, {0x14, 0x1A},
        {0x37, 0x08}, {0x31, 0x00}, {0x32, 0xBF},
    };
    i2c_master_bus_handle_t bus = board_i2c_bus();
    if (!bus) return ESP_ERR_INVALID_STATE;
    esp_err_t rc = i2c_master_probe(bus, ES8311_ADDR, 50);
    if (rc != ESP_OK) return rc;
    for (size_t i = 0; i < sizeof(seq) / sizeof(seq[0]); ++i) {
        rc = es8311_write(seq[i][0], seq[i][1]);
        if (rc != ESP_OK) return rc;
    }
    return ESP_OK;
}

static void es8311_power_down(void)
{
    if (!codec) return;
    static const uint8_t seq[][2] = {
        {0x31, 0x60}, {0x12, 0x02}, {0x13, 0x00}, {0x0D, 0xFC}, {0x00, 0x1F},
    };
    for (size_t i = 0; i < sizeof(seq) / sizeof(seq[0]); ++i) {
        (void)es8311_write(seq[i][0], seq[i][1]);
    }
}

static bool hardware_start(int16_t *silence, size_t bytes)
{
    board_audio_amp(false);
    board_audio_power(true);
    vTaskDelay(pdMS_TO_TICKS(30));
    esp_err_t rc = i2s_channel_enable(tx_chan);
    if (rc != ESP_OK) {
        ESP_LOGW(TAG, "I2S enable failed: %s", esp_err_to_name(rc));
        board_audio_power(false);
        return false;
    }
    vTaskDelay(pdMS_TO_TICKS(10));
    rc = es8311_power_up();
    if (rc != ESP_OK) {
        ESP_LOGW(TAG, "ES8311 init failed: %s", esp_err_to_name(rc));
        (void)i2s_channel_disable(tx_chan);
        board_audio_power(false);
        return false;
    }
    size_t written = 0;
    (void)i2s_channel_write(tx_chan, silence, bytes, &written, pdMS_TO_TICKS(100));
    board_audio_amp(true);
    return true;
}

static void hardware_stop(void)
{
    board_audio_amp(false);
    vTaskDelay(pdMS_TO_TICKS(10));
    es8311_power_down();
    (void)i2s_channel_disable(tx_chan);
    board_audio_power(false);
}

static void play_chime_notes(int16_t *pcm, bool focus_done)
{
    static const uint16_t focus_seq[][2] = {{1047, 130}, {1319, 130}, {1568, 220}};
    static const uint16_t break_seq[][2] = {{784, 130}, {1047, 200}};
    const uint16_t (*notes)[2] = focus_done ? focus_seq : break_seq;
    size_t count = focus_done ? 3 : 2;
    for (size_t n = 0; n < count; ++n) {
        uint32_t freq = notes[n][0];
        uint32_t total = (uint32_t)notes[n][1] * (METRO_SAMPLE_RATE / 1000u);
        for (uint32_t pos = 0; pos < total; pos += AUDIO_CHUNK_FRAMES) {
            size_t chunk = total - pos < AUDIO_CHUNK_FRAMES ? (size_t)(total - pos) : AUDIO_CHUNK_FRAMES;
            for (size_t i = 0; i < chunk; ++i) {
                uint32_t k = pos + (uint32_t)i;
                uint32_t ph = (uint32_t)(((uint64_t)k * freq * 65536ULL) / METRO_SAMPLE_RATE);
                int32_t env = k < 160u ? (int32_t)(k * 1024u / 160u)
                                       : (int32_t)((uint64_t)(total - k) * (total - k) * 1024ULL / ((uint64_t)total * total));
                int32_t s = (eval_sine(ph) * env) >> 10;
                int16_t out = (int16_t)((s * 18000) >> 15);
                pcm[2u * i] = out;
                pcm[2u * i + 1u] = out;
            }
            size_t written = 0;
            (void)i2s_channel_write(tx_chan, pcm, chunk * 2u * sizeof(int16_t), &written, pdMS_TO_TICKS(200));
        }
    }
}

static void audio_task(void *arg)
{
    (void)arg;
    static int16_t pcm[AUDIO_CHUNK_FRAMES * 2];
    metro_synth_t synth = {0};
    audio_cmd_t cmd = {0};
    bool active = false;
    for (;;) {
        if (!active) {
            if (xQueueReceive(cmd_queue, &cmd, portMAX_DELAY) != pdTRUE) continue;
            if (cmd.kind == AUDIO_CMD_CHIME) {
                memset(pcm, 0, sizeof(pcm));
                if (hardware_start(pcm, sizeof(pcm))) {
                    play_chime_notes(pcm, cmd.focus_done);
                    memset(pcm, 0, sizeof(pcm));
                    size_t written = 0;
                    (void)i2s_channel_write(tx_chan, pcm, sizeof(pcm), &written, pdMS_TO_TICKS(100));
                    hardware_stop();
                }
                continue;
            }
            if (!cmd.metro.running) continue;
            memset(pcm, 0, sizeof(pcm));
            if (!hardware_start(pcm, sizeof(pcm))) continue;
            metro_synth_reset(&synth, &cmd.metro);
            active = true;
        } else {
            while (xQueueReceive(cmd_queue, &cmd, 0) == pdTRUE) {
                if (cmd.kind == AUDIO_CMD_CHIME) {
                    play_chime_notes(pcm, cmd.focus_done);
                } else {
                    metro_synth_update(&synth, &cmd.metro);
                    if (!cmd.metro.running) {
                        hardware_stop();
                        active = false;
                        break;
                    }
                }
            }
            if (!active) continue;
            metro_synth_render(&synth, pcm, AUDIO_CHUNK_FRAMES);
            size_t written = 0;
            esp_err_t rc = i2s_channel_write(tx_chan, pcm, sizeof(pcm), &written, pdMS_TO_TICKS(200));
            if (rc != ESP_OK) {
                ESP_LOGW(TAG, "I2S write failed: %s", esp_err_to_name(rc));
                hardware_stop();
                active = false;
            }
        }
    }
}

esp_err_t audio_init(void)
{
    esp_err_t rc = board_i2c_init();
    if (rc != ESP_OK) return rc;
    const i2c_device_config_t dev = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = ES8311_ADDR,
        .scl_speed_hz = 100000,
    };
    rc = i2c_master_bus_add_device(board_i2c_bus(), &dev, &codec);
    if (rc != ESP_OK) return rc;

    i2s_chan_config_t chan_cfg = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
    rc = i2s_new_channel(&chan_cfg, &tx_chan, NULL);
    if (rc != ESP_OK) return rc;

    i2s_std_config_t std_cfg = {
        .clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(METRO_SAMPLE_RATE),
        .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO),
        .gpio_cfg = {
            .mclk = I2S_MCLK_PIN,
            .bclk = I2S_BCLK_PIN,
            .ws = I2S_WS_PIN,
            .dout = I2S_DOUT_PIN,
            .din = I2S_GPIO_UNUSED,
            .invert_flags = { .mclk_inv = false, .bclk_inv = false, .ws_inv = false },
        },
    };
    std_cfg.clk_cfg.mclk_multiple = I2S_MCLK_MULTIPLE_256;
    rc = i2s_channel_init_std_mode(tx_chan, &std_cfg);
    if (rc != ESP_OK) return rc;

    cmd_queue = xQueueCreate(6, sizeof(audio_cmd_t));
    if (!cmd_queue) return ESP_ERR_NO_MEM;
    if (xTaskCreate(audio_task, "audio", 4096, NULL, 5, NULL) != pdPASS) {
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}

void audio_metronome_set(const metro_config_t *cfg)
{
    if (cmd_queue && cfg) {
        audio_cmd_t cmd = {.kind = AUDIO_CMD_METRO, .metro = *cfg};
        (void)xQueueSend(cmd_queue, &cmd, 0);
    }
}

void audio_chime(bool focus_done)
{
    if (cmd_queue) {
        audio_cmd_t cmd = {.kind = AUDIO_CMD_CHIME, .focus_done = focus_done};
        (void)xQueueSend(cmd_queue, &cmd, 0);
    }
}
