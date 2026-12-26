#include "metronome.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

static int max_abs(const int16_t *buf, size_t samples)
{
    int peak = 0;
    for (size_t i = 0; i < samples; ++i) {
        int v = buf[i] < 0 ? -buf[i] : buf[i];
        if (v > peak) peak = v;
    }
    return peak;
}

int main(void)
{
    metro_config_t m;
    metro_init(&m, 0, 0, 0);
    assert(m.bpm == METRO_DEFAULT_BPM && m.beats == 4 && m.unit == 4 && m.accent && !m.running);
    assert(metro_beat_ms(&m) == 750);

    // BPM clamping.
    metro_adjust_bpm(&m, -500);
    assert(m.bpm == METRO_MIN_BPM);
    metro_adjust_bpm(&m, 500);
    assert(m.bpm == METRO_MAX_BPM);

    // Meter cycle: 4/4 -> 3/4 -> 2/4 -> 6/8 -> 1/4(no accent) -> 4/4.
    metro_init(&m, 120, 4, 4);
    assert(metro_beat_ms(&m) == 500);
    metro_cycle_meter(&m);
    assert(m.beats == 3 && m.unit == 4 && m.accent);
    metro_cycle_meter(&m);
    assert(m.beats == 2 && m.unit == 4 && m.accent);
    metro_cycle_meter(&m);
    assert(m.beats == 6 && m.unit == 8 && m.accent);
    assert(metro_beat_ms(&m) == 250);
    metro_cycle_meter(&m);
    assert(m.beats == 1 && m.unit == 4 && !m.accent);
    metro_cycle_meter(&m);
    assert(m.beats == 4 && m.unit == 4 && m.accent);

    // Stopped synth emits pure silence and zero attacks.
    metro_synth_t s;
    int16_t buf[512];
    metro_synth_reset(&s, &m);
    assert(metro_synth_render(&s, buf, 256) == 0);
    assert(max_abs(buf, 512) == 0);

    // Running at 120 BPM 4/4: 8000 frames per beat.
    // Over 40000 frames (2.5 s), attacks occur at frames 0, 8000, 16000, 24000, 32000 (5 attacks).
    m.running = true;
    metro_synth_reset(&s, &m);
    unsigned attacks = 0;
    int first_peak = 0, second_peak = 0, quiet_peak = 0;
    for (unsigned frame = 0; frame < 40000; frame += 256) {
        size_t chunk = frame + 256 <= 40000 ? 256 : 40000 - frame;
        attacks += metro_synth_render(&s, buf, chunk);
        int p = max_abs(buf, chunk * 2);
        if (frame == 0) first_peak = p;
        if (frame == 4096) quiet_peak = p;
        if (frame >= 7936 && frame <= 8192 && p > second_peak) second_peak = p;
    }
    assert(attacks == 5);
    assert(first_peak > 15000 && first_peak < 32000);
    assert(second_peak > 8000 && second_peak < first_peak); // accent louder than weak beat
    assert(quiet_peak == 0);

    // Non-integer sample period (97 BPM 4/4) must stay drift-free over 60 seconds (97 beats + initial beat).
    metro_init(&m, 97, 4, 4);
    m.running = true;
    metro_synth_reset(&s, &m);
    attacks = 0;
    for (unsigned sec = 0; sec < 60; ++sec) {
        for (unsigned k = 0; k < METRO_SAMPLE_RATE / 256; ++k) {
            attacks += metro_synth_render(&s, buf, 256);
        }
        size_t rem = METRO_SAMPLE_RATE % 256;
        if (rem) attacks += metro_synth_render(&s, buf, rem);
    }
    // Half-open 60.000 s window [0, 960000) holds exactly 97 beats; beat #98 lands at frame 960000.
    assert(attacks == 97);
    assert(metro_synth_render(&s, buf, 1) == 1);

    // Live update of BPM and stopping resets cleanly.
    m.bpm = 150;
    m.beats = 3;
    metro_synth_update(&s, &m);
    assert(s.cfg.bpm == 150 && s.cfg.beats == 3 && s.beat < 3);
    m.running = false;
    metro_synth_update(&s, &m);
    assert(metro_synth_render(&s, buf, 256) == 0);
    assert(max_abs(buf, 512) == 0);

    puts("Metronome tests passed");
}
