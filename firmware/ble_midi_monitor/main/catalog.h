#pragma once

#include "card_score.h"

enum { CATALOG_LIMIT = 32, CATALOG_FILE_LIMIT = 64 };

typedef enum {
    CATALOG_OK, CATALOG_NO_CARD, CATALOG_NO_FOLDER,
    CATALOG_EMPTY, CATALOG_INVALID, CATALOG_IO_ERROR
} catalog_status_t;

typedef struct {
    char filename[97];
    card_score_t score;
} catalog_entry_t;

typedef struct {
    catalog_status_t status;
    unsigned count, skipped;
    bool truncated;
    catalog_entry_t entries[CATALOG_LIMIT];
} catalog_t;

// directory is the scores folder on an already mounted volume. No files stay open.
// Keep the output off the task stack. An I/O error invalidates the entire snapshot.
void catalog_scan(const char *directory, catalog_t *out);
