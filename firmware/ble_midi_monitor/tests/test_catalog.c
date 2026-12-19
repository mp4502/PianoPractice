#define _POSIX_C_SOURCE 200809L

#include "catalog.h"

#include <assert.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static unsigned reads;

// Stand in for the separate score parser. '!' makes the next file disappear
// after enumeration, to exercise an interrupted scan without physical media.
bool card_score_read(FILE *file, card_score_t *out)
{
    ++reads;
    int marker = fgetc(file);
    if (marker == '!') assert(unlink("02.json") == 0);
    if (marker == EOF || marker == '?') return false;
    *out = (card_score_t){.title = {(char)marker}, .bpm = 80, .measures = 3, .groups = 12};
    return true;
}

static void make_file(const char *path, char marker)
{
    FILE *fp = fopen(path, "wb");
    assert(fp && fputc(marker, fp) == marker && fclose(fp) == 0);
}

static void test_filters(void)
{
    catalog_t out;
    catalog_scan("absent", &out);
    assert(out.status == CATALOG_NO_FOLDER && !out.count);
    make_file(".hidden.json", 'H');
    make_file("piano.mid", 'M');
    assert(symlink("piano.mid", "link.json") == 0);
    assert(mkdir("nested.json", 0700) == 0);
    make_file("nested.json/01.json", 'N');
    catalog_scan(".", &out);
    assert(out.status == CATALOG_EMPTY && !out.count && !out.skipped && !reads);

    make_file("03.json", '?');
    catalog_scan(".", &out);
    assert(out.status == CATALOG_INVALID && !out.count && out.skipped == 1);
    make_file("练习.JsoN", 'C');
    make_file("02.JSON", 'B');
    make_file("01.json", 'A');
    errno = EIO;
    catalog_scan(".", &out);
    assert(out.status == CATALOG_OK && out.count == 3 && out.skipped == 1 && !out.truncated);
    assert(!strcmp(out.entries[0].filename, "01.json") && out.entries[0].score.groups == 12);
    assert(!strcmp(out.entries[1].score.title, "B") && out.entries[1].score.bpm == 80);
    assert(!strcmp(out.entries[2].filename, "练习.JsoN") && out.entries[2].score.measures == 3);
    catalog_scan("absent", &out);
    assert(out.status == CATALOG_NO_FOLDER && !out.count && !out.entries[0].filename[0]);
    const char *files[] = {".hidden.json", "piano.mid", "link.json", "nested.json/01.json",
                           "03.json", "练习.JsoN", "02.JSON", "01.json"};
    for (size_t i = 0; i < sizeof(files)/sizeof(files[0]); ++i) assert(unlink(files[i]) == 0);
    assert(rmdir("nested.json") == 0);
}

static void test_limits(void)
{
    catalog_t out;
    char long_name[98];
    memset(long_name, 'x', 92);
    strcpy(long_name + 92, ".json");
    make_file(long_name, 'X');
    make_file(long_name + 1, 'Y');
    catalog_scan(".", &out);
    assert(out.status == CATALOG_OK && out.count == 1 && out.skipped == 1);
    assert(!strcmp(out.entries[0].filename, long_name + 1));
    assert(unlink(long_name) == 0 && unlink(long_name + 1) == 0);

    char filename[24];
    for (int i = 69; i >= 0; --i) {
        snprintf(filename, sizeof(filename), "%02d.json", i);
        make_file(filename, i < 4 ? '?' : 'A');
    }
    reads = 0;
    catalog_scan(".", &out);
    assert(reads == 64 && out.count == 32 && out.truncated && out.skipped == 4);
    assert(!strcmp(out.entries[0].filename, "04.json"));
    assert(!strcmp(out.entries[31].filename, "35.json"));
    for (int i = 69; i >= 0; --i) {
        if (i == 36 || i == 35) {
            catalog_scan(".", &out);
            assert(out.count == 32 && out.truncated == (i == 36));
        }
        snprintf(filename, sizeof(filename), "%02d.json", i);
        assert(unlink(filename) == 0);
    }
}

static void test_interrupted_scan(void)
{
    catalog_t out;
    make_file("01.json", '!');
    make_file("02.json", 'A');
    catalog_scan(".", &out);
    assert(out.status == CATALOG_IO_ERROR && !out.count && !out.entries[0].score.title[0]);
    assert(unlink("01.json") == 0);
}

int main(void)
{
    char dir[] = "/tmp/piano-catalog-XXXXXX";
    assert(mkdtemp(dir) && chdir(dir) == 0);
    test_filters();
    test_limits();
    test_interrupted_scan();
    assert(chdir("/") == 0 && rmdir(dir) == 0);
    puts("SD catalog tests passed");
}
