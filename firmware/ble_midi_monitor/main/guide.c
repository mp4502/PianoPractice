#include "guide.h"
#include <string.h>

static void load_target(guide_t *g)
{
    guide_view_t *v = &g->view;
    v->target = g->lesson->steps[g->first + v->index];
    if (v->unfolded) {
        v->target.planned = true;
        v->target.octaves[0] = v->target.octaves[1] = 0;
    }
}

void guide_toggle_octaves(guide_t *g)
{
    if (g->view.index >= g->view.total) return;
    g->view.unfolded = !g->view.unfolded;
    load_target(g);
}

void guide_begin(guide_t *g, const lesson_t *lesson)
{
    *g = (guide_t){
        .lesson = lesson,
        .view = {.total = lesson->score.groups, .target = lesson->steps[0]},
    };
}

bool guide_measure(guide_t *g, const lesson_t *lesson, uint32_t group)
{
    if (group >= lesson->score.groups) return false;
    uint16_t measure = lesson->steps[group].measure;
    uint32_t first = group, end = group+1;
    while (first && lesson->steps[first-1].measure == measure) --first;
    while (end < lesson->score.groups && lesson->steps[end].measure == measure) ++end;
    guide_begin(g, lesson);
    g->first = first;
    g->view.total = end-first;
    g->view.target = lesson->steps[first];
    return true;
}

void guide_interrupt(guide_t *g)
{
    g->view.matched = 0;
    g->view.wrong_count = 0;
}

bool guide_press_at(guide_t *g, uint8_t pitch, uint32_t ms)
{
    guide_view_t *v = &g->view;
    if (v->index >= v->total || pitch >= 128) return false;
    // A correct key following an incorrect key in the same chord should
    // not erase the error before the e-paper has a chance to show it.
    bool together = v->wrong_count && (uint32_t)(ms - g->wrong_ms) <= CHORD_WINDOW_MS;
    for (unsigned i = 0; i < v->target.count; ++i) {
        if (pitch != v->target.notes[i]) continue;
        unsigned bit = 1u << i;
        if (v->matched & bit) return false;
        v->matched |= bit;
        if (!together) v->wrong_count = 0;
        if (v->matched == (1u << v->target.count) - 1) {
            ++v->index;
            v->matched = 0;
            v->wrong_count = 0;
            g->missed = false;
            if (v->index < v->total) load_target(g);
        }
        return true;
    }
    if (!v->errors) v->first_error_measure = v->target.measure;
    if (!g->missed) ++v->error_groups;
    g->missed = true;
    ++v->errors;
    if (!together || memchr(v->wrong, pitch, v->wrong_count)) {
        bool unchanged = v->wrong_count == 1 && v->wrong[0] == pitch;
        g->wrong_ms = ms;
        v->wrong[0] = pitch;
        v->wrong_count = 1;
        return !unchanged;
    }
    if (v->wrong_count == STEP_NOTES) {
        memmove(v->wrong, v->wrong + 1, STEP_NOTES - 1);
        --v->wrong_count;
    }
    v->wrong[v->wrong_count++] = pitch;
    return true;
}
