#include "guide.h"

void guide_begin(guide_t *g, const lesson_t *lesson)
{
    *g = (guide_t){
        .lesson = lesson,
        .view = {.total = lesson->score.groups, .wrong = GUIDE_NO_ERROR,
                 .target = lesson->steps[0]},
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
    g->view.wrong = GUIDE_NO_ERROR;
}

bool guide_press(guide_t *g, uint8_t pitch)
{
    guide_view_t *v = &g->view;
    if (v->index >= v->total || pitch >= 128) return false;
    for (unsigned i = 0; i < v->target.count; ++i) {
        if (pitch != v->target.notes[i]) continue;
        unsigned bit = 1u << i;
        if (v->matched & bit) return false;
        v->matched |= bit;
        v->wrong = GUIDE_NO_ERROR;
        if (v->matched == (1u << v->target.count) - 1) {
            ++v->index;
            v->matched = 0;
            g->missed = false;
            if (v->index < v->total) v->target = g->lesson->steps[g->first + v->index];
        }
        return true;
    }
    if (!v->errors) v->first_error_measure = v->target.measure;
    if (!g->missed) ++v->error_groups;
    g->missed = true;
    ++v->errors;
    bool changed = v->wrong != pitch;
    v->wrong = pitch;
    return changed;
}
