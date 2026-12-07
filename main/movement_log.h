#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum {
    MOVEMENT_FIRST_YEAR = 2020,
    MOVEMENT_LAST_YEAR = 2099,
    MOVEMENT_DAY = 86400,
    MOVEMENT_HOUR = 3600,
    MOVEMENT_RECORD_GUARD_SECONDS = 60,
    MOVEMENT_HOURS_PER_DAY = MOVEMENT_DAY / MOVEMENT_HOUR,
    MOVEMENT_WEEK_DAYS = 7,
    MOVEMENT_CAPACITY = 4096,
    MOVEMENT_HISTORY_ROWS = 6,
    MOVEMENT_REFERENCE_LOOKBACK_DAYS = 14,
    MOVEMENT_REFERENCE_MIN_DAYS = 3,
};

typedef struct {
    int year, month, day, hour, minute, second;
} movement_date_t;

typedef enum {
    MOVEMENT_YEAR, MOVEMENT_MONTH, MOVEMENT_DATE, MOVEMENT_HOURS,
    MOVEMENT_MINUTES, MOVEMENT_CONFIRM_TIME,
} movement_date_field_t;

// Civil seconds since 2020-01-01 in the device's manually set local time.
bool movement_date_encode(movement_date_t date, uint32_t *stamp);
bool movement_stamp_valid(uint32_t stamp);
movement_date_t movement_date_decode(uint32_t stamp);
void movement_date_adjust(movement_date_t *date, movement_date_field_t field, int step);

typedef struct {
    uint32_t stamp;
    uint8_t automatic_bpm; // Zero means the optional automatic field is absent.
} movement_record_t;

bool movement_record_valid(movement_record_t record);

typedef struct {
    // Zero is an empty slot. Valid stamps are represented as stamp + 1.
    uint32_t slots[MOVEMENT_CAPACITY];
    uint8_t automatic_bpm[MOVEMENT_CAPACITY];
    uint32_t last_sequence;
    unsigned count;
} movement_log_t;

typedef struct {
    uint32_t first_sequence, last_sequence;
    unsigned count;
} movement_restore_t;

unsigned movement_slot(uint32_t sequence);
bool movement_restore_add(movement_log_t *log, movement_restore_t *restore,
                          uint32_t sequence, uint32_t stamp);
bool movement_restore_finish(movement_log_t *log, const movement_restore_t *restore);
bool movement_log_append(movement_log_t *log, uint32_t stamp);
bool movement_log_append_record(movement_log_t *log, movement_record_t record);
bool movement_log_undo(movement_log_t *log);
bool movement_log_latest(const movement_log_t *log, uint32_t *stamp);
// The index is in newest-first insertion order and must be below log->count.
movement_record_t movement_log_newest(const movement_log_t *log, unsigned index);
// Seconds left in the guard window after a recording in this boot.
unsigned movement_record_wait_elapsed(int64_t elapsed_us);
// Seconds left before another entry is allowed based on the stored local times.
unsigned movement_log_record_wait(const movement_log_t *log, uint32_t now);

typedef struct {
    unsigned today, yesterday, recent_hour;
} movement_home_stats_t;

typedef struct {
    unsigned counts[MOVEMENT_WEEK_DAYS];
    unsigned total, recorded_days;
} movement_week_stats_t;

typedef struct {
    unsigned hours[MOVEMENT_HOURS_PER_DAY];
    unsigned total, record_count;
    uint32_t first, last;
} movement_day_stats_t;

typedef struct {
    unsigned hour, recorded_days, mean_tenths;
} movement_hour_reference_t;

movement_home_stats_t movement_home_stats(const movement_log_t *log, uint32_t now);
movement_week_stats_t movement_week_stats(const movement_log_t *log, int end_day);
movement_day_stats_t movement_day_stats(const movement_log_t *log, int day);
// The next whole hour today, or MOVEMENT_HOURS_PER_DAY after 23:00.
// Average only preceding dates with entries in that hour, once enough dates match.
movement_hour_reference_t movement_next_hour_reference(const movement_log_t *log, uint32_t now);

// Find the closest recorded day in the given direction, skipping empty days.
bool movement_adjacent_day(const movement_log_t *log, int day, int direction, int *result);
bool movement_date_bounds(const movement_log_t *log, int *oldest, int *newest);
unsigned movement_history(const movement_log_t *log, int day, unsigned offset,
                          movement_record_t records[MOVEMENT_HISTORY_ROWS]);
