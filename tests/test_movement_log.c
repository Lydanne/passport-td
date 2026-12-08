#include "movement_log.h"
#include "movement_heart.h"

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
    movement_record_t records[MOVEMENT_HISTORY_ROWS];
    assert(movement_history(&log, today, 1, records, NULL) == 3);
    assert(records[0].stamp == now - 1 && records[1].stamp == now + 60 && records[2].stamp == now - 60);

    assert(movement_log_undo(&log));
    assert(movement_day_stats(&log, today).total == 3);
}

static void test_today_hour_reference(void)
{
    movement_log_t log = {0};
    uint32_t now = date(2026, 12, 7, 12, 42, 0);
    uint32_t midnight = now - now % MOVEMENT_DAY;
    uint32_t hour_13 = midnight + 13 * MOVEMENT_HOUR;
    movement_hour_reference_t reference = movement_today_hour_reference(&log, now);
    assert(reference.count == 0);

    assert(movement_log_append(&log, hour_13 - MOVEMENT_DAY));
    assert(movement_log_append(&log, hour_13 - MOVEMENT_DAY));
    assert(movement_log_append(&log, hour_13 - MOVEMENT_REFERENCE_LOOKBACK_DAYS * MOVEMENT_DAY));
    reference = movement_today_hour_reference(&log, now);
    assert(reference.count == 0 && reference.mean_tenths[13] == 0);
    for (unsigned i = 0; i < 5; ++i) {
        assert(movement_log_append(&log, hour_13 - 5 * MOVEMENT_DAY + i));
    }
    assert(movement_log_append(&log, hour_13 - (MOVEMENT_REFERENCE_LOOKBACK_DAYS + 1) * MOVEMENT_DAY));
    assert(movement_log_append(&log, hour_13));
    assert(movement_log_append(&log, hour_13 + MOVEMENT_DAY));

    for (unsigned age = 1; age <= 3; ++age) {
        uint32_t previous = midnight - age * MOVEMENT_DAY;
        assert(movement_log_append(&log, previous + 11 * MOVEMENT_HOUR));
        assert(movement_log_append(&log, previous + 12 * MOVEMENT_HOUR));
        assert(movement_log_append(&log, previous + 17 * MOVEMENT_HOUR));
        for (unsigned i = 0; i < age; ++i) {
            assert(movement_log_append(&log, previous + 23 * MOVEMENT_HOUR + i));
        }
    }
    assert(movement_log_append(&log, now));
    assert(movement_log_append(&log, midnight + 14 * MOVEMENT_HOUR - MOVEMENT_DAY));
    assert(movement_log_append(&log, midnight + 14 * MOVEMENT_HOUR - 2 * MOVEMENT_DAY));
    assert(movement_log_append_record(&log, (movement_record_t){
        .stamp = midnight + 14 * MOVEMENT_HOUR - 3 * MOVEMENT_DAY, .automatic_bpm = 146,
    }));
    reference = movement_today_hour_reference(&log, now);
    assert(reference.count == 4 && reference.mean_tenths[11] == 0);
    assert(reference.mean_tenths[12] == 10 && reference.mean_tenths[13] == 27);
    assert(reference.mean_tenths[14] == 0 && reference.mean_tenths[17] == 10);
    assert(reference.mean_tenths[23] == 20);
    assert(movement_hour_reference_adjacent(&reference, -1, true) == 12);
    assert(movement_hour_reference_adjacent(&reference, 13, true) == 17);
    assert(movement_hour_reference_adjacent(&reference, 17, false) == 13);
    assert(movement_hour_reference_adjacent(&reference, 23, true) == -1);
    assert(movement_hour_reference_adjacent(&reference, 12, false) == -1);

    reference = movement_today_hour_reference(&log, midnight + 13 * MOVEMENT_HOUR);
    assert(reference.count == 3 && reference.mean_tenths[12] == 0 && reference.mean_tenths[13] == 27);
    reference = movement_today_hour_reference(&log, midnight + MOVEMENT_DAY - 1);
    assert(reference.count == 1 && reference.mean_tenths[23] == 20);
    reference = movement_today_hour_reference(&log, midnight + MOVEMENT_DAY);
    assert(reference.mean_tenths[11] == 10 && reference.mean_tenths[14] == 0);
    assert(movement_today_hour_reference(&log, 0).count == 0);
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

    movement_record_t records[MOVEMENT_HISTORY_ROWS];
    assert(movement_history(&restored, 0, MOVEMENT_CAPACITY - 2, records, NULL) == 2);
    assert(records[0].stamp == 14 && records[1].stamp == 13);
    assert(movement_log_undo(&restored));
    assert(restored.count == MOVEMENT_CAPACITY - 1);
    assert(movement_log_append(&restored, 42));
    uint32_t stamp;
    assert(movement_log_latest(&restored, &stamp) && stamp == 42);
    for (unsigned remaining = MOVEMENT_CAPACITY; remaining; --remaining) {
        assert(movement_log_undo(&restored));
    }
    assert(!movement_log_undo(&restored));
    assert(movement_log_append(&restored, 0));
    assert(movement_log_latest(&restored, &stamp) && stamp == 0);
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

static void test_record_sources(void)
{
    movement_log_t log = {0};
    uint32_t now = date(2026, 12, 7, 12, 10, 0);
    int today = now / MOVEMENT_DAY;
    assert(movement_log_append_record(&log, (movement_record_t){.stamp = now, .automatic_bpm = 146}));
    assert(movement_log_append_record(&log, (movement_record_t){.stamp = now - MOVEMENT_DAY, .automatic_bpm = 151}));
    assert(movement_log_record_wait(&log, now) == 0);
    assert(movement_home_stats(&log, now).recent_hour == 0);
    assert(movement_week_stats(&log, today).total == 0);
    assert(movement_day_stats(&log, today - 1).record_count == 1);
    assert(movement_day_stats(&log, today - 1).total == 0);
    assert(movement_log_append(&log, now));
    assert(movement_log_record_wait(&log, now) == MOVEMENT_RECORD_GUARD_SECONDS);
    movement_day_stats_t day = movement_day_stats(&log, today);
    assert(day.record_count == 2 && day.total == 1 && day.first == now && day.last == now);
    movement_record_t records[MOVEMENT_HISTORY_ROWS];
    uint32_t sequences[MOVEMENT_HISTORY_ROWS];
    assert(movement_history(&log, today, 0, records, sequences) == 2);
    assert(sequences[0] == 3 && sequences[1] == 1);
    assert(movement_log_contains(&log, sequences[0]) && !movement_log_contains(&log, 0));
    assert(records[0].stamp == now && !records[0].automatic_bpm);
    assert(records[1].stamp == now && records[1].automatic_bpm == 146);
}

static void test_heart_candidates_and_paging(void)
{
    movement_log_t log = {0};
    assert(movement_log_append(&log, 90));
    assert(movement_log_append_record(&log, (movement_record_t){
        .stamp = 120, .automatic_bpm = 145, .suspected_movement = true,
    }));
    assert(movement_log_append_record(&log, (movement_record_t){.stamp = 122, .automatic_bpm = 146}));
    assert(movement_log_append(&log, 150)); // The time was set back before the next estimate.
    assert(movement_log_append(&log, 139)); // Manual records never add a candidate flag.
    assert(movement_log_append_record(&log, (movement_record_t){.stamp = 140, .automatic_bpm = 147}));
    assert(movement_log_append_record(&log, (movement_record_t){
        .stamp = 160, .automatic_bpm = 148, .suspected_movement = true,
    }));
    assert(movement_log_append_record(&log, (movement_record_t){.stamp = 162, .automatic_bpm = 149}));
    assert(movement_log_append(&log, 162));
    assert(!movement_log_append_record(&log, (movement_record_t){.stamp = 180, .suspected_movement = true}));

    unsigned total;
    movement_record_t entries[3];
    assert(movement_heart_history(&log, false, 0, NULL, 0, &total) == 0 && total == 5);
    assert(movement_heart_history(&log, false, 0, entries, 3, &total) == 3 && total == 5);
    assert(entries[0].automatic_bpm == 149 && !entries[0].suspected_movement);
    assert(entries[1].automatic_bpm == 148 && entries[1].suspected_movement);
    assert(entries[2].automatic_bpm == 147 && !entries[2].suspected_movement);
    assert(movement_heart_history(&log, false, 3, entries, 3, &total) == 2 && total == 5);
    assert(entries[0].automatic_bpm == 146 && !entries[0].suspected_movement);
    assert(entries[1].automatic_bpm == 145 && entries[1].suspected_movement);
    assert(movement_heart_history(&log, false, 6, entries, 3, &total) == 0 && total == 5);
    assert(movement_heart_history(&log, true, 1, entries, 3, &total) == 1 && total == 2);
    assert(entries[0].stamp == 120 && movement_record_pending(entries[0]));
    assert(movement_day_stats(&log, 0).record_count == 7);
    movement_record_t visible[MOVEMENT_HISTORY_ROWS];
    uint32_t sequences[MOVEMENT_HISTORY_ROWS];
    assert(movement_history(&log, 0, 5, visible, sequences) == 2);
    assert(visible[0].stamp == 122 && visible[1].stamp == 90 && sequences[0] == 3 && sequences[1] == 1);

    movement_record_t candidate = {.stamp = MOVEMENT_DAY, .automatic_bpm = 145, .suspected_movement = true};
    assert(movement_log_append_record(&log, candidate));
    int oldest, newest;
    assert(movement_date_bounds(&log, &oldest, &newest) && oldest == 0 && newest == 0);
    assert(!movement_adjacent_day(&log, 0, 1, &newest));

    candidate.movement_saved = true;
    log.automatic_data[movement_slot(log.last_sequence)] = movement_record_automatic_data(candidate);
    assert(movement_adjacent_day(&log, 0, 1, &newest) && newest == 1);
    assert(movement_history(&log, 1, 0, visible, sequences) == 1 && visible[0].movement_saved);
    assert(sequences[0] == log.last_sequence);
    assert(movement_day_stats(&log, 1).record_count == 1 && movement_day_stats(&log, 1).total == 0);
    assert(movement_heart_history(&log, true, 0, entries, 3, &total) == 2 && total == 2);

    for (unsigned bpm = MOVEMENT_HEART_MIN_BPM; bpm <= MOVEMENT_HEART_MAX_BPM; ++bpm) {
        candidate.automatic_bpm = bpm;
        uint8_t packed = movement_record_automatic_data(candidate);
        movement_record_t decoded = movement_record_from_data(candidate.stamp, packed);
        assert(movement_record_valid(decoded) && decoded.automatic_bpm == bpm);
        assert(decoded.suspected_movement && decoded.movement_saved);
    }
}

static void test_missing_minute_only_appears_in_heart_records(void)
{
    movement_log_t log = {0};
    const movement_record_t missing = {.stamp = MOVEMENT_DAY, .heart_quality = MOVEMENT_HEART_QUALITY_MISSING};
    assert(movement_log_append(&log, 60));
    assert(movement_log_append_record(&log, (movement_record_t){.stamp = 120, .automatic_bpm = 145}));
    assert(movement_log_append_record(&log, missing));

    unsigned total;
    movement_record_t entries[MOVEMENT_HISTORY_ROWS];
    assert(movement_heart_history(&log, false, 0, entries, 2, &total) == 2 && total == 2);
    assert(entries[0].stamp == MOVEMENT_DAY && entries[0].heart_quality == MOVEMENT_HEART_QUALITY_MISSING);
    assert(entries[1].automatic_bpm == 145);
    assert(!movement_heart_history(&log, true, 0, entries, 2, &total) && !total);
    assert(!movement_history(&log, 1, 0, entries, NULL) && !movement_day_stats(&log, 1).record_count);
    assert(movement_history(&log, 0, 0, entries, NULL) == 2);
    int oldest, newest;
    assert(movement_date_bounds(&log, &oldest, &newest) && oldest == 0 && newest == 0);
    assert(!movement_log_record_wait(&log, MOVEMENT_DAY) && !movement_home_stats(&log, MOVEMENT_DAY).today);

    uint32_t sequence;
    assert(movement_log_latest_entry(&log, &entries[0], &sequence));
    assert(sequence == 2 && entries[0].automatic_bpm == 145);
}

static void test_latest_entry_skips_pending_movement_until_saved(void)
{
    movement_log_t log = {0};
    assert(movement_log_append(&log, 60));
    movement_record_t candidate = {.stamp = 120, .automatic_bpm = 145, .suspected_movement = true};
    assert(movement_log_append_record(&log, candidate));

    movement_record_t latest;
    uint32_t sequence;
    assert(movement_log_latest_entry(&log, &latest, &sequence));
    assert(sequence == 1 && latest.stamp == 60 && !latest.automatic_bpm);

    candidate.movement_saved = true;
    log.automatic_data[movement_slot(log.last_sequence)] = movement_record_automatic_data(candidate);
    assert(movement_log_latest_entry(&log, &latest, &sequence));
    assert(sequence == 2 && latest.stamp == 120 && latest.movement_saved);
}

int main(void)
{
    test_calendar();
    test_aggregates();
    test_today_hour_reference();
    test_record_guard_window();
    test_capacity_and_restart();
    test_bad_restore();
    test_record_sources();
    test_heart_candidates_and_paging();
    test_missing_minute_only_appears_in_heart_records();
    test_latest_entry_skips_pending_movement_until_saved();
    puts("Movement log tests: PASS");
    return 0;
}
