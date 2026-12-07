#pragma once

#include "movement_log.h"
#include "esp_err.h"

esp_err_t movement_store_open(movement_log_t *log);
esp_err_t movement_store_get_clock(uint32_t *stamp);
esp_err_t movement_store_set_clock(uint32_t stamp);
esp_err_t movement_store_append(movement_log_t *log, uint32_t stamp);
esp_err_t movement_store_undo(movement_log_t *log);
// Atomically append a validated batch that fits without overwriting existing entries.
esp_err_t movement_store_import(movement_log_t *log, const uint32_t *stamps, unsigned count);
