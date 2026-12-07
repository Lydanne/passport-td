#pragma once

#include "esp_err.h"
#include "movement_log.h"

#define MOVEMENT_TRANSFER_HOST "192.168.4.1"

typedef struct {
    char ssid[17];
    char password[13];
} movement_transfer_network_t;

typedef enum {
    MOVEMENT_TRANSFER_ACTIVE,
    MOVEMENT_TRANSFER_EXPORTED,
    MOVEMENT_TRANSFER_UPLOADED,
    MOVEMENT_TRANSFER_EXPIRED,
} movement_transfer_event_t;

// Seed a new boot's hotspot credentials before initializing the ADC or Wi-Fi.
void movement_transfer_seed(void);

// These calls belong to the app task. The HTTP worker may read the log until
// stop succeeds, so the caller must keep it alive and refrain from mutating it.
esp_err_t movement_transfer_start(const movement_log_t *log, movement_transfer_network_t *network);
movement_transfer_event_t movement_transfer_poll(int64_t now, unsigned *seconds_left);
// On success, transfer ownership of a completed upload, or discard it if NULL.
esp_err_t movement_transfer_stop(uint32_t **stamps, unsigned *count);
