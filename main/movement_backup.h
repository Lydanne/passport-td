#pragma once

#include "movement_log.h"

enum {
    MOVEMENT_BACKUP_HEADER_SIZE = 16,
    MOVEMENT_BACKUP_MAX_SIZE = MOVEMENT_BACKUP_HEADER_SIZE + 4 * MOVEMENT_CAPACITY,
};

// The backup stores timestamps in entry order, including same-second entries.
size_t movement_backup_size(const movement_log_t *log);
bool movement_backup_write(const movement_log_t *log, uint8_t *data, size_t size);
bool movement_backup_read(const uint8_t *data, size_t size, uint32_t *stamps,
                          unsigned capacity, unsigned *count);

typedef enum {
    MOVEMENT_BACKUP_MERGE_OK,
    MOVEMENT_BACKUP_MERGE_FULL,
    MOVEMENT_BACKUP_MERGE_NO_MEMORY,
} movement_backup_merge_t;

// Compact the backup in place to the entries missing from the local log.
// A timestamp present in both keeps the larger occurrence count.
movement_backup_merge_t movement_backup_missing(const movement_log_t *log, uint32_t *stamps,
                                                 unsigned count, unsigned *missing);
