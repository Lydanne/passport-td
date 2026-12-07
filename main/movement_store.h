#pragma once

#include "movement_log.h"
#include "movement_settings.h"
#include "esp_err.h"

esp_err_t movement_store_open(movement_log_t *log);
esp_err_t movement_store_get_clock(uint32_t *stamp);
esp_err_t movement_store_set_clock(uint32_t stamp);
// The output uses defaults when settings are absent or cannot be loaded.
esp_err_t movement_store_get_settings(movement_settings_t *settings);
esp_err_t movement_store_set_settings(movement_settings_t settings);
esp_err_t movement_store_append(movement_log_t *log, uint32_t stamp);
esp_err_t movement_store_append_record(movement_log_t *log, movement_record_t record);
esp_err_t movement_store_undo(movement_log_t *log);
// Erase all records. Startup resumes an interrupted clear.
esp_err_t movement_store_clear(movement_log_t *log);
// Keep the manual timestamps in entry order. Startup resumes an interrupted deletion.
esp_err_t movement_store_delete_automatic(movement_log_t *log);
// Atomically append a validated batch that fits without overwriting existing entries.
esp_err_t movement_store_import(movement_log_t *log, const uint32_t *stamps, unsigned count);
esp_err_t movement_store_import_records(movement_log_t *log, const uint32_t *stamps,
                                        const uint8_t *automatic_bpm, unsigned count);
// Read the previous experimental journal, in oldest-first order, for migration.
esp_err_t movement_store_get_legacy_automatic(uint32_t *stamps, uint8_t *bpm, unsigned *count);
esp_err_t movement_store_remove_legacy_automatic(void);
