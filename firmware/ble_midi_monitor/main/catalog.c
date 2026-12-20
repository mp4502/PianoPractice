#ifndef ESP_PLATFORM
#define _POSIX_C_SOURCE 200809L
#endif

#include "catalog.h"

#include <dirent.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

typedef char filename_t[sizeof(((catalog_entry_t *)0)->filename)];

// FAT directory order depends on copy history. Keep the first CATALOG_FILE_LIMIT names
// in byte order so the same files are checked even if the directory is larger.
static void insert_name(filename_t *names, unsigned *count, const char *name)
{
    unsigned pos = *count;
    while (pos && strcmp(names[pos - 1], name) > 0) --pos;
    if (pos == CATALOG_FILE_LIMIT) return;
    if (*count < CATALOG_FILE_LIMIT) ++*count;
    memmove(names + pos + 1, names + pos, (*count - pos - 1) * sizeof(*names));
    strcpy(names[pos], name);
}

static bool scan_files(DIR *dir, const char *directory, filename_t *names, catalog_t *out)
{
    char path[512];
    unsigned count = 0;
    for (;;) {
        errno = 0;
        struct dirent *entry = readdir(dir);
        if (!entry) {
            if (errno) return false;
            break;
        }
        const char *name = entry->d_name;
        const char *suffix = strrchr(name, '.');
        if (*name == '.' || !suffix || strcasecmp(suffix, ".json")) continue;
        int n = snprintf(path, sizeof(path), "%s/%s", directory, name);
        if (n < 0 || (size_t)n >= sizeof(path)) return false;
        struct stat info;
#ifdef ESP_PLATFORM
        if (stat(path, &info) != 0) return false; // FatFs has no symbolic links.
#else
        if (lstat(path, &info) != 0) return false;
#endif
        if (!S_ISREG(info.st_mode)) continue;
        if (strlen(name) >= sizeof(*names)) {
            ++out->skipped;
            continue;
        }
        if (count == CATALOG_FILE_LIMIT) out->truncated = true;
        insert_name(names, &count, name);
    }
    for (unsigned i = 0; i < count; ++i) {
        // The same path already fit in this buffer during enumeration.
        snprintf(path, sizeof(path), "%s/%s", directory, names[i]);
        FILE *file = fopen(path, "rb");
        if (!file) return false;
        card_score_t score = {0};
        bool valid = card_score_read(file, &score);
        bool error = ferror(file);
        if (fclose(file) || error) return false;
        if (!valid) {
            ++out->skipped;
        } else if (out->count == CATALOG_LIMIT) {
            out->truncated = true;
        } else {
            catalog_entry_t *item = &out->entries[out->count++];
            strcpy(item->filename, names[i]);
            item->score = score;
        }
    }
    return true;
}

void catalog_scan(const char *directory, catalog_t *out)
{
    memset(out, 0, sizeof(*out));
    DIR *dir = opendir(directory);
    if (!dir) {
        out->status = errno == ENOENT || errno == ENOTDIR ? CATALOG_NO_FOLDER : CATALOG_IO_ERROR;
        return;
    }
    filename_t *names = malloc(CATALOG_FILE_LIMIT * sizeof(*names));
    bool success = names && scan_files(dir, directory, names, out);
    free(names);
    if (closedir(dir) || !success) {
        memset(out, 0, sizeof(*out));
        out->status = CATALOG_IO_ERROR;
        return;
    }
    out->status = out->count ? CATALOG_OK : out->skipped ? CATALOG_INVALID : CATALOG_EMPTY;
}
