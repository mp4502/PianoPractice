// Instantaneous sounding pitches: no stem or rhythm is inferred from MIDI.
#include "staff.h"
#include "panel.h"
#include <stdio.h>
#include <stdlib.h>

typedef struct {
    const uint64_t *rows;
    int height;
} clef_t;
#include "clefs.h"

static const uint8_t degree[] = {0,0,1,1,2,3,3,4,4,5,5,6};
static const char *const names[] = {"C","C#","D","D#","E","F","F#","G","G#","A","A#","B"};

void pitch_name(char out[6], uint8_t midi)
{
    snprintf(out, 6, "%s%d", names[midi % 12], midi / 12 - 1);
}

// One step in pitch moves half a staff space. The extra space between
// staves separates the middle C ledger line from B3 on the bass staff.
static int step_y(int steps, int gap)
{
    int v = steps * gap;
    return (v + (v < 0 ? -1 : 1)) / 2;
}

staff_layout_t staff_target_layout(const score_step_t *group, bool plain)
{
    staff_layout_t s = {0};
    const int top = plain ? 2 : 31, bottom = plain ? 197 : 162;
    // Use the extra space in notation-only mode. Translate, then tighten if
    // ledger lines would otherwise run into the controls or pitch labels.
    for (int g = plain ? 15 : 10; g >= 3; --g) {
        s.gap = g;
        s.treble_y = step_y(-11, g);
        s.bass_y = step_y(3, g);
        int low = s.treble_y - (g * 3 + 1) / 2, high = s.bass_y + 4 * g + 1;
        int upper_bottom = s.treble_y + 4*g, lower_top = s.bass_y;
        int x_max = 0;
        for (unsigned i = 0; i < group->count; ++i) {
            int m = group->notes[i];
            staff_pitch_t *p = &s.pitch[i];
            p->treble = (group->upper & (1u << i)) != 0;
            p->sharp = names[m % 12][1] == '#';
            int step = 7 * (m / 12) + degree[m % 12];
            p->y = p->treble ? s.treble_y + step_y(45 - step, g)
                             : s.bass_y + step_y(33 - step, g);
            int margin = p->sharp ? g + 1 : g / 2 + 1;
            if (p->treble) {
                if (p->y - margin < low) low = p->y - margin;
                if (p->y + margin > upper_bottom) upper_bottom = p->y + margin;
            } else {
                if (p->y - margin < lower_top) lower_top = p->y - margin;
                if (p->y + margin > high) high = p->y + margin;
            }
            p->x = 0;
            // Seconds, adjacent accidentals and e.g. C + C# need their
            // own space. Thirds and wider intervals normally stack.
            for (unsigned j = 0; j < i; ++j) {
                const staff_pitch_t *q = &s.pitch[j];
                if (q->treble != p->treble) continue;
                int dy = abs(q->y - p->y);
                if (dy < g || (p->sharp && q->sharp && dy < 2*g)) {
                    int x = q->x + (p->sharp ? 5*g/2 + 2 : 3*g/2 + 1);
                    if (p->x < x) p->x = x;
                }
            }
            if (p->x > x_max) x_max = p->x;
        }
        // With crossing hands the bass may be above C4 and the treble below.
        // Separate their ledger lines instead of swapping the written staves.
        int extra = upper_bottom + g/2 - lower_top;
        if (extra > 0) {
            s.bass_y += extra;
            high += extra;
            for (unsigned i = 0; i < group->count; ++i) {
                if (!s.pitch[i].treble) s.pitch[i].y += extra;
            }
        }
        if ((high - low > bottom - top || x_max + 3*g > 144) && g > 3) continue;
        int cy = 100;
        if (cy + high > bottom) cy = bottom - high;
        if (cy + low < top) cy = top - low;
        s.treble_y += cy;
        s.bass_y += cy;
        for (unsigned i = 0; i < group->count; ++i) {
            s.pitch[i].y += cy;
            s.pitch[i].x += 118 - x_max / 2;
        }
        break;
    }
    return s;
}

static void pixel(uint8_t *buf, int x, int y, bool black)
{
    if ((unsigned)x >= PANEL_WIDTH || (unsigned)y >= PANEL_HEIGHT) return;
    uint8_t *dst = buf + (y * PANEL_WIDTH + x) / 8;
    uint8_t mask = 0x80 >> (x & 7);
    if (black) *dst &= ~mask;
    else *dst |= mask;
}

static void rule(uint8_t *buf, int x, int end, int y)
{
    for (; x <= end; ++x) pixel(buf, x, y, true);
}

static void draw_clef(uint8_t *buf, const clef_t *clef, int top)
{
    for (int y = 0; y < clef->height; ++y) {
        uint64_t bits = clef->rows[y];
        for (int x = 11; bits; ++x, bits >>= 1) {
            if (bits & 1) pixel(buf, x, top + y, true);
        }
    }
}

static void head(uint8_t *buf, int x, int y, int gap, bool hollow)
{
    // An inclined ellipse with a 1.35:0.9 width-to-height ratio.
    for (int j = -gap/2; j <= gap/2; ++j) {
        for (int i = -gap; i <= gap; ++i) {
            int a = 3*i - j, b = i + 3*j;
            int d = 4*a*a + 9*b*b;
            if (d <= 18*gap*gap) pixel(buf, x+i, y+j, !hollow || d > 5*gap*gap);
        }
    }
}

static void sharp(uint8_t *buf, int x, int y, int gap)
{
    int r = (gap + 1) / 2;
    if (r < 3) r = 3;
    for (int i = -r; i <= r; ++i) {
        int shift = i < -1 ? 1 : i > 1 ? -1 : 0;
        for (int side = -1; side <= 1; side += 2) {
            int cy = y + shift + side * ((r + 1) / 2);
            pixel(buf, x+i, cy, true);
            pixel(buf, x+i, cy+1, true);
        }
    }
    for (int j = -gap + 1; j < gap; ++j) {
        pixel(buf, x-r/2, y+j+1, true);
        pixel(buf, x+r/2, y+j-1, true);
    }
}

void staff_target(uint8_t *pixels, const score_step_t *group, uint16_t matched, bool plain)
{
    staff_layout_t s = staff_target_layout(group, plain);
    int g = s.gap;
    for (int row = 0; row < 5; ++row) {
        rule(pixels, 6, 193, s.treble_y + row*g);
        rule(pixels, 6, 193, s.bass_y + row*g);
    }
    for (int y = s.treble_y; y <= s.bass_y + 4*g; ++y) {
        pixel(pixels, 6, y, true);
        pixel(pixels, 193, y, true);
    }
    draw_clef(pixels, &symbols[g-3][0], s.treble_y + 3*g - (35*g+4)/8);
    draw_clef(pixels, &symbols[g-3][1], s.bass_y);
    for (unsigned i = 0; i < group->count; ++i) {
        const staff_pitch_t *p = &s.pitch[i];
        int top = p->treble ? s.treble_y : s.bass_y;
        for (int y = top - g; y >= p->y; y -= g) {
            rule(pixels, p->x-g, p->x+g, y);
        }
        for (int y = top + 5*g; y <= p->y; y += g) {
            rule(pixels, p->x-g, p->x+g, y);
        }
        head(pixels, p->x, p->y, g, (matched & (1u << i)) != 0);
        if (p->sharp) sharp(pixels, p->x - (3*g/2 + 1), p->y, g);
    }
}

// Live MIDI carries pitch but no staff assignment. Infer a split at C4 only here.
static score_step_t infer_staff(const live_snapshot_t *live)
{
    score_step_t group = {.count = live->count};
    for (unsigned i = 0; i < live->count; ++i) {
        group.notes[i] = live->notes[i];
        if (group.notes[i] >= 60) group.upper |= 1u << i;
    }
    return group;
}

staff_layout_t staff_layout(const live_snapshot_t *group, bool plain)
{
    score_step_t step = infer_staff(group);
    return staff_target_layout(&step, plain);
}

void staff_draw(uint8_t *pixels, const live_snapshot_t *group, bool plain)
{
    score_step_t step = infer_staff(group);
    staff_target(pixels, &step, 0, plain);
}
