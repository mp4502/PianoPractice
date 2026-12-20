// Instantaneous sounding pitches: no stem or rhythm is inferred from MIDI.
#include "staff.h"
#include "panel.h"
#include "notation.h"
#include <stdio.h>
#include <stdlib.h>

typedef struct {
    const uint64_t *rows;
    int height;
} clef_t;
typedef struct {
    const uint64_t *rows;
    int width, height;
} octave_glyph_t;
#include "clefs.h"

void spelled_name(char out[6], uint8_t midi, int alter)
{
    static const char letters[] = "CCDDEFFGGAAB";
    if (alter < -1 || alter > 1 || (midi == 0 && alter == 1)) alter = black_key(midi);
    uint8_t natural = midi - alter;
    snprintf(out, 6, "%c%s%d", letters[natural%12], alter < 0 ? "b" : alter ? "#" : "", natural/12-1);
}

void pitch_name(char out[6], uint8_t midi)
{
    spelled_name(out, midi, black_key(midi));
}

// One step in pitch moves half a staff space. The extra space between
// staves separates the middle C ledger line from B3 on the bass staff.
static int step_y(int steps, int gap)
{
    int v = steps * gap;
    return (v + (v < 0 ? -1 : 1)) / 2;
}

static bool upper_staff(const score_step_t *group, unsigned i, bool split)
{
    return split ? group->notes[i] >= 60 : (group->upper & (1u << i)) != 0;
}

// Use the source mark on both sides. A wrong note cannot move the target.
// Live MIDI and older cards lack the engraved position; estimate it there.
static int row_octaves(const score_step_t *target, const score_step_t *played,
                       bool upper, bool split)
{
    if (!split && target->planned) return target->octaves[!upper];
    int low = 128, high = -128;
    const score_step_t *columns[] = {target, played};
    for (unsigned side = 0; side < 2 && columns[side]; ++side) {
        const score_step_t *group = columns[side];
        for (unsigned i = 0; i < group->count; ++i) {
            if (upper_staff(group, i, split) != upper) continue;
            int d = written_step(group, i) - staff_middle(split ? 0 : target->clefs, upper);
            if (d < low) low = d;
            if (d > high) high = d;
        }
        if (low <= high && !split) break;
    }
    return octave_shift(low, high);
}

static int clef_offset(bool treble, int g)
{
    return treble ? 3*g - (35*g+4)/8 : 0;
}

static int key_gap(int g)
{
    return g < 6 ? 5 : (4*g+2)/5;
}

static int key_width(int count, int g)
{
    return abs(count)*(key_gap(g)+2);
}

static int key_y(bool treble, int count, int i, int g)
{
    // Half-spaces down from the top line, in fifths order.
    static const int8_t sharp_pos[2][7] = {{0,3,-1,2,5,1,4}, {2,5,1,4,7,3,6}};
    static const int8_t flat_pos[2][7]  = {{4,1,5,2,6,3,7}, {6,3,7,4,8,5,2}};
    return step_y(count < 0 ? flat_pos[!treble][i] : sharp_pos[!treble][i],g);
}

static const octave_glyph_t *octave_glyph(int octaves)
{
    return &octave_glyphs[2 * (abs(octaves)-1) + (octaves < 0)];
}

static void reserve_octave(octave_mark_t *mark, int *top, int *bottom)
{
    if (!mark->octaves) return;
    int height = octave_glyph(mark->octaves)->height;
    if (mark->octaves > 0) {
        *top -= height + 3;
        mark->y = *top;
    } else {
        mark->y = *bottom + 3;
        *bottom += height + 3;
    }
}

// Give both columns the same pitch scale, staff origins and ledger space.
// A pitch appearing on both sides must have exactly the same vertical position.
typedef struct {
    int low, high, upper_bottom, lower_top;
    unsigned used;
    bool far;
} bounds_t;

static int layout_column(staff_layout_t *s, const score_step_t *group, int g,
                         bounds_t *b, bool comparison, bool split)
{
    int x_max = 0;
    s->gap = g;
    s->upper_y = step_y(-11, g);
    s->lower_y = step_y(3, g);
    for (unsigned i = 0; i < group->count; ++i) {
        staff_pitch_t *p = &s->pitch[i];
        p->upper = upper_staff(group, i, split);
        int step = written_step(group, i);
        int middle = staff_middle(s->clefs, p->upper);
        int alter = pitch_alter(group, i);
        bool explicit_sign = group->courtesy & (1u << i);
        p->accidental = !explicit_sign && key_alter(s->fifths[!p->upper], step) == alter ? ACC_NONE : alter;
        b->used |= p->upper ? STAFF_UPPER : STAFF_LOWER;
        if (abs(step - middle) >= 10) b->far = true;
        step -= 7 * (p->upper ? s->upper_mark.octaves : s->lower_mark.octaves);
        p->y = (p->upper ? s->upper_y : s->lower_y) + step_y(middle + 4 - step, g);
        int margin = (comparison || p->accidental != ACC_NONE) ? g + 1 : g/2 + 1;
        if (p->upper) {
            if (p->y - margin < b->low) b->low = p->y - margin;
            if (p->y + margin > b->upper_bottom) b->upper_bottom = p->y + margin;
        } else {
            if (p->y - margin < b->lower_top) b->lower_top = p->y - margin;
            if (p->y + margin > b->high) b->high = p->y + margin;
        }
        p->x = 0;
        // Adjacent accidentals and e.g. C + C# need their own space.
        for (unsigned j = 0; j < i; ++j) {
            const staff_pitch_t *q = &s->pitch[j];
            if (q->upper != p->upper) continue;
            int dy = abs(q->y - p->y);
            if (dy < g || (p->accidental != ACC_NONE && q->accidental != ACC_NONE && dy < 2*g)) {
                int x = q->x + (p->accidental != ACC_NONE ? 5*g/2 + 2 : 3*g/2 + 1);
                if (p->x < x) p->x = x;
            }
        }
        if (p->x > x_max) x_max = p->x;
    }
    return x_max;
}

static void position(staff_layout_t *s, unsigned count, int cy, int extra, int cx,
                     int width, int available)
{
    s->upper_y += cy;
    s->lower_y += cy + extra;
    s->upper_mark.y += cy;
    s->lower_mark.y += cy + extra;
    for (unsigned i = 0; i < count; ++i) {
        staff_pitch_t *p = &s->pitch[i];
        p->y += cy + (p->upper ? 0 : extra);
        if (width > available) p->x = p->x * available / width;
        p->x += cx - (width < available ? width : available)/2;
    }
}

static void arrange(const score_step_t *target, const score_step_t *played, bool plain,
                    staff_layout_t *left, staff_layout_t *right)
{
    const int top = plain ? 2 : 31, bottom = plain ? 197 : 162;
    // A score can put even the lowest and highest keys on opposite staves.
    // Only if that cannot fit at minimum size, retry both sides split at C4.
    const int max_gap = plain ? 15 : 10;
    // At 3 px spacing an octave sign can be taller than the seven
    // steps it replaces. For extreme MIDI input, the last fit is always
    // the unshifted, split layout. No octave is ever omitted silently.
    enum { WRITTEN, SPLIT, SPLIT_NO_MARKS } layout = WRITTEN;
    for (int g = max_gap; ; --g) {
        bool split = layout != WRITTEN;
        if (g == max_gap) {
            bool marks = layout != SPLIT_NO_MARKS;
            left->upper_mark = (octave_mark_t){.octaves=marks ? row_octaves(target, played, true, split) : 0};
            left->lower_mark = (octave_mark_t){.octaves=marks ? row_octaves(target, played, false, split) : 0};
        }
        left->clefs = split ? 0 : target->clefs;
        for (int row=0; row<2; ++row) left->fifths[row] = split ? 0 : target->fifths[row];
        if (right) *right = *left;
        int upper = step_y(-11, g), lower = step_y(3, g);
        bounds_t b = {.low=upper, .high=lower+4*g+1, .upper_bottom=upper+4*g, .lower_top=lower};
        for (int row=0; row<2; ++row) {
            bool treble = g_clef(left->clefs, !row);
            int origin = row ? lower : upper;
            int start = origin + clef_offset(treble, g);
            int end = start + symbols[g-3][!treble].height-1;
            int *lo = row ? &b.lower_top : &b.low, *hi = row ? &b.high : &b.upper_bottom;
            if (start < *lo) *lo = start;
            if (end > *hi) *hi = end;
            int count = left->fifths[row];
            for (int i = 0; i < abs(count); ++i) {
                int y = origin + key_y(treble,count,i,g);
                if (y - key_gap(g) < *lo) *lo = y - key_gap(g);
                if (y + key_gap(g) > *hi) *hi = y + key_gap(g);
            }
        }
        int a = layout_column(left, target, g, &b, played != NULL, split);
        int d = played ? layout_column(right, played, g, &b, true, split) : 0;
        reserve_octave(&left->upper_mark, &b.low, &b.upper_bottom);
        reserve_octave(&left->lower_mark, &b.lower_top, &b.high);
        // Very high or low solo notes need ledger space more than an
        // empty staff. Use both columns to decide, and never hide a note.
        bool wide = b.far || left->upper_mark.octaves || left->lower_mark.octaves;
        // Live monitor notes have neither a bar nor a beat. Pickups have a
        // beat even though their measure number is zero.
        unsigned visible = (target->measure || target->beat > 0) && wide ? b.used : STAFF_BOTH;
        int extra = 0;
        if (visible == STAFF_UPPER) {
            b.high = b.upper_bottom;
        } else if (visible == STAFF_LOWER) {
            b.low = b.lower_top;
        } else {
            // Keep the two staves apart for crossing hands.
            extra = b.upper_bottom + g/2 - b.lower_top;
            if (extra < 0) extra = 0;
            b.high += extra;
        }
        int signature = visible & STAFF_UPPER ? key_width(left->fifths[0], g) : 0;
        if ((visible & STAFF_LOWER) && key_width(left->fifths[1], g) > signature)
            signature = key_width(left->fifths[1], g);
        int xmin = 15 + 3*g + signature;
        int limit_a = (played ? COMPARE_DIVIDER : 193) - xmin - 3*g - 8;
        int limit_d = 193 - COMPARE_DIVIDER - 3*g - 9;
        bool too_tall = b.high - b.low > bottom - top;
        if (g > 3 && (too_tall || a > limit_a || (played && d > limit_d))) continue;
        if (too_tall && layout != SPLIT_NO_MARKS) {
            ++layout;
            g = max_gap + 1;
            continue;
        }
        left->visible = visible;
        if (right) {
            right->visible = visible;
            right->upper_mark = left->upper_mark;
            right->lower_mark = left->lower_mark;
        }
        int cy = visible == STAFF_BOTH ? 100 : (top + bottom - b.low - b.high)/2;
        if (cy + b.high > bottom) cy = bottom - b.high;
        if (cy + b.low < top) cy = top - b.low;
        if (played) {
            int cx = (xmin + COMPARE_DIVIDER + g)/2;
            position(left, target->count, cy, extra, cx, a, limit_a);
            position(right, played->count, cy, extra, (COMPARE_DIVIDER + 193 + g)/2, d, limit_d);
        } else {
            int cx = (xmin + 193 + g)/2;
            if (118 - a/2 >= xmin + 2*g + 3 && 118 + a/2 <= 193-g-3) cx = 118;
            position(left, target->count, cy, extra, cx, a, limit_a);
        }
        break;
    }
}

staff_layout_t staff_target_layout(const score_step_t *group, bool plain)
{
    staff_layout_t layout = {0};
    arrange(group, NULL, plain, &layout, NULL);
    return layout;
}

// Use the nearest outstanding written part for local mistakes, so B3 next to
// an expected C4 stays on the same staff. Do not infer which hand was used.
static bool wrong_upper(const guide_view_t *v, uint8_t note)
{
    int distance = 13;
    bool upper = note >= 60;
    for (unsigned i = 0; i < v->target.count; ++i) {
        if (v->matched & (1u << i)) continue;
        int d = abs(note - v->target.notes[i]);
        if (d < distance) {
            upper = (v->target.upper & (1u << i)) != 0;
            distance = d;
        }
    }
    return upper;
}

staff_comparison_t staff_compare_layout(const guide_view_t *v, bool plain)
{
    staff_comparison_t pair = {0};
    score_step_t actual = {0};
    // Keep all the wrong keys, then include as many already accepted keys as
    // fit in the ten-note column. Sort both together for accidental placement.
    for (unsigned i = 0; i < v->wrong_count; ++i) actual.notes[actual.count++] = v->wrong[i];
    for (unsigned i = 0; i < v->target.count && actual.count < STEP_NOTES; ++i) {
        if (v->matched & (1u << i)) actual.notes[actual.count++] = v->target.notes[i];
    }
    for (unsigned i = 1; i < actual.count; ++i) {
        unsigned j = i;
        uint8_t note = actual.notes[i];
        while (j && actual.notes[j-1] > note) {
            actual.notes[j] = actual.notes[j-1];
            --j;
        }
        actual.notes[j] = note;
    }
    for (unsigned i = 0; i < actual.count; ++i) {
        uint8_t note = actual.notes[i];
        bool upper = wrong_upper(v, note);
        for (unsigned j = 0; j < v->target.count; ++j) {
            if (v->target.notes[j] != note) continue;
            pair.matched |= 1u << i;
            if (v->target.flats & (1u << j)) actual.flats |= 1u << i;
            if (v->target.sharps & (1u << j)) actual.sharps |= 1u << i;
            if (v->target.courtesy & (1u << j)) actual.courtesy |= 1u << i;
            upper = (v->target.upper & (1u << j)) != 0;
            break;
        }
        if (upper) actual.upper |= 1u << i;
        if (!(pair.matched & (1u << i)) && v->target.fifths[!upper] < 0 && black_key(note))
            actual.flats |= 1u << i;
    }
    pair.played = actual;
    arrange(&v->target, &actual, plain, &pair.expected, &pair.actual);
    return pair;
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

static void accidental(uint8_t *buf, int x, int y, int g, int type)
{
    if (type == ACC_SHARP) {
        sharp(buf, x, y, g);
        return;
    }
    int r = (g + 2)/4;
    if (r < 2) r = 2;
    for (int j = -g; j <= g/2; ++j) pixel(buf, x-r, y+j, true);
    if (type == ACC_FLAT) {
        for (int i = -r; i <= r; ++i) {
            pixel(buf, x+i, y-r + (abs(i)==r), true);
            pixel(buf, x+i, y-i + 1, true);
        }
        for (int j = -r+1; j <= 0; ++j) pixel(buf, x+r, y+j, true);
    } else {
        for (int j = -g/2; j <= g; ++j) pixel(buf, x+r, y+j, true);
        for (int i = -r; i <= r; ++i) {
            int dy = i < 0 ? 1 : 0;
            for (int side = -1; side <= 1; side += 2) {
                pixel(buf, x+i, y+side*r+dy, true);
                if (g >= 7) pixel(buf, x+i, y+side*r+dy-1, true);
            }
        }
    }
}

static void draw_signature(uint8_t *buf, const staff_layout_t *s, bool upper)
{
    int g = s->gap, top = upper ? s->upper_y : s->lower_y;
    bool treble = g_clef(s->clefs, upper);
    draw_clef(buf, &symbols[g-3][!treble], top + clef_offset(treble,g));
    int count = s->fifths[!upper], size = key_gap(g);
    int x = 13 + 3*g + size/2;
    for (int i = 0; i < abs(count); ++i) {
        accidental(buf,x,top+key_y(treble,count,i,g),size,count < 0 ? ACC_FLAT : ACC_SHARP);
        x += size+2;
    }
}

static void draw_octave(uint8_t *pixels, octave_mark_t mark, int gap, bool compare)
{
    if (!mark.octaves) return;
    const octave_glyph_t *sym = octave_glyph(mark.octaves);
    int x = compare ? 15 + gap*2 : 65;
    int end = compare ? 184 : 165;
    for (int j = 0; j < sym->height; ++j) {
        uint64_t bits = sym->rows[j];
        for (int i = x; bits; ++i, bits >>= 1) {
            if (bits & 1) pixel(pixels, i, mark.y+j, true);
        }
    }
    // Short end hook points back towards the notes. One continuous span
    // over a comparison also covers the actual pitches on the right.
    int dy = mark.octaves > 0 ? 1 : -1;
    int y = mark.y + (dy > 0 ? 2 : sym->height-3);
    for (int i = end; i >= x + sym->width + 4; i -= 9) rule(pixels, i-4, i, y);
    for (int j = 0; j < 8; ++j) pixel(pixels, end, y+dy*j, true);
}

static void staves(uint8_t *pixels, const staff_layout_t *s, bool compare)
{
    int g = s->gap;
    for (int row = 0; row < 5; ++row) {
        if (s->visible & STAFF_UPPER) rule(pixels, 6, 193, s->upper_y + row*g);
        if (s->visible & STAFF_LOWER) rule(pixels, 6, 193, s->lower_y + row*g);
    }
    int top = s->visible & STAFF_UPPER ? s->upper_y : s->lower_y;
    int bottom = s->visible & STAFF_LOWER ? s->lower_y : s->upper_y;
    for (int y = top; y <= bottom + 4*g; ++y) {
        pixel(pixels, 6, y, true);
        pixel(pixels, 193, y, true);
    }
    if (s->visible & STAFF_UPPER) draw_signature(pixels, s, true);
    if (s->visible & STAFF_LOWER) draw_signature(pixels, s, false);
    draw_octave(pixels, s->upper_mark, g, compare);
    draw_octave(pixels, s->lower_mark, g, compare);
}

static void ring(uint8_t *pixels, int x, int y, int gap)
{
    int radius = gap + 1, inner = radius - (gap >= 6 ? 2 : 1);
    for (int v = -radius; v <= radius; ++v) {
        for (int u = -radius; u <= radius; ++u) {
            int d = u*u + v*v;
            if (d <= radius*radius && d > inner*inner) pixel(pixels, x+u, y+v, true);
        }
    }
}

static void column(uint8_t *pixels, const staff_layout_t *s, unsigned count,
                   uint16_t matched, bool mark_errors)
{
    int g = s->gap;
    for (unsigned i = 0; i < count; ++i) {
        const staff_pitch_t *p = &s->pitch[i];
        int top = p->upper ? s->upper_y : s->lower_y;
        for (int y = top - g; y >= p->y; y -= g) rule(pixels, p->x-g, p->x+g, y);
        for (int y = top + 5*g; y <= p->y; y += g) rule(pixels, p->x-g, p->x+g, y);
    }
    for (unsigned i = 0; i < count; ++i) {
        const staff_pitch_t *p = &s->pitch[i];
        bool hollow = (matched & (1u << i)) != 0;
        bool isolated = mark_errors && !hollow;
        // A ring must not run through a neighbouring head in a dense chord.
        for (unsigned j = 0; isolated && j < count; ++j) {
            int dx = s->pitch[j].x - p->x, dy = s->pitch[j].y - p->y;
            if (i != j && dx*dx + dy*dy < 4*(g+1)*(g+1)) isolated = false;
        }
        if (isolated) ring(pixels, p->x, p->y, g);
        head(pixels, p->x, p->y, g, hollow);
        if (p->accidental != ACC_NONE)
            accidental(pixels, p->x - (3*g/2 + (isolated ? 4 : 1)), p->y, g, p->accidental);
    }
}

void staff_target(uint8_t *pixels, const score_step_t *group, uint16_t matched, bool plain)
{
    staff_layout_t s = staff_target_layout(group, plain);
    staves(pixels, &s, false);
    column(pixels, &s, group->count, matched, false);
}

score_step_t staff_compare(uint8_t *pixels, const guide_view_t *v, bool plain)
{
    staff_comparison_t pair = staff_compare_layout(v, plain);
    const staff_layout_t *s = &pair.expected;
    staves(pixels, s, true);
    int top = s->visible == STAFF_BOTH ? s->upper_y : (plain ? 4 : 34);
    int bottom = s->visible == STAFF_BOTH ? s->lower_y + 4*s->gap : (plain ? 195 : 160);
    if (s->visible == STAFF_UPPER && s->upper_mark.octaves > 0)
        top = s->upper_mark.y + octave_glyph(s->upper_mark.octaves)->height + 1;
    if (s->visible == STAFF_LOWER && s->lower_mark.octaves < 0) bottom = s->lower_mark.y-1;
    for (int y = top; y <= bottom; ++y) {
        if ((y-top) % 7 < 4) pixel(pixels, COMPARE_DIVIDER, y, true);
    }
    column(pixels, s, v->target.count, v->matched, false);
    column(pixels, &pair.actual, pair.played.count, pair.matched, true);
    return pair.played;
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
