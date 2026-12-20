#include "flow.h"
#include "notation.h"

#include <stdlib.h>
#include <string.h>
#ifdef ESP_PLATFORM
#include "esp_heap_caps.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#endif

// Store a set, not a snapshot of sounding keys. Pedal and release events
// don't enter the recording. A keyboard outside the 88-key range is allowed.
typedef struct {
    uint32_t bits[4], ms;
    uint8_t count;
} onset_t;

struct flow {
    flow_summary_t summary;
    uint32_t capacity, maximum, last_ms;
    uint8_t window_ms;
    onset_t *played;
    flow_issue_t *issues;
    score_step_t steps[];
};

static void *resize(void *ptr, size_t bytes)
{
#ifdef ESP_PLATFORM
    if (heap_caps_get_total_size(MALLOC_CAP_SPIRAM)) {
        return heap_caps_realloc(ptr, bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    }
    if (bytes > 32768) return NULL;
#endif
    return realloc(ptr, bytes);
}

void flow_free(flow_t *f)
{
    if (!f) return;
    free(f->played);
    free(f->issues);
    free(f);
}

// Same rule as compare.js. A 32nd at 120 BPM is only 62.5 ms long.
// Beat positions are already in the original meter, including tuplets.
static uint8_t chord_window(const lesson_t *lesson)
{
    uint8_t window = CHORD_WINDOW_MS;
    const uint16_t bpm = lesson->score.bpm;
    if (!bpm) return window;
    const score_step_t *prev = NULL;
    unsigned graces = 0;
    for (unsigned i = 0; i < lesson->score.groups; ++i) {
        const score_step_t *s = &lesson->steps[i];
        if (s->grace) {
            ++graces;
            continue;
        }
        float gap = 0;
        if (prev && prev->unit && s->unit) {
            if (prev->measure == s->measure) {
                gap = (s->beat - prev->beat) * 4 / s->unit;
            } else if (prev->measure + 1 == s->measure || (!prev->measure && s->measure == 2)) {
                gap = (prev->beats + 1 - prev->beat) * 4 / prev->unit + (s->beat - 1) * 4 / s->unit;
            }
        }
        if (graces) {
            // Place unmeasured grace attacks just before their anchor, as
            // in score.js. They still need individual Note On messages.
            gap /= graces + 1;
            if (gap <= 0 || gap > 0.125f) gap = 0.125f;
        }
        const float ms = gap * 40000 / bpm;
        if (ms > 0 && ms < window) window = (uint8_t)(ms + 0.5f);
        graces = 0;
        prev = s;
    }
    return window;
}

flow_status_t flow_begin(const lesson_t *lesson, flow_t **out)
{
    *out = NULL;
    unsigned m = lesson->score.groups;
    if (!m) return FLOW_EMPTY;
    // Reject scores too large for even a note-perfect take before playing.
    if (m > FLOW_MAX_GROUPS || (m+1)*(m+1) > FLOW_MAX_CELLS) return FLOW_TOO_LONG;
    flow_t *f = resize(NULL, sizeof(*f) + m * sizeof(score_step_t));
    if (!f) return FLOW_MEMORY;
    *f = (flow_t){.summary.expected = m, .maximum = FLOW_MAX_CELLS / (m+1) - 1,
                  .window_ms = chord_window(lesson)};
    if (f->maximum > FLOW_MAX_GROUPS) f->maximum = FLOW_MAX_GROUPS;
    memcpy(f->steps, lesson->steps, m * sizeof(score_step_t));
    *out = f;
    return FLOW_OK;
}

static bool contains(const onset_t *g, uint8_t note)
{
    return (g->bits[note/32] & (UINT32_C(1) << (note%32))) != 0;
}

flow_status_t flow_press(flow_t *f, uint8_t pitch, uint32_t ms)
{
    if (pitch >= 128) return FLOW_OK;
    unsigned n = f->summary.played;
    // Preserve packet order across small timestamp regressions and clock wrap.
    if (n && (int32_t)(ms - f->last_ms) < 0) ms = f->last_ms;
    f->last_ms = ms;
    onset_t *last = n ? &f->played[n-1] : NULL;
    if (!last || ms - last->ms > f->window_ms || contains(last, pitch)) {
        if (n >= f->maximum) return FLOW_TOO_LONG;
        if (n == f->capacity) {
            unsigned capacity = n ? n*2 : f->summary.expected + 16u;
            if (capacity > f->maximum) capacity = f->maximum;
            onset_t *p = resize(f->played, capacity * sizeof(*p));
            if (!p) return FLOW_MEMORY;
            f->played = p;
            f->capacity = capacity;
        }
        last = &f->played[n];
        *last = (onset_t){.ms = ms};
        ++f->summary.played;
    }
    last->bits[pitch/32] |= UINT32_C(1) << (pitch%32);
    ++last->count;
    return FLOW_OK;
}

enum { PAIR, SKIP_SCORE, SKIP_PLAYED };

static unsigned common(const score_step_t *a, const onset_t *b)
{
    unsigned shared = 0;
    for (unsigned k = 0; k < a->count; ++k) shared += contains(b, a->notes[k]);
    return shared;
}

// One row of costs and two bits of traceback per cell. Scaling the JS costs
// by 10000 avoids software double arithmetic in the ESP32-S3 inner loop.
static bool trace(const flow_t *f, uint8_t *path, unsigned *start)
{
    unsigned m = f->summary.expected, n = f->summary.played, stride = n+1;
    size_t bytes = ((m+1)*stride + 3)/4;
    uint8_t *moves = resize(NULL, bytes);
    int64_t *row = resize(NULL, stride * sizeof(*row));
    if (!moves || !row) {
        free(row);
        free(moves);
        return false;
    }
    memset(moves, 0, bytes);
    const int64_t unit = INT64_C(1000000000);
    row[0] = 0;
    for (unsigned j = 1; j <= n; ++j) {
        row[j] = row[j-1] + f->played[j-1].count * unit;
    }
#ifdef ESP_PLATFORM
    unsigned budget = 0;
#endif
    for (unsigned i = 1; i <= m; ++i) {
        const score_step_t *a = &f->steps[i-1];
        int64_t diagonal = row[0], deletion = a->count * unit;
        row[0] += deletion;
        for (unsigned j = 1; j <= n; ++j) {
            const onset_t *b = &f->played[j-1];
            unsigned shared = common(a, b);
            unsigned delta = (a->count > b->count ? a->count : b->count) - shared;
            unsigned distance = i > j ? i-j : j-i;
            int64_t best = diagonal + delta * unit - shared * 100000 + (distance > 100 ? 100 : distance);
            int64_t del = row[j] + deletion, ins = row[j-1] + b->count * unit;
            unsigned move = PAIR;
            if (del < best) { best = del; move = SKIP_SCORE; }
            if (ins < best) { best = ins; move = SKIP_PLAYED; }
            diagonal = row[j];
            row[j] = best;
            unsigned index = i*stride+j;
            moves[index/4] |= move << (2*(index%4));
        }
#ifdef ESP_PLATFORM
        budget += n;
        if (budget >= 32768) {
            vTaskDelay(1); // give the idle task and watchdog time during long takes
            budget = 0;
        }
#endif
    }
    unsigned i = m, j = n;
    *start = m+n;
    while (i || j) {
        unsigned index = i*stride+j;
        unsigned move = !i ? SKIP_PLAYED : !j ? SKIP_SCORE :
                        (moves[index/4] >> (2*(index%4))) & 3;
        path[--*start] = move;
        if (move != SKIP_PLAYED) --i;
        if (move != SKIP_SCORE) --j;
    }
    free(row);
    free(moves);
    return true;
}

static void append(flow_t *f, uint16_t group, int position, uint8_t want, uint8_t got)
{
    flow_summary_t *s = &f->summary;
    f->issues[s->wrong + s->missing + s->extra] = (flow_issue_t){group, want, got, position};
    if (want == FLOW_NO_NOTE) ++s->extra;
    else if (got == FLOW_NO_NOTE) ++s->missing;
    else ++s->wrong;
}

static void changes(flow_t *f, unsigned i, const score_step_t *a, const onset_t *b)
{
    // An inserted onset belongs after the previous group, or before the first.
    unsigned anchor = a || !i ? i : i-1;
    int position = a ? 0 : !i ? -1 : 1;
    uint8_t missing[STEP_NOTES], extra[128];
    unsigned left = 0, right = 0;
    if (a) {
        for (unsigned k = 0; k < a->count; ++k) {
            if (!b || !contains(b, a->notes[k])) missing[left++] = a->notes[k];
        }
    }
    if (b) {
        unsigned k = 0;
        for (unsigned note = 0; note < 128; ++note) {
            if (a && k < a->count && note == a->notes[k]) ++k;
            else if (contains(b, note)) extra[right++] = note;
        }
    }
    // Greedily pair the closest pitches first, keeping ascending tie order.
    while (left && right) {
        unsigned x = 0, y = 0;
        int best = 128;
        for (unsigned l = 0; l < left; ++l) {
            for (unsigned r = 0; r < right; ++r) {
                int diff = abs(missing[l] - extra[r]);
                if (diff < best) { best = diff; x = l; y = r; }
            }
        }
        append(f, anchor, position, missing[x], extra[y]);
        --left;
        --right;
        memmove(missing+x, missing+x+1, left-x);
        memmove(extra+y, extra+y+1, right-y);
    }
    for (unsigned k = 0; k < left; ++k) append(f, anchor, position, missing[k], FLOW_NO_NOTE);
    for (unsigned k = 0; k < right; ++k) append(f, anchor, position, FLOW_NO_NOTE, extra[k]);
}

flow_status_t flow_compare(flow_t *f)
{
    unsigned end = f->summary.expected + f->summary.played, start;
    if (!f->summary.played) return FLOW_EMPTY;
    uint8_t *path = resize(NULL, end);
    if (!path || !trace(f, path, &start)) {
        free(path);
        return FLOW_MEMORY;
    }
    // Allocate exactly the number of note-level edits on the chosen path.
    unsigned count = 0, i = 0, j = 0;
    for (unsigned k = start; k < end; ++k) {
        if (path[k] == SKIP_PLAYED) count += f->played[j++].count;
        else if (path[k] == SKIP_SCORE) count += f->steps[i++].count;
        else {
            const score_step_t *a = &f->steps[i++];
            const onset_t *b = &f->played[j++];
            count += (a->count > b->count ? a->count : b->count) - common(a, b);
        }
    }
    free(f->issues);
    f->issues = count ? resize(NULL, count * sizeof(*f->issues)) : NULL;
    f->summary.wrong = f->summary.missing = f->summary.extra = 0;
    if (count && !f->issues) {
        free(path);
        return FLOW_MEMORY;
    }
    i = j = 0;
    for (unsigned k = start; k < end && count; ++k) {
        const score_step_t *a = path[k] == SKIP_PLAYED ? NULL : &f->steps[i];
        const onset_t *b = path[k] == SKIP_SCORE ? NULL : &f->played[j++];
        changes(f, i, a, b);
        if (a) ++i;
    }
    free(path);
    return FLOW_OK;
}

flow_view_t flow_view(const flow_t *f, uint32_t cursor)
{
    flow_view_t v = {.summary = f->summary};
    if (cursor < v.summary.wrong + v.summary.missing + v.summary.extra) {
        v.has_issue = true;
        v.cursor = cursor;
        v.issue = f->issues[cursor];
        const score_step_t *step = &f->steps[v.issue.group];
        v.measure = step->measure;
        v.beat = step->beat;
        v.grace = step->grace;
        for (unsigned i=0; i<step->count; ++i)
            if (step->notes[i]==v.issue.want) v.want_alter = pitch_alter(step,i);
    }
    return v;
}
