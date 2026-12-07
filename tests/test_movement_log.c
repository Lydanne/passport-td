#include "movement_log.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static uint32_t date(unsigned year, unsigned month, unsigned day, unsigned h, unsigned m, unsigned s)
{
    uint32_t stamp;
    assert(movement_date_encode((movement_date_t){year, month, day, h, m, s}, &stamp));
    return stamp;
}

static void test_calendar(void)
{
    assert(date(2020, 1, 1, 0, 0, 0) == 0);
    assert(date(2024, 3, 1, 0, 0, 0) - date(2024, 2, 28, 23, 59, 59) == MOVEMENT_DAY + 1);
    assert(date(2025, 3, 1, 0, 0, 0) - date(2025, 2, 28, 23, 59, 59) == 1);
    uint32_t stamp = date(2099, 12, 31, 23, 59, 59);
    assert(movement_stamp_valid(stamp) && !movement_stamp_valid(stamp + 1));
    assert(!movement_date_encode((movement_date_t){2025, 2, 29, 0, 0, 0}, &stamp));
    assert(!movement_date_encode((movement_date_t){2025, 1, 1, 24, 0, 0}, &stamp));

    // Round trip every supported date, including the signed 32-bit Unix rollover.
    for (uint32_t day = 0; movement_stamp_valid(day); day += MOVEMENT_DAY) {
        assert(movement_date_encode(movement_date_decode(day), &stamp));
        assert(stamp == day);
    }
    movement_date_t edit = {2024, 2, 29, 0, 0, 0};
    movement_date_adjust(&edit, MOVEMENT_YEAR, 1);
    assert(edit.year == 2025 && edit.day == 28);
    movement_date_adjust(&edit, MOVEMENT_DATE, 1);
    assert(edit.day == 1);
    movement_date_adjust(&edit, MOVEMENT_MINUTES, -5);
    assert(edit.minute == 55);
}

static void test_aggregates(void)
{
    movement_log_t log = {0};
    const uint32_t now = date(2026, 12, 7, 0, 30, 0);
    const int today = now / MOVEMENT_DAY;
    assert(movement_log_append(&log, now - 3600));             // exactly outside the last hour
    assert(movement_log_append(&log, now - 3599));             // yesterday, inside the last hour
    assert(movement_log_append(&log, now - 60));
    assert(movement_log_append(&log, now + 60));               // clock moved backward after logging
    assert(movement_log_append(&log, now - 6 * MOVEMENT_DAY));
    assert(movement_log_append(&log, now - 7 * MOVEMENT_DAY));
    assert(movement_log_append(&log, now - 1));                // inserted later than a newer time
    assert(movement_log_append(&log, now - 1));                // more than one press in a second

    movement_home_stats_t home = movement_home_stats(&log, now);
    assert(home.today == 4 && home.yesterday == 2 && home.recent_hour == 4);
    movement_week_stats_t week = movement_week_stats(&log, today);
    assert(week.total == 7 && week.recorded_days == 3);
    assert(week.counts[0] == 1 && week.counts[5] == 2 && week.counts[6] == 4);
    movement_day_stats_t day = movement_day_stats(&log, today);
    assert(day.total == 4 && day.hours[0] == 4);
    assert(day.first == now - 60 && day.last == now + 60);

    int nearest, oldest, newest;
    assert(movement_adjacent_day(&log, today - 1, -1, &nearest) && nearest == today - 6);
    assert(movement_adjacent_day(&log, today - 3, 1, &nearest) && nearest == today - 1);
    assert(!movement_adjacent_day(&log, today, 1, &nearest));
    assert(movement_date_bounds(&log, &oldest, &newest));
    assert(oldest == today - 7 && newest == today);
    uint32_t stamps[MOVEMENT_HISTORY_ROWS];
    assert(movement_history(&log, today, 1, stamps) == 3);
    assert(stamps[0] == now - 1 && stamps[1] == now + 60 && stamps[2] == now - 60);

    assert(movement_log_undo(&log));
    assert(movement_day_stats(&log, today).total == 3);
}

static void test_next_hour_reference(void)
{
    movement_log_t log = {0};
    uint32_t now = date(2026, 12, 7, 12, 42, 0);
    uint32_t hour_start = date(2026, 12, 7, 13, 0, 0);
    movement_hour_reference_t reference = movement_next_hour_reference(&log, now);
    assert(reference.hour == 13 && reference.recorded_days == 0 && reference.mean_tenths == 0);

    assert(movement_log_append(&log, hour_start - MOVEMENT_DAY));
    assert(movement_log_append(&log, hour_start - MOVEMENT_DAY));
    assert(movement_log_append(&log, hour_start - MOVEMENT_REFERENCE_LOOKBACK_DAYS * MOVEMENT_DAY));
    reference = movement_next_hour_reference(&log, now);
    assert(reference.recorded_days == 2 && reference.mean_tenths == 0);

    for (unsigned i = 0; i < 5; ++i) {
        assert(movement_log_append(&log, hour_start - 5 * MOVEMENT_DAY + i));
    }
    assert(movement_log_append(&log, hour_start - (MOVEMENT_REFERENCE_LOOKBACK_DAYS + 1) * MOVEMENT_DAY));
    assert(movement_log_append(&log, hour_start - 2 * MOVEMENT_DAY - 1));
    assert(movement_log_append(&log, hour_start - 2 * MOVEMENT_DAY + MOVEMENT_HOUR));
    assert(movement_log_append(&log, hour_start));
    assert(movement_log_append(&log, hour_start + MOVEMENT_DAY));
    reference = movement_next_hour_reference(&log, now);
    assert(reference.recorded_days == 3 && reference.mean_tenths == 27);

    reference = movement_next_hour_reference(&log, date(2026, 12, 7, 22, 59, 59));
    assert(reference.hour == 23);
    reference = movement_next_hour_reference(&log, date(2026, 12, 7, 23, 0, 0));
    assert(reference.hour == MOVEMENT_HOURS_PER_DAY && reference.recorded_days == 0);
    reference = movement_next_hour_reference(&log, date(2026, 12, 8, 0, 0, 0));
    assert(reference.hour == 1);
    reference = movement_next_hour_reference(&log, 0);
    assert(reference.hour == 1 && reference.recorded_days == 0);
}

static void test_record_guard_window(void)
{
    const int64_t guard_us = (int64_t)MOVEMENT_RECORD_GUARD_SECONDS * 1000000;
    assert(movement_record_wait_elapsed(-1) == MOVEMENT_RECORD_GUARD_SECONDS);
    assert(movement_record_wait_elapsed(0) == MOVEMENT_RECORD_GUARD_SECONDS);
    assert(movement_record_wait_elapsed(999999) == MOVEMENT_RECORD_GUARD_SECONDS);
    assert(movement_record_wait_elapsed(1000000) == MOVEMENT_RECORD_GUARD_SECONDS - 1);
    assert(movement_record_wait_elapsed(guard_us - 1) == 1);
    assert(movement_record_wait_elapsed(guard_us) == 0);

    movement_log_t log = {0};
    const uint32_t midnight = date(2026, 12, 8, 0, 0, 0);
    assert(movement_log_record_wait(&log, midnight) == 0);
    assert(movement_log_append(&log, midnight + 30));
    assert(movement_log_append(&log, midnight - MOVEMENT_RECORD_GUARD_SECONDS));
    assert(movement_log_record_wait(&log, midnight) == 0);

    assert(movement_log_append(&log, midnight - MOVEMENT_RECORD_GUARD_SECONDS + 1));
    assert(movement_log_append(&log, midnight - MOVEMENT_DAY));
    assert(movement_log_record_wait(&log, midnight) == 1);
    assert(movement_log_record_wait(&log, midnight + 1) == 0);
    assert(movement_log_undo(&log) && movement_log_undo(&log));
    assert(movement_log_record_wait(&log, midnight) == 0);

    assert(movement_log_append(&log, midnight));
    assert(movement_log_record_wait(&log, midnight) == MOVEMENT_RECORD_GUARD_SECONDS);
    assert(movement_log_record_wait(&log, midnight + 5) == MOVEMENT_RECORD_GUARD_SECONDS - 5);
    assert(movement_log_record_wait(&log, midnight + MOVEMENT_RECORD_GUARD_SECONDS) == 30);
    assert(movement_log_record_wait(&log, midnight + MOVEMENT_RECORD_GUARD_SECONDS + 30) == 0);
}

static void test_capacity_and_restart(void)
{
    static movement_log_t log;
    static movement_log_t restored;
    movement_restore_t restore = {0};
    for (uint32_t stamp = 0; stamp < MOVEMENT_CAPACITY + 13; ++stamp) {
        assert(movement_log_append(&log, stamp));
    }
    assert(log.count == MOVEMENT_CAPACITY);
    assert(movement_day_stats(&log, 0).first == 13);

    // NVS enumeration has no ordering guarantee. Restore the wrapped ring in reverse.
    for (unsigned index = 0; index < log.count; ++index) {
        uint32_t seq = log.last_sequence - index;
        assert(movement_restore_add(&restored, &restore, seq, log.slots[movement_slot(seq)] - 1));
    }
    assert(movement_restore_finish(&restored, &restore));
    assert(restored.count == log.count && restored.last_sequence == log.last_sequence);
    assert(memcmp(restored.slots, log.slots, sizeof(log.slots)) == 0);

    uint32_t stamps[MOVEMENT_HISTORY_ROWS];
    assert(movement_history(&restored, 0, MOVEMENT_CAPACITY - 2, stamps) == 2);
    assert(stamps[0] == 14 && stamps[1] == 13);
    assert(movement_log_undo(&restored));
    assert(restored.count == MOVEMENT_CAPACITY - 1);
    assert(movement_log_append(&restored, 42));
    assert(movement_log_latest(&restored, &stamps[0]) && stamps[0] == 42);
    for (unsigned remaining = MOVEMENT_CAPACITY; remaining; --remaining) {
        assert(movement_log_undo(&restored));
    }
    assert(!movement_log_undo(&restored));
    assert(movement_log_append(&restored, 0));
    assert(movement_log_latest(&restored, &stamps[0]) && stamps[0] == 0);
    assert(restored.last_sequence == 1);
}

static void test_bad_restore(void)
{
    movement_log_t log = {0};
    movement_restore_t restore = {0};
    assert(!movement_restore_add(&log, &restore, 0, 0));
    assert(!movement_restore_add(&log, &restore, 1, UINT32_MAX));
    assert(movement_restore_add(&log, &restore, 1, 0));
    assert(!movement_restore_add(&log, &restore, MOVEMENT_CAPACITY + 1, 1));
    assert(movement_restore_add(&log, &restore, 3, 1));
    assert(!movement_restore_finish(&log, &restore));
}

int main(void)
{
    test_calendar();
    test_aggregates();
    test_next_hour_reference();
    test_record_guard_window();
    test_capacity_and_restart();
    test_bad_restore();
    puts("Movement log tests: PASS");
    return 0;
}
