#include "browse.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

static lesson_t *make_lesson(void)
{
    // Pickup (measure 0, 2 groups), measure 1 (2 groups), empty measure 2 (omitted),
    // measure 3 (1 group with octave shift).
    lesson_t *l = calloc(1, sizeof(*l) + 5 * sizeof(score_step_t));
    assert(l);
    l->score = (card_score_t){
        .title = "Browse Demo", .pickup = true, .bpm = 96, .measures = 4, .groups = 5,
    };
    l->steps[0] = (score_step_t){.measure = 0, .beat = 4, .count = 1, .notes = {67}, .upper = 1, .beats = 4, .unit = 4};
    l->steps[1] = (score_step_t){.measure = 0, .beat = 4.5f, .count = 1, .notes = {69}, .upper = 1, .beats = 4, .unit = 4};
    l->steps[2] = (score_step_t){.measure = 1, .beat = 1, .count = 2, .notes = {48, 60}, .upper = 2, .beats = 4, .unit = 4};
    l->steps[3] = (score_step_t){.measure = 1, .beat = 3, .count = 1, .notes = {64}, .upper = 1, .beats = 4, .unit = 4};
    l->steps[4] = (score_step_t){.measure = 3, .beat = 1, .count = 1, .notes = {91}, .upper = 1,
                                 .planned = true, .octaves = {1, 0}, .beats = 3, .unit = 4};
    return l;
}

int main(void)
{
    lesson_t *l = make_lesson();
    browse_t b;
    browse_begin(&b, l);
    assert(b.view.index == 0 && b.view.total == 5);
    assert(b.view.measure_pos == 0 && b.view.measure_count == 3);
    assert(b.view.target.measure == 0 && b.view.target.notes[0] == 67);

    // Clamping at boundaries.
    assert(!browse_step(&b, -1));
    assert(browse_step(&b, 1));
    assert(b.view.index == 1 && b.view.measure_pos == 0);
    assert(browse_step(&b, 1));
    assert(b.view.index == 2 && b.view.measure_pos == 1 && b.view.target.measure == 1);
    assert(browse_step(&b, 10));
    assert(b.view.index == 4 && b.view.measure_pos == 2 && b.view.target.measure == 3);
    assert(!browse_step(&b, 1));

    // Octave unfolding persists across navigation and toggles cleanly.
    assert(b.view.target.octaves[0] == 1 && !b.view.unfolded);
    browse_toggle_octaves(&b);
    assert(b.view.unfolded && b.view.target.octaves[0] == 0 && b.view.target.planned);
    assert(browse_step(&b, -2));
    assert(b.view.index == 2 && b.view.unfolded);
    assert(browse_step(&b, 2));
    assert(b.view.target.octaves[0] == 0);
    browse_toggle_octaves(&b);
    assert(!b.view.unfolded && b.view.target.octaves[0] == 1);

    // Measure jump skips empty measure 2 and clamps cleanly.
    browse_jump_t j = browse_jump_at(&b, 0);
    assert(j.measure == 0 && j.pos == 0 && j.count == 3 && j.group == 0);
    j = browse_jump_step(&b, j.pos, 1);
    assert(j.measure == 1 && j.pos == 1 && j.group == 2);
    j = browse_jump_step(&b, j.pos, 1);
    assert(j.measure == 3 && j.pos == 2 && j.group == 4);
    j = browse_jump_step(&b, j.pos, 5);
    assert(j.measure == 3 && j.pos == 2);
    j = browse_jump_step(&b, j.pos, -5);
    assert(j.measure == 0 && j.pos == 0);

    assert(browse_jump_apply(&b, 1));
    assert(b.view.index == 2 && b.view.target.measure == 1 && b.view.measure_pos == 1);
    assert(browse_jump_apply(&b, 2));
    assert(b.view.index == 4 && b.view.target.measure == 3 && b.view.measure_pos == 2);

    free(l);
    puts("Browse tests passed");
}
