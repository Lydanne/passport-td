#pragma once

#include "movement_log.h"
#include "movement_settings.h"
#include "movement_transfer.h"

typedef enum {
    MOVEMENT_HOME, MOVEMENT_TODAY, MOVEMENT_WEEK, MOVEMENT_HOURS_VIEW,
    MOVEMENT_TIMES, MOVEMENT_MENU, MOVEMENT_SETTINGS, MOVEMENT_CLEAR_RECORDS,
    MOVEMENT_CLOCK, MOVEMENT_UNDO, MOVEMENT_BACKUP,
} movement_page_t;

typedef enum {
    MOVEMENT_MENU_UNDO, MOVEMENT_MENU_CLOCK, MOVEMENT_MENU_BACKUP, MOVEMENT_MENU_SETTINGS,
} movement_menu_item_t;

enum { MOVEMENT_MENU_ITEM_COUNT = MOVEMENT_MENU_SETTINGS + 1 };

typedef enum {
    MOVEMENT_SETTING_THEME, MOVEMENT_SETTING_VOLUME, MOVEMENT_SETTING_BRIGHTNESS, MOVEMENT_SETTING_SAVE,
    MOVEMENT_SETTING_CLEAR,
} movement_setting_field_t;

typedef enum {
    MOVEMENT_CLEAR_CANCEL, MOVEMENT_CLEAR_ACCEPT, MOVEMENT_CLEAR_RUNNING,
} movement_clear_view_t;

typedef enum {
    MOVEMENT_BACKUP_ONLINE, MOVEMENT_BACKUP_CLOSING, MOVEMENT_BACKUP_CONFIRM,
    MOVEMENT_BACKUP_SAVING, MOVEMENT_BACKUP_SENT, MOVEMENT_BACKUP_SAVED,
    MOVEMENT_BACKUP_NO_CHANGES, MOVEMENT_BACKUP_FULL, MOVEMENT_BACKUP_TIMEOUT,
    MOVEMENT_BACKUP_FAILED, MOVEMENT_BACKUP_CANCELLED,
} movement_backup_view_t;

typedef enum {
    MOVEMENT_NOTICE_NONE, MOVEMENT_NOTICE_SAVED, MOVEMENT_NOTICE_UNDONE,
    MOVEMENT_NOTICE_CLOCK_SET, MOVEMENT_NOTICE_NO_RECORD, MOVEMENT_NOTICE_INPUT_LOST,
    MOVEMENT_NOTICE_SETTINGS_SAVED, MOVEMENT_NOTICE_SETTINGS_SAVE_FAILED,
    MOVEMENT_NOTICE_CLEARED,
} movement_notice_t;

typedef struct {
    movement_page_t page;
    movement_notice_t notice;
    bool store_ready, buttons_ready, clock_ready, has_latest;
    int battery;
    uint32_t now, latest;
    int selected_day, week_end;
    unsigned history_offset, history_count;
    uint32_t history[MOVEMENT_HISTORY_ROWS];
    movement_menu_item_t menu_item;
    movement_settings_t settings;
    movement_setting_field_t setting_field;
    movement_clear_view_t clear;
    unsigned clear_count;
    movement_date_t edit_date;
    movement_date_field_t edit_field;
    movement_home_stats_t home;
    movement_week_stats_t week;
    movement_day_stats_t day;
    movement_hour_reference_t hour_reference;
    movement_backup_view_t backup;
    bool phone_clock;
    char backup_ssid[MOVEMENT_TRANSFER_SSID_SIZE];
    unsigned backup_seconds, backup_count;
} movement_view_t;

// The caller owns the BSP LVGL lock for initialization and each frame.
void movement_ui_init(void);
void movement_ui_draw(const movement_view_t *view);
