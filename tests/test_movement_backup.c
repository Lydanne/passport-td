#include "movement_backup.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static movement_log_t log;
static uint32_t roundtrip[MOVEMENT_CAPACITY];
static uint8_t data[MOVEMENT_BACKUP_MAX_SIZE];

static void preserves_timestamps_and_entry_order(void)
{
    movement_date_t date = {.year = 2099, .month = 12, .day = 31, .hour = 23,
                            .minute = 59, .second = 59};
    uint32_t last;
    assert(movement_date_encode(date, &last));
    const uint32_t expected[] = {last, 0, 450, 450, 2};
    for (unsigned i = 0; i < sizeof(expected) / sizeof(*expected); ++i) {
        assert(movement_log_append(&log, expected[i]));
    }

    size_t size = movement_backup_size(&log);
    assert(movement_backup_write(&log, data, size));
    unsigned count;
    assert(movement_backup_read(data, size, roundtrip, MOVEMENT_CAPACITY, &count));
    assert(count == sizeof(expected) / sizeof(*expected));
    assert(memcmp(roundtrip, expected, sizeof(expected)) == 0);

    // The HTTP receiver decodes into the same aligned heap allocation.
    void *buffer = malloc(size);
    assert(buffer);
    memcpy(buffer, data, size);
    assert(movement_backup_read(buffer, size, buffer, MOVEMENT_CAPACITY, &count));
    assert(memcmp(buffer, expected, sizeof(expected)) == 0);
    free(buffer);
}

static void rejects_invalid_backups(void)
{
    unsigned count = 0;
    size_t size = movement_backup_size(&log);
    assert(!movement_backup_read(data, size - 1, roundtrip, MOVEMENT_CAPACITY, &count));
    assert(!movement_backup_read(data, size + 1, roundtrip, MOVEMENT_CAPACITY, &count));
    assert(!movement_backup_read(data, size, roundtrip, 1, &count));
    ++data[6];
    assert(!movement_backup_read(data, size, roundtrip, MOVEMENT_CAPACITY, &count));
    --data[6];
    data[size - 1] ^= 1;
    assert(!movement_backup_read(data, size, roundtrip, MOVEMENT_CAPACITY, &count));

    // Even a file with a valid CRC must contain supported timestamps.
    unsigned slot = movement_slot(log.last_sequence);
    uint32_t saved = log.slots[slot];
    log.slots[slot] = UINT32_MAX;
    assert(movement_backup_write(&log, data, size));
    assert(!movement_backup_read(data, size, roundtrip, MOVEMENT_CAPACITY, &count));
    log.slots[slot] = saved;
}

static void merges_by_timestamp_occurrence(void)
{
    log = (movement_log_t){0};
    assert(movement_log_append(&log, 40));
    assert(movement_log_append(&log, 30));
    assert(movement_log_append(&log, 40));
    const uint32_t incoming[] = {10, 40, 40, 30, 40, 20, 10};
    const uint32_t expected[] = {10, 40, 20, 10};
    memcpy(roundtrip, incoming, sizeof(incoming));
    unsigned count;
    assert(movement_backup_missing(&log, roundtrip, 7, &count) == MOVEMENT_BACKUP_MERGE_OK);
    assert(count == 4 && !memcmp(roundtrip, expected, sizeof(expected)));
    for (unsigned i = 0; i < count; ++i) {
        assert(movement_log_append(&log, roundtrip[i]));
    }
    memcpy(roundtrip, incoming, sizeof(incoming));
    assert(movement_backup_missing(&log, roundtrip, 7, &count) == MOVEMENT_BACKUP_MERGE_OK);
    assert(count == 0 && log.count == 7);
}

static void handles_empty_and_wrapped_full_logs(void)
{
    log = (movement_log_t){0};
    unsigned count;
    assert(movement_backup_write(&log, data, MOVEMENT_BACKUP_HEADER_SIZE));
    assert(movement_backup_read(data, MOVEMENT_BACKUP_HEADER_SIZE, roundtrip, 0, &count));
    assert(count == 0);
    for (uint32_t i = 0; i < MOVEMENT_CAPACITY + 5; ++i) {
        assert(movement_log_append(&log, i));
    }
    assert(movement_backup_size(&log) == sizeof(data));
    assert(movement_backup_write(&log, data, sizeof(data)));
    assert(movement_backup_read(data, sizeof(data), roundtrip, MOVEMENT_CAPACITY, &count));
    assert(count == MOVEMENT_CAPACITY);
    for (unsigned i = 0; i < count; ++i) {
        assert(roundtrip[i] == i + 5);
    }
    assert(movement_backup_missing(&log, roundtrip, count, &count) == MOVEMENT_BACKUP_MERGE_OK);
    assert(count == 0);
    roundtrip[0] = 0;
    assert(movement_backup_missing(&log, roundtrip, 1, &count) == MOVEMENT_BACKUP_MERGE_FULL);
    assert(!count && log.count == MOVEMENT_CAPACITY && log.last_sequence == MOVEMENT_CAPACITY + 5);
}

int main(void)
{
    preserves_timestamps_and_entry_order();
    rejects_invalid_backups();
    merges_by_timestamp_occurrence();
    handles_empty_and_wrapped_full_logs();
    puts("Movement backup format and idempotent merge: PASS");
}
