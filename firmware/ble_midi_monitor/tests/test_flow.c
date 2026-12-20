#include "flow.h"
#include "guide.h"
#include "keys.h"
#include <assert.h>
#include <stdlib.h>

static lesson_t *piece(unsigned groups)
{
    lesson_t *song = calloc(1, sizeof(*song) + groups*sizeof(score_step_t));
    assert(song);
    song->score.groups = groups;
    for (unsigned i = 0; i < groups; ++i) {
        song->steps[i] = (score_step_t){.measure = i/2+1, .beat = i%2+1, .count = 1,
                                         .notes = {60+i%12}, .upper = 1};
    }
    return song;
}

static void issue(flow_t *f, unsigned index, unsigned group, int pos, int want, int got)
{
    flow_view_t view = flow_view(f, index);
    assert(view.has_issue && view.cursor == index && view.issue.group == group && view.issue.position == pos);
    assert(view.issue.want == want && view.issue.got == got);
}

static void position_and_counts(void)
{
    flow_t *f;
    lesson_t *song = piece(6);
    assert(flow_begin(song, &f) == FLOW_OK);
    free(song); // background analysis only sees its own immutable reference
    assert(flow_compare(f) == FLOW_EMPTY);
    uint8_t notes[] = {33,60,75,62,64,65,21};
    for (unsigned i = 0; i < sizeof(notes); ++i) assert(flow_press(f, notes[i], i*100) == FLOW_OK);
    assert(flow_compare(f) == FLOW_OK);
    flow_summary_t sum = flow_view(f,0).summary;
    assert(sum.expected == 6 && sum.played == 7 && sum.missing == 1 && sum.wrong == 1 && sum.extra == 2);
    issue(f,0,0,-1,FLOW_NO_NOTE,33);
    issue(f,1,1,0,61,75);
    issue(f,2,3,0,63,FLOW_NO_NOTE);
    issue(f,3,5,1,FLOW_NO_NOTE,21);
    assert(flow_view(f,2).measure == 2 && flow_view(f,2).beat == 2);
    assert(!flow_view(f,4).has_issue);
    flow_free(f);
}

static void pickup_and_drill(void)
{
    lesson_t *song = piece(3);
    song->steps[0].measure = song->steps[1].measure = 0;
    song->steps[0].beat = 4;
    song->steps[1].beat = 4.5f;
    song->steps[2].measure = 1;
    flow_t *f;
    assert(flow_begin(song,&f) == FLOW_OK);
    assert(flow_press(f,60,0) == FLOW_OK);
    assert(flow_press(f,63,250) == FLOW_OK);
    assert(flow_press(f,62,500) == FLOW_OK);
    assert(flow_compare(f) == FLOW_OK);
    flow_view_t v = flow_view(f,0);
    assert(v.has_issue && v.measure == 0 && v.beat == 4.5f);
    assert(!flow_view(f,1).has_issue && v.summary.wrong == 1);
    guide_t drill;
    assert(guide_measure(&drill,song,v.issue.group));
    assert(drill.first == 0 && drill.view.total == 2);
    assert(guide_press(&drill,59) && drill.view.errors == 1 && drill.view.first_error_measure == 0);
    assert(guide_press(&drill,60) && guide_press(&drill,61) && drill.view.index == 2);
    assert(guide_measure(&drill,song,2) && drill.first == 2 && drill.view.total == 1);
    flow_free(f);
    free(song);
}

static void grace_and_drill(void)
{
    lesson_t *song = piece(3);
    song->steps[0].grace = true;
    song->steps[1].beat = 1;
    flow_t *f;
    assert(flow_begin(song, &f) == FLOW_OK);
    assert(flow_press(f,61,0) == FLOW_OK);
    assert(flow_press(f,62,300) == FLOW_OK);
    assert(flow_compare(f) == FLOW_OK);
    flow_view_t v = flow_view(f,0);
    assert(v.summary.missing == 1 && v.issue.group == 0 && v.grace && v.beat == 1);
    guide_t drill;
    assert(guide_measure(&drill, song, v.issue.group) && drill.view.target.grace);
    assert(guide_press(&drill,60) && !drill.view.target.grace);
    assert(guide_press(&drill,61) && drill.view.index == drill.view.total);
    flow_free(f);
    free(song);
}

static void chords(void)
{
    lesson_t *song = piece(3);
    song->steps[0] = (score_step_t){.count=4,.notes={48,55,60,64},.measure=1,.beat=1};
    song->steps[1].notes[0] = 60;
    flow_t *f;
    assert(flow_begin(song, &f) == FLOW_OK);
    // The 68 ms boundary is inclusive even across the unsigned timer wrap.
    assert(flow_press(f,60,UINT32_MAX-30) == FLOW_OK);
    assert(flow_press(f,48,UINT32_MAX-26) == FLOW_OK);
    assert(flow_press(f,55,10) == FLOW_OK);
    assert(flow_press(f,64,37) == FLOW_OK);
    assert(flow_press(f,60,37) == FLOW_OK); // repeated pitch starts a new group
    assert(flow_press(f,62,106) == FLOW_OK);
    assert(flow_compare(f) == FLOW_OK);
    flow_summary_t s = flow_view(f,0).summary;
    assert(s.expected == s.played && !s.extra && !s.wrong && !s.missing);
    flow_free(f);

    song->score.groups = 1;
    assert(flow_begin(song,&f) == FLOW_OK);
    uint8_t chord[] = {48,51,59,60,62,80};
    for (unsigned i=0; i<sizeof(chord); ++i) assert(flow_press(f,chord[i],200+i)==FLOW_OK);
    assert(flow_compare(f)==FLOW_OK);
    s = flow_view(f,0).summary;
    assert(s.played == 1 && s.wrong == 2 && s.extra == 2 && !s.missing);
    issue(f,0,0,0,64,62);
    issue(f,1,0,0,55,51);
    issue(f,2,0,0,FLOW_NO_NOTE,59);
    issue(f,3,0,0,FLOW_NO_NOTE,80);
    flow_free(f);
    free(song);
}

static void fast_notes(void)
{
    lesson_t *song = piece(3);
    song->score.bpm = 120;
    song->steps[0]=(score_step_t){.measure=1,.beat=1,.beats=4,.unit=4,.count=2,.notes={48,60},.upper=2};
    song->steps[1]=(score_step_t){.measure=1,.beat=1.125f,.beats=4,.unit=4,.count=1,.notes={62},.upper=1};
    song->steps[2]=(score_step_t){.measure=1,.beat=1.25f,.beats=4,.unit=4,.count=1,.notes={64},.upper=1};
    flow_t *f;
    assert(flow_begin(song,&f)==FLOW_OK);
    assert(flow_press(f,48,0)==FLOW_OK && flow_press(f,60,42)==FLOW_OK);
    assert(flow_press(f,62,63)==FLOW_OK && flow_press(f,64,125)==FLOW_OK);
    assert(flow_compare(f)==FLOW_OK);
    flow_view_t v=flow_view(f,0);
    assert(!v.has_issue && v.summary.played==3);
    flow_free(f);

    // Only a pickup and the following downbeat. There is no within-bar
    // pair from which the short window could otherwise be deduced.
    song->score.groups=2;
    song->steps[0].measure=0;
    song->steps[0].beat=6.75f;
    song->steps[0].beats=6;
    song->steps[0].unit=8;
    song->steps[1].beat=1;
    assert(flow_begin(song,&f)==FLOW_OK);
    assert(flow_press(f,60,0)==FLOW_OK && flow_press(f,48,12)==FLOW_OK);
    assert(flow_press(f,62,62)==FLOW_OK && flow_compare(f)==FLOW_OK);
    assert(!flow_view(f,0).has_issue && flow_view(f,0).summary.played==2);
    flow_free(f);

    // A 16th triplet in 6/8 at 160 BPM is another 62.5 ms interval.
    song->score.bpm=160;
    song->steps[0].beat=1;
    song->steps[0].measure=1;
    song->steps[1].beat=4.0f/3;
    song->steps[1].beats=6;
    song->steps[1].unit=8;
    for(int i=0;i<2;i++){
        song->steps[i].actual=3;
        song->steps[i].normal=2;
    }
    assert(flow_begin(song,&f)==FLOW_OK);
    assert(flow_press(f,60,0)==FLOW_OK && flow_press(f,48,14)==FLOW_OK);
    assert(flow_press(f,63,62)==FLOW_OK && flow_compare(f)==FLOW_OK);
    v=flow_view(f,0);
    assert(v.summary.wrong==1 && v.summary.played==2 && v.beat==4.0f/3);
    issue(f,0,1,0,62,63);
    guide_t drill;
    assert(guide_measure(&drill,song,1) && drill.view.target.actual==3);
    assert(guide_press(&drill,48) && guide_press(&drill,60));
    assert(drill.view.target.normal==2 && guide_press(&drill,62));
    assert(drill.view.index==2);
    flow_free(f);
    free(song);
}

static void limits(void)
{
    flow_t *f;
    lesson_t *song = piece(2236);
    assert(flow_begin(song,&f) == FLOW_TOO_LONG && !f);
    song->score.groups = 2235;
    assert(flow_begin(song,&f) == FLOW_OK);
    for (unsigned i=0; i<2235; ++i) assert(flow_press(f,60+i%12,i*200)==FLOW_OK);
    assert(flow_press(f,66,500000) == FLOW_TOO_LONG);
    assert(flow_compare(f)==FLOW_OK);
    flow_summary_t s = flow_view(f,0).summary;
    assert(s.played==2235 && !s.extra && !s.wrong && !s.missing);
    flow_free(f);

    song->score.groups = 1;
    assert(flow_begin(song,&f)==FLOW_OK);
    for (unsigned i=0; i<128; ++i) assert(flow_press(f,i,100)==FLOW_OK);
    assert(flow_compare(f)==FLOW_OK);
    s = flow_view(f,0).summary;
    assert(s.played==1 && s.extra==127 && !s.wrong && !s.missing);
    issue(f,126,0,0,FLOW_NO_NOTE,127);
    flow_free(f);
    free(song);
}

static void take_and_drill(void)
{
    catalog_t list;
    catalog_scan("sdcard/scores", &list);
    lesson_t *song;
    assert(lesson_load("sdcard/scores", &list.entries[2], &song) == LESSON_OK);
    flow_t *f;
    assert(flow_begin(song,&f)==FLOW_OK);
    live_notes_t live = {0};
    attacks_t attacks;
    for (unsigned i=0; i<8; ++i) {
        const uint8_t *pair = song->steps[i].notes;
        const uint8_t data[] = {0x80,0x80,0x90,pair[0],60, 0x84,pair[1]+(i==6),70,
                                0x85,pair[0],0, 0x86,0xb0,64,127};
        assert(keys_decode(&live,&attacks,data,sizeof(data),NULL,NULL));
        assert(attacks.count==2);
        for (unsigned j=0;j<attacks.count;++j) {
            key_press_t hit = keys_press(&attacks,j,5,250*i+100);
            assert(flow_press(f,hit.pitch,hit.ms)==FLOW_OK);
        }
    }
    assert(flow_compare(f)==FLOW_OK);
    flow_view_t v = flow_view(f,0);
    assert(v.summary.wrong==1 && v.measure==2 && v.beat==3 && v.issue.group==6);
    issue(f,0,6,0,64,65);

    guide_t drill;
    assert(!guide_measure(&drill,song,8));
    assert(guide_measure(&drill,song,v.issue.group));
    assert(drill.first==4 && drill.view.total==4 && drill.view.target.notes[0]==55);
    assert(guide_press(&drill,56) && !drill.view.index && drill.view.errors==1);
    for (unsigned i=4;i<8;++i) {
        assert(guide_press(&drill,song->steps[i].notes[1]));
        assert(guide_press(&drill,song->steps[i].notes[0]));
        assert(drill.view.index==i-3);
    }
    assert(!guide_press(&drill,60));
    assert(flow_view(f,0).summary.wrong==1); // drill did not rewrite the take
    flow_free(f);
    free(song);
}

// Cross-check every edit against the browser implementation, including the
// anchoring of insertions before or after an onset and chord substitutions.
static void check_reference(void)
{
    unsigned m, n, runs = 0;
    while (scanf("%u%u", &m, &n) == 2) {
        assert(m > 0 && m <= 50 && n < 1000);
        lesson_t *song = piece(m);
        for (unsigned i=0; i<m; ++i) {
            unsigned count, pitch;
            assert(scanf("%u", &count)==1 && count > 0 && count <= STEP_NOTES);
            song->steps[i].count = count;
            for (unsigned k=0; k<count; ++k) {
                assert(scanf("%u", &pitch)==1 && pitch < 128);
                song->steps[i].notes[k] = pitch;
            }
        }
        flow_t *f;
        assert(flow_begin(song,&f)==FLOW_OK);
        free(song);
        for (unsigned i=0; i<n; ++i) {
            unsigned pitch, ms;
            assert(scanf("%u%u",&pitch,&ms)==2 && pitch < 128);
            assert(flow_press(f,pitch,ms)==FLOW_OK);
        }
        assert(flow_compare(f)==FLOW_OK);
        unsigned played, wrong, missing, extra;
        assert(scanf("%u%u%u%u",&played,&wrong,&missing,&extra)==4);
        flow_summary_t s = flow_view(f,0).summary;
        assert(s.played==played && s.wrong==wrong && s.missing==missing && s.extra==extra);
        for (unsigned i=0; i<wrong+missing+extra; ++i) {
            unsigned group, want, got;
            int position;
            assert(scanf("%u%d%u%u",&group,&position,&want,&got)==4);
            issue(f,i,group,position,want,got);
        }
        flow_free(f);
        ++runs;
    }
    assert(feof(stdin) && runs==2500);
    puts("2500 continuous practice comparisons matched compare.js");
}

int main(int argc, char **argv)
{
    (void)argv;
    if (argc == 2) {
        check_reference();
        return 0;
    }
    position_and_counts();
    pickup_and_drill();
    grace_and_drill();
    chords();
    fast_notes();
    limits();
    take_and_drill();
    puts("Continuous recording, edit alignment and measure drill tests passed");
}
