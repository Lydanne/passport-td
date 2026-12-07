#include "movement_store.h"

#include <stdio.h>
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs.h"
#include "nvs_flash.h"

#define STORE_PARTITION "movement"
#define STORE_NAMESPACE "journal_v1"

static nvs_handle_t s_store;

static void record_key(char key[5], uint32_t sequence)
{
    snprintf(key, 5, "f%03x", movement_slot(sequence));
}

static esp_err_t restore_record(movement_log_t *log, movement_restore_t *restore,
                                const nvs_entry_info_t *entry)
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
    return strcmp(key, entry->key) == 0 && movement_restore_add(log, restore, sequence, stamp)
           ? ESP_OK : ESP_ERR_INVALID_STATE;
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

    movement_restore_t restore = {0};
    nvs_iterator_t iterator = NULL;
    error = nvs_entry_find_in_handle(s_store, NVS_TYPE_U64, &iterator);
    while (error == ESP_OK) {
        nvs_entry_info_t entry;
        error = nvs_entry_info(iterator, &entry);
        if (error == ESP_OK) {
            error = restore_record(log, &restore, &entry);
        }
        if (error != ESP_OK) {
            break;
        }
        if (restore.count % 32 == 0) {
            vTaskDelay(1);
        }
        error = nvs_entry_next(&iterator);
    }
    nvs_release_iterator(iterator);
    if (error == ESP_ERR_NVS_NOT_FOUND && movement_restore_finish(log, &restore)) {
        return ESP_OK;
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

esp_err_t movement_store_append(movement_log_t *log, uint32_t stamp)
{
    if (log->last_sequence == UINT32_MAX || !movement_stamp_valid(stamp)) {
        return ESP_ERR_INVALID_STATE;
    }
    uint32_t sequence = log->last_sequence + 1;
    char key[5];
    record_key(key, sequence);
    // Slot, sequence and timestamp change in a single NVS scalar write.
    esp_err_t error = nvs_set_u64(s_store, key, (uint64_t)sequence << 32 | stamp);
    if (error == ESP_OK) {
        error = nvs_commit(s_store);
    }
    if (error == ESP_OK) {
        movement_log_append(log, stamp);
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
    if (error == ESP_OK) {
        movement_log_undo(log);
    }
    return error;
}
