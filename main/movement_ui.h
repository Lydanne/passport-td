#pragma once

#include "movement_clock.h"
#include "movement_heart.h"
#include "movement_log.h"
#include "movement_settings.h"
#include "movement_transfer.h"

typedef enum {
    MOVEMENT_HOME, MOVEMENT_TODAY, MOVEMENT_WEEK, MOVEMENT_HOURS_VIEW,
    MOVEMENT_TIMES, MOVEMENT_MENU, MOVEMENT_SETTINGS, MOVEMENT_CLEAR_RECORDS,
    MOVEMENT_CLOCK, MOVEMENT_UNDO, MOVEMENT_BACKUP, MOVEMENT_HEART_CHECK,
    MOVEMENT_HEART_HISTORY, MOVEMENT_HEART_DELETE,
} movement_page_t;

typedef enum {
    MOVEMENT_MENU_UNDO, MOVEMENT_MENU_CLOCK, MOVEMENT_MENU_BACKUP, MOVEMENT_MENU_HEART_CHECK,
    MOVEMENT_MENU_SETTINGS,
} movement_menu_item_t;

enum { MOVEMENT_MENU_ITEM_COUNT = MOVEMENT_MENU_SETTINGS + 1 };

typedef enum {
    MOVEMENT_HEART_READY, MOVEMENT_HEART_LISTENING, MOVEMENT_HEART_SAVED,
    MOVEMENT_HEART_UNSTABLE, MOVEMENT_HEART_MIC_ERROR, MOVEMENT_HEART_STOPPED,
    MOVEMENT_HEART_DELETED, MOVEMENT_HEART_DELETE_FAILED,
} movement_heart_view_t;

typedef enum {
    MOVEMENT_HEART_START, MOVEMENT_HEART_SHOW_HISTORY, MOVEMENT_HEART_REMOVE_ALL,
    MOVEMENT_HEART_ACTION_COUNT,
} movement_heart_action_t;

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
    MOVEMENT_NOTICE_CLEARED, MOVEMENT_NOTICE_RECORD_TOO_SOON,
} movement_notice_t;

typedef struct {
    movement_page_t page;
    movement_notice_t notice;
    bool store_ready, buttons_ready, clock_ready, has_latest;
    int battery;
    uint32_t now;
    movement_record_t latest;
    unsigned record_wait_seconds;
    int selected_day, week_end;
    unsigned history_offset, history_count;
    movement_record_t history[MOVEMENT_HISTORY_ROWS];
    movement_menu_item_t menu_item;
    movement_settings_t settings;
    movement_settings_editor_t setting_editor;
    movement_clear_view_t clear;
    unsigned clear_count;
    movement_clock_editor_t clock_editor;
    movement_home_stats_t home;
    movement_week_stats_t week;
    movement_day_stats_t day;
    movement_hour_reference_t hour_reference;
    movement_backup_view_t backup;
    movement_heart_view_t heart;
    movement_heart_action_t heart_selected;
    movement_heart_diagnostics_t heart_diagnostics;
    unsigned heart_saved_bpm, heart_manual_count;
    movement_record_t heart_history[MOVEMENT_HEART_HISTORY_ROWS];
    unsigned heart_offset, heart_count, heart_total;
    bool phone_clock;
    char backup_ssid[MOVEMENT_TRANSFER_SSID_SIZE];
    unsigned backup_seconds, backup_count;
} movement_view_t;

// The caller owns the BSP LVGL lock for initialization and each frame.
void movement_ui_init(void);
void movement_ui_draw(const movement_view_t *view);
