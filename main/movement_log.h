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
    MOVEMENT_RECORD_DETAIL_ONLY = 1 << 8,
    // Bits 9 and 10 encode one quality value.
    MOVEMENT_RECORD_HEART_MEASURED = 1 << 9,
    MOVEMENT_RECORD_HEART_INFERRED = 1 << 10,
    MOVEMENT_RECORD_HEART_ESTIMATED = MOVEMENT_RECORD_HEART_MEASURED | MOVEMENT_RECORD_HEART_INFERRED,
    MOVEMENT_RECORD_NO_SIGNAL_DATA = UINT8_MAX,
};

typedef struct {
    int year, month, day, hour, minute, second;
} movement_date_t;

typedef enum {
    MOVEMENT_YEAR, MOVEMENT_MONTH, MOVEMENT_DATE, MOVEMENT_HOURS,
    MOVEMENT_MINUTES, MOVEMENT_SECONDS, MOVEMENT_CONFIRM_TIME,
} movement_date_field_t;

// Civil seconds since 2020-01-01 in the device's manually set local time.
bool movement_date_encode(movement_date_t date, uint32_t *stamp);
bool movement_stamp_valid(uint32_t stamp);
movement_date_t movement_date_decode(uint32_t stamp);
void movement_date_adjust(movement_date_t *date, movement_date_field_t field, int step);

typedef enum {
    MOVEMENT_HEART_QUALITY_UNSPECIFIED, MOVEMENT_HEART_QUALITY_MEASURED,
    MOVEMENT_HEART_QUALITY_INFERRED, MOVEMENT_HEART_QUALITY_MISSING, MOVEMENT_HEART_QUALITY_ESTIMATED,
} movement_heart_quality_t;

typedef struct {
    uint32_t stamp;
    uint8_t automatic_bpm; // Zero when no BPM was estimated.
    bool suspected_movement;
    bool movement_saved;
    bool detail_only;
    movement_heart_quality_t heart_quality;
} movement_record_t;

bool movement_record_valid(movement_record_t record);
static inline bool movement_record_pending(movement_record_t record)
{
    return record.suspected_movement && !record.movement_saved;
}

static inline bool movement_record_is_heart(movement_record_t record)
{
    return record.automatic_bpm || record.heart_quality == MOVEMENT_HEART_QUALITY_MISSING;
}

static inline bool movement_record_visible_in_details(movement_record_t record)
{
    return record.heart_quality != MOVEMENT_HEART_QUALITY_MISSING && !movement_record_pending(record);
}

// The low byte preserves BPM, review state or a missing minute. The upper bits carry record flags.
uint16_t movement_record_automatic_data(movement_record_t record);
movement_record_t movement_record_from_data(uint32_t stamp, uint16_t automatic_data);

typedef struct {
    // Zero is an empty slot. Valid stamps are represented as stamp + 1.
    uint32_t slots[MOVEMENT_CAPACITY];
    uint16_t automatic_data[MOVEMENT_CAPACITY];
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
// Most recent entry visible in the general record details.
bool movement_log_latest_entry(const movement_log_t *log, movement_record_t *record, uint32_t *sequence);
bool movement_log_contains(const movement_log_t *log, uint32_t sequence);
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
    uint16_t mean_tenths[MOVEMENT_HOURS_PER_DAY]; // Zero means no reference for that hour.
    unsigned count;
} movement_hour_reference_t;

movement_home_stats_t movement_home_stats(const movement_log_t *log, uint32_t now);
movement_week_stats_t movement_week_stats(const movement_log_t *log, int end_day);
movement_day_stats_t movement_day_stats(const movement_log_t *log, int day);
// Full-hour means for the current and remaining hours today, once enough preceding dates match.
movement_hour_reference_t movement_today_hour_reference(const movement_log_t *log, uint32_t now);
// Find the next eligible hour after from, or -1 if there is none in that direction.
int movement_hour_reference_adjacent(const movement_hour_reference_t *reference, int from, bool forward);

// Find the closest recorded day in the given direction, skipping empty days.
bool movement_adjacent_day(const movement_log_t *log, int day, int direction, int *result);
bool movement_date_bounds(const movement_log_t *log, int *oldest, int *newest);
unsigned movement_history(const movement_log_t *log, int day, unsigned offset,
                          movement_record_t records[MOVEMENT_HISTORY_ROWS], uint32_t *sequences);

// Newest estimates first, optionally limited to movement candidates awaiting review.
// Pass a zero limit to count matching estimates without writing any entries.
unsigned movement_heart_history(const movement_log_t *log, bool pending_only,
                                unsigned offset, movement_record_t *entries,
                                unsigned limit, unsigned *total);
