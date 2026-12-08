#include "movement_store.h"
#include "movement_heart.h"

#include <inttypes.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs.h"
#include "nvs_flash.h"

#define STORE_PARTITION "movement"
#define STORE_NAMESPACE "journal_v1"
#define IMPORT_KEY "pending_import"
#define CLEAR_KEY "pending_clear2"
#define LEGACY_CLEAR_KEY "pending_clear"
#define DELETE_AUTOMATIC_KEY "pending_delauto"
#define CLEAR_HEART_KEY "clear_heart"
#define LEGACY_DELETE_RECORD_KEY "pending_delone"
#define DELETE_RECORD_KEY "pending_delone2"
#define SAVE_MOVEMENT_KEY "save_movement"
#define LEGACY_SETTINGS_KEY "settings"
#define SETTINGS_V3_KEY "settings_v3"
#define SETTINGS_V4_KEY "settings_v4"
#define SETTINGS_V5_KEY "settings_v5"
#define SETTINGS_KEY "settings_v6"
#define HEART_KEY "heart_v1"

enum { SETTINGS_VERSION_LEGACY = 1, SETTINGS_VERSION_WITH_GUARD = 2, SETTINGS_GUARD_DISABLED = 0x80 };
enum { MOTION_FLAGS_PER_KEY = 32, DELETE_MAX_MOVED = (MOVEMENT_CAPACITY - 1) / 2 };

typedef struct {
    uint16_t hourly_reference;
    uint16_t daily_reference;
    uint8_t theme;
    uint8_t volume;
    uint8_t brightness;
    uint8_t flags;
} stored_settings_v3_t;

typedef struct {
    stored_settings_v3_t base;
    uint8_t heart_movement_min_bpm;
    uint8_t heart_analysis_rate; // Reserved and zero in V4.
    uint8_t heart_min_coverage_seconds;
    uint8_t reserved;
} stored_settings_t;

enum { SETTINGS_V5_SIZE = offsetof(stored_settings_t, heart_min_coverage_seconds) };
_Static_assert(sizeof(stored_settings_v3_t) == 8, "V3 settings storage layout must be stable");
_Static_assert(SETTINGS_V5_SIZE == 10 && sizeof(stored_settings_t) == 12,
               "V4, V5 and V6 settings storage layouts must be stable");

typedef struct {
    uint32_t before;
    uint32_t count;
} pending_import_t;

typedef struct {
    uint32_t first;
    uint32_t count;
} pending_clear_t;

typedef struct {
    uint32_t first;
    uint32_t original_count;
    uint32_t manual_stamps[];
} pending_delete_automatic_t;

typedef struct {
    uint32_t first;
    uint32_t original_count;
    uint32_t stamps[]; // Followed by the retained entries' automatic bytes.
} pending_clear_heart_t;

typedef struct {
    uint32_t first; // First destination sequence.
    uint32_t edge; // Slot left empty by compaction.
    uint32_t stamps[]; // Followed by packed automatic fields, one per timestamp.
} pending_delete_record_t;

static nvs_handle_t s_store;

static esp_err_t write_record(uint32_t sequence, movement_record_t record);

static void record_key(char key[5], uint32_t sequence)
{
    snprintf(key, 5, "f%03x", movement_slot(sequence));
}

static esp_err_t write_timestamp(uint32_t sequence, uint32_t stamp)
{
    char key[5];
    record_key(key, sequence);
    return nvs_set_u64(s_store, key, (uint64_t)sequence << 32 | stamp);
}

static void automatic_key(char key[10], uint32_t sequence)
{
    // The full sequence keeps a staged marker separate from the old occupant
    // of the same ring slot until its new timestamp is durable.
    snprintf(key, 10, "a%08" PRIx32, sequence);
}

static esp_err_t erase_optional(const char *key)
{
    esp_err_t error = nvs_erase_key(s_store, key);
    return error == ESP_ERR_NVS_NOT_FOUND ? ESP_OK : error;
}

static void motion_key(char key[10], char prefix, uint32_t group)
{
    // Packed U32 record flags leave the original U8 BPM entries readable and
    // reserve enough Flash for a full journal even when every estimate is marked.
    snprintf(key, 10, "%c%08" PRIx32, prefix, group);
}

static esp_err_t update_motion_flags(char prefix, uint32_t group, uint32_t mask, bool marked)
{
    char key[10];
    motion_key(key, prefix, group);
    uint32_t flags = 0;
    esp_err_t error = nvs_get_u32(s_store, key, &flags);
    if (error != ESP_OK && error != ESP_ERR_NVS_NOT_FOUND) {
        return error;
    }
    uint32_t updated = marked ? flags | mask : flags & ~mask;
    if (updated == flags) {
        return ESP_OK;
    }
    return updated ? nvs_set_u32(s_store, key, updated) : erase_optional(key);
}

static esp_err_t set_motion_flag(char prefix, uint32_t sequence, bool marked)
{
    uint32_t index = sequence - 1;
    return update_motion_flags(prefix, index / MOTION_FLAGS_PER_KEY,
                               UINT32_C(1) << (index % MOTION_FLAGS_PER_KEY), marked);
}

static esp_err_t write_record_flags(uint32_t sequence, movement_record_t record)
{
    const struct { char prefix; bool marked; } flags[] = {
        {'m', record.suspected_movement},
        {'p', record.movement_saved},
        {'h', record.detail_only},
        {'q', record.heart_quality == MOVEMENT_HEART_QUALITY_MEASURED},
        {'i', record.heart_quality == MOVEMENT_HEART_QUALITY_INFERRED},
        {'e', record.heart_quality == MOVEMENT_HEART_QUALITY_ESTIMATED},
    };
    for (unsigned i = 0; i < sizeof(flags) / sizeof(flags[0]); ++i) {
        esp_err_t error = set_motion_flag(flags[i].prefix, sequence, flags[i].marked);
        if (error != ESP_OK) {
            return error;
        }
    }
    return ESP_OK;
}

static esp_err_t erase_automatic(uint32_t sequence)
{
    char key[10];
    automatic_key(key, sequence);
    esp_err_t error = erase_optional(key);
    return error == ESP_OK ? write_record_flags(sequence, (movement_record_t){0}) : error;
}

static esp_err_t restore_record(movement_log_t *log, movement_restore_t *restore,
                                const nvs_entry_info_t *entry, const pending_import_t *pending)
{
    uint64_t value;
    esp_err_t error = nvs_get_u64(s_store, entry->key, &value);
    if (error != ESP_OK) {
        return error;
    }
    uint32_t sequence = value >> 32;
    uint32_t stamp = (uint32_t)value;
    if (!sequence) {
        return ESP_ERR_INVALID_STATE;
    }
    char key[5];
    record_key(key, sequence);
    if (strcmp(key, entry->key) != 0) {
        return ESP_ERR_INVALID_STATE;
    }
    if (pending->count && sequence > pending->before) {
        return sequence - pending->before <= pending->count ? ESP_OK : ESP_ERR_INVALID_STATE;
    }
    return movement_restore_add(log, restore, sequence, stamp) ? ESP_OK : ESP_ERR_INVALID_STATE;
}

static esp_err_t read_pending_import(pending_import_t *pending)
{
    size_t size = sizeof(*pending);
    esp_err_t error = nvs_get_blob(s_store, IMPORT_KEY, pending, &size);
    if (error == ESP_ERR_NVS_NOT_FOUND) {
        return ESP_OK;
    }
    if (error != ESP_OK) {
        return error;
    }
    return size == sizeof(*pending) && pending->count && pending->count <= MOVEMENT_CAPACITY &&
           pending->count <= UINT32_MAX - pending->before ? ESP_OK : ESP_ERR_INVALID_STATE;
}

static esp_err_t restore_automatic(movement_log_t *log)
{
    uint32_t first = log->count ? log->last_sequence - log->count + 1 : 0;
    nvs_iterator_t iterator = NULL;
    bool removed = false;
    unsigned scanned = 0;
    esp_err_t error = nvs_entry_find_in_handle(s_store, NVS_TYPE_U8, &iterator);
    while (error == ESP_OK) {
        nvs_entry_info_t entry;
        error = nvs_entry_info(iterator, &entry);
        if (error != ESP_OK) {
            break;
        }
        if (entry.key[0] == 'a' && strlen(entry.key) == 9) {
            uint32_t sequence = (uint32_t)strtoul(entry.key + 1, NULL, 16);
            char key[10];
            automatic_key(key, sequence);
            if (!sequence || strcmp(key, entry.key) != 0) {
                error = ESP_ERR_INVALID_STATE;
                break;
            }
            if (!log->count || sequence < first || sequence > log->last_sequence) {
                // Erasing the current scalar leaves the iterator's next position valid.
                error = erase_optional(key);
                removed = true;
            } else {
                uint8_t bpm;
                error = nvs_get_u8(s_store, key, &bpm);
                if (error == ESP_ERR_NVS_NOT_FOUND) {
                    error = ESP_ERR_INVALID_STATE;
                }
                if (error == ESP_OK) {
                    if (bpm != MOVEMENT_RECORD_NO_SIGNAL_DATA &&
                        (bpm < MOVEMENT_HEART_MIN_BPM || bpm > MOVEMENT_HEART_MAX_BPM)) {
                        error = ESP_ERR_INVALID_STATE;
                    } else {
                        log->automatic_data[movement_slot(sequence)] = bpm;
                    }
                }
            }
            if (error != ESP_OK) {
                break;
            }
        }
        if (++scanned % 32 == 0) {
            vTaskDelay(1);
        }
        error = nvs_entry_next(&iterator);
    }
    nvs_release_iterator(iterator);
    if (error == ESP_ERR_NVS_NOT_FOUND) {
        return removed ? nvs_commit(s_store) : ESP_OK;
    }
    return error;
}

static esp_err_t restore_motion_flags(movement_log_t *log)
{
    uint32_t first = log->count ? log->last_sequence - log->count + 1 : 0;
    nvs_iterator_t iterator = NULL;
    bool removed = false;
    unsigned scanned = 0;
    esp_err_t error = nvs_entry_find_in_handle(s_store, NVS_TYPE_U32, &iterator);
    while (error == ESP_OK) {
        nvs_entry_info_t entry;
        error = nvs_entry_info(iterator, &entry);
        if (error != ESP_OK) {
            break;
        }
        char prefix = entry.key[0];
        if ((prefix == 'm' || prefix == 'p' || prefix == 'h' || prefix == 'q' || prefix == 'i' || prefix == 'e') &&
            strlen(entry.key) == 9) {
            uint32_t group = (uint32_t)strtoul(entry.key + 1, NULL, 16);
            char key[10];
            motion_key(key, prefix, group);
            if (group > (UINT32_MAX - 1) / MOTION_FLAGS_PER_KEY || strcmp(key, entry.key)) {
                error = ESP_ERR_INVALID_STATE;
                break;
            }
            uint64_t start = (uint64_t)group * MOTION_FLAGS_PER_KEY + 1;
            if (!log->count || start > log->last_sequence || start + MOTION_FLAGS_PER_KEY - 1 < first) {
                error = erase_optional(key);
                removed = true;
            } else {
                uint32_t flags;
                error = nvs_get_u32(s_store, key, &flags);
                if (error != ESP_OK) {
                    error = error == ESP_ERR_NVS_NOT_FOUND ? ESP_ERR_INVALID_STATE : error;
                    break;
                }
                for (unsigned bit = 0; bit < MOTION_FLAGS_PER_KEY; ++bit) {
                    uint64_t sequence = start + bit;
                    if ((flags & (UINT32_C(1) << bit)) && sequence >= first && sequence <= log->last_sequence) {
                        unsigned slot = movement_slot((uint32_t)sequence);
                        movement_record_t record = movement_record_from_data(0, log->automatic_data[slot]);
                        if (record.automatic_bpm) {
                            record.detail_only |= prefix == 'h';
                            record.suspected_movement |= prefix == 'm' || prefix == 'p';
                            record.movement_saved |= prefix == 'p';
                            if (prefix == 'e') {
                                record.heart_quality = MOVEMENT_HEART_QUALITY_ESTIMATED;
                            } else if (prefix == 'i' && record.heart_quality != MOVEMENT_HEART_QUALITY_ESTIMATED) {
                                record.heart_quality = MOVEMENT_HEART_QUALITY_INFERRED;
                            } else if (prefix == 'q' && record.heart_quality == MOVEMENT_HEART_QUALITY_UNSPECIFIED) {
                                record.heart_quality = MOVEMENT_HEART_QUALITY_MEASURED;
                            }
                            log->automatic_data[slot] = movement_record_automatic_data(record);
                        }
                    }
                }
            }
            if (error != ESP_OK) {
                break;
            }
        }
        if (++scanned % 32 == 0) {
            vTaskDelay(1);
        }
        error = nvs_entry_next(&iterator);
    }
    nvs_release_iterator(iterator);
    return error == ESP_ERR_NVS_NOT_FOUND ? (removed ? nvs_commit(s_store) : ESP_OK) : error;
}

static esp_err_t erase_marker(const char *key)
{
    esp_err_t error = nvs_erase_key(s_store, key);
    return error == ESP_OK ? nvs_commit(s_store) : error;
}

static esp_err_t finish_save_movement(movement_log_t *log, uint32_t through)
{
    if (!log->count || through != log->last_sequence) {
        return ESP_ERR_INVALID_STATE;
    }
    uint32_t group = 0;
    uint32_t mask = 0;
    for (unsigned remaining = log->count; remaining > 0; --remaining) {
        unsigned index = remaining - 1;
        if (!movement_record_pending(movement_log_newest(log, index))) {
            continue;
        }
        uint32_t bit_index = through - index - 1;
        uint32_t next_group = bit_index / MOTION_FLAGS_PER_KEY;
        if (mask && next_group != group) {
            esp_err_t error = update_motion_flags('p', group, mask, true);
            if (error != ESP_OK) {
                return error;
            }
            vTaskDelay(1);
            mask = 0;
        }
        group = next_group;
        mask |= UINT32_C(1) << (bit_index % MOTION_FLAGS_PER_KEY);
    }
    esp_err_t error = mask ? update_motion_flags('p', group, mask, true) : ESP_OK;
    if (error == ESP_OK) {
        error = nvs_commit(s_store);
    }
    if (error == ESP_OK) {
        error = erase_marker(SAVE_MOVEMENT_KEY);
    }
    if (error != ESP_OK) {
        return error;
    }

    for (unsigned i = 0; i < log->count; ++i) {
        movement_record_t record = movement_log_newest(log, i);
        if (movement_record_pending(record)) {
            record.movement_saved = true;
            log->automatic_data[movement_slot(through - i)] = movement_record_automatic_data(record);
        }
    }
    return ESP_OK;
}

static esp_err_t recover_save_movement(movement_log_t *log)
{
    uint32_t through;
    esp_err_t error = nvs_get_u32(s_store, SAVE_MOVEMENT_KEY, &through);
    if (error == ESP_ERR_NVS_NOT_FOUND) {
        return ESP_OK;
    }
    return error == ESP_OK ? finish_save_movement(log, through) : error;
}

esp_err_t movement_store_save_movement(movement_log_t *log, uint32_t through)
{
    if (!log->count || through != log->last_sequence) {
        return ESP_ERR_INVALID_STATE;
    }
    // Complete the confirmed batch on next boot if power fails between group writes.
    esp_err_t error = nvs_set_u32(s_store, SAVE_MOVEMENT_KEY, through);
    if (error == ESP_OK) {
        error = nvs_commit(s_store);
    }
    return error == ESP_OK ? finish_save_movement(log, through) : error;
}

static esp_err_t rollback_import(const pending_import_t *pending)
{
    for (uint32_t i = 0; i < pending->count; ++i) {
        uint32_t sequence = pending->before + 1 + i;
        char key[5];
        uint64_t value;
        record_key(key, sequence);
        esp_err_t error = nvs_get_u64(s_store, key, &value);
        if (error == ESP_OK) {
            if ((value >> 32) != sequence) {
                return ESP_ERR_INVALID_STATE;
            }
            error = nvs_erase_key(s_store, key);
        }
        if (error != ESP_OK && error != ESP_ERR_NVS_NOT_FOUND) {
            return error;
        }
        error = erase_automatic(sequence);
        if (error != ESP_OK) {
            return error;
        }
        if ((i + 1) % 32 == 0) {
            vTaskDelay(1);
        }
    }
    esp_err_t error = nvs_commit(s_store);
    return error == ESP_OK ? erase_marker(IMPORT_KEY) : error;
}

static esp_err_t finish_clear(const pending_clear_t *pending, bool legacy_marker)
{
    for (uint32_t i = 0; i < pending->count; ++i) {
        char key[5];
        record_key(key, pending->first + i);
        esp_err_t error = erase_optional(key);
        if (error == ESP_OK) {
            error = erase_automatic(pending->first + i);
        }
        if (error != ESP_OK) {
            return error;
        }
        if ((i + 1) % 32 == 0) {
            vTaskDelay(1);
        }
    }
    esp_err_t error = legacy_marker ? ESP_OK : erase_optional(HEART_KEY);
    if (error == ESP_OK) {
        error = nvs_commit(s_store);
    }
    return error == ESP_OK ? erase_marker(legacy_marker ? LEGACY_CLEAR_KEY : CLEAR_KEY) : error;
}

static esp_err_t recover_clear(movement_log_t *log)
{
    pending_clear_t pending = {0};
    size_t size = sizeof(pending);
    esp_err_t error = nvs_get_blob(s_store, CLEAR_KEY, &pending, &size);
    bool legacy_marker = error == ESP_ERR_NVS_NOT_FOUND;
    if (legacy_marker) {
        size = sizeof(pending);
        error = nvs_get_blob(s_store, LEGACY_CLEAR_KEY, &pending, &size);
    }
    if (error == ESP_ERR_NVS_NOT_FOUND) {
        return ESP_OK;
    }
    if (error != ESP_OK) {
        return error;
    }
    if (size != sizeof(pending) || !pending.first || !pending.count ||
        pending.count > MOVEMENT_CAPACITY || pending.count - 1 > UINT32_MAX - pending.first) {
        return ESP_ERR_INVALID_STATE;
    }
    memset(log, 0, sizeof(*log));
    return finish_clear(&pending, legacy_marker);
}

static esp_err_t finish_delete_automatic(const pending_delete_automatic_t *pending, unsigned kept)
{
    // The durable snapshot supplies every manual timestamp even if a previous
    // attempt overwrote some source slots before losing power.
    for (unsigned i = 0; i < pending->original_count; ++i) {
        uint32_t sequence = pending->first + i;
        esp_err_t error;
        if (i < kept) {
            error = write_timestamp(sequence, pending->manual_stamps[i]);
        } else {
            char key[5];
            record_key(key, sequence);
            error = erase_optional(key);
        }
        if (error == ESP_OK) {
            error = erase_automatic(sequence);
        }
        if (error != ESP_OK) {
            return error;
        }
        if ((i + 1) % 32 == 0) {
            vTaskDelay(1);
        }
    }
    esp_err_t error = movement_store_remove_legacy_automatic();
    return error == ESP_OK ? erase_marker(DELETE_AUTOMATIC_KEY) : error;
}

static esp_err_t recover_delete_automatic(void)
{
    size_t size = 0;
    esp_err_t error = nvs_get_blob(s_store, DELETE_AUTOMATIC_KEY, NULL, &size);
    if (error == ESP_ERR_NVS_NOT_FOUND) {
        return ESP_OK;
    }
    if (error != ESP_OK) {
        return error;
    }
    const size_t header = sizeof(pending_delete_automatic_t);
    if (size < header || size > header + sizeof(uint32_t) * MOVEMENT_CAPACITY ||
        (size - header) % sizeof(uint32_t) != 0) {
        return ESP_ERR_INVALID_STATE;
    }
    pending_delete_automatic_t *pending = malloc(size);
    if (!pending) {
        return ESP_ERR_NO_MEM;
    }
    unsigned kept = (size - header) / sizeof(uint32_t);
    size_t read_size = size;
    error = nvs_get_blob(s_store, DELETE_AUTOMATIC_KEY, pending, &read_size);
    if (error == ESP_OK && (read_size != size || !pending->first ||
                            pending->original_count > MOVEMENT_CAPACITY ||
                            kept >= pending->original_count ||
                            pending->original_count - 1 > UINT32_MAX - pending->first)) {
        error = ESP_ERR_INVALID_STATE;
    }
    for (unsigned i = 0; i < kept && error == ESP_OK; ++i) {
        if (!movement_stamp_valid(pending->manual_stamps[i])) {
            error = ESP_ERR_INVALID_STATE;
        }
    }
    if (error == ESP_OK) {
        error = finish_delete_automatic(pending, kept);
    }
    free(pending);
    return error;
}

static esp_err_t rewrite_record(uint32_t sequence, movement_record_t record)
{
    esp_err_t error = movement_record_is_heart(record) ? ESP_OK : erase_automatic(sequence);
    return error == ESP_OK ? write_record(sequence, record) : error;
}

static size_t clear_heart_size(unsigned kept)
{
    return sizeof(pending_clear_heart_t) + kept * (sizeof(uint32_t) + sizeof(uint8_t));
}

static movement_record_t cleared_heart_record(const pending_clear_heart_t *pending, unsigned kept, unsigned index)
{
    const uint8_t *data = (const uint8_t *)(pending->stamps + kept);
    uint16_t flags = data[index] ? MOVEMENT_RECORD_DETAIL_ONLY : 0;
    return movement_record_from_data(pending->stamps[index], data[index] | flags);
}

static esp_err_t finish_clear_heart(const pending_clear_heart_t *pending, unsigned kept)
{
    for (unsigned i = 0; i < pending->original_count; ++i) {
        uint32_t sequence = pending->first + i;
        esp_err_t error;
        if (i < kept) {
            error = rewrite_record(sequence, cleared_heart_record(pending, kept, i));
        } else {
            char key[5];
            record_key(key, sequence);
            error = erase_optional(key);
            if (error == ESP_OK) {
                error = erase_automatic(sequence);
            }
        }
        if (error != ESP_OK) {
            return error;
        }
        if ((i + 1) % 32 == 0) {
            vTaskDelay(1);
        }
    }
    esp_err_t error = movement_store_remove_legacy_automatic();
    return error == ESP_OK ? erase_marker(CLEAR_HEART_KEY) : error;
}

static esp_err_t recover_clear_heart(void)
{
    size_t size = 0;
    esp_err_t error = nvs_get_blob(s_store, CLEAR_HEART_KEY, NULL, &size);
    if (error == ESP_ERR_NVS_NOT_FOUND) {
        return ESP_OK;
    }
    if (error != ESP_OK) {
        return error;
    }
    if (size < clear_heart_size(0) || size > clear_heart_size(MOVEMENT_CAPACITY)) {
        return ESP_ERR_INVALID_STATE;
    }
    unsigned kept = (size - clear_heart_size(0)) / (sizeof(uint32_t) + sizeof(uint8_t));
    if (size != clear_heart_size(kept)) {
        return ESP_ERR_INVALID_STATE;
    }
    pending_clear_heart_t *pending = malloc(size);
    if (!pending) {
        return ESP_ERR_NO_MEM;
    }
    size_t read_size = size;
    error = nvs_get_blob(s_store, CLEAR_HEART_KEY, pending, &read_size);
    if (error == ESP_OK && (read_size != size || !pending->first || !pending->original_count ||
                            pending->original_count > MOVEMENT_CAPACITY || kept > pending->original_count ||
                            pending->original_count - 1 > UINT32_MAX - pending->first)) {
        error = ESP_ERR_INVALID_STATE;
    }
    for (unsigned i = 0; i < kept && error == ESP_OK; ++i) {
        if (!movement_record_valid(cleared_heart_record(pending, kept, i))) {
            error = ESP_ERR_INVALID_STATE;
        }
    }
    if (error == ESP_OK) {
        error = finish_clear_heart(pending, kept);
    }
    free(pending);
    return error;
}

static size_t delete_record_size(unsigned moved, bool legacy)
{
    return sizeof(pending_delete_record_t) + moved * (sizeof(uint32_t) + (legacy ? sizeof(uint8_t) : sizeof(uint16_t)));
}

static movement_record_t moved_record(const pending_delete_record_t *pending, unsigned moved, unsigned index, bool legacy)
{
    const void *data = pending->stamps + moved;
    uint16_t packed = legacy ? ((const uint8_t *)data)[index] : ((const uint16_t *)data)[index];
    return movement_record_from_data(pending->stamps[index], packed);
}

static esp_err_t finish_delete_record(const pending_delete_record_t *pending, unsigned moved, bool legacy)
{
    // The snapshot stays available until all destinations and the vacant edge are durable.
    for (unsigned i = 0; i < moved; ++i) {
        uint32_t sequence = pending->first + i;
        esp_err_t error = rewrite_record(sequence, moved_record(pending, moved, i, legacy));
        if (error != ESP_OK) {
            return error;
        }
        if ((i + 1) % 16 == 0) {
            vTaskDelay(1);
        }
    }
    char key[5];
    record_key(key, pending->edge);
    esp_err_t error = erase_optional(key);
    if (error == ESP_OK) {
        error = erase_automatic(pending->edge);
    }
    if (error == ESP_OK) {
        error = nvs_commit(s_store);
    }
    return error == ESP_OK ? erase_marker(legacy ? LEGACY_DELETE_RECORD_KEY : DELETE_RECORD_KEY) : error;
}

static esp_err_t recover_delete_record(void)
{
    size_t size = 0;
    const char *key = DELETE_RECORD_KEY;
    esp_err_t error = nvs_get_blob(s_store, key, NULL, &size);
    bool legacy = error == ESP_ERR_NVS_NOT_FOUND;
    if (legacy) {
        key = LEGACY_DELETE_RECORD_KEY;
        error = nvs_get_blob(s_store, key, NULL, &size);
    }
    if (error == ESP_ERR_NVS_NOT_FOUND) {
        return ESP_OK;
    }
    if (error != ESP_OK) {
        return error;
    }
    size_t header = delete_record_size(0, legacy);
    if (size < header || size > delete_record_size(DELETE_MAX_MOVED, legacy)) {
        return ESP_ERR_INVALID_STATE;
    }
    unsigned moved = (size - header) / (delete_record_size(1, legacy) - header);
    if (size != delete_record_size(moved, legacy)) {
        return ESP_ERR_INVALID_STATE;
    }
    pending_delete_record_t *pending = malloc(size);
    if (!pending) {
        return ESP_ERR_NO_MEM;
    }
    size_t read_size = size;
    error = nvs_get_blob(s_store, key, pending, &read_size);
    if (error == ESP_OK) {
        bool valid_range = pending->first && pending->edge &&
            ((uint64_t)pending->first + moved == pending->edge ||
             (moved && (uint64_t)pending->edge + 1 == pending->first && moved - 1 <= UINT32_MAX - pending->first));
        if (read_size != size || !valid_range) {
            error = ESP_ERR_INVALID_STATE;
        }
    }
    for (unsigned i = 0; i < moved && error == ESP_OK; ++i) {
        if (!movement_record_valid(moved_record(pending, moved, i, legacy))) {
            error = ESP_ERR_INVALID_STATE;
        }
    }
    if (error == ESP_OK) {
        error = finish_delete_record(pending, moved, legacy);
    }
    free(pending);
    return error;
}

esp_err_t movement_store_open(movement_log_t *log)
{
    esp_err_t error = nvs_flash_init_partition(STORE_PARTITION);
    if (error != ESP_OK) {
        return error;
    }
    error = nvs_open_from_partition(STORE_PARTITION, STORE_NAMESPACE, NVS_READWRITE, &s_store);
    if (error != ESP_OK) {
        return error;
    }

    pending_import_t pending = {0};
    error = recover_clear(log);
    if (error == ESP_OK) {
        error = recover_delete_automatic();
    }
    if (error == ESP_OK) {
        error = recover_clear_heart();
    }
    if (error == ESP_OK) {
        error = recover_delete_record();
    }
    if (error == ESP_OK) {
        error = read_pending_import(&pending);
    }
    if (error != ESP_OK) {
        nvs_close(s_store);
        return error;
    }

    movement_restore_t restore = {0};
    nvs_iterator_t iterator = NULL;
    unsigned scanned = 0;
    error = nvs_entry_find_in_handle(s_store, NVS_TYPE_U64, &iterator);
    while (error == ESP_OK) {
        nvs_entry_info_t entry;
        error = nvs_entry_info(iterator, &entry);
        if (error == ESP_OK) {
            error = restore_record(log, &restore, &entry, &pending);
        }
        if (error != ESP_OK) {
            break;
        }
        if (++scanned % 32 == 0) {
            vTaskDelay(1);
        }
        error = nvs_entry_next(&iterator);
    }
    nvs_release_iterator(iterator);
    if (error == ESP_ERR_NVS_NOT_FOUND && movement_restore_finish(log, &restore)) {
        if (!pending.count || (log->last_sequence == pending.before &&
                               pending.count <= MOVEMENT_CAPACITY - log->count)) {
            error = restore_automatic(log);
            if (error == ESP_OK) {
                error = restore_motion_flags(log);
            }
            if (error == ESP_OK) {
                if (pending.count) {
                    error = rollback_import(&pending);
                }
                if (error == ESP_OK) {
                    error = recover_save_movement(log);
                }
                if (error != ESP_OK) {
                    // Retain the restored history for viewing, while disabling writes.
                    nvs_close(s_store);
                }
                return error;
            }
        }
    }
    memset(log, 0, sizeof(*log));
    nvs_close(s_store);
    return error == ESP_ERR_NVS_NOT_FOUND ? ESP_ERR_INVALID_STATE : error;
}

esp_err_t movement_store_get_clock(uint32_t *stamp)
{
    esp_err_t error = nvs_get_u32(s_store, "clock", stamp);
    if (error == ESP_OK && !movement_stamp_valid(*stamp)) {
        return ESP_ERR_INVALID_STATE;
    }
    return error;
}

esp_err_t movement_store_set_clock(uint32_t stamp)
{
    esp_err_t error = nvs_set_u32(s_store, "clock", stamp);
    return error == ESP_OK ? nvs_commit(s_store) : error;
}

static bool settings_valid(movement_settings_t settings)
{
    return (settings.theme == MOVEMENT_THEME_PINK || settings.theme == MOVEMENT_THEME_DARK) &&
           settings.volume <= 100 && settings.brightness >= MOVEMENT_BRIGHTNESS_MIN &&
           settings.brightness <= 100 && settings.hourly_reference <= MOVEMENT_REFERENCE_MAX &&
           settings.daily_reference <= MOVEMENT_REFERENCE_MAX &&
           movement_heart_analysis_rate_valid(settings.heart_analysis_rate) &&
           movement_heart_coverage_seconds_valid(settings.heart_min_coverage_seconds) &&
           (!settings.heart_movement_min_bpm ||
            (settings.heart_movement_min_bpm >= MOVEMENT_HEART_MIN_BPM &&
             settings.heart_movement_min_bpm <= MOVEMENT_HEART_MAX_BPM));
}

static esp_err_t read_legacy_settings(movement_settings_t *settings)
{
    uint32_t value;
    esp_err_t error = nvs_get_u32(s_store, LEGACY_SETTINGS_KEY, &value);
    if (error != ESP_OK) {
        return error;
    }
    unsigned version = value >> 24;
    if (version != SETTINGS_VERSION_LEGACY && version != SETTINGS_VERSION_WITH_GUARD) {
        return ESP_ERR_INVALID_STATE;
    }
    unsigned theme_flags = (value >> 16) & 0xff;
    bool guard_disabled = false;
    if (version == SETTINGS_VERSION_WITH_GUARD) {
        guard_disabled = (theme_flags & SETTINGS_GUARD_DISABLED) != 0;
        theme_flags &= ~SETTINGS_GUARD_DISABLED;
    }
    *settings = (movement_settings_t){
        .theme = (movement_theme_t)theme_flags,
        .volume = (uint8_t)(value >> 8),
        .brightness = (uint8_t)value,
        .record_guard_disabled = guard_disabled,
        .heart_analysis_rate = MOVEMENT_HEART_ANALYSIS_RATE_DEFAULT,
        .heart_min_coverage_seconds = MOVEMENT_HEART_COVERAGE_SECONDS_DEFAULT,
    };
    return ESP_OK;
}

esp_err_t movement_store_get_settings(movement_settings_t *settings)
{
    *settings = (movement_settings_t)MOVEMENT_SETTINGS_DEFAULT;
    movement_settings_t decoded;
    stored_settings_t stored = {0};
    bool has_min_coverage = true;
    bool has_analysis_rate = true;
    size_t expected_size = sizeof(stored);
    size_t size = expected_size;
    esp_err_t error = nvs_get_blob(s_store, SETTINGS_KEY, &stored, &size);
    if (error == ESP_ERR_NVS_NOT_FOUND) {
        has_min_coverage = false;
        expected_size = SETTINGS_V5_SIZE;
        size = expected_size;
        error = nvs_get_blob(s_store, SETTINGS_V5_KEY, &stored, &size);
    }
    if (error == ESP_ERR_NVS_NOT_FOUND) {
        has_analysis_rate = false;
        size = expected_size;
        error = nvs_get_blob(s_store, SETTINGS_V4_KEY, &stored, &size);
    }
    if (error == ESP_ERR_NVS_NOT_FOUND) {
        expected_size = sizeof(stored.base);
        size = expected_size;
        error = nvs_get_blob(s_store, SETTINGS_V3_KEY, &stored.base, &size);
    }
    if (error == ESP_OK) {
        if (size != expected_size || stored.reserved || (!has_analysis_rate && stored.heart_analysis_rate) ||
            (stored.base.flags & ~SETTINGS_GUARD_DISABLED)) {
            return ESP_ERR_INVALID_STATE;
        }
        decoded = (movement_settings_t){
            .theme = (movement_theme_t)stored.base.theme,
            .volume = stored.base.volume,
            .brightness = stored.base.brightness,
            .record_guard_disabled = (stored.base.flags & SETTINGS_GUARD_DISABLED) != 0,
            .hourly_reference = stored.base.hourly_reference,
            .daily_reference = stored.base.daily_reference,
            .heart_movement_min_bpm = stored.heart_movement_min_bpm,
            .heart_analysis_rate = has_analysis_rate ? stored.heart_analysis_rate : MOVEMENT_HEART_ANALYSIS_RATE_DEFAULT,
            .heart_min_coverage_seconds = has_min_coverage ? stored.heart_min_coverage_seconds
                                                          : MOVEMENT_HEART_COVERAGE_SECONDS_DEFAULT,
        };
    } else if (error == ESP_ERR_NVS_NOT_FOUND) {
        error = read_legacy_settings(&decoded);
        if (error == ESP_ERR_NVS_NOT_FOUND) {
            return ESP_OK;
        }
    }
    if (error != ESP_OK) {
        return error;
    }
    if (!settings_valid(decoded)) {
        return ESP_ERR_INVALID_STATE;
    }
    *settings = decoded;
    return ESP_OK;
}

esp_err_t movement_store_set_settings(movement_settings_t settings)
{
    if (!settings.heart_analysis_rate) {
        settings.heart_analysis_rate = MOVEMENT_HEART_ANALYSIS_RATE_DEFAULT;
    }
    if (!settings.heart_min_coverage_seconds) {
        settings.heart_min_coverage_seconds = MOVEMENT_HEART_COVERAGE_SECONDS_DEFAULT;
    }
    if (!settings_valid(settings)) {
        return ESP_ERR_INVALID_ARG;
    }
    const stored_settings_t stored = {
        .base = {
            .hourly_reference = settings.hourly_reference,
            .daily_reference = settings.daily_reference,
            .theme = settings.theme,
            .volume = settings.volume,
            .brightness = settings.brightness,
            .flags = settings.record_guard_disabled ? SETTINGS_GUARD_DISABLED : 0,
        },
        .heart_movement_min_bpm = settings.heart_movement_min_bpm,
        .heart_analysis_rate = settings.heart_analysis_rate,
        .heart_min_coverage_seconds = settings.heart_min_coverage_seconds,
    };
    esp_err_t error = nvs_set_blob(s_store, SETTINGS_KEY, &stored, sizeof(stored));
    return error == ESP_OK ? nvs_commit(s_store) : error;
}

esp_err_t movement_store_get_legacy_automatic(uint32_t *stamps, uint16_t *bpm, unsigned *count)
{
    struct {
        uint32_t stamp, bpm;
    } legacy[MOVEMENT_LEGACY_HEART_CAPACITY];
    size_t size = sizeof(legacy);
    *count = 0;
    esp_err_t error = nvs_get_blob(s_store, HEART_KEY, legacy, &size);
    if (error == ESP_ERR_NVS_NOT_FOUND) {
        return ESP_OK;
    }
    if (error != ESP_OK) {
        return error;
    }
    if (size % sizeof(legacy[0]) != 0 || size > sizeof(legacy)) {
        return ESP_ERR_INVALID_STATE;
    }
    unsigned entries = size / sizeof(legacy[0]);
    for (unsigned i = 0; i < entries; ++i) {
        unsigned index = entries - 1 - i;
        if (!movement_stamp_valid(legacy[index].stamp) || legacy[index].bpm < MOVEMENT_HEART_MIN_BPM ||
            legacy[index].bpm > MOVEMENT_HEART_MAX_BPM) {
            return ESP_ERR_INVALID_STATE;
        }
        stamps[i] = legacy[index].stamp;
        bpm[i] = (uint8_t)legacy[index].bpm;
    }
    *count = entries;
    return ESP_OK;
}

esp_err_t movement_store_remove_legacy_automatic(void)
{
    esp_err_t error = erase_optional(HEART_KEY);
    return error == ESP_OK ? nvs_commit(s_store) : error;
}

static esp_err_t write_record(uint32_t sequence, movement_record_t record)
{
    if (movement_record_is_heart(record)) {
        char marker[10];
        automatic_key(marker, sequence);
        esp_err_t error = write_record_flags(sequence, record);
        if (error == ESP_OK) {
            uint8_t stored_bpm = record.automatic_bpm ? record.automatic_bpm : MOVEMENT_RECORD_NO_SIGNAL_DATA;
            error = nvs_set_u8(s_store, marker, stored_bpm);
        }
        if (error == ESP_OK) {
            error = nvs_commit(s_store);
        }
        if (error != ESP_OK) {
            return error;
        }
    }
    // The original timestamp entry makes this record visible after its optional marker.
    return write_timestamp(sequence, record.stamp);
}

esp_err_t movement_store_append(movement_log_t *log, uint32_t stamp)
{
    return movement_store_append_record(log, (movement_record_t){.stamp = stamp});
}

bool movement_store_heart_has_room(const movement_log_t *log)
{
    return log->count < MOVEMENT_CAPACITY ||
           !movement_record_visible_in_details(movement_log_newest(log, log->count - 1));
}

esp_err_t movement_store_append_record(movement_log_t *log, movement_record_t record)
{
    if (log->last_sequence == UINT32_MAX || !movement_record_valid(record)) {
        return ESP_ERR_INVALID_STATE;
    }
    if (movement_record_is_heart(record) && !movement_store_heart_has_room(log)) {
        return ESP_ERR_INVALID_SIZE;
    }
    uint32_t sequence = log->last_sequence + 1;
    bool replaces_auto = log->count == MOVEMENT_CAPACITY && log->automatic_data[movement_slot(sequence)];
    esp_err_t error = write_record(sequence, record);
    if (error == ESP_OK) {
        error = nvs_commit(s_store);
    }
    if (error == ESP_OK && replaces_auto) {
        error = erase_automatic(sequence - MOVEMENT_CAPACITY);
        if (error == ESP_OK) {
            error = nvs_commit(s_store);
        }
    }
    if (error == ESP_OK) {
        movement_log_append_record(log, record);
    }
    return error;
}

esp_err_t movement_store_import(movement_log_t *log, const uint32_t *stamps, unsigned count)
{
    return movement_store_import_records(log, stamps, NULL, count);
}

static movement_record_t import_record(const uint32_t *stamps, const uint16_t *automatic_data, unsigned index)
{
    return movement_record_from_data(stamps[index], automatic_data ? automatic_data[index] : 0);
}

esp_err_t movement_store_import_records(movement_log_t *log, const uint32_t *stamps,
                                        const uint16_t *automatic_data, unsigned count)
{
    if (count > MOVEMENT_CAPACITY - log->count || count > UINT32_MAX - log->last_sequence) {
        return ESP_ERR_INVALID_SIZE;
    }
    for (unsigned i = 0; i < count; ++i) {
        if (!movement_record_valid(import_record(stamps, automatic_data, i))) {
            return ESP_ERR_INVALID_ARG;
        }
    }
    if (!count) {
        return ESP_OK;
    }

    // The marker keeps the staged slots invisible until the whole batch is
    // durable. A reset before that point rolls back only these unused slots.
    pending_import_t pending = {.before = log->last_sequence, .count = count};
    esp_err_t error = nvs_set_blob(s_store, IMPORT_KEY, &pending, sizeof(pending));
    if (error == ESP_OK) {
        error = nvs_commit(s_store);
    }
    for (unsigned i = 0; error == ESP_OK && i < count; ++i) {
        error = write_record(pending.before + 1 + i, import_record(stamps, automatic_data, i));
        if ((i + 1) % 32 == 0) {
            vTaskDelay(1);
        }
    }
    if (error == ESP_OK) {
        error = nvs_commit(s_store);
    }
    if (error == ESP_OK) {
        error = erase_marker(IMPORT_KEY);
    }
    if (error == ESP_OK) {
        for (unsigned i = 0; i < count; ++i) {
            movement_log_append_record(log, import_record(stamps, automatic_data, i));
        }
    }
    return error;
}

esp_err_t movement_store_undo(movement_log_t *log)
{
    if (!log->count) {
        return ESP_ERR_NOT_FOUND;
    }
    char key[5];
    record_key(key, log->last_sequence);
    esp_err_t error = nvs_erase_key(s_store, key);
    if (error == ESP_OK) {
        error = nvs_commit(s_store);
    }
    if (error == ESP_OK && log->automatic_data[movement_slot(log->last_sequence)]) {
        error = erase_automatic(log->last_sequence);
        if (error == ESP_OK) {
            error = nvs_commit(s_store);
        }
    }
    if (error == ESP_OK) {
        movement_log_undo(log);
    }
    return error;
}

esp_err_t movement_store_update_time(movement_log_t *log, uint32_t sequence, uint32_t stamp)
{
    if (!movement_log_contains(log, sequence) || !movement_stamp_valid(stamp)) {
        return ESP_ERR_INVALID_ARG;
    }
    unsigned slot = movement_slot(sequence);
    if (log->slots[slot] == stamp + 1) {
        return ESP_OK;
    }
    esp_err_t error = write_timestamp(sequence, stamp);
    if (error == ESP_OK) {
        error = nvs_commit(s_store);
    }
    if (error == ESP_OK) {
        log->slots[slot] = stamp + 1;
    }
    return error;
}

esp_err_t movement_store_delete_record(movement_log_t *log, uint32_t sequence, uint32_t *tracked_sequence)
{
    if (!movement_log_contains(log, sequence)) {
        return ESP_ERR_INVALID_ARG;
    }
    uint32_t oldest = log->last_sequence - log->count + 1;
    unsigned older = sequence - oldest;
    unsigned newer = log->last_sequence - sequence;
    // Compact toward the nearest edge to preserve order and limit Flash writes.
    bool move_older = older < newer;
    unsigned moved = move_older ? older : newer;
    size_t size = delete_record_size(moved, false);
    pending_delete_record_t *pending = malloc(size);
    if (!pending) {
        return ESP_ERR_NO_MEM;
    }
    pending->edge = move_older ? oldest : log->last_sequence;
    pending->first = move_older && moved ? oldest + 1 : sequence;
    uint16_t *data = (uint16_t *)(pending->stamps + moved);
    uint32_t from = move_older ? oldest : sequence + (moved != 0);
    for (unsigned i = 0; i < moved; ++i) {
        unsigned slot = movement_slot(from + i);
        pending->stamps[i] = log->slots[slot] - 1;
        data[i] = log->automatic_data[slot];
    }

    esp_err_t error = nvs_set_blob(s_store, DELETE_RECORD_KEY, pending, size);
    if (error == ESP_OK) {
        error = nvs_commit(s_store);
    }
    if (error == ESP_OK) {
        error = finish_delete_record(pending, moved, false);
    }
    if (error == ESP_OK) {
        if (tracked_sequence) {
            uint32_t tracked = *tracked_sequence;
            if (tracked == sequence || !movement_log_contains(log, tracked)) {
                *tracked_sequence = 0;
            } else if (tracked >= from && tracked - from < moved) {
                *tracked_sequence = move_older ? tracked + 1 : tracked - 1;
            }
        }
        for (unsigned i = 0; i < moved; ++i) {
            unsigned slot = movement_slot(pending->first + i);
            log->slots[slot] = pending->stamps[i] + 1;
            log->automatic_data[slot] = data[i];
        }
        unsigned empty = movement_slot(pending->edge);
        log->slots[empty] = 0;
        log->automatic_data[empty] = 0;
        --log->count;
        if (pending->edge == log->last_sequence) {
            log->last_sequence = log->count ? log->last_sequence - 1 : 0;
        }
    }
    free(pending);
    return error;
}

esp_err_t movement_store_clear(movement_log_t *log)
{
    if (!log->count) {
        return ESP_OK;
    }

    // Persist the exact retained range so a reboot can finish erasing it.
    const pending_clear_t pending = {
        .first = log->last_sequence - log->count + 1,
        .count = log->count,
    };
    esp_err_t error = nvs_set_blob(s_store, CLEAR_KEY, &pending, sizeof(pending));
    if (error == ESP_OK) {
        error = nvs_commit(s_store);
    }
    if (error == ESP_OK) {
        memset(log, 0, sizeof(*log));
        error = finish_clear(&pending, false);
    }
    return error;
}

esp_err_t movement_store_clear_heart(movement_log_t *log, uint32_t *tracked_sequence)
{
    unsigned kept = 0;
    bool affected = false;
    for (unsigned i = 0; i < log->count; ++i) {
        movement_record_t record = movement_log_newest(log, i);
        kept += movement_record_visible_in_details(record);
        affected |= movement_record_is_heart(record) && !record.detail_only;
    }
    if (!affected) {
        return movement_store_remove_legacy_automatic();
    }

    size_t size = clear_heart_size(kept);
    pending_clear_heart_t *pending = malloc(size);
    if (!pending) {
        return ESP_ERR_NO_MEM;
    }
    pending->first = log->last_sequence - log->count + 1;
    pending->original_count = log->count;
    uint8_t *data = (uint8_t *)(pending->stamps + kept);
    uint32_t tracked = 0;
    unsigned copied = 0;
    for (unsigned i = log->count; i > 0; --i) {
        movement_record_t record = movement_log_newest(log, i - 1);
        if (movement_record_visible_in_details(record)) {
            if (tracked_sequence && *tracked_sequence == log->last_sequence - i + 1) {
                tracked = pending->first + copied;
            }
            pending->stamps[copied] = record.stamp;
            data[copied++] = (uint8_t)movement_record_automatic_data(record);
        }
    }

    esp_err_t error = nvs_set_blob(s_store, CLEAR_HEART_KEY, pending, size);
    if (error == ESP_OK) {
        error = nvs_commit(s_store);
    }
    if (error == ESP_OK) {
        error = finish_clear_heart(pending, kept);
    }
    if (error == ESP_OK) {
        memset(log, 0, sizeof(*log));
        if (kept) {
            log->last_sequence = pending->first - 1;
            for (unsigned i = 0; i < kept; ++i) {
                movement_log_append_record(log, cleared_heart_record(pending, kept, i));
            }
        }
        if (tracked_sequence) {
            *tracked_sequence = tracked;
        }
    }
    free(pending);
    return error;
}
