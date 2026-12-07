#include "movement_backup.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static movement_log_t log;
static uint32_t roundtrip[MOVEMENT_CAPACITY];
static uint8_t automatic_bpm[MOVEMENT_CAPACITY];
static uint8_t data[MOVEMENT_BACKUP_MAX_SIZE];

static movement_backup_merge_t missing_manual(uint32_t *stamps, unsigned count, unsigned *missing)
{
    movement_backup_batch_t batch = {.stamps = stamps, .count = count};
    movement_backup_merge_t result = movement_backup_missing(&log, &batch);
    *missing = batch.count;
    return result;
}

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
    static const uint8_t legacy[] = {
        0x50, 0x41, 0x53, 0x53, 0x54, 0x44, 0x01, 0x00, 0x05, 0x00, 0x00, 0x00,
        0x54, 0x72, 0xd5, 0x09, 0xff, 0x75, 0x7a, 0x96, 0x00, 0x00, 0x00, 0x00,
        0xc2, 0x01, 0x00, 0x00, 0xc2, 0x01, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00,
    };
    assert(size == sizeof(legacy) && !memcmp(legacy, data, size));
    unsigned count;
    memset(automatic_bpm, 146, sizeof(automatic_bpm));
    assert(movement_backup_read(legacy, size, roundtrip, automatic_bpm, MOVEMENT_CAPACITY, &count));
    assert(count == sizeof(expected) / sizeof(*expected));
    assert(memcmp(roundtrip, expected, sizeof(expected)) == 0);
    for (unsigned i = 0; i < count; ++i) {
        assert(automatic_bpm[i] == 0);
    }

    // The HTTP receiver decodes into the same aligned heap allocation.
    void *buffer = malloc(size);
    assert(buffer);
    memcpy(buffer, data, size);
    assert(movement_backup_read(buffer, size, buffer, NULL, MOVEMENT_CAPACITY, &count));
    assert(memcmp(buffer, expected, sizeof(expected)) == 0);
    free(buffer);
}

static void rejects_invalid_backups(void)
{
    unsigned count = 0;
    size_t size = movement_backup_size(&log);
    assert(!movement_backup_read(data, size - 1, roundtrip, NULL, MOVEMENT_CAPACITY, &count));
    assert(!movement_backup_read(data, size + 1, roundtrip, NULL, MOVEMENT_CAPACITY, &count));
    assert(!movement_backup_read(data, size, roundtrip, NULL, 1, &count));
    data[6] = 3;
    assert(!movement_backup_read(data, size, roundtrip, NULL, MOVEMENT_CAPACITY, &count));
    data[6] = 1;
    data[size - 1] ^= 1;
    assert(!movement_backup_read(data, size, roundtrip, NULL, MOVEMENT_CAPACITY, &count));

    // Even a file with a valid CRC must contain supported timestamps.
    unsigned slot = movement_slot(log.last_sequence);
    uint32_t saved = log.slots[slot];
    log.slots[slot] = UINT32_MAX;
    assert(movement_backup_write(&log, data, size));
    assert(!movement_backup_read(data, size, roundtrip, NULL, MOVEMENT_CAPACITY, &count));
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
    assert(missing_manual(roundtrip, 7, &count) == MOVEMENT_BACKUP_MERGE_OK);
    assert(count == 4 && !memcmp(roundtrip, expected, sizeof(expected)));
    for (unsigned i = 0; i < count; ++i) {
        assert(movement_log_append(&log, roundtrip[i]));
    }
    memcpy(roundtrip, incoming, sizeof(incoming));
    assert(missing_manual(roundtrip, 7, &count) == MOVEMENT_BACKUP_MERGE_OK);
    assert(count == 0 && log.count == 7);
}

static void handles_empty_and_wrapped_full_logs(void)
{
    log = (movement_log_t){0};
    unsigned count;
    assert(movement_backup_write(&log, data, MOVEMENT_BACKUP_HEADER_SIZE));
    assert(movement_backup_read(data, MOVEMENT_BACKUP_HEADER_SIZE, roundtrip, NULL, 0, &count));
    assert(count == 0);
    for (uint32_t i = 0; i < MOVEMENT_CAPACITY + 5; ++i) {
        assert(movement_log_append(&log, i));
    }
    size_t size = MOVEMENT_BACKUP_HEADER_SIZE + 4 * MOVEMENT_CAPACITY;
    assert(movement_backup_size(&log) == size);
    assert(movement_backup_write(&log, data, size));
    assert(movement_backup_read(data, size, roundtrip, NULL, MOVEMENT_CAPACITY, &count));
    assert(count == MOVEMENT_CAPACITY);
    for (unsigned i = 0; i < count; ++i) {
        assert(roundtrip[i] == i + 5);
    }
    assert(missing_manual(roundtrip, count, &count) == MOVEMENT_BACKUP_MERGE_OK);
    assert(count == 0);
    roundtrip[0] = 0;
    assert(missing_manual(roundtrip, 1, &count) == MOVEMENT_BACKUP_MERGE_FULL);
    assert(!count && log.count == MOVEMENT_CAPACITY && log.last_sequence == MOVEMENT_CAPACITY + 5);
}

static void preserves_sources_and_merges_same_second_entries(void)
{
    log = (movement_log_t){0};
    assert(movement_log_append(&log, 40));
    assert(movement_log_append_record(&log, (movement_record_t){.stamp = 40, .automatic_bpm = 145}));
    assert(movement_log_append_record(&log, (movement_record_t){.stamp = 40, .automatic_bpm = 149}));
    assert(movement_log_append(&log, 41));
    size_t size = movement_backup_size(&log);
    assert(size == MOVEMENT_BACKUP_HEADER_SIZE + 4 * 4 + 2 * 4);
    assert(movement_backup_write(&log, data, size) && data[6] == 2);
    unsigned count;
    assert(!movement_backup_read(data, size, roundtrip, NULL, MOVEMENT_CAPACITY, &count));
    uint8_t *buffer = malloc(size + 4);
    assert(buffer);
    memcpy(buffer, data, size);
    movement_backup_batch_t batch = {.stamps = (uint32_t *)buffer, .automatic_bpm = buffer + size};
    assert(movement_backup_read(buffer, size, batch.stamps, batch.automatic_bpm, 4, &batch.count));
    const uint32_t stamps[] = {40, 40, 40, 41};
    const uint8_t rates[] = {0, 145, 149, 0};
    assert(batch.count == 4 && !memcmp(batch.stamps, stamps, sizeof(stamps)));
    assert(!memcmp(batch.automatic_bpm, rates, sizeof(rates)));

    log = (movement_log_t){0};
    assert(movement_log_append_record(&log, (movement_record_t){.stamp = 40, .automatic_bpm = 145}));
    assert(movement_backup_missing(&log, &batch) == MOVEMENT_BACKUP_MERGE_OK && batch.count == 3);
    assert(!batch.automatic_bpm[0] && batch.automatic_bpm[1] == 149 && !batch.automatic_bpm[2]);
    for (unsigned i = 0; i < batch.count; ++i) {
        movement_record_t record = {.stamp = batch.stamps[i], .automatic_bpm = batch.automatic_bpm[i]};
        assert(movement_log_append_record(&log, record));
    }
    assert(movement_backup_read(data, size, batch.stamps, batch.automatic_bpm, 4, &batch.count));
    assert(movement_backup_missing(&log, &batch) == MOVEMENT_BACKUP_MERGE_OK && batch.count == 0);
    free(buffer);

    log.automatic_bpm[movement_slot(1)] = 80;
    assert(movement_backup_write(&log, data, size));
    assert(!movement_backup_read(data, size, roundtrip, automatic_bpm, MOVEMENT_CAPACITY, &count));
}

static void handles_maximum_mixed_backup(void)
{
    log = (movement_log_t){0};
    for (uint32_t i = 0; i < MOVEMENT_CAPACITY; ++i) {
        assert(movement_log_append_record(&log, (movement_record_t){.stamp = i, .automatic_bpm = 145}));
    }
    assert(movement_backup_size(&log) == sizeof(data));
    assert(movement_backup_write(&log, data, sizeof(data)));
    unsigned count;
    assert(movement_backup_read(data, sizeof(data), roundtrip, automatic_bpm, MOVEMENT_CAPACITY, &count));
    assert(count == MOVEMENT_CAPACITY && automatic_bpm[count - 1] == 145 && roundtrip[count - 1] == count - 1);
}

int main(void)
{
    preserves_timestamps_and_entry_order();
    rejects_invalid_backups();
    merges_by_timestamp_occurrence();
    handles_empty_and_wrapped_full_logs();
    preserves_sources_and_merges_same_second_entries();
    handles_maximum_mixed_backup();
    puts("Movement backup legacy format, automatic fields and idempotent merge: PASS");
}
