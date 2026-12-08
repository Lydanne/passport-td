#pragma once

#include "movement_log.h"

enum {
    MOVEMENT_BACKUP_HEADER_SIZE = 16,
    MOVEMENT_BACKUP_MAX_SIZE = MOVEMENT_BACKUP_HEADER_SIZE + 8 * MOVEMENT_CAPACITY,
};

typedef struct {
    uint32_t *stamps;
    uint16_t *automatic_data;
    unsigned count;
} movement_backup_batch_t;

// Manual entries use the original timestamp encoding. Mixed backups add an
// optional field to each automatic entry, preserving entry order.
size_t movement_backup_size(const movement_log_t *log);
bool movement_backup_write(const movement_log_t *log, uint8_t *data, size_t size);
bool movement_backup_read(const uint8_t *data, size_t size, uint32_t *stamps, uint16_t *automatic_data,
                          unsigned capacity, unsigned *count);

typedef enum {
    MOVEMENT_BACKUP_MERGE_OK,
    MOVEMENT_BACKUP_MERGE_FULL,
    MOVEMENT_BACKUP_MERGE_NO_MEMORY,
} movement_backup_merge_t;

// Compact the backup in place to the entries missing from the local log.
// Matching uses timestamp, BPM and candidate flag. Local review decisions are preserved.
// Matching entries keep the larger occurrence count.
movement_backup_merge_t movement_backup_missing(const movement_log_t *log, movement_backup_batch_t *batch);
