#include "lesson.h"

#include <stdlib.h>
#include <string.h>
#ifdef ESP_PLATFORM
#include "esp_heap_caps.h"
#endif

static void *allocate_score(size_t bytes)
{
#ifdef ESP_PLATFORM
    void *p = heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (p) return p;
    // If PSRAM is unavailable, preserve internal memory for BLE and FAT.
    if (bytes > 32 * 1024) return NULL;
#endif
    return malloc(bytes);
}

lesson_status_t lesson_load(const char *directory, const catalog_entry_t *entry, lesson_t **out)
{
    *out = NULL;
    const card_score_t *expected = &entry->score;
    if (!expected->groups || expected->groups > CARD_SCORE_MAX_BYTES ||
        entry->filename[0] == '.' || strpbrk(entry->filename, "/\\:")) return LESSON_CHANGED;
    char path[512];
    int n = snprintf(path, sizeof(path), "%s/%s", directory, entry->filename);
    if (n < 0 || (size_t)n >= sizeof(path)) return LESSON_IO_ERROR;
    FILE *file = fopen(path, "rb");
    if (!file) return LESSON_IO_ERROR;
    lesson_t *lesson = allocate_score(sizeof(*lesson) + expected->groups * sizeof(score_step_t));
    if (!lesson) {
        fclose(file);
        return LESSON_NO_MEMORY;
    }
    bool valid = card_score_decode(file, &lesson->score, lesson->steps, expected->groups);
    bool error = ferror(file);
    if (fclose(file) || error) {
        free(lesson);
        return LESSON_IO_ERROR;
    }
    if (!valid || lesson->score.groups != expected->groups ||
        lesson->score.measures != expected->measures || lesson->score.pickup != expected->pickup ||
        lesson->score.bpm != expected->bpm ||
        strcmp(lesson->score.title, expected->title)) {
        free(lesson);
        return LESSON_CHANGED;
    }
    *out = lesson;
    return LESSON_OK;
}
