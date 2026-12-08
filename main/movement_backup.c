#include "movement_backup.h"

#include <stdlib.h>
#include <string.h>

static const uint8_t magic[] = {'P', 'A', 'S', 'S', 'T', 'D'};
enum {
    TIMESTAMP_VERSION = 1, AUTOMATIC_VERSION = 2, MOTION_VERSION = 3, REVIEWED_VERSION = 4,
    DETAIL_ONLY_VERSION = 5, HEART_STATUS_VERSION = 6, HEART_ESTIMATED_VERSION = 7,
};
#define AUTOMATIC_FIELD UINT32_C(0xffffff00)
#define DETAIL_ONLY_FIELD UINT32_C(0xfffffe00)
#define HEART_STATUS_FIELD UINT32_C(0xfffff000)
#define HEART_STATUS_FIELD_MASK UINT32_C(0xfffff800)

static uint32_t read_u32(const uint8_t *in)
{
    return (uint32_t)in[0] | (uint32_t)in[1] << 8 |
           (uint32_t)in[2] << 16 | (uint32_t)in[3] << 24;
}

static void write_u32(uint8_t *out, uint32_t value)
{
    for (unsigned byte = 0; byte < 4; ++byte) {
        out[byte] = (uint8_t)(value >> (byte * 8));
    }
}

static uint32_t crc32(const uint8_t *data, size_t size)
{
    uint32_t crc = UINT32_MAX;
    for (size_t i = 0; i < size; ++i) {
        crc ^= data[i];
        for (unsigned bit = 0; bit < 8; ++bit) {
            crc = (crc >> 1) ^ ((crc & 1) ? UINT32_C(0xedb88320) : 0);
        }
    }
    return ~crc;
}

size_t movement_backup_size(const movement_log_t *log)
{
    size_t size = MOVEMENT_BACKUP_HEADER_SIZE + 4 * log->count;
    for (unsigned i = 0; i < log->count; ++i) {
        if (movement_record_is_heart(movement_log_newest(log, i))) {
            size += 4;
        }
    }
    return size;
}

bool movement_backup_write(const movement_log_t *log, uint8_t *data, size_t size)
{
    if (log->count > MOVEMENT_CAPACITY || size != movement_backup_size(log)) {
        return false;
    }
    uint8_t *payload = data + MOVEMENT_BACKUP_HEADER_SIZE;
    uint8_t *write = payload;
    memcpy(data, magic, sizeof(magic));
    data[6] = size > MOVEMENT_BACKUP_HEADER_SIZE + 4 * log->count ? AUTOMATIC_VERSION : TIMESTAMP_VERSION;
    data[7] = 0;
    write_u32(data + 8, log->count);
    for (unsigned i = 0; i < log->count; ++i) {
        movement_record_t record = movement_log_newest(log, log->count - 1 - i);
        if (movement_record_is_heart(record)) {
            uint32_t tag = record.detail_only ? DETAIL_ONLY_FIELD : AUTOMATIC_FIELD;
            uint16_t automatic = movement_record_automatic_data(record);
            if (record.heart_quality != MOVEMENT_HEART_QUALITY_UNSPECIFIED) {
                write_u32(write, HEART_STATUS_FIELD | automatic);
                uint8_t version = record.heart_quality == MOVEMENT_HEART_QUALITY_ESTIMATED
                    ? HEART_ESTIMATED_VERSION : HEART_STATUS_VERSION;
                if (data[6] < version) {
                    data[6] = version;
                }
            } else {
                write_u32(write, tag | (uint8_t)automatic);
            }
            if (record.detail_only && data[6] < DETAIL_ONLY_VERSION) {
                data[6] = DETAIL_ONLY_VERSION;
            } else if (record.movement_saved && data[6] < REVIEWED_VERSION) {
                data[6] = REVIEWED_VERSION;
            } else if (record.suspected_movement && data[6] < MOTION_VERSION) {
                data[6] = MOTION_VERSION;
            }
            write += 4;
        }
        write_u32(write, record.stamp);
        write += 4;
    }
    write_u32(data + 12, crc32(payload, size - MOVEMENT_BACKUP_HEADER_SIZE));
    return true;
}

bool movement_backup_read(const uint8_t *data, size_t size, uint32_t *stamps, uint16_t *automatic_data,
                          unsigned capacity, unsigned *count)
{
    if (size < MOVEMENT_BACKUP_HEADER_SIZE || size > MOVEMENT_BACKUP_MAX_SIZE ||
        memcmp(data, magic, sizeof(magic)) || data[7] ||
        data[6] < TIMESTAMP_VERSION || data[6] > HEART_ESTIMATED_VERSION) {
        return false;
    }
    const uint8_t version = data[6];
    bool tagged = version != TIMESTAMP_VERSION;
    uint32_t entries = read_u32(data + 8);
    size_t payload_size = size - MOVEMENT_BACKUP_HEADER_SIZE;
    if (entries > MOVEMENT_CAPACITY || entries > capacity ||
        payload_size < 4 * entries || payload_size > (tagged ? 8 : 4) * entries) {
        return false;
    }
    const uint8_t *payload = data + MOVEMENT_BACKUP_HEADER_SIZE;
    if (crc32(payload, payload_size) != read_u32(data + 12)) {
        return false;
    }
    // The destination may start at the input buffer. Decoded entries are
    // written behind the portion of the payload still being read.
    size_t offset = 0;
    for (unsigned i = 0; i < entries; ++i) {
        if (payload_size - offset < 4) {
            return false;
        }
        uint32_t stamp = read_u32(payload + offset);
        uint16_t automatic = 0;
        offset += 4;
        uint32_t tag = stamp & AUTOMATIC_FIELD;
        bool detail_only = version >= DETAIL_ONLY_VERSION && tag == DETAIL_ONLY_FIELD;
        bool heart_status = version >= HEART_STATUS_VERSION && (stamp & HEART_STATUS_FIELD_MASK) == HEART_STATUS_FIELD;
        if (tagged && (tag == AUTOMATIC_FIELD || detail_only || heart_status)) {
            automatic = heart_status ? (uint16_t)(stamp & ~HEART_STATUS_FIELD_MASK) : (uint8_t)stamp;
            if (!automatic_data || !automatic || payload_size - offset < 4) {
                return false;
            }
            if (detail_only) {
                automatic |= MOVEMENT_RECORD_DETAIL_ONLY;
            }
            stamp = read_u32(payload + offset);
            offset += 4;
        }
        movement_record_t record = movement_record_from_data(stamp, automatic);
        bool has_heart_status = record.heart_quality != MOVEMENT_HEART_QUALITY_UNSPECIFIED;
        if (!movement_record_valid(record) || (record.suspected_movement && version < MOTION_VERSION) ||
            (record.movement_saved && version < REVIEWED_VERSION) || has_heart_status != heart_status ||
            (record.heart_quality == MOVEMENT_HEART_QUALITY_ESTIMATED && version < HEART_ESTIMATED_VERSION)) {
            return false;
        }
        stamps[i] = stamp;
        if (automatic_data) {
            automatic_data[i] = automatic;
        }
    }
    if (offset != payload_size) {
        return false;
    }
    *count = entries;
    return true;
}

static int compare_keys(const void *a, const void *b)
{
    uint64_t left = *(const uint64_t *)a;
    uint64_t right = *(const uint64_t *)b;
    return (left > right) - (left < right);
}

static unsigned key_lower_bound(const uint64_t *sorted, unsigned count, uint64_t key)
{
    unsigned first = 0;
    while (first < count) {
        unsigned mid = first + (count - first) / 2;
        if (sorted[mid] < key) {
            first = mid + 1;
        } else {
            count = mid;
        }
    }
    return first;
}

static uint64_t match_key(uint32_t stamp, uint16_t automatic_data)
{
    // Reimporting an earlier backup must preserve the local review decision.
    movement_record_t record = movement_record_from_data(stamp, automatic_data);
    record.movement_saved = false;
    record.detail_only = false;
    if (record.heart_quality != MOVEMENT_HEART_QUALITY_MISSING) {
        record.heart_quality = MOVEMENT_HEART_QUALITY_UNSPECIFIED;
    }
    return (uint64_t)stamp << 8 | movement_record_automatic_data(record);
}

movement_backup_merge_t movement_backup_missing(const movement_log_t *log, movement_backup_batch_t *batch)
{
    unsigned count = batch->count;
    batch->count = 0;
    uint32_t *stamps = batch->stamps;
    uint16_t *automatic = batch->automatic_data;
    if (!count || !log->count) {
        if (count > MOVEMENT_CAPACITY) {
            return MOVEMENT_BACKUP_MERGE_FULL;
        }
        batch->count = count;
        return MOVEMENT_BACKUP_MERGE_OK;
    }

    uint64_t *sorted = malloc(log->count * sizeof(*sorted));
    uint16_t *matched = calloc(log->count, sizeof(*matched));
    if (!sorted || !matched) {
        free(sorted);
        free(matched);
        return MOVEMENT_BACKUP_MERGE_NO_MEMORY;
    }
    for (unsigned i = 0; i < log->count; ++i) {
        movement_record_t record = movement_log_newest(log, i);
        sorted[i] = match_key(record.stamp, movement_record_automatic_data(record));
    }
    qsort(sorted, log->count, sizeof(*sorted), compare_keys);

    unsigned added = 0;
    for (unsigned i = 0; i < count; ++i) {
        uint32_t stamp = stamps[i];
        uint64_t key = match_key(stamp, automatic ? automatic[i] : 0);
        unsigned first = key_lower_bound(sorted, log->count, key);
        if (first < log->count) {
            unsigned next = first + matched[first];
            if (next < log->count && sorted[next] == key) {
                ++matched[first];
                continue;
            }
        }
        stamps[added] = stamp;
        if (automatic) {
            automatic[added] = automatic[i];
        }
        ++added;
    }
    free(matched);
    free(sorted);

    if (added > MOVEMENT_CAPACITY - log->count || added > UINT32_MAX - log->last_sequence) {
        return MOVEMENT_BACKUP_MERGE_FULL;
    }
    batch->count = added;
    return MOVEMENT_BACKUP_MERGE_OK;
}
