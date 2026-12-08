#include "movement_log.h"
#include "movement_heart.h"

static bool leap_year(int year)
{
    return year % 4 == 0 && (year % 100 != 0 || year % 400 == 0);
}

static int days_in_month(int year, int month)
{
    static const int lengths[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    return lengths[month - 1] + (month == 2 && leap_year(year));
}

bool movement_date_encode(movement_date_t date, uint32_t *stamp)
{
    if (date.year < MOVEMENT_FIRST_YEAR || date.year > MOVEMENT_LAST_YEAR ||
        date.month < 1 || date.month > 12 || date.day < 1 ||
        date.day > days_in_month(date.year, date.month) ||
        date.hour < 0 || date.hour > 23 || date.minute < 0 || date.minute > 59 ||
        date.second < 0 || date.second > 59) {
        return false;
    }
    uint32_t days = date.day - 1;
    for (int year = MOVEMENT_FIRST_YEAR; year < date.year; ++year) {
        days += 365 + leap_year(year);
    }
    for (int month = 1; month < date.month; ++month) {
        days += days_in_month(date.year, month);
    }
    *stamp = days * MOVEMENT_DAY + date.hour * MOVEMENT_HOUR + date.minute * 60 + date.second;
    return true;
}

bool movement_stamp_valid(uint32_t stamp)
{
    // 2020–2099 spans 80 years with 20 leap days.
    return stamp < (80u * 365 + 20) * MOVEMENT_DAY;
}

movement_date_t movement_date_decode(uint32_t stamp)
{
    int days = stamp / MOVEMENT_DAY;
    movement_date_t date = {
        .year = MOVEMENT_FIRST_YEAR,
        .month = 1,
        .hour = (int)(stamp % MOVEMENT_DAY / MOVEMENT_HOUR),
        .minute = (int)(stamp % MOVEMENT_HOUR / 60),
        .second = (int)(stamp % 60),
    };
    while (days >= 365 + leap_year(date.year)) {
        days -= 365 + leap_year(date.year);
        ++date.year;
    }
    while (days >= days_in_month(date.year, date.month)) {
        days -= days_in_month(date.year, date.month);
        ++date.month;
    }
    date.day = days + 1;
    return date;
}

static int wrap(int value, int step, int min, int max)
{
    int width = max - min + 1;
    return min + ((value - min + step) % width + width) % width;
}

void movement_date_adjust(movement_date_t *date, movement_date_field_t field, int step)
{
    switch (field) {
    case MOVEMENT_YEAR:
        date->year = wrap(date->year, step, MOVEMENT_FIRST_YEAR, MOVEMENT_LAST_YEAR);
        break;
    case MOVEMENT_MONTH:
        date->month = wrap(date->month, step, 1, 12);
        break;
    case MOVEMENT_DATE:
        date->day = wrap(date->day, step, 1, days_in_month(date->year, date->month));
        break;
    case MOVEMENT_HOURS:
        date->hour = wrap(date->hour, step, 0, 23);
        break;
    case MOVEMENT_MINUTES:
        date->minute = wrap(date->minute, step, 0, 59);
        break;
    case MOVEMENT_SECONDS:
        date->second = wrap(date->second, step, 0, 59);
        break;
    case MOVEMENT_CONFIRM_TIME:
        break;
    }
    int limit = days_in_month(date->year, date->month);
    if (date->day > limit) {
        date->day = limit;
    }
}

unsigned movement_slot(uint32_t sequence)
{
    return (sequence - 1) % MOVEMENT_CAPACITY;
}

bool movement_restore_add(movement_log_t *log, movement_restore_t *restore,
                          uint32_t sequence, uint32_t stamp)
{
    if (!sequence || !movement_stamp_valid(stamp) || log->slots[movement_slot(sequence)]) {
        return false;
    }
    log->slots[movement_slot(sequence)] = stamp + 1;
    if (!restore->count || sequence < restore->first_sequence) {
        restore->first_sequence = sequence;
    }
    if (sequence > restore->last_sequence) {
        restore->last_sequence = sequence;
    }
    ++restore->count;
    return true;
}

bool movement_restore_finish(movement_log_t *log, const movement_restore_t *restore)
{
    // A completed append or undo leaves exactly one contiguous sequence of slots.
    if (restore->count && restore->last_sequence - restore->first_sequence + 1 != restore->count) {
        return false;
    }
    log->last_sequence = restore->last_sequence;
    log->count = restore->count;
    return true;
}

bool movement_log_append(movement_log_t *log, uint32_t stamp)
{
    return movement_log_append_record(log, (movement_record_t){.stamp = stamp});
}

bool movement_record_valid(movement_record_t record)
{
    if (!movement_stamp_valid(record.stamp) || (record.movement_saved && !record.suspected_movement)) {
        return false;
    }
    if (!record.automatic_bpm) {
        return !record.suspected_movement && !record.detail_only &&
               (record.heart_quality == MOVEMENT_HEART_QUALITY_UNSPECIFIED ||
                record.heart_quality == MOVEMENT_HEART_QUALITY_MISSING);
    }
    return record.automatic_bpm >= MOVEMENT_HEART_MIN_BPM && record.automatic_bpm <= MOVEMENT_HEART_MAX_BPM &&
           (!record.detail_only || !movement_record_pending(record)) &&
           (record.heart_quality == MOVEMENT_HEART_QUALITY_UNSPECIFIED ||
            record.heart_quality == MOVEMENT_HEART_QUALITY_MEASURED ||
            record.heart_quality == MOVEMENT_HEART_QUALITY_INFERRED ||
            record.heart_quality == MOVEMENT_HEART_QUALITY_ESTIMATED);
}

enum {
    CANDIDATE_BPM_COUNT = MOVEMENT_HEART_MAX_BPM - MOVEMENT_HEART_MIN_BPM + 1,
    SAVED_LOW_START = CANDIDATE_BPM_COUNT + 1,
    SAVED_LOW_COUNT = MOVEMENT_HEART_MIN_BPM - SAVED_LOW_START,
    SAVED_HIGH_START = MOVEMENT_HEART_MAX_BPM + 1,
    SAVED_HIGH_END = SAVED_HIGH_START + CANDIDATE_BPM_COUNT - SAVED_LOW_COUNT - 1,
};
_Static_assert(SAVED_LOW_COUNT > 0 && (unsigned)SAVED_HIGH_END < MOVEMENT_RECORD_NO_SIGNAL_DATA,
               "The missing-minute marker must not overlap BPM encodings");

uint16_t movement_record_automatic_data(movement_record_t record)
{
    uint16_t flags = record.detail_only ? MOVEMENT_RECORD_DETAIL_ONLY : 0;
    if (record.heart_quality == MOVEMENT_HEART_QUALITY_MISSING) {
        return MOVEMENT_RECORD_NO_SIGNAL_DATA;
    }
    if (record.heart_quality == MOVEMENT_HEART_QUALITY_MEASURED) {
        flags |= MOVEMENT_RECORD_HEART_MEASURED;
    } else if (record.heart_quality == MOVEMENT_HEART_QUALITY_INFERRED) {
        flags |= MOVEMENT_RECORD_HEART_INFERRED;
    } else if (record.heart_quality == MOVEMENT_HEART_QUALITY_ESTIMATED) {
        flags |= MOVEMENT_RECORD_HEART_ESTIMATED;
    }
    if (!record.suspected_movement) {
        return flags | record.automatic_bpm;
    }
    unsigned offset = record.automatic_bpm - MOVEMENT_HEART_MIN_BPM;
    if (!record.movement_saved) {
        return flags | (1 + offset);
    }
    // Use the space on either side of raw BPM values for confirmed candidates.
    unsigned saved = offset < SAVED_LOW_COUNT ? SAVED_LOW_START + offset : SAVED_HIGH_START + offset - SAVED_LOW_COUNT;
    return flags | saved;
}

movement_record_t movement_record_from_data(uint32_t stamp, uint16_t data)
{
    uint8_t automatic_data = (uint8_t)data;
    movement_record_t record = {.stamp = stamp, .automatic_bpm = automatic_data,
                                .detail_only = (data & MOVEMENT_RECORD_DETAIL_ONLY) != 0};
    const unsigned quality_mask = MOVEMENT_RECORD_HEART_MEASURED | MOVEMENT_RECORD_HEART_INFERRED;
    unsigned quality = data & quality_mask;
    if (data & ~(MOVEMENT_RECORD_DETAIL_ONLY | quality_mask | UINT8_MAX)) {
        record.automatic_bpm = UINT8_MAX;
        return record;
    }
    if (automatic_data == MOVEMENT_RECORD_NO_SIGNAL_DATA && !quality) {
        record.automatic_bpm = 0;
        record.heart_quality = MOVEMENT_HEART_QUALITY_MISSING;
        return record;
    }
    if (quality == MOVEMENT_RECORD_HEART_MEASURED) {
        record.heart_quality = MOVEMENT_HEART_QUALITY_MEASURED;
    } else if (quality == MOVEMENT_RECORD_HEART_INFERRED) {
        record.heart_quality = MOVEMENT_HEART_QUALITY_INFERRED;
    } else if (quality == MOVEMENT_RECORD_HEART_ESTIMATED) {
        record.heart_quality = MOVEMENT_HEART_QUALITY_ESTIMATED;
    }
    if (!automatic_data || (automatic_data >= MOVEMENT_HEART_MIN_BPM && automatic_data <= MOVEMENT_HEART_MAX_BPM) ||
        automatic_data > SAVED_HIGH_END) {
        return record;
    }
    record.suspected_movement = true;
    record.movement_saved = automatic_data > CANDIDATE_BPM_COUNT;
    if (automatic_data < SAVED_LOW_START) {
        record.automatic_bpm = MOVEMENT_HEART_MIN_BPM + automatic_data - 1;
    } else if (automatic_data < MOVEMENT_HEART_MIN_BPM) {
        record.automatic_bpm = MOVEMENT_HEART_MIN_BPM + automatic_data - SAVED_LOW_START;
    } else {
        record.automatic_bpm = MOVEMENT_HEART_MIN_BPM + SAVED_LOW_COUNT + automatic_data - SAVED_HIGH_START;
    }
    return record;
}

bool movement_log_append_record(movement_log_t *log, movement_record_t record)
{
    if (log->last_sequence == UINT32_MAX || !movement_record_valid(record)) {
        return false;
    }
    unsigned slot = movement_slot(++log->last_sequence);
    log->slots[slot] = record.stamp + 1;
    log->automatic_data[slot] = movement_record_automatic_data(record);
    if (log->count < MOVEMENT_CAPACITY) {
        ++log->count;
    }
    return true;
}

bool movement_log_undo(movement_log_t *log)
{
    if (!log->count) {
        return false;
    }
    unsigned slot = movement_slot(log->last_sequence);
    log->slots[slot] = 0;
    log->automatic_data[slot] = 0;
    --log->count;
    log->last_sequence = log->count ? log->last_sequence - 1 : 0;
    return true;
}

movement_record_t movement_log_newest(const movement_log_t *log, unsigned index)
{
    unsigned slot = movement_slot(log->last_sequence - index);
    return movement_record_from_data(log->slots[slot] - 1, log->automatic_data[slot]);
}

bool movement_log_latest(const movement_log_t *log, uint32_t *stamp)
{
    if (!log->count) {
        return false;
    }
    *stamp = movement_log_newest(log, 0).stamp;
    return true;
}

bool movement_log_contains(const movement_log_t *log, uint32_t sequence)
{
    return sequence && sequence <= log->last_sequence && log->last_sequence - sequence < log->count;
}

bool movement_log_latest_entry(const movement_log_t *log, movement_record_t *record, uint32_t *sequence)
{
    for (unsigned i = 0; i < log->count; ++i) {
        movement_record_t entry = movement_log_newest(log, i);
        if (movement_record_visible_in_details(entry)) {
            *record = entry;
            if (sequence) {
                *sequence = log->last_sequence - i;
            }
            return true;
        }
    }
    return false;
}

unsigned movement_record_wait_elapsed(int64_t elapsed_us)
{
    if (elapsed_us <= 0) {
        return MOVEMENT_RECORD_GUARD_SECONDS;
    }
    int64_t seconds = elapsed_us / INT64_C(1000000);
    return seconds < MOVEMENT_RECORD_GUARD_SECONDS ? MOVEMENT_RECORD_GUARD_SECONDS - (unsigned)seconds : 0;
}

unsigned movement_log_record_wait(const movement_log_t *log, uint32_t now)
{
    unsigned wait = 0;
    for (unsigned i = 0; i < log->count; ++i) {
        movement_record_t record = movement_log_newest(log, i);
        if (movement_record_is_heart(record)) {
            continue;
        }
        uint32_t stamp = record.stamp;
        if (stamp <= now && now - stamp < MOVEMENT_RECORD_GUARD_SECONDS) {
            unsigned remaining = MOVEMENT_RECORD_GUARD_SECONDS - (now - stamp);
            if (remaining > wait) {
                wait = remaining;
            }
        }
    }
    return wait;
}

movement_home_stats_t movement_home_stats(const movement_log_t *log, uint32_t now)
{
    movement_home_stats_t result = {0};
    int today = now / MOVEMENT_DAY;
    for (unsigned i = 0; i < log->count; ++i) {
        movement_record_t record = movement_log_newest(log, i);
        if (movement_record_is_heart(record)) {
            continue;
        }
        uint32_t stamp = record.stamp;
        int day = stamp / MOVEMENT_DAY;
        result.today += day == today;
        result.yesterday += day == today - 1;
        result.recent_hour += stamp <= now && now - stamp < MOVEMENT_HOUR;
    }
    return result;
}

movement_week_stats_t movement_week_stats(const movement_log_t *log, int end_day)
{
    movement_week_stats_t result = {0};
    int start_day = end_day - MOVEMENT_WEEK_DAYS + 1;
    for (unsigned i = 0; i < log->count; ++i) {
        movement_record_t record = movement_log_newest(log, i);
        if (movement_record_is_heart(record)) {
            continue;
        }
        int day = record.stamp / MOVEMENT_DAY;
        if (day >= start_day && day <= end_day) {
            unsigned *count = &result.counts[day - start_day];
            result.recorded_days += *count == 0;
            ++*count;
            ++result.total;
        }
    }
    return result;
}

movement_day_stats_t movement_day_stats(const movement_log_t *log, int day)
{
    movement_day_stats_t result = {0};
    for (unsigned i = 0; i < log->count; ++i) {
        movement_record_t record = movement_log_newest(log, i);
        uint32_t stamp = record.stamp;
        if ((int)(stamp / MOVEMENT_DAY) != day || !movement_record_visible_in_details(record)) {
            continue;
        }
        ++result.record_count;
        if (record.automatic_bpm) {
            continue;
        }
        if (result.total == 0 || stamp < result.first) {
            result.first = stamp;
        }
        if (result.total == 0 || stamp > result.last) {
            result.last = stamp;
        }
        ++result.total;
        ++result.hours[stamp % MOVEMENT_DAY / MOVEMENT_HOUR];
    }
    return result;
}

movement_hour_reference_t movement_today_hour_reference(const movement_log_t *log, uint32_t now)
{
    _Static_assert(MOVEMENT_REFERENCE_LOOKBACK_DAYS <= 16, "Reference dates must fit the per-hour mask");
    _Static_assert(MOVEMENT_CAPACITY * 10 <= UINT16_MAX, "Reference means must fit the result");
    movement_hour_reference_t result = {0};
    unsigned current_hour = now % MOVEMENT_DAY / MOVEMENT_HOUR;

    int today = (int)(now / MOVEMENT_DAY);
    uint16_t matched[MOVEMENT_HOURS_PER_DAY] = {0};
    uint16_t counts[MOVEMENT_HOURS_PER_DAY] = {0};
    uint8_t days[MOVEMENT_HOURS_PER_DAY] = {0};
    for (unsigned i = 0; i < log->count; ++i) {
        movement_record_t record = movement_log_newest(log, i);
        if (movement_record_is_heart(record)) {
            continue;
        }
        uint32_t stamp = record.stamp;
        int age = today - (int)(stamp / MOVEMENT_DAY);
        unsigned hour = stamp % MOVEMENT_DAY / MOVEMENT_HOUR;
        if (age <= 0 || age > MOVEMENT_REFERENCE_LOOKBACK_DAYS || hour < current_hour) {
            continue;
        }
        uint16_t day_mask = UINT16_C(1) << (age - 1);
        ++counts[hour];
        days[hour] += (matched[hour] & day_mask) == 0;
        matched[hour] |= day_mask;
    }
    for (unsigned hour = current_hour; hour < MOVEMENT_HOURS_PER_DAY; ++hour) {
        if (days[hour] >= MOVEMENT_REFERENCE_MIN_DAYS) {
            result.mean_tenths[hour] = (counts[hour] * 10u + days[hour] / 2u) / days[hour];
            ++result.count;
        }
    }
    return result;
}

int movement_hour_reference_adjacent(const movement_hour_reference_t *reference, int from, bool forward)
{
    int step = forward ? 1 : -1;
    for (int hour = from + step; hour >= 0 && hour < MOVEMENT_HOURS_PER_DAY; hour += step) {
        if (reference->mean_tenths[hour]) {
            return hour;
        }
    }
    return -1;
}

bool movement_adjacent_day(const movement_log_t *log, int day, int direction, int *result)
{
    bool found = false;
    for (unsigned i = 0; i < log->count; ++i) {
        movement_record_t record = movement_log_newest(log, i);
        if (!movement_record_visible_in_details(record)) {
            continue;
        }
        int candidate = record.stamp / MOVEMENT_DAY;
        int difference = (candidate - day) * direction;
        if (difference > 0 && (!found || difference < (*result - day) * direction)) {
            *result = candidate;
            found = true;
        }
    }
    return found;
}

bool movement_date_bounds(const movement_log_t *log, int *oldest, int *newest)
{
    bool found = false;
    for (unsigned i = 0; i < log->count; ++i) {
        movement_record_t record = movement_log_newest(log, i);
        if (!movement_record_visible_in_details(record)) {
            continue;
        }
        int day = record.stamp / MOVEMENT_DAY;
        if (!found || day < *oldest) {
            *oldest = day;
        }
        if (!found || day > *newest) {
            *newest = day;
        }
        found = true;
    }
    return found;
}

unsigned movement_history(const movement_log_t *log, int day, unsigned offset,
                          movement_record_t records[MOVEMENT_HISTORY_ROWS], uint32_t *sequences)
{
    unsigned count = 0;
    // Reverse insertion order keeps an accidentally mis-set clock from hiding new entries.
    for (unsigned i = 0; i < log->count && count < MOVEMENT_HISTORY_ROWS; ++i) {
        movement_record_t record = movement_log_newest(log, i);
        if ((int)(record.stamp / MOVEMENT_DAY) == day && movement_record_visible_in_details(record)) {
            if (offset) {
                --offset;
            } else {
                if (sequences) {
                    sequences[count] = log->last_sequence - i;
                }
                records[count++] = record;
            }
        }
    }
    return count;
}

unsigned movement_heart_history(const movement_log_t *log, bool pending_only,
                                unsigned offset, movement_record_t *entries,
                                unsigned limit, unsigned *total)
{
    unsigned count = 0;
    *total = 0;
    for (unsigned i = 0; i < log->count; ++i) {
        movement_record_t record = movement_log_newest(log, i);
        if (movement_record_is_heart(record) && !record.detail_only && (!pending_only || movement_record_pending(record)) &&
            (*total)++ >= offset && count < limit) {
            entries[count++] = record;
        }
    }
    return count;
}
