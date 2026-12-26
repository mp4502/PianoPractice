#include "metronome.h"
#include <string.h>

// Quarter-wave sine table (0..pi/2 in 16 steps, scaled to 32767) so the click
// synthesizer needs no libm dependency on host tests or WASI builds.
static const int16_t quarter_sine[17] = {
    0, 3212, 6393, 9512, 12539, 15446, 18204, 20787,
    23170, 25329, 27245, 28898, 30273, 31356, 32137, 32609, 32767
};

static int32_t sample_sine(uint32_t phase16)
{
    // Top 6 bits select one of 64 segments; next 10 bits interpolate linearly.
    uint32_t idx = (phase16 >> 10) & 63u;
    uint32_t frac = phase16 & 1023u;
    uint32_t i0 = idx, i1 = (idx + 1u) & 63u;
    int32_t v[2];
    uint32_t pts[2] = {i0, i1};
    for (int k = 0; k < 2; ++k) {
        uint32_t q = pts[k] >> 4;
        uint32_t p = pts[k] & 15u;
        if (q == 0) v[k] = quarter_sine[p];
        else if (q == 1) v[k] = quarter_sine[16u - p];
        else if (q == 2) v[k] = -quarter_sine[p];
        else v[k] = -quarter_sine[16u - p];
    }
    return v[0] + (((v[1] - v[0]) * (int32_t)frac) >> 10);
}

static uint16_t clamp_bpm(int bpm)
{
    if (bpm < METRO_MIN_BPM) return METRO_MIN_BPM;
    if (bpm > METRO_MAX_BPM) return METRO_MAX_BPM;
    return (uint16_t)bpm;
}

static bool valid_unit(uint8_t unit)
{
    return unit == 2 || unit == 4 || unit == 8 || unit == 16;
}

static void sanitize(metro_config_t *m)
{
    m->bpm = clamp_bpm(m->bpm);
    if (m->beats < 1 || m->beats > 16) m->beats = 4;
    if (!valid_unit(m->unit)) m->unit = 4;
    if (m->beats == 1) m->accent = false;
}

void metro_init(metro_config_t *m, uint16_t bpm, uint8_t beats, uint8_t unit)
{
    *m = (metro_config_t){
        .bpm = bpm ? bpm : METRO_DEFAULT_BPM,
        .beats = beats ? beats : 4,
        .unit = valid_unit(unit) ? unit : 4,
        .running = false,
        .accent = beats != 1,
    };
    sanitize(m);
}

void metro_adjust_bpm(metro_config_t *m, int delta)
{
    m->bpm = clamp_bpm((int)m->bpm + delta);
}

void metro_cycle_meter(metro_config_t *m)
{
    static const uint8_t presets[][2] = {{4, 4}, {3, 4}, {2, 4}, {6, 8}, {1, 4}};
    const size_t count = sizeof(presets) / sizeof(presets[0]);
    size_t next = 0;
    for (size_t i = 0; i < count; ++i) {
        if (m->beats == presets[i][0] && m->unit == presets[i][1]) {
            next = (i + 1) % count;
            break;
        }
    }
    m->beats = presets[next][0];
    m->unit = presets[next][1];
    m->accent = m->beats > 1;
}

uint32_t metro_beat_ms(const metro_config_t *m)
{
    metro_config_t c = *m;
    sanitize(&c);
    uint64_t denom = (uint64_t)c.bpm * c.unit;
    return (uint32_t)((240000ULL + denom / 2) / denom);
}

static void trigger_click(metro_synth_t *s)
{
    s->click_active = true;
    s->click_pos = 0;
    s->click_accent = s->cfg.accent && s->beat == 0;
}

void metro_synth_reset(metro_synth_t *s, const metro_config_t *cfg)
{
    *s = (metro_synth_t){.cfg = *cfg};
    sanitize(&s->cfg);
}

void metro_synth_update(metro_synth_t *s, const metro_config_t *cfg)
{
    metro_config_t next = *cfg;
    sanitize(&next);
    if (!next.running) {
        s->cfg = next;
        s->started = false;
        s->phase = 0;
        s->beat = 0;
        s->click_active = false;
        return;
    }
    if (!s->cfg.running) {
        metro_synth_reset(s, &next);
        return;
    }
    if (s->cfg.beats != next.beats) {
        s->beat %= next.beats;
    }
    s->cfg = next;
}

static int16_t click_sample(uint16_t pos, bool accent)
{
    if (pos >= METRO_CLICK_FRAMES) return 0;
    // 1320 Hz + 2nd harmonic for accented beat 1; 880 Hz for regular beats.
    const uint32_t freq = accent ? 1320u : 880u;
    const uint32_t phase1 = (uint32_t)(((uint64_t)pos * freq * 65536ULL) / METRO_SAMPLE_RATE);
    const uint32_t phase2 = phase1 << 1;
    int32_t wave = (sample_sine(phase1) * 4 + sample_sine(phase2)) / 5;
    int32_t env;
    if (pos < 16u) {
        env = ((int32_t)(pos + 1u) * 1024) / 16;
    } else {
        int32_t rem = (int32_t)(METRO_CLICK_FRAMES - pos);
        int32_t span = (int32_t)(METRO_CLICK_FRAMES - 16u);
        env = (rem * rem * 1024) / (span * span);
    }
    int32_t gain = accent ? 24576 : 16384; // <= 0.75 FS, crisp without clipping
    int32_t out = (wave * env) >> 10;
    out = (out * gain) >> 15;
    if (out > 32767) out = 32767;
    if (out < -32768) out = -32768;
    return (int16_t)out;
}

unsigned metro_synth_render(metro_synth_t *s, int16_t *stereo_out, size_t frames)
{
    if (!s->cfg.running) {
        memset(stereo_out, 0, frames * 2u * sizeof(int16_t));
        return 0;
    }
    const uint64_t denom = (uint64_t)METRO_SAMPLE_RATE * 60ULL * 4ULL;
    const uint64_t step = (uint64_t)s->cfg.bpm * (uint64_t)s->cfg.unit;
    unsigned attacks = 0;
    for (size_t i = 0; i < frames; ++i) {
        if (!s->started) {
            s->started = true;
            s->phase = 0;
            s->beat = 0;
            trigger_click(s);
            ++attacks;
        } else {
            s->phase += step;
            if (s->phase >= denom) {
                s->phase -= denom;
                s->beat = (s->beat + 1u) % s->cfg.beats;
                trigger_click(s);
                ++attacks;
            }
        }
        int16_t sample = 0;
        if (s->click_active) {
            sample = click_sample(s->click_pos++, s->click_accent);
            if (s->click_pos >= METRO_CLICK_FRAMES) s->click_active = false;
        }
        stereo_out[2u * i] = sample;
        stereo_out[2u * i + 1u] = sample;
    }
    return attacks;
}
