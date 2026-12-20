#include "keys.h"
#include "guide.h"
#include "panel.h"
#include "staff.h"
#include <assert.h>
#include <stdlib.h>
#include <string.h>

static void test_packets(void)
{
    attacks_t a;
    live_notes_t live = {0};
    const uint8_t batch[] = {
        0xbf,0xfe,0x90,60,83, 0xff,0xfe, 0x80,48,100, 0x81,0xb0,64,127,
        0x82,0x90,60,0, 0x83,0x80,48,21, 0x84,0x9f,60,74
    };
    assert(keys_decode(&live,&a,batch,sizeof(batch),NULL,NULL));
    assert(a.count == 3 && a.pitch[0] == 60 && a.pitch[1] == 48 && a.pitch[2] == 60);
    key_press_t first = keys_press(&a,0,27,1000);
    assert(first.take == 27 && first.ms == 994 && first.pitch == 60);
    assert(keys_press(&a,2,27,1000).ms == 1000);
    assert(live_notes_snapshot(&live).sustain);
    assert(!keys_decode(&live,&a,batch,sizeof(batch)-1,NULL,NULL));
    assert(!a.count && !live_notes_snapshot(&live).count);
    // Longest valid stream of running-status attacks in a normal ATT value.
    uint8_t fast[511] = {0x80,0x80,0x90};
    for (unsigned i = 3; i < sizeof(fast); i+=2) {
        fast[i] = i % 88 + 21;
        fast[i+1] = 80;
    }
    assert(keys_decode(&live,&a,fast,sizeof(fast),NULL,NULL));
    assert(a.count == 254);
    for (unsigned j = 0; j < a.count; ++j) assert(a.pitch[j] == fast[3+2*j]);
}

static void test_actual_keys(void)
{
    catalog_t list;
    catalog_scan("sdcard/scores", &list);
    lesson_t *lesson = NULL;
    assert(lesson_load("sdcard/scores",&list.entries[1],&lesson) == LESSON_OK);
    guide_t g;
    guide_begin(&g, lesson);
    const uint8_t partial[] = {
        0x80,0x80,0x90,48,77, 48,0, 48,95, 0x81,0x80,48,3,
        0x82,0xb0,64,80, 0x83,0x90,66,87, 66,0
    };
    live_notes_t live = {0};
    attacks_t a;
    assert(keys_decode(&live,&a,partial,sizeof(partial),NULL,NULL));
    for (unsigned i = 0; i < a.count; ++i) guide_press(&g,a.pitch[i]);
    assert(g.view.matched == 1 && g.view.index == 0 && g.view.errors == 1 && g.view.wrong == 66);

    uint8_t frame[PANEL_BYTES];
    panel_view_t view = {.kind = VIEW_GUIDE, .guide = g.view};
    panel_render(&view,frame);
    staff_layout_t s = staff_target_layout(&view.guide.target,false);
    for (unsigned i = 0; i < 2; ++i) {
        int offset = s.pitch[i].y * PANEL_WIDTH + s.pitch[i].x;
        bool white = (frame[offset/8] & (0x80 >> (offset%8))) != 0;
        assert(white == (i == 0)); // C3 is hollow. C4 still needs to be played.
    }
    // The next two groups arrive before another display refresh.
    const uint8_t tail[] = {0x81,0x81,0x90,60,76, 0x84,62,81, 0x89,64,90, 43,50};
    assert(keys_decode(&live,&a,tail,sizeof(tail),NULL,NULL));
    for (unsigned i = 0; i < a.count; ++i) guide_press(&g, a.pitch[i]);
    assert(g.view.index == 3 && g.view.wrong == GUIDE_NO_ERROR);
    assert(!g.view.matched && g.view.errors == 1 && g.view.target.notes[0] == 67);
    free(lesson);
}

int main(void)
{
    test_packets();
    test_actual_keys();
    puts("BLE attacks to guided score and screen tests passed");
}
