#include "movement_store.h"
#include "movement_heart.h"
#include "nvs.h"
#include "nvs_flash.h"
#include "freertos/task.h"

#include <assert.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static movement_log_t log;
static uint64_t flash_records[MOVEMENT_CAPACITY];
static uint8_t flash_marker[8];
static bool marker_present;
static uint8_t flash_clear_marker[8];
static bool clear_marker_present, legacy_clear_marker_present;
static bool fail_write_clear_marker, fail_erase_clear_marker;
static uint8_t flash_delete_automatic[(MOVEMENT_CAPACITY + 2) * sizeof(uint32_t)];
static size_t delete_automatic_size;
static bool fail_write_delete_automatic;
static uint32_t flash_clock;
static uint32_t flash_settings;
static uint8_t flash_settings_v3[8];
static size_t settings_v3_size;
static bool settings_present, fail_settings_write;
static struct { uint32_t stamp, bpm; } flash_heart[MOVEMENT_LEGACY_HEART_CAPACITY];
static size_t heart_size;
static struct { uint32_t sequence; uint8_t bpm; } flash_automatic[MOVEMENT_CAPACITY + 2];
static bool fail_automatic_write, fail_automatic_erase;
static int writes_before_failure = -1;
static int erases_before_failure = -1;
static bool fail_erase_marker, fail_erase_record, fail_commit_after_marker, marker_erased;

static struct mock_nvs_iterator {
    unsigned slot;
    int type;
} iterator_storage;

static unsigned slot_for_key(const char *key)
{
    assert(key[0] == 'f' && strlen(key) == 4);
    unsigned slot = (unsigned)strtoul(key + 1, NULL, 16);
    assert(slot < MOVEMENT_CAPACITY);
    return slot;
}

void vTaskDelay(TickType_t ticks)
{
    assert(ticks == 1);
}

esp_err_t nvs_flash_init_partition(const char *partition)
{
    assert(!strcmp(partition, "movement"));
    return ESP_OK;
}

esp_err_t nvs_open_from_partition(const char *partition, const char *name, int mode,
                                  nvs_handle_t *handle)
{
    assert(!strcmp(partition, "movement") && !strcmp(name, "journal_v1") && mode == NVS_READWRITE);
    *handle = 1;
    return ESP_OK;
}

void nvs_close(nvs_handle_t handle) { assert(handle == 1); }

static uint8_t *automatic_value(const char *key, bool create)
{
    assert(key[0] == 'a' && strlen(key) == 9);
    uint32_t sequence = (uint32_t)strtoul(key + 1, NULL, 16);
    assert(sequence);
    unsigned available = sizeof(flash_automatic) / sizeof(flash_automatic[0]);
    for (unsigned i = 0; i < sizeof(flash_automatic) / sizeof(flash_automatic[0]); ++i) {
        if (flash_automatic[i].sequence == sequence) {
            return &flash_automatic[i].bpm;
        }
        if (!flash_automatic[i].bpm) {
            available = i;
        }
    }
    if (!create) {
        return NULL;
    }
    assert(available < sizeof(flash_automatic) / sizeof(flash_automatic[0]));
    flash_automatic[available].sequence = sequence;
    return &flash_automatic[available].bpm;
}

esp_err_t nvs_get_u8(nvs_handle_t handle, const char *key, uint8_t *value)
{
    assert(handle == 1);
    const uint8_t *found = automatic_value(key, false);
    if (!found || !*found) {
        return ESP_ERR_NVS_NOT_FOUND;
    }
    *value = *found;
    return ESP_OK;
}

esp_err_t nvs_set_u8(nvs_handle_t handle, const char *key, uint8_t value)
{
    assert(handle == 1);
    if (fail_automatic_write) {
        return ESP_FAIL;
    }
    *automatic_value(key, true) = value;
    return ESP_OK;
}

esp_err_t nvs_get_u64(nvs_handle_t handle, const char *key, uint64_t *value)
{
    assert(handle == 1);
    *value = flash_records[slot_for_key(key)];
    return *value ? ESP_OK : ESP_ERR_NVS_NOT_FOUND;
}

esp_err_t nvs_set_u64(nvs_handle_t handle, const char *key, uint64_t value)
{
    assert(handle == 1);
    if (writes_before_failure == 0) {
        return ESP_FAIL;
    }
    if (writes_before_failure > 0) {
        --writes_before_failure;
    }
    flash_records[slot_for_key(key)] = value;
    return ESP_OK;
}

esp_err_t nvs_get_u32(nvs_handle_t handle, const char *key, uint32_t *value)
{
    assert(handle == 1);
    if (!strcmp(key, "settings")) {
        if (!settings_present) {
            return ESP_ERR_NVS_NOT_FOUND;
        }
        *value = flash_settings;
        return ESP_OK;
    }
    assert(!strcmp(key, "clock"));
    *value = flash_clock;
    return ESP_OK;
}

esp_err_t nvs_set_u32(nvs_handle_t handle, const char *key, uint32_t value)
{
    assert(handle == 1);
    assert(!strcmp(key, "clock"));
    flash_clock = value;
    return ESP_OK;
}

esp_err_t nvs_get_blob(nvs_handle_t handle, const char *key, void *data, size_t *size)
{
    assert(handle == 1);
    if (!strcmp(key, "pending_delauto")) {
        if (!delete_automatic_size) {
            return ESP_ERR_NVS_NOT_FOUND;
        }
        if (data) {
            assert(*size >= delete_automatic_size);
            memcpy(data, flash_delete_automatic, delete_automatic_size);
        }
        *size = delete_automatic_size;
        return ESP_OK;
    }
    if (!strcmp(key, "heart_v1")) {
        assert(*size == sizeof(flash_heart));
        if (!heart_size) {
            return ESP_ERR_NVS_NOT_FOUND;
        }
        *size = heart_size;
        memcpy(data, flash_heart, heart_size);
        return ESP_OK;
    }
    if (!strcmp(key, "settings_v3")) {
        assert(*size == sizeof(flash_settings_v3));
        if (!settings_v3_size) {
            return ESP_ERR_NVS_NOT_FOUND;
        }
        *size = settings_v3_size;
        memcpy(data, flash_settings_v3, *size);
        return ESP_OK;
    }
    if (!strcmp(key, "pending_clear2") || !strcmp(key, "pending_clear")) {
        assert(*size == sizeof(flash_clear_marker));
        if (!(!strcmp(key, "pending_clear2") ? clear_marker_present : legacy_clear_marker_present)) {
            return ESP_ERR_NVS_NOT_FOUND;
        }
        memcpy(data, flash_clear_marker, *size);
        return ESP_OK;
    }
    assert(!strcmp(key, "pending_import") && *size == sizeof(flash_marker));
    if (!marker_present) {
        return ESP_ERR_NVS_NOT_FOUND;
    }
    memcpy(data, flash_marker, *size);
    return ESP_OK;
}

esp_err_t nvs_set_blob(nvs_handle_t handle, const char *key, const void *data, size_t size)
{
    assert(handle == 1);
    if (!strcmp(key, "pending_delauto")) {
        if (fail_write_delete_automatic) {
            return ESP_FAIL;
        }
        assert(size && size <= sizeof(flash_delete_automatic));
        memcpy(flash_delete_automatic, data, size);
        delete_automatic_size = size;
        return ESP_OK;
    }
    if (!strcmp(key, "settings_v3")) {
        assert(size == sizeof(flash_settings_v3));
        if (fail_settings_write) {
            return ESP_FAIL;
        }
        memcpy(flash_settings_v3, data, size);
        settings_v3_size = size;
        return ESP_OK;
    }
    if (!strcmp(key, "pending_clear2")) {
        assert(size == sizeof(flash_clear_marker));
        if (fail_write_clear_marker) {
            return ESP_FAIL;
        }
        memcpy(flash_clear_marker, data, size);
        clear_marker_present = true;
        return ESP_OK;
    }
    assert(!strcmp(key, "pending_import") && size == sizeof(flash_marker));
    memcpy(flash_marker, data, size);
    marker_present = true;
    marker_erased = false;
    return ESP_OK;
}

esp_err_t nvs_erase_key(nvs_handle_t handle, const char *key)
{
    assert(handle == 1);
    if (!strcmp(key, "pending_delauto")) {
        assert(delete_automatic_size);
        delete_automatic_size = 0;
        return ESP_OK;
    }
    if (!strcmp(key, "heart_v1")) {
        if (!heart_size) {
            return ESP_ERR_NVS_NOT_FOUND;
        }
        heart_size = 0;
        return ESP_OK;
    }
    if (key[0] == 'a') {
        uint8_t *value = automatic_value(key, false);
        if (!value || !*value) {
            return ESP_ERR_NVS_NOT_FOUND;
        }
        if (fail_automatic_erase) {
            return ESP_FAIL;
        }
        *value = 0;
        return ESP_OK;
    }
    if (!strcmp(key, "pending_clear2")) {
        if (fail_erase_clear_marker) {
            return ESP_FAIL;
        }
        assert(clear_marker_present);
        clear_marker_present = false;
        return ESP_OK;
    }
    if (!strcmp(key, "pending_clear")) {
        assert(legacy_clear_marker_present);
        legacy_clear_marker_present = false;
        return ESP_OK;
    }
    if (!strcmp(key, "pending_import")) {
        if (fail_erase_marker) {
            return ESP_FAIL;
        }
        marker_present = false;
        marker_erased = true;
        return ESP_OK;
    }
    unsigned slot = slot_for_key(key);
    if (!flash_records[slot]) {
        return ESP_ERR_NVS_NOT_FOUND;
    }
    if (fail_erase_record || erases_before_failure == 0) {
        return ESP_FAIL;
    }
    if (erases_before_failure > 0) {
        --erases_before_failure;
    }
    flash_records[slot] = 0;
    return ESP_OK;
}

esp_err_t nvs_commit(nvs_handle_t handle)
{
    assert(handle == 1);
    return fail_commit_after_marker && marker_erased ? ESP_FAIL : ESP_OK;
}

static esp_err_t iterate_from(unsigned first, int type, nvs_iterator_t *iterator)
{
    unsigned limit = type == NVS_TYPE_U64 ? MOVEMENT_CAPACITY : sizeof(flash_automatic) / sizeof(flash_automatic[0]);
    for (unsigned slot = first; slot < limit; ++slot) {
        if (type == NVS_TYPE_U64 ? flash_records[slot] != 0 : flash_automatic[slot].bpm != 0) {
            iterator_storage.slot = slot;
            iterator_storage.type = type;
            *iterator = &iterator_storage;
            return ESP_OK;
        }
    }
    *iterator = NULL;
    return ESP_ERR_NVS_NOT_FOUND;
}

esp_err_t nvs_entry_find_in_handle(nvs_handle_t handle, int type, nvs_iterator_t *iterator)
{
    assert(handle == 1 && (type == NVS_TYPE_U64 || type == NVS_TYPE_U8));
    return iterate_from(0, type, iterator);
}

esp_err_t nvs_entry_next(nvs_iterator_t *iterator)
{
    return iterate_from((*iterator)->slot + 1, (*iterator)->type, iterator);
}

esp_err_t nvs_entry_info(nvs_iterator_t iterator, nvs_entry_info_t *entry)
{
    if (iterator->type == NVS_TYPE_U64) {
        snprintf(entry->key, sizeof(entry->key), "f%03x", iterator->slot);
    } else {
        snprintf(entry->key, sizeof(entry->key), "a%08" PRIx32, flash_automatic[iterator->slot].sequence);
    }
    return ESP_OK;
}

void nvs_release_iterator(nvs_iterator_t iterator) { (void)iterator; }

static esp_err_t reboot(void)
{
    log = (movement_log_t){0};
    return movement_store_open(&log);
}

static void test_atomic_import(void)
{
    assert(reboot() == ESP_OK);
    assert(movement_store_append(&log, 20) == ESP_OK);
    assert(movement_store_set_clock(100) == ESP_OK);
    const uint32_t incoming[] = {50, 50, 15};

    writes_before_failure = 1;
    assert(movement_store_import(&log, incoming, 3) == ESP_FAIL);
    assert(marker_present && flash_records[movement_slot(2)] && log.count == 1);

    // A second power interruption during rollback must keep the old history available.
    fail_erase_record = true;
    assert(reboot() == ESP_FAIL && marker_present && log.count == 1);
    fail_erase_record = false;
    writes_before_failure = -1;
    assert(reboot() == ESP_OK && !marker_present && log.count == 1);
    assert(!flash_records[movement_slot(2)]);

    fail_erase_marker = true;
    assert(movement_store_import(&log, incoming, 3) == ESP_FAIL);
    assert(marker_present && log.count == 1);
    fail_erase_marker = false;
    assert(reboot() == ESP_OK && !marker_present && log.count == 1);

    assert(movement_store_import(&log, incoming, 3) == ESP_OK);
    assert(reboot() == ESP_OK && log.count == 4 && log.last_sequence == 4);
    const uint32_t expected[] = {20, 50, 50, 15};
    for (unsigned i = 0; i < 4; ++i) {
        assert(log.slots[movement_slot(i + 1)] == expected[i] + 1);
    }
    uint32_t stamp;
    assert(movement_store_get_clock(&stamp) == ESP_OK && stamp == 100);

    fail_commit_after_marker = true;
    assert(movement_store_import(&log, incoming, 3) == ESP_FAIL);
    assert(!marker_present && log.count == 4);
    fail_commit_after_marker = false;
    assert(reboot() == ESP_OK && log.count == 7);
}

static void test_wraparound_preserves_existing_slots(void)
{
    for (uint32_t i = 0; i < MOVEMENT_CAPACITY + 3; ++i) {
        assert(movement_store_append(&log, i) == ESP_OK);
    }
    const uint32_t incoming[] = {500, 600, 700};
    assert(movement_store_import(&log, incoming, 1) == ESP_ERR_INVALID_SIZE);
    assert(!marker_present);
    assert(movement_store_undo(&log) == ESP_OK);
    assert(movement_store_undo(&log) == ESP_OK);

    uint32_t before = log.last_sequence;
    uint32_t oldest = before - log.count + 1;
    uint64_t oldest_value = flash_records[movement_slot(oldest)];
    writes_before_failure = 1;
    assert(movement_store_import(&log, incoming, 2) == ESP_FAIL);
    writes_before_failure = -1;
    assert(reboot() == ESP_OK && log.last_sequence == before && log.count == MOVEMENT_CAPACITY - 2);
    assert(flash_records[movement_slot(oldest)] == oldest_value);
    assert(movement_store_import(&log, incoming, 2) == ESP_OK);
    assert(reboot() == ESP_OK && log.count == MOVEMENT_CAPACITY);
    assert(log.slots[movement_slot(log.last_sequence)] == incoming[1] + 1);
}

static void test_settings_persistence(void)
{
    const movement_settings_t defaults = MOVEMENT_SETTINGS_DEFAULT;
    movement_settings_t settings = {0};
    assert(movement_store_get_settings(&settings) == ESP_OK && !settings_present && !settings_v3_size);
    assert(settings.theme == defaults.theme && settings.volume == defaults.volume &&
           settings.brightness == defaults.brightness && !settings.record_guard_disabled);
    assert(!settings.hourly_reference && !settings.daily_reference);

    const unsigned entry_count = log.count;
    const uint32_t last_sequence = log.last_sequence;
    flash_settings = UINT32_C(0x01014f2a); // Version 1: dark, 79% volume, 42% brightness.
    settings_present = true;
    assert(reboot() == ESP_OK && log.count == entry_count && log.last_sequence == last_sequence);
    assert(movement_store_get_settings(&settings) == ESP_OK);
    assert(settings.theme == MOVEMENT_THEME_DARK && settings.volume == 79 && settings.brightness == 42);
    assert(!settings.record_guard_disabled && !settings.hourly_reference && !settings.daily_reference);

    flash_settings = UINT32_C(0x00014f2a); // Unknown version.
    assert(movement_store_get_settings(&settings) == ESP_ERR_INVALID_STATE);
    assert(settings.theme == defaults.theme && settings.volume == defaults.volume &&
           settings.brightness == defaults.brightness && !settings.record_guard_disabled);

    flash_settings = UINT32_C(0x02815a2d); // Version 2: dark, 90% volume, 45% brightness, guard off.
    assert(reboot() == ESP_OK && log.count == entry_count);
    assert(movement_store_get_settings(&settings) == ESP_OK);
    assert(settings.theme == MOVEMENT_THEME_DARK && settings.volume == 90 && settings.brightness == 45);
    assert(settings.record_guard_disabled && !settings.hourly_reference && !settings.daily_reference);

    movement_settings_t saved = {
        .theme = MOVEMENT_THEME_DARK, .brightness = MOVEMENT_BRIGHTNESS_MIN, .record_guard_disabled = true,
        .hourly_reference = 7, .daily_reference = MOVEMENT_REFERENCE_MAX,
    };
    assert(movement_store_set_settings(saved) == ESP_OK && settings_v3_size == sizeof(flash_settings_v3));
    assert(flash_settings == UINT32_C(0x02815a2d));
    assert(reboot() == ESP_OK && log.count == entry_count && log.last_sequence == last_sequence);
    assert(movement_store_get_settings(&settings) == ESP_OK);
    assert(settings.theme == MOVEMENT_THEME_DARK && settings.volume == 0 &&
           settings.brightness == MOVEMENT_BRIGHTNESS_MIN && settings.record_guard_disabled);
    assert(settings.hourly_reference == saved.hourly_reference && settings.daily_reference == saved.daily_reference);
    uint32_t clock;
    assert(movement_store_get_clock(&clock) == ESP_OK && clock == 100);

    uint8_t original[sizeof(flash_settings_v3)];
    memcpy(original, flash_settings_v3, sizeof(original));
    assert(movement_store_set_settings((movement_settings_t){.volume = 101, .brightness = 65}) == ESP_ERR_INVALID_ARG);
    assert(movement_store_set_settings((movement_settings_t){.theme = MOVEMENT_THEME_DARK, .volume = 60}) == ESP_ERR_INVALID_ARG);
    assert(movement_store_set_settings((movement_settings_t){.theme = (movement_theme_t)2, .volume = 60, .brightness = 65}) == ESP_ERR_INVALID_ARG);
    assert(movement_store_set_settings((movement_settings_t){.brightness = 65, .hourly_reference = MOVEMENT_REFERENCE_MAX + 1}) == ESP_ERR_INVALID_ARG);
    assert(movement_store_set_settings((movement_settings_t){.brightness = 65, .daily_reference = MOVEMENT_REFERENCE_MAX + 1}) == ESP_ERR_INVALID_ARG);
    assert(!memcmp(flash_settings_v3, original, sizeof(original)));

    fail_settings_write = true;
    assert(movement_store_set_settings(defaults) == ESP_FAIL);
    assert(!memcmp(flash_settings_v3, original, sizeof(original)));
    fail_settings_write = false;

    --settings_v3_size;
    assert(reboot() == ESP_OK && log.count == entry_count);
    assert(movement_store_get_settings(&settings) == ESP_ERR_INVALID_STATE);
    assert(settings.theme == defaults.theme && settings.volume == defaults.volume &&
           settings.brightness == defaults.brightness && !settings.record_guard_disabled);
    assert(!settings.hourly_reference && !settings.daily_reference);
    assert(movement_store_set_settings((movement_settings_t){.volume = 100, .brightness = 100}) == ESP_OK);
    assert(reboot() == ESP_OK && movement_store_get_settings(&settings) == ESP_OK);
    assert(settings.theme == MOVEMENT_THEME_PINK && settings.volume == 100 && settings.brightness == 100);
    assert(!settings.record_guard_disabled && !settings.hourly_reference && !settings.daily_reference);
}

static void test_clear_records(void)
{
    const movement_settings_t saved = {
        .theme = MOVEMENT_THEME_DARK, .volume = 40, .brightness = 35, .record_guard_disabled = true,
        .hourly_reference = 4, .daily_reference = 30,
    };
    assert(movement_store_set_settings(saved) == ESP_OK);
    assert(log.count == MOVEMENT_CAPACITY && log.last_sequence > MOVEMENT_CAPACITY);
    uint32_t first = log.last_sequence - log.count + 1;
    uint32_t last = log.last_sequence;
    uint64_t first_record = flash_records[movement_slot(first)];
    uint64_t last_record = flash_records[movement_slot(last)];

    fail_write_clear_marker = true;
    assert(movement_store_clear(&log) == ESP_FAIL && !clear_marker_present);
    assert(reboot() == ESP_OK && log.count == MOVEMENT_CAPACITY && log.last_sequence == last);
    assert(flash_records[movement_slot(first)] == first_record && flash_records[movement_slot(last)] == last_record);
    fail_write_clear_marker = false;

    erases_before_failure = 3;
    assert(movement_store_clear(&log) == ESP_FAIL && clear_marker_present && !log.count);
    assert(!flash_records[movement_slot(first)] && flash_records[movement_slot(last)] == last_record);
    assert(reboot() == ESP_FAIL && clear_marker_present && !log.count);
    erases_before_failure = -1;
    assert(reboot() == ESP_OK && !clear_marker_present && !log.count && !log.last_sequence);
    for (unsigned slot = 0; slot < MOVEMENT_CAPACITY; ++slot) {
        assert(!flash_records[slot]);
    }

    assert(movement_store_append(&log, 73) == ESP_OK && log.last_sequence == 1);
    assert(movement_store_append(&log, 74) == ESP_OK);
    fail_erase_clear_marker = true;
    assert(movement_store_clear(&log) == ESP_FAIL && clear_marker_present && !log.count);
    assert(!flash_records[movement_slot(1)] && !flash_records[movement_slot(2)]);
    fail_erase_clear_marker = false;
    assert(reboot() == ESP_OK && !clear_marker_present && !log.count);

    fail_write_clear_marker = true;
    assert(movement_store_clear(&log) == ESP_OK && !clear_marker_present);
    fail_write_clear_marker = false;

    assert(movement_store_append(&log, 87) == ESP_OK && log.count == 1);
    const uint32_t invalid_marker[] = {UINT32_MAX, 2};
    memcpy(flash_clear_marker, invalid_marker, sizeof(invalid_marker));
    clear_marker_present = true;
    assert(reboot() == ESP_ERR_INVALID_STATE && flash_records[movement_slot(1)]);
    clear_marker_present = false;
    assert(reboot() == ESP_OK && log.count == 1);
    assert(movement_store_clear(&log) == ESP_OK && !clear_marker_present && !log.count);
    assert(reboot() == ESP_OK && !log.count);

    movement_settings_t settings;
    uint32_t clock;
    assert(movement_store_get_settings(&settings) == ESP_OK);
    assert(settings.theme == saved.theme && settings.volume == saved.volume && settings.brightness == saved.brightness);
    assert(settings.record_guard_disabled);
    assert(settings.hourly_reference == saved.hourly_reference && settings.daily_reference == saved.daily_reference);
    assert(movement_store_get_clock(&clock) == ESP_OK && clock == 100);
    const uint32_t imported[] = {17, 29};
    assert(movement_store_import(&log, imported, 2) == ESP_OK);
    assert(reboot() == ESP_OK && log.count == 2 && log.last_sequence == 2);
}

static void test_automatic_records(void)
{
    uint8_t bpm = 0;
    assert(log.last_sequence == 2 && movement_log_newest(&log, 0).automatic_bpm == 0);
    assert(flash_records[1] == (UINT64_C(2) << 32 | 29));
    assert(nvs_get_u8(1, "a00000002", &bpm) == ESP_ERR_NVS_NOT_FOUND);
    assert(movement_store_append_record(&log, (movement_record_t){.stamp = 29, .automatic_bpm = 144}) == ESP_OK);
    assert(nvs_get_u8(1, "a00000003", &bpm) == ESP_OK && bpm == 144);
    assert(reboot() == ESP_OK && log.count == 3);
    assert(movement_log_newest(&log, 0).automatic_bpm == 144);
    assert(movement_log_newest(&log, 1).automatic_bpm == 0);

    const movement_record_t automatic = {.stamp = 30, .automatic_bpm = 150};
    fail_automatic_write = true;
    assert(movement_store_append_record(&log, automatic) == ESP_FAIL && !flash_records[3]);
    fail_automatic_write = false;
    writes_before_failure = 0;
    assert(movement_store_append_record(&log, automatic) == ESP_FAIL && !flash_records[3]);
    assert(nvs_get_u8(1, "a00000004", &bpm) == ESP_OK);
    writes_before_failure = -1;
    assert(reboot() == ESP_OK && log.count == 3);
    assert(nvs_get_u8(1, "a00000004", &bpm) == ESP_ERR_NVS_NOT_FOUND);
    assert(movement_store_append(&log, 30) == ESP_OK);
    assert(reboot() == ESP_OK && movement_log_newest(&log, 0).automatic_bpm == 0);

    const uint32_t stamps[] = {31, 31, 31};
    const uint8_t rates[] = {143, 0, 145};
    writes_before_failure = 2;
    assert(movement_store_import_records(&log, stamps, rates, 3) == ESP_FAIL && marker_present);
    writes_before_failure = -1;
    assert(reboot() == ESP_OK && log.count == 4 && !marker_present);
    assert(nvs_get_u8(1, "a00000005", &bpm) == ESP_ERR_NVS_NOT_FOUND);
    assert(nvs_get_u8(1, "a00000007", &bpm) == ESP_ERR_NVS_NOT_FOUND);
    assert(movement_store_import_records(&log, stamps, rates, 3) == ESP_OK);
    assert(reboot() == ESP_OK && log.count == 7);
    assert(movement_log_newest(&log, 0).automatic_bpm == 145);
    assert(movement_log_newest(&log, 1).automatic_bpm == 0);
    assert(movement_log_newest(&log, 2).automatic_bpm == 143);

    fail_automatic_erase = true;
    assert(movement_store_undo(&log) == ESP_FAIL);
    fail_automatic_erase = false;
    assert(reboot() == ESP_OK && log.count == 6 && !movement_log_newest(&log, 0).automatic_bpm);
    assert(nvs_get_u8(1, "a00000007", &bpm) == ESP_ERR_NVS_NOT_FOUND);

    assert(movement_store_clear(&log) == ESP_OK && reboot() == ESP_OK && log.count == 0);
    assert(nvs_get_u8(1, "a00000003", &bpm) == ESP_ERR_NVS_NOT_FOUND);
    assert(nvs_get_u8(1, "a00000005", &bpm) == ESP_ERR_NVS_NOT_FOUND);
}

static void test_automatic_wraparound(void)
{
    assert(movement_store_append_record(&log, (movement_record_t){.stamp = 17, .automatic_bpm = 145}) == ESP_OK);
    for (unsigned i = 1; i < MOVEMENT_CAPACITY; ++i) {
        assert(movement_store_append(&log, 17 + i) == ESP_OK);
    }
    const movement_record_t incoming = {.stamp = 8192, .automatic_bpm = 146};
    writes_before_failure = 0;
    assert(movement_store_append_record(&log, incoming) == ESP_FAIL);
    writes_before_failure = -1;
    assert(reboot() == ESP_OK && log.count == MOVEMENT_CAPACITY);
    assert(log.last_sequence == MOVEMENT_CAPACITY);
    assert(movement_log_newest(&log, log.count - 1).automatic_bpm == 145);
    assert(movement_store_append_record(&log, incoming) == ESP_OK);
    assert(reboot() == ESP_OK && log.count == MOVEMENT_CAPACITY);
    assert(movement_log_newest(&log, 0).automatic_bpm == 146);
    uint8_t bpm;
    assert(nvs_get_u8(1, "a00000001", &bpm) == ESP_ERR_NVS_NOT_FOUND);
    assert(movement_store_clear(&log) == ESP_OK);
}

static void test_legacy_experimental_records(void)
{
    uint32_t stamps[MOVEMENT_LEGACY_HEART_CAPACITY];
    uint8_t rates[MOVEMENT_LEGACY_HEART_CAPACITY];
    unsigned count = 9;
    assert(movement_store_get_legacy_automatic(stamps, rates, &count) == ESP_OK && !count);
    flash_heart[0].stamp = 3;
    flash_heart[0].bpm = 151;
    flash_heart[1].stamp = 7;
    flash_heart[1].bpm = 140;
    heart_size = 2 * sizeof(flash_heart[0]);
    assert(movement_store_append(&log, 10) == ESP_OK);
    const uint32_t clear[] = {1, 1};
    memcpy(flash_clear_marker, clear, sizeof(clear));
    legacy_clear_marker_present = true;
    assert(reboot() == ESP_OK && !log.count && !legacy_clear_marker_present && heart_size);
    assert(movement_store_get_legacy_automatic(stamps, rates, &count) == ESP_OK && count == 2);
    assert(stamps[0] == 7 && rates[0] == 140 && stamps[1] == 3 && rates[1] == 151);
    assert(movement_store_import_records(&log, stamps, rates, count) == ESP_OK);
    assert(reboot() == ESP_OK && movement_log_newest(&log, 0).automatic_bpm == 151 && heart_size);
    assert(movement_store_remove_legacy_automatic() == ESP_OK && !heart_size);
}

static void test_delete_automatic_recovery(void)
{
    assert(movement_store_clear(&log) == ESP_OK);
    const uint32_t stamps[] = {58, 43, 58, 14, 15, 58};
    const uint8_t rates[] = {144, 0, 0, 146, 0, 148};
    assert(movement_store_import_records(&log, stamps, rates, 6) == ESP_OK);
    flash_heart[0].stamp = 15;
    flash_heart[0].bpm = 145;
    heart_size = sizeof(flash_heart[0]);
    const uint64_t original = flash_records[0];

    fail_write_delete_automatic = true;
    assert(movement_store_delete_automatic(&log) == ESP_FAIL);
    assert(!delete_automatic_size && flash_records[0] == original && log.count == 6 && heart_size);
    fail_write_delete_automatic = false;
    writes_before_failure = 2;
    assert(movement_store_delete_automatic(&log) == ESP_FAIL);
    assert(delete_automatic_size && flash_records[0] != original && log.count == 6);
    assert(reboot() == ESP_FAIL && delete_automatic_size);
    writes_before_failure = -1;
    fail_automatic_erase = true;
    assert(reboot() == ESP_FAIL && delete_automatic_size);
    fail_automatic_erase = false;
    assert(reboot() == ESP_OK && !delete_automatic_size && !heart_size);
    assert(log.count == 3 && log.last_sequence == 3);
    assert(movement_log_newest(&log, 0).stamp == 15 && !movement_log_newest(&log, 0).automatic_bpm);
    assert(movement_log_newest(&log, 1).stamp == 58 && !movement_log_newest(&log, 1).automatic_bpm);
    assert(movement_log_newest(&log, 2).stamp == 43 && !movement_log_newest(&log, 2).automatic_bpm);
    uint8_t bpm;
    assert(nvs_get_u8(1, "a00000001", &bpm) == ESP_ERR_NVS_NOT_FOUND);
    assert(nvs_get_u8(1, "a00000004", &bpm) == ESP_ERR_NVS_NOT_FOUND);
    assert(nvs_get_u8(1, "a00000006", &bpm) == ESP_ERR_NVS_NOT_FOUND);
    assert(movement_store_append(&log, 10) == ESP_OK && reboot() == ESP_OK && log.count == 4);
    assert(movement_log_newest(&log, 0).stamp == 10 && !movement_log_newest(&log, 0).automatic_bpm);
    assert(movement_store_undo(&log) == ESP_OK);

    // A legacy-only experimental journal can be deleted without rewriting manual entries.
    heart_size = sizeof(flash_heart[0]);
    writes_before_failure = 0;
    assert(movement_store_delete_automatic(&log) == ESP_OK && !heart_size && log.count == 3);
    writes_before_failure = -1;
}

static void test_delete_automatic_wrapped_and_empty(void)
{
    assert(movement_store_clear(&log) == ESP_OK);
    for (unsigned i = 0; i < MOVEMENT_CAPACITY + 1; ++i) {
        movement_record_t record = {.stamp = i, .automatic_bpm = i == 1 || i == MOVEMENT_CAPACITY ? 149 : 0};
        assert(movement_store_append_record(&log, record) == ESP_OK);
    }
    assert(reboot() == ESP_OK && log.count == MOVEMENT_CAPACITY && log.last_sequence == MOVEMENT_CAPACITY + 1);
    assert(movement_store_delete_automatic(&log) == ESP_OK);
    assert(reboot() == ESP_OK && log.count == MOVEMENT_CAPACITY - 2);
    for (unsigned i = 0; i < log.count; ++i) {
        movement_record_t record = movement_log_newest(&log, i);
        assert(record.stamp == MOVEMENT_CAPACITY - 1 - i && !record.automatic_bpm);
    }
    assert(movement_store_clear(&log) == ESP_OK);
    assert(movement_store_append_record(&log, (movement_record_t){.stamp = 33, .automatic_bpm = 146}) == ESP_OK);
    assert(movement_store_delete_automatic(&log) == ESP_OK);
    assert(reboot() == ESP_OK && !log.count && !log.last_sequence);
}

int main(void)
{
    test_atomic_import();
    test_settings_persistence();
    test_wraparound_preserves_existing_slots();
    test_clear_records();
    test_automatic_records();
    test_automatic_wraparound();
    test_legacy_experimental_records();
    test_delete_automatic_recovery();
    test_delete_automatic_wrapped_and_empty();
    puts("Movement storage settings, import, clear, recovery, wraparound, record sources and automatic deletion: PASS");
}
