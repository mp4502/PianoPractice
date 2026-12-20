#pragma once
#include "card_score.h"

// Diatonic coordinates are counted from MIDI 0 (C-1), not from C0.
static inline bool black_key(int midi)
{
    return (0x54a >> (midi % 12)) & 1; // C#, D#, F#, G#, A#
}

static inline int pitch_alter(const score_step_t *s, unsigned i)
{
    if (s->flats & (1u << i)) return -1;
    return (s->sharps & (1u << i)) || black_key(s->notes[i]);
}

static inline int written_step(const score_step_t *s, unsigned i)
{
    static const uint8_t degree[] = {0,0,1,1,2,3,3,4,4,5,5,6};
    int natural = s->notes[i] - pitch_alter(s, i);
    return 7 * (natural / 12) + degree[natural % 12];
}

static inline bool g_clef(unsigned clefs, bool upper)
{
    return upper ? !(clefs & UPPER_F) : (clefs & LOWER_G) != 0;
}

static inline int staff_middle(unsigned clefs, bool upper)
{
    return g_clef(clefs, upper) ? 41 : 29; // B4 or D3
}

static inline int key_alter(int fifths, int step)
{
    // Index in the circle of fifths (F C G D A E B), starting from one.
    static const int index[] = {2,4,6,1,3,5,7};
    int order = index[step % 7];
    return fifths >= order ? 1 : -fifths >= 8-order ? -1 : 0;
}

static inline int octave_shift(int low, int high)
{
    if (high >= 19 && low >= 9) return 2;
    if (high >= 10 && low >= 0) return 1;
    if (low <= -19 && high <= -9) return -2;
    if (low <= -10 && high <= 0) return -1;
    return 0;
}
