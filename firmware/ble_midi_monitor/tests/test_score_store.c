#define _POSIX_C_SOURCE 200809L
#include "score_store.h"
#include "lesson.h"
#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static size_t read_example(const char *name, uint8_t *buffer)
{
    FILE *in = fopen(name, "rb");
    assert(in);
    size_t n = fread(buffer, 1, 4096, in);
    assert(n && feof(in) && !ferror(in) && !fclose(in));
    return n;
}

static void keep(const char *path)
{
    FILE *f = fopen(path, "wb");
    assert(f && fputs("keep", f) >= 0 && !fclose(f));
}

static void check(const char *path)
{
    FILE *f = fopen(path, "rb");
    char s[8];
    assert(f && fgets(s,sizeof(s),f) && !strcmp(s,"keep") && !fclose(f));
    assert(!unlink(path));
}

int main(void)
{
    uint8_t one[4096], two[4096];
    size_t n = read_example("sdcard/scores/01.json", one);
    size_t m = read_example("sdcard/scores/02.json", two);
    char dir[] = "/tmp/piano-store-XXXXXX";
    assert(mkdtemp(dir) && !chdir(dir));
    catalog_t library;
    catalog_scan("scores", &library);
    assert(library.status == CATALOG_NO_FOLDER);
    assert(score_store_add("scores",&library,one,n-2) == STORE_INVALID);
    assert(score_store_add("scores",&library,one,CARD_SCORE_MAX_BYTES + 1) == STORE_INVALID);
    assert(access("scores",F_OK) != 0);
    assert(score_store_add("scores",&library,one,n) == STORE_OK);
    assert(library.count == 1 && !strcmp(library.entries[0].filename,"PP001.json"));
    assert(score_store_add("scores",&library,one,n) == STORE_DUPLICATE);
    assert(access("scores/PP002.json",F_OK) != 0);
    keep("scores/PP002.tmp");
    keep("scores/PP003.json");
    assert(score_store_add("scores",&library,two,m) == STORE_OK);
    assert(library.count == 2 && !strcmp(library.entries[1].filename,"PP004.json"));
    assert(access("scores/PP004.tmp", F_OK) != 0);
    assert(score_store_add("scores",&library,two,m) == STORE_DUPLICATE);
    check("scores/PP002.tmp");
    check("scores/PP003.json");
    catalog_scan("scores",&library);
    assert(library.count == 2 && library.skipped == 0);
    lesson_t *song;
    assert(lesson_load("scores",&library.entries[1],&song) == LESSON_OK);
    assert(song->score.groups == 16 && song->steps[0].count == 2 && song->steps[0].notes[0] == 48);
    free(song);
    library.truncated = true;
    assert(score_store_add("scores",&library,one,n) == STORE_FULL);
    library.truncated = false;
    library.count = CATALOG_LIMIT;
    assert(score_store_add("scores",&library,one,n) == STORE_FULL);
    library.count = 0;
    library.skipped = CATALOG_FILE_LIMIT;
    assert(score_store_full(&library));
    assert(!unlink("scores/PP001.json") && !unlink("scores/PP004.json"));
    assert(!rmdir("scores"));
    catalog_scan("absent/scores",&library);
    assert(score_store_add("absent/scores",&library,one,n) == STORE_IO_ERROR);
    assert(!chdir("/") && !rmdir(dir));
    puts("Non-destructive SD score upload tests passed");
}
