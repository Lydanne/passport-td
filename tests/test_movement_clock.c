#include "movement_clock.h"

#include <assert.h>
#include <inttypes.h>
#include <stdio.h>

static void test_confirm_after_midnight(void)
{
    const int64_t received_at = 6 * INT64_C(1000000);
    uint32_t sent_stamp;
    assert(movement_date_encode((movement_date_t){2026, 12, 7, 23, 59, 59}, &sent_stamp));
    char digits[MOVEMENT_PHONE_TIME_MAX_DIGITS + 1];
    int length = snprintf(digits, sizeof(digits), "%" PRIu64, (uint64_t)sent_stamp * 1000 + 750);

    movement_clock_sample_t clock;
    assert(movement_clock_parse(digits, (size_t)length, received_at, &clock));
    assert(clock.stamp == sent_stamp && clock.started_at_us == received_at - 750000);

    uint32_t stamp;
    assert(movement_clock_at(clock, received_at + 249999, &stamp) && stamp == sent_stamp);
    assert(movement_clock_at(clock, received_at + 250000, &stamp) && stamp == sent_stamp + 1);
    assert(movement_clock_at(clock, received_at + 3400000, &stamp) && stamp == sent_stamp + 4);
    movement_date_t date = movement_date_decode(stamp);
    assert(date.year == 2026 && date.month == 12 && date.day == 8 && date.second == 3);
}

static void test_input_and_date_bounds(void)
{
    movement_clock_sample_t clock;
    uint32_t stamp;
    assert(movement_clock_parse("789", 3, 100000, &clock));
    assert(clock.started_at_us == -689000);
    assert(movement_clock_at(clock, 100000, &stamp) && stamp == 0);
    assert(movement_clock_at(clock, 311000, &stamp) && stamp == 1);
    assert(!movement_clock_at(clock, clock.started_at_us - 1, &stamp));
    assert(!movement_clock_at(clock, INT64_MAX, &stamp));

    assert(!movement_clock_parse("", 0, 0, &clock));
    assert(!movement_clock_parse("12x", 3, 0, &clock));
    assert(!movement_clock_parse("-1", 2, 0, &clock));
    assert(!movement_clock_parse("12\n", 3, 0, &clock));
    assert(!movement_clock_parse("1", 1, -1, &clock));
    assert(!movement_clock_parse("99999999999999", 14, 0, &clock));
    assert(!movement_clock_parse("9999999999999", 13, 0, &clock));

    assert(movement_date_encode((movement_date_t){2099, 12, 31, 23, 59, 59}, &stamp));
    char digits[MOVEMENT_PHONE_TIME_MAX_DIGITS + 1];
    int length = snprintf(digits, sizeof(digits), "%" PRIu64, (uint64_t)stamp * 1000 + 999);
    assert(movement_clock_parse(digits, (size_t)length, 2000000, &clock));
    assert(!movement_clock_at(clock, 2001000, &stamp));

    length = snprintf(digits, sizeof(digits), "%" PRIu64, ((uint64_t)clock.stamp + 1) * 1000);
    assert(!movement_clock_parse(digits, (size_t)length, 2000000, &clock));
}

static void test_manual_clock_editor(void)
{
    movement_clock_editor_t editor = {
        .date = {2024, 2, 29, 12, 57, 0},
        .field = MOVEMENT_YEAR,
    };
    movement_clock_arrow(&editor, true, false);
    assert(editor.field == MOVEMENT_CONFIRM_TIME && !editor.editing);
    assert(movement_clock_confirm(&editor));
    movement_clock_arrow(&editor, false, false);
    assert(editor.field == MOVEMENT_YEAR && editor.date.year == 2024);

    assert(!movement_clock_confirm(&editor) && editor.editing);
    movement_clock_arrow(&editor, true, true);
    assert(editor.field == MOVEMENT_YEAR && editor.date.year == 2029 && editor.date.day == 28);
    movement_clock_cancel_field(&editor);
    assert(!editor.editing && editor.date.year == 2024 && editor.date.day == 29);

    movement_clock_arrow(&editor, false, false);
    assert(editor.field == MOVEMENT_MONTH && editor.date.month == 2);
    assert(!movement_clock_confirm(&editor) && editor.editing);
    movement_clock_arrow(&editor, true, false);
    assert(!movement_clock_confirm(&editor) && !editor.editing);
    assert(editor.field == MOVEMENT_MONTH && editor.date.month == 3);

    movement_clock_arrow(&editor, false, false);
    assert(editor.field == MOVEMENT_DATE && editor.date.day == 29);
    movement_clock_arrow(&editor, false, false);
    assert(editor.field == MOVEMENT_HOURS && editor.date.hour == 12);
    movement_clock_arrow(&editor, false, false);
    assert(editor.field == MOVEMENT_MINUTES && editor.date.minute == 57);
    assert(!movement_clock_confirm(&editor) && editor.editing);
    movement_clock_arrow(&editor, true, true);
    assert(editor.date.minute == 2);
    assert(!movement_clock_confirm(&editor) && !editor.editing);
    movement_clock_arrow(&editor, false, false);
    assert(editor.field == MOVEMENT_CONFIRM_TIME && movement_clock_confirm(&editor));
    uint32_t stamp;
    assert(movement_date_encode(editor.date, &stamp));
}

static void test_entry_editor_seconds(void)
{
    movement_clock_editor_t editor = {
        .date = {2026, 12, 8, 23, 59, 58},
        .field = MOVEMENT_MINUTES,
        .show_seconds = true,
    };
    movement_clock_arrow(&editor, false, false);
    assert(editor.field == MOVEMENT_SECONDS && !movement_clock_confirm(&editor));
    movement_clock_arrow(&editor, true, true);
    assert(editor.date.minute == 59 && editor.date.second == 3);
    movement_clock_cancel_field(&editor);
    assert(editor.date.second == 58);
    assert(!movement_clock_confirm(&editor));
    movement_clock_arrow(&editor, true, false);
    assert(!movement_clock_confirm(&editor) && editor.date.second == 59);
    movement_clock_arrow(&editor, false, false);
    assert(editor.field == MOVEMENT_CONFIRM_TIME && movement_clock_confirm(&editor));
}

int main(void)
{
    test_confirm_after_midnight();
    test_input_and_date_bounds();
    test_manual_clock_editor();
    test_entry_editor_seconds();
    puts("Movement phone clock synchronization and manual editing: PASS");
    return 0;
}
