#include "browse.h"

static uint16_t count_measures(const lesson_t *lesson)
{
    if (!lesson || !lesson->score.groups) return 0;
    uint16_t count = 1, last = lesson->steps[0].measure;
    for (uint32_t i = 1; i < lesson->score.groups; ++i) {
        if (lesson->steps[i].measure != last) {
            last = lesson->steps[i].measure;
            ++count;
        }
    }
    return count;
}

static uint16_t measure_ordinal(const lesson_t *lesson, uint32_t index)
{
    if (!lesson || !lesson->score.groups || index >= lesson->score.groups) return 0;
    uint16_t pos = 0, last = lesson->steps[0].measure;
    for (uint32_t i = 1; i <= index; ++i) {
        if (lesson->steps[i].measure != last) {
            last = lesson->steps[i].measure;
            ++pos;
        }
    }
    return pos;
}

static void load_target(browse_t *b)
{
    browse_view_t *v = &b->view;
    if (!b->lesson || v->index >= v->total) return;
    v->target = b->lesson->steps[v->index];
    v->measure_pos = measure_ordinal(b->lesson, v->index);
    if (v->unfolded) {
        v->target.planned = true;
        v->target.octaves[0] = v->target.octaves[1] = 0;
    }
}

void browse_begin(browse_t *b, const lesson_t *lesson)
{
    *b = (browse_t){
        .lesson = lesson,
        .view = {
            .total = lesson ? lesson->score.groups : 0,
            .measure_count = count_measures(lesson),
        },
    };
    if (lesson && lesson->score.groups) load_target(b);
}

bool browse_step(browse_t *b, int delta)
{
    browse_view_t *v = &b->view;
    if (!b->lesson || !v->total || !delta) return false;
    int64_t next = (int64_t)v->index + delta;
    if (next < 0) next = 0;
    if ((uint64_t)next >= v->total) next = (int64_t)v->total - 1;
    if ((uint32_t)next == v->index) return false;
    v->index = (uint32_t)next;
    load_target(b);
    return true;
}

void browse_toggle_octaves(browse_t *b)
{
    if (!b->lesson || b->view.index >= b->view.total) return;
    b->view.unfolded = !b->view.unfolded;
    load_target(b);
}

browse_jump_t browse_jump_at(const browse_t *b, uint16_t pos)
{
    browse_jump_t out = {0};
    if (!b->lesson || !b->view.measure_count) return out;
    if (pos >= b->view.measure_count) pos = b->view.measure_count - 1;
    out.count = b->view.measure_count;
    out.pos = pos;
    uint16_t cur = 0, last = b->lesson->steps[0].measure;
    if (pos == 0) {
        out.measure = last;
        out.group = 0;
        return out;
    }
    for (uint32_t i = 1; i < b->lesson->score.groups; ++i) {
        if (b->lesson->steps[i].measure != last) {
            last = b->lesson->steps[i].measure;
            if (++cur == pos) {
                out.measure = last;
                out.group = i;
                return out;
            }
        }
    }
    out.measure = last;
    out.group = b->lesson->score.groups - 1;
    return out;
}

browse_jump_t browse_jump_step(const browse_t *b, uint16_t pos, int delta)
{
    if (!b->lesson || !b->view.measure_count) return (browse_jump_t){0};
    int next = (int)pos + delta;
    if (next < 0) next = 0;
    if (next >= (int)b->view.measure_count) next = (int)b->view.measure_count - 1;
    return browse_jump_at(b, (uint16_t)next);
}

bool browse_jump_apply(browse_t *b, uint16_t pos)
{
    if (!b->lesson || !b->view.measure_count) return false;
    browse_jump_t target = browse_jump_at(b, pos);
    if (target.group >= b->view.total) return false;
    b->view.index = target.group;
    load_target(b);
    return true;
}
