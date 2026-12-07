#pragma once

#include "movement_log.h"
#include "movement_transfer.h"

typedef enum {
    MOVEMENT_HOME, MOVEMENT_WEEK, MOVEMENT_HOURS_VIEW, MOVEMENT_HISTORY,
    MOVEMENT_TIMES, MOVEMENT_MENU, MOVEMENT_CLOCK, MOVEMENT_UNDO, MOVEMENT_BACKUP,
} movement_page_t;

typedef enum {
    MOVEMENT_BACKUP_ONLINE, MOVEMENT_BACKUP_CLOSING, MOVEMENT_BACKUP_CONFIRM,
    MOVEMENT_BACKUP_SAVING, MOVEMENT_BACKUP_SENT, MOVEMENT_BACKUP_SAVED,
    MOVEMENT_BACKUP_NO_CHANGES, MOVEMENT_BACKUP_FULL, MOVEMENT_BACKUP_TIMEOUT,
    MOVEMENT_BACKUP_FAILED, MOVEMENT_BACKUP_CANCELLED,
} movement_backup_view_t;

typedef enum {
    MOVEMENT_NOTICE_NONE, MOVEMENT_NOTICE_SAVED, MOVEMENT_NOTICE_UNDONE,
    MOVEMENT_NOTICE_CLOCK_SET, MOVEMENT_NOTICE_NO_RECORD, MOVEMENT_NOTICE_INPUT_LOST,
} movement_notice_t;

typedef struct {
    movement_page_t page;
    movement_notice_t notice;
    bool store_ready, buttons_ready, clock_ready, has_latest;
    int battery;
    uint32_t now, latest;
    int selected_day;
    unsigned history_offset, history_count;
    uint32_t history[MOVEMENT_HISTORY_ROWS];
    bool menu_undo;
    movement_date_t edit_date;
    movement_date_field_t edit_field;
    movement_home_stats_t home;
    movement_week_stats_t week;
    movement_day_stats_t day;
    movement_backup_view_t backup;
    movement_transfer_network_t backup_network;
    unsigned backup_seconds, backup_count;
} movement_view_t;

// The caller owns the BSP LVGL lock for initialization and each frame.
void movement_ui_init(void);
void movement_ui_draw(const movement_view_t *view);
