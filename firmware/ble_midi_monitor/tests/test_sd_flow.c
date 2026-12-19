#include "catalog.h"
#include "panel.h"
#include <assert.h>
#include <string.h>

// A directory on the host substitutes for the mounted SD volume.
int main(int argc, char **argv)
{
    catalog_t list;
    catalog_scan(argc == 2 ? argv[1] : "sdcard/scores", &list);
    assert(list.status == CATALOG_OK && !list.skipped && !list.truncated);
    assert(list.count == (argc == 2 ? 4 : 3));
    assert(!strcmp(list.entries[0].score.title, "晨光练习曲 单手版"));
    assert(!strcmp(list.entries[1].score.title, "晨光练习曲 双手版"));
    for (unsigned i = 0; i < list.count; ++i) {
        const card_score_t *s = &list.entries[i].score;
        printf("%s: %u measures, %u groups, %u BPM\n", s->title, s->measures,
               (unsigned)s->groups, s->bpm);
        if (i < 2) assert(s->measures == 4 && s->groups == 16 && s->bpm == 80);
    }
    if (argc == 2) {
        assert(list.entries[2].score.groups == 16 && list.entries[2].score.measures == 4);
        assert(list.entries[3].score.groups == 4 && list.entries[3].score.measures == 1);
    } else {
        const card_score_t *s = &list.entries[2].score;
        assert(!strcmp(s->title, "五指练习") && s->measures == 2 && s->groups == 8 && s->bpm == 60);
    }
    panel_view_t view = {.kind = VIEW_CATALOG, .visible = list.count};
    uint8_t first[PANEL_BYTES], next[PANEL_BYTES];
    for (unsigned i = 0; i < ROWS; ++i) view.scores[i] = list.entries[i].score;
    panel_render(&view, first);
    assert(panel_tap(&view, 170, 177) == ACT_NEXT);
    ++view.page;
    view.scores[0] = list.entries[2].score;
    if (list.count == 4) view.scores[1] = list.entries[3].score;
    panel_render(&view, next);
    assert(memcmp(first, next, PANEL_BYTES));
    assert(panel_tap(&view, 100, 177) == ACT_CATALOG);
    assert(panel_tap(&view, 35, 177) == ACT_BACK);
    puts("SD directory to display tests passed");
}
