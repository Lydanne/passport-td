#pragma once

#include "esp_err.h"
#include "movement_backup.h"
#include "movement_clock.h"

#define MOVEMENT_TRANSFER_HOST "192.168.4.1"

enum { MOVEMENT_TRANSFER_SSID_SIZE = sizeof("Passport-TD-000000") };

typedef enum {
    MOVEMENT_TRANSFER_ACTIVE,
    MOVEMENT_TRANSFER_CLOCK_RECEIVED,
    MOVEMENT_TRANSFER_EXPIRED,
} movement_transfer_event_t;

typedef enum {
    MOVEMENT_DATA_PREVIEW_IMPORT, MOVEMENT_DATA_IMPORT, MOVEMENT_DATA_CANCEL_IMPORT,
    MOVEMENT_DATA_EDIT, MOVEMENT_DATA_DELETE,
} movement_data_action_t;

typedef struct {
    movement_data_action_t action;
    movement_backup_batch_t upload;
    uint32_t sequence;
    uint32_t stamp;
} movement_data_request_t;

typedef enum {
    MOVEMENT_DATA_IDLE, MOVEMENT_DATA_WORKING, MOVEMENT_DATA_PREVIEW,
    MOVEMENT_DATA_IMPORTED, MOVEMENT_DATA_NO_CHANGES, MOVEMENT_DATA_FULL,
    MOVEMENT_DATA_CANCELLED, MOVEMENT_DATA_UPDATED, MOVEMENT_DATA_DELETED,
    MOVEMENT_DATA_FAILED,
} movement_data_status_t;

// These calls belong to the app task. Only mutate the live journal while
// handling a taken request. The HTTP worker cannot read it until completion.
// A null log starts a clock-only session.
esp_err_t movement_transfer_start(const movement_log_t *log, bool needs_clock,
                                  char ssid[MOVEMENT_TRANSFER_SSID_SIZE]);
movement_transfer_event_t movement_transfer_poll(int64_t now, unsigned *seconds_left);
bool movement_transfer_take_clock(movement_clock_sample_t *sample);
// A taken upload owns both arrays and is freed through its stamps pointer.
bool movement_transfer_take_request(movement_data_request_t *request);
void movement_transfer_finish_request(movement_data_status_t status, unsigned count, bool records_changed);
esp_err_t movement_transfer_stop(void);
