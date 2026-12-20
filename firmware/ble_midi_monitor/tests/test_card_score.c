#include "card_score.h"
#include "notation.h"

#include <assert.h>
#include <string.h>

#define START "{\"version\":1,\"title\":\"示例\",\"bpm\":80,\"measures\":["
#define BAR "{\"number\":1,\"time\":[4,4],\"events\":["
#define CHORD "{\"beat\":1,\"left\":[48],\"right\":[60,64]}"
#define UPBEAT "{\"beat\":4.5,\"left\":[],\"right\":[74]}"
#define GRACE "{\"grace\":true,\"right\":[95],\"beat\":1,\"left\":[]}"
#define END "]}]}"
#define GOOD START BAR CHORD END

static bool read_text(const char *json, size_t n, size_t padding)
{
    FILE *f = tmpfile();
    assert(f && fwrite(json, 1, n, f) == n);
    while (padding--) assert(fputc(' ', f) == ' ');
    rewind(f);
    card_score_t summary = {.title = "unchanged"};
    bool ok = card_score_read(f, &summary);
    if (!ok) assert(!strcmp(summary.title, "unchanged"));
    assert(!fclose(f));
    return ok;
}

static void check_pickup(void)
{
    // The marker, number and meter can all follow the events. A second
    // convention numbers the pickup itself as 1, then continues with 2.
    const char *zero = START "{\"events\":[" UPBEAT "],\"pickup\":true,\"time\":[4,4],\"number\":0},"
        BAR CHORD END;
    const char *one = START BAR UPBEAT "],\"pickup\":true},"
        "{\"number\":2,\"time\":[4,4],\"events\":[" CHORD END;
    for (int number=0; number<=1; ++number) {
        const char *doc = number ? one : zero;
        card_score_t info;
        assert(card_score_validate((const uint8_t *)doc,strlen(doc),&info));
        assert(info.pickup && info.measures == 2 && info.groups == 2);
        FILE *file = tmpfile();
        assert(file && fputs(doc,file)>=0);
        rewind(file);
        score_step_t steps[2];
        assert(card_score_decode(file,&info,steps,2));
        assert(info.pickup && steps[0].measure == 0 && steps[0].beat == 4.5f);
        assert(steps[1].measure == number+1 && steps[1].beat == 1);
        assert(!fclose(file));
    }
}

static void check_tuplets(void)
{
    const char *doc = START "{\"events\":["
        "{\"tuplet\":[3,2],\"beat\":1,\"right\":[60],\"left\":[48]},"
        "{\"beat\":1.3333333333333333,\"right\":[62],\"left\":[],\"tuplet\":[3,2]},"
        "{\"beat\":1.6666666666666665,\"right\":[64],\"left\":[],\"tuplet\":[3,2]},"
        "{\"beat\":2,\"right\":[65],\"left\":[53],\"value\":[32,0,1]}"
        "],\"number\":1,\"time\":[6,8]}]}";
    card_score_t info;
    assert(card_score_validate((const uint8_t *)doc,strlen(doc),&info));
    FILE *f = tmpfile();
    assert(f && fputs(doc,f)>=0);
    rewind(f);
    score_step_t steps[4];
    assert(card_score_decode(f,&info,steps,4));
    assert(info.groups==4 && steps[0].notes[0]==48 && steps[0].notes[1]==60);
    for (int i=0; i<4; ++i) {
        assert(steps[i].beats==6 && steps[i].unit==8);
        assert(steps[i].actual==(i<3?3:0) && steps[i].normal==(i<3?2:0));
    }
    assert(steps[1].beat==4.0f/3 && steps[2].beat==5.0f/3);
    assert(steps[3].value==32 && steps[3].dots==0 && steps[3].value_staff==1);
    assert(!fclose(f));
    const char *bad[] = {"[]","[3]","[0,2]","[-3,2]","[3,0]","[256,1]","[3,2.1]",
        "[3,2,1]","true","\"3:2\"","[3,2],\"tuplet\":[5,4]"};
    for (unsigned i=0; i<sizeof(bad)/sizeof(*bad); ++i) {
        char buf[256];
        snprintf(buf,sizeof(buf),START BAR "{\"beat\":1,\"left\":[],\"right\":[60],\"tuplet\":%s}" END,bad[i]);
        assert(!read_text(buf,strlen(buf),0));
        assert(!card_score_validate((const uint8_t *)buf,strlen(buf),&info));
    }
    const char *invalid[] = {"[]","[3,0,0]","[4,0,0]","[4,2,3]","[4,5,0]","[32,0,1]","[32,0]","[64,1,0,1]"};
    for (unsigned i=0; i<sizeof(invalid)/sizeof(*invalid); ++i) {
        char buf[256];
        snprintf(buf,sizeof(buf),START BAR "{\"value\":%s,\"beat\":1,\"left\":[],\"right\":[60]}" END,invalid[i]);
        assert(!read_text(buf,strlen(buf),0));
    }
}

int main(void)
{
    check_pickup();
    check_tuplets();
    // A run of unmetered grace attacks and its main chord share one beat.
    const char *graces = START BAR GRACE "," GRACE "," CHORD END;
    assert(read_text(graces, strlen(graces), 0));
    FILE *grace_file = tmpfile();
    assert(grace_file && fputs(graces, grace_file) >= 0);
    rewind(grace_file);
    card_score_t grace_score;
    score_step_t attacks[3];
    assert(card_score_decode(grace_file, &grace_score, attacks, 3));
    assert(grace_score.groups == 3 && attacks[0].grace && attacks[1].grace && !attacks[2].grace);
    assert(attacks[0].notes[0] == 95 && attacks[0].beat == attacks[2].beat);
    assert(!fclose(grace_file));
    // Optional notation metadata can precede or follow notes. Cb4 and
    // B#4 must resolve to different staff steps than B3 and C5.
    const char *written = START BAR
        "{\"courtesy\":2,\"octaves\":[1,-1],\"spell\":\"bb#\",\"beat\":1,\"left\":[59],\"right\":[72,70]}"
        "],\"clefs\":\"GG\",\"fifths\":[-2,3]}]}";
    FILE *notes = tmpfile();
    assert(notes && fputs(written, notes) >= 0);
    rewind(notes);
    assert(card_score_decode(notes, &grace_score, attacks, 3));
    assert(!fclose(notes));
    const score_step_t *s = &attacks[0];
    assert(s->count==3 && s->upper==6 && s->clefs==LOWER_G);
    assert(s->fifths[0]==-2 && s->fifths[1]==3 && s->planned);
    assert(s->octaves[0]==1 && s->octaves[1]==-1);
    assert(s->flats==3 && s->sharps==4 && s->courtesy==2);
    assert(written_step(s,0)==35 && written_step(s,1)==41 && written_step(s,2)==41);
    assert(key_alter(2,35)==1 && key_alter(-2,41)==-1);
    const char *bad[] = {
        "", "{}", "[]", GOOD "x",
        START BAR END, START BAR CHORD "," CHORD END,
        START BAR GRACE END, START BAR GRACE "," GRACE END,
        START BAR GRACE ",{\"beat\":2,\"left\":[],\"right\":[91]}" END,
        START BAR CHORD "," GRACE "," CHORD END,
        START BAR "{\"grace\":false,\"beat\":1,\"left\":[],\"right\":[90]}" END,
        START BAR "{\"grace\":1,\"beat\":1,\"left\":[],\"right\":[90]}," CHORD END,
        START BAR "{\"grace\":t rue,\"beat\":1,\"left\":[],\"right\":[90]}," CHORD END,
        START BAR "{\"grace\":true,\"beat\":1,\"right\":[90]}," CHORD END,
        START BAR "{\"beat\":1,\"left\":[],\"right\":[]}" END,
        START BAR CHORD "],\"clefs\":\"G\"}]}",
        START BAR CHORD "],\"clefs\":\"GC\"}]}",
        START BAR CHORD "],\"clefs\":\"GF\",\"clefs\":\"GG\"}]}",
        START BAR CHORD "],\"fifths\":[3,8]}]}",
        START BAR CHORD "],\"fifths\":[- 1,0]}]}",
        START BAR CHORD "],\"fifths\":[2]}]}",
        START BAR "{\"beat\":1,\"left\":[],\"right\":[60],\"octaves\":[0,-3]}" END,
        START BAR "{\"beat\":1,\"left\":[],\"right\":[60],\"octaves\":[0,1,2]}" END,
        START BAR "{\"beat\":1,\"left\":[],\"right\":[61],\"spell\":\"n\"}" END,
        START BAR "{\"beat\":1,\"left\":[],\"right\":[60],\"spell\":\"b\"}" END,
        START BAR "{\"beat\":1,\"left\":[],\"right\":[60],\"spell\":\"x\"}" END,
        START BAR "{\"beat\":1,\"left\":[],\"right\":[60],\"spell\":\"nn\"}" END,
        START BAR "{\"beat\":1,\"left\":[],\"right\":[60],\"courtesy\":0}" END,
        START BAR "{\"beat\":1,\"left\":[60],\"right\":[60],\"courtesy\":2}" END,
        START BAR "{\"beat\":1,\"left\":[60]}" END,
        START BAR "{\"beat\":1,\"left\":[60],\"left\":[],\"right\":[61]}" END,
        START BAR "{\"beat\":0,\"left\":[],\"right\":[60]}" END,
        START BAR "{\"beat\":1.,\"left\":[],\"right\":[60]}" END,
        START BAR "{\"beat\":1,\"left\":[20],\"right\":[64]}" END,
        START BAR "{\"beat\":1,\"left\":[109],\"right\":[]}" END,
        START BAR "{\"beat\":1,\"left\":[48,49,50,51,52,53],\"right\":[]}" END,
        START "{\"number\":1,\"time\":[4,3],\"events\":[" CHORD END,
        START "{\"number\":2,\"time\":[4,4],\"events\":[" CHORD END,
        START "{\"number\":0,\"time\":[4,4],\"events\":[" UPBEAT END,
        START BAR UPBEAT "],\"pickup\":false}]}",
        START BAR UPBEAT "],\"pickup\":t rue}]}",
        START BAR UPBEAT "],\"pickup\":true,\"pickup\":true}]}",
        START BAR CHORD "],\"pickup\":true}]}",
        START "{\"number\":0,\"time\":[3,4],\"pickup\":true,\"events\":[" UPBEAT END,
        START BAR CHORD "]},{\"number\":2,\"time\":[4,4],\"pickup\":true,\"events\":[" UPBEAT END,
        START BAR UPBEAT "],\"pickup\":true}," BAR CHORD END,
        START "{\"number\":0,\"pickup\":true,\"time\":[4,4],\"events\":[" UPBEAT "]},"
          "{\"number\":2,\"time\":[4,4],\"events\":[" CHORD END,
        "{\"version\":2,\"title\":\"a\",\"bpm\":60,\"measures\":[" BAR CHORD END,
        "{\"version\":1,\"title\":\" \",\"bpm\":60,\"measures\":[" BAR CHORD END,
        "{\"version\":1,\"title\":\"\xed\xa0\x80\",\"bpm\":60,\"measures\":[" BAR CHORD END,
        "{\"version\":1,\"title\":\"a\",\"bpm\":301,\"measures\":[" BAR CHORD END,
    };
    for (size_t i = 0; i < sizeof(bad)/sizeof(*bad); ++i) {
        assert(!read_text(bad[i], strlen(bad[i]), 0));
    }
    assert(!read_text(GOOD, sizeof(GOOD), 0));
    for (size_t n = 0; n < strlen(GOOD); ++n) assert(!read_text(GOOD, n, 0));
    assert(read_text(GOOD, strlen(GOOD), CARD_SCORE_MAX_BYTES - strlen(GOOD)));
    assert(!read_text(GOOD, strlen(GOOD), CARD_SCORE_MAX_BYTES - strlen(GOOD) + 1));

    FILE *f = tmpfile();
    assert(f);
    // Embedded UTF-8 crosses the input window. One bar is entirely silent.
    for (int i = 0; i < 1013; ++i) fputc(' ', f);
    fputs("{\"title\":\"练习 \\\"A\\\"\", \"bpm\":60, \"measures\":[" BAR "]},\r\n"
          "{\"events\":[" CHORD ",{\"beat\":2.5,\"right\":[108],\"left\":[21]}],"
          "\"number\":2,\"time\":[6,8]}],\"version\":1}", f);
    rewind(f);
    card_score_t out;
    assert(card_score_read(f, &out));
    assert(!strcmp(out.title, "练习 \"A\"") && out.bpm == 60);
    assert(!out.pickup && out.measures == 2 && out.groups == 2);
    assert(!fclose(f));
    puts("Card score stream tests passed");
}
