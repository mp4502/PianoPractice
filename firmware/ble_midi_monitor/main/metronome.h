#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum {
    METRO_MIN_BPM = 20,
    METRO_MAX_BPM = 300,
    METRO_DEFAULT_BPM = 80,
    METRO_SAMPLE_RATE = 16000,
    METRO_CLICK_FRAMES = 320, // 20 ms percussive click at 16 kHz
};

typedef struct {
    uint16_t bpm;      // quarter notes per minute, matching card_score_t.bpm
    uint8_t beats;     // beats per bar (1..16; 1 disables downbeat accent)
    uint8_t unit;      // time-signature denominator (2, 4, 8, 16)
    bool running;
    bool accent;       // accentuate beat 1 when beats > 1
} metro_config_t;

typedef struct {
    metro_config_t cfg;
    uint64_t phase;
    uint32_t beat;
    uint16_t click_pos;
    bool click_accent;
    bool click_active;
    bool started;
} metro_synth_t;

void metro_init(metro_config_t *m, uint16_t bpm, uint8_t beats, uint8_t unit);
void metro_adjust_bpm(metro_config_t *m, int delta);
void metro_cycle_meter(metro_config_t *m);
uint32_t metro_beat_ms(const metro_config_t *m);

void metro_synth_reset(metro_synth_t *s, const metro_config_t *cfg);
void metro_synth_update(metro_synth_t *s, const metro_config_t *cfg);
// Render `frames` stereo 16-bit PCM frames (2 * frames int16_t samples).
// Returns the number of beat attacks triggered within this block.
unsigned metro_synth_render(metro_synth_t *s, int16_t *stereo_out, size_t frames);
