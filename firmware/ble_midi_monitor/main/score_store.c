#ifndef ESP_PLATFORM
#define _POSIX_C_SOURCE 200809L
#endif
#include "score_store.h"
#include <errno.h>
#include <fcntl.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

bool score_store_full(const catalog_t *library)
{
    return library->truncated || library->count >= CATALOG_LIMIT ||
           library->skipped >= CATALOG_FILE_LIMIT - library->count;
}

static bool verify_file(const char *path, const uint8_t *data, size_t size)
{
    FILE *f = fopen(path, "rb");
    if (!f) return false;
    uint8_t block[1024];
    while (size) {
        size_t n = size < sizeof(block) ? size : sizeof(block);
        if (fread(block, 1, n, f) != n || memcmp(block, data, n)) break;
        size -= n;
        data += n;
    }
    bool ok = !size && fgetc(f) == EOF && !ferror(f);
    return fclose(f) == 0 && ok;
}

static int path_status(const char *path)
{
    struct stat info;
#ifdef ESP_PLATFORM
    if (!stat(path, &info)) return 0;
#else
    if (!lstat(path, &info)) return 0;
#endif
    return errno;
}

static bool store_new(const char *directory, catalog_entry_t *item, const uint8_t *data, size_t size)
{
    char path[256], temp[256];
    if (strlen(directory) + 16 >= sizeof(path)) return false;
    for (unsigned i = 1; i <= 128; ++i) {
        snprintf(item->filename, sizeof(item->filename), "PP%03u.json", i);
        snprintf(path, sizeof(path), "%s/%s", directory, item->filename);
        int status = path_status(path);
        if (!status) continue;
        if (status != ENOENT) return false;
        snprintf(temp, sizeof(temp), "%s/PP%03u.tmp", directory, i);
        int fd = open(temp, O_CREAT | O_EXCL | O_WRONLY, 0600);
        if (fd < 0) {
            if (errno == EEXIST) continue;
            return false;
        }
        size_t bytes = 0;
        while (bytes < size) {
            ssize_t n = write(fd, data + bytes, size - bytes);
            if (n <= 0) break;
            bytes += (size_t)n;
        }
        bool ok = bytes == size && fsync(fd) == 0;
        if (close(fd)) ok = false;
        // Only a complete, verified file may become visible to a catalog scan.
        if (ok && verify_file(temp, data, size) && path_status(path) == ENOENT && !rename(temp, path)) return true;
        unlink(temp);
        return false;
    }
    return false;
}

store_status_t score_store_add(const char *directory, catalog_t *library,
                               const uint8_t *data, size_t size)
{
    if (library->status == CATALOG_IO_ERROR || library->status == CATALOG_NO_CARD) {
        return STORE_IO_ERROR;
    }
    if (score_store_full(library)) return STORE_FULL;
    catalog_entry_t item = {0};
    if (!card_score_validate(data, size, &item.score)) return STORE_INVALID;
    for (unsigned i = 0; i < library->count; ++i) {
        if (!strcmp(item.score.title, library->entries[i].score.title)) return STORE_DUPLICATE;
    }
    if (library->status == CATALOG_NO_FOLDER && mkdir(directory, 0755) && errno != EEXIST) {
        return STORE_IO_ERROR;
    }
    if (!store_new(directory, &item, data, size)) return STORE_IO_ERROR;
    library->entries[library->count++] = item;
    library->status = CATALOG_OK;
    return STORE_OK;
}
