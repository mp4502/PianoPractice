#include "guide.h"

#include <assert.h>
#include <stdlib.h>
#include <string.h>

static void test_loaded_song(void)
{
    catalog_t library;
    catalog_scan("sdcard/scores", &library);
    assert(library.status == CATALOG_OK && library.count == 3);
    lesson_t *song = NULL;
    for (unsigned i = 0; i < library.count; ++i) {
        assert(lesson_load("sdcard/scores", &library.entries[i], &song) == LESSON_OK);
        assert(song && song->steps[0].measure == 1);
        guide_t g;
        guide_begin(&g, song);
        for (unsigned j = 0; j < song->score.groups; ++j) {
            const score_step_t *s = &song->steps[j];
            assert(g.view.index == j);
            for (int k = s->count-1; k >= 0; --k) assert(guide_press(&g, s->notes[k]));
        }
        assert(g.view.index == g.view.total && !g.view.errors && !guide_press(&g, 0));
        if (i == 1) {
            guide_begin(&g, song);
            assert(g.view.target.count == 2 && g.view.target.upper == 2);
            assert(guide_press(&g, 60) && g.view.matched == 2);
            assert(!guide_press(&g, 60));
            assert(guide_press(&g, 72) && !g.view.index && g.view.wrong == 72);
            assert(!guide_press(&g, 72) && g.view.errors == 2 && g.view.error_groups == 1);
            assert(g.view.first_error_measure == 1 && g.view.matched == 2);
            assert(guide_press(&g, 48) && g.view.index == 1);
            assert(!g.view.matched && g.view.wrong == GUIDE_NO_ERROR && g.view.target.notes[0] == 62);
            assert(guide_press(&g, 62) && g.view.index == 2);
            assert(guide_press(&g, 43) && g.view.matched == 1);
            guide_interrupt(&g);
            assert(!g.view.matched && g.view.errors == 2 && g.view.index == 2);
            assert(guide_press(&g, 64) && g.view.index == 2);
            assert(guide_press(&g, 43) && g.view.index == 3);
            guide_begin(&g, song);
            assert(!g.view.errors && !g.view.index && !g.view.first_error_measure);
        }
        free(song);
    }
    catalog_entry_t stale = library.entries[0];
    --stale.score.groups;
    assert(lesson_load("sdcard/scores", &stale, &song) == LESSON_CHANGED && !song);
    stale = library.entries[0];
    stale.score.bpm += 1;
    assert(lesson_load("sdcard/scores", &stale, &song) == LESSON_CHANGED && !song);
    strcpy(stale.filename, "../01.json");
    assert(lesson_load("sdcard/scores", &stale, &song) == LESSON_CHANGED && !song);
    strcpy(stale.filename, "missing.json");
    assert(lesson_load("sdcard/scores", &stale, &song) == LESSON_IO_ERROR && !song);
}

static void test_crossing_and_unison(void)
{
    FILE *f = tmpfile();
    assert(f);
    fputs("{\"version\":1,\"title\":\"Test\",\"bpm\":45,\"measures\":["
          "{\"number\":1,\"time\":[4,4],\"events\":[]},"
          "{\"events\":[{\"left\":[64,60],\"right\":[60,54,59],\"beat\":1.5},"
          "{\"beat\":2,\"right\":[60],\"left\":[60]},"
          "{\"beat\":3,\"right\":[60],\"left\":[]},"
          "{\"right\":[108,98,89,86,77],\"left\":[65,48,43,41,21],\"beat\":4}],"
          "\"time\":[4,4],\"number\":2}]}", f);
    rewind(f);
    lesson_t *song = calloc(1, sizeof(*song) + 4*sizeof(score_step_t));
    assert(song && card_score_decode(f, &song->score, song->steps, 4));
    assert(!fclose(f));
    assert(song->score.groups == 4);
    guide_t g;
    guide_begin(&g, song);
    assert(g.view.target.beat == 1.5f && g.view.target.measure == 2);
    assert(g.view.target.count == 4 && g.view.target.upper == 7);
    assert(!memcmp(g.view.target.notes, (uint8_t[]){54,59,60,64},4));
    for (int i=0; i<4; ++i) assert(guide_press(&g, song->steps[0].notes[i]));
    assert(g.view.index == 1 && g.view.target.count == 1);
    assert(guide_press(&g, 60) && g.view.index == 2);
    assert(guide_press(&g, 60) && g.view.index == 3);
    assert(g.view.target.count == 10 && g.view.target.upper == 0x3e0);
    for (int i=9; i>=0; --i) assert(guide_press(&g, song->steps[3].notes[i]));
    assert(g.view.index == g.view.total && g.view.total == 4);
    free(song);
}

int main(void)
{
    test_loaded_song();
    test_crossing_and_unison();
    puts("Lesson loading and guide tests passed");
}
