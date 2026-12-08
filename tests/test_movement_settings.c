#include "movement_settings.h"
#include "movement_heart.h"

#include <assert.h>
#include <stdio.h>

static void test_selection(void)
{
    movement_settings_editor_t editor = {.field = MOVEMENT_SETTING_THEME};
    movement_settings_t settings = MOVEMENT_SETTINGS_DEFAULT;
    const movement_setting_field_t down[] = {
        MOVEMENT_SETTING_VOLUME, MOVEMENT_SETTING_BRIGHTNESS, MOVEMENT_SETTING_RECORD_GUARD,
        MOVEMENT_SETTING_HOURLY_REFERENCE, MOVEMENT_SETTING_DAILY_REFERENCE,
        MOVEMENT_SETTING_SAVE, MOVEMENT_SETTING_CLEAR, MOVEMENT_SETTING_THEME,
    };
    const movement_setting_field_t up[] = {
        MOVEMENT_SETTING_CLEAR, MOVEMENT_SETTING_SAVE, MOVEMENT_SETTING_DAILY_REFERENCE,
        MOVEMENT_SETTING_HOURLY_REFERENCE, MOVEMENT_SETTING_RECORD_GUARD,
        MOVEMENT_SETTING_BRIGHTNESS, MOVEMENT_SETTING_VOLUME, MOVEMENT_SETTING_THEME,
    };
    for (unsigned i = 0; i < sizeof(down) / sizeof(down[0]); ++i) {
        movement_settings_arrow(&editor, &settings, false, false);
        assert(editor.field == down[i] && !editor.editing);
    }
    for (unsigned i = 0; i < sizeof(up) / sizeof(up[0]); ++i) {
        movement_settings_arrow(&editor, &settings, true, true);
        assert(editor.field == up[i] && !editor.editing);
    }
    assert(settings.theme == MOVEMENT_THEME_PINK && settings.volume == 70 && settings.brightness == 65);
    assert(!settings.record_guard_disabled);
    assert(!settings.hourly_reference && !settings.daily_reference && !settings.heart_movement_min_bpm);
}

static void test_confirm_and_cancel(void)
{
    movement_settings_t settings = MOVEMENT_SETTINGS_DEFAULT;
    movement_settings_editor_t editor = {.field = MOVEMENT_SETTING_THEME};
    assert(movement_settings_confirm(&editor, &settings) == MOVEMENT_SETTINGS_STAY);
    assert(editor.editing && settings.theme == MOVEMENT_THEME_PINK);
    movement_settings_arrow(&editor, &settings, true, false);
    assert(editor.field == MOVEMENT_SETTING_THEME && settings.theme == MOVEMENT_THEME_DARK);
    assert(movement_settings_confirm(&editor, &settings) == MOVEMENT_SETTINGS_STAY);
    assert(!editor.editing && settings.theme == MOVEMENT_THEME_DARK);

    movement_settings_arrow(&editor, &settings, false, false);
    assert(editor.field == MOVEMENT_SETTING_VOLUME && settings.volume == 70);
    assert(movement_settings_confirm(&editor, &settings) == MOVEMENT_SETTINGS_STAY);
    movement_settings_arrow(&editor, &settings, false, false);
    assert(editor.editing && settings.volume == 60);
    movement_settings_cancel_field(&editor, &settings);
    assert(!editor.editing && editor.field == MOVEMENT_SETTING_VOLUME && settings.volume == 70);
    assert(settings.theme == MOVEMENT_THEME_DARK);
}

static void test_values_and_actions(void)
{
    movement_settings_t settings = {.theme = MOVEMENT_THEME_DARK, .volume = 97, .brightness = 98};
    movement_settings_editor_t editor = {.field = MOVEMENT_SETTING_VOLUME};
    assert(movement_settings_confirm(&editor, &settings) == MOVEMENT_SETTINGS_STAY);
    movement_settings_arrow(&editor, &settings, true, false);
    movement_settings_arrow(&editor, &settings, true, false);
    assert(settings.volume == 100);
    for (unsigned i = 0; i < 11; ++i) {
        movement_settings_arrow(&editor, &settings, false, false);
    }
    assert(settings.volume == 0);
    assert(movement_settings_confirm(&editor, &settings) == MOVEMENT_SETTINGS_STAY);

    movement_settings_arrow(&editor, &settings, false, false);
    assert(editor.field == MOVEMENT_SETTING_BRIGHTNESS);
    assert(movement_settings_confirm(&editor, &settings) == MOVEMENT_SETTINGS_STAY);
    movement_settings_arrow(&editor, &settings, true, false);
    movement_settings_arrow(&editor, &settings, false, false);
    assert(settings.brightness == 95);
    for (unsigned i = 0; i < 16; ++i) {
        movement_settings_arrow(&editor, &settings, false, false);
    }
    assert(settings.brightness == MOVEMENT_BRIGHTNESS_MIN);
    assert(movement_settings_confirm(&editor, &settings) == MOVEMENT_SETTINGS_STAY);

    movement_settings_arrow(&editor, &settings, false, false);
    assert(editor.field == MOVEMENT_SETTING_RECORD_GUARD);
    assert(movement_settings_confirm(&editor, &settings) == MOVEMENT_SETTINGS_STAY);
    assert(editor.editing && !settings.record_guard_disabled);
    movement_settings_arrow(&editor, &settings, false, false);
    assert(settings.record_guard_disabled);
    movement_settings_arrow(&editor, &settings, true, false);
    assert(!settings.record_guard_disabled);
    movement_settings_arrow(&editor, &settings, false, false);
    assert(movement_settings_confirm(&editor, &settings) == MOVEMENT_SETTINGS_STAY);
    assert(!editor.editing && settings.record_guard_disabled);

    editor.field = MOVEMENT_SETTING_SAVE;
    assert(movement_settings_confirm(&editor, &settings) == MOVEMENT_SETTINGS_SAVE && !editor.editing);
    movement_settings_arrow(&editor, &settings, false, false);
    assert(movement_settings_confirm(&editor, &settings) == MOVEMENT_SETTINGS_OPEN_CLEAR && !editor.editing);
    assert(settings.volume == 0 && settings.brightness == MOVEMENT_BRIGHTNESS_MIN && settings.record_guard_disabled);
}

static void test_references(void)
{
    movement_settings_t settings = MOVEMENT_SETTINGS_DEFAULT;
    movement_settings_editor_t editor = {.field = MOVEMENT_SETTING_HOURLY_REFERENCE};
    assert(movement_settings_confirm(&editor, &settings) == MOVEMENT_SETTINGS_STAY);
    movement_settings_arrow(&editor, &settings, false, true);
    assert(!settings.hourly_reference);
    movement_settings_arrow(&editor, &settings, true, false);
    movement_settings_arrow(&editor, &settings, true, true);
    assert(editor.editing && settings.hourly_reference == 11 && !settings.daily_reference);
    assert(movement_settings_confirm(&editor, &settings) == MOVEMENT_SETTINGS_STAY && !editor.editing);

    movement_settings_arrow(&editor, &settings, false, false);
    assert(editor.field == MOVEMENT_SETTING_DAILY_REFERENCE);
    assert(movement_settings_confirm(&editor, &settings) == MOVEMENT_SETTINGS_STAY);
    movement_settings_arrow(&editor, &settings, true, true);
    assert(settings.daily_reference == 10);
    movement_settings_cancel_field(&editor, &settings);
    assert(!editor.editing && settings.hourly_reference == 11 && !settings.daily_reference);

    settings.daily_reference = MOVEMENT_REFERENCE_MAX - 1;
    assert(movement_settings_confirm(&editor, &settings) == MOVEMENT_SETTINGS_STAY);
    movement_settings_arrow(&editor, &settings, true, true);
    assert(settings.daily_reference == MOVEMENT_REFERENCE_MAX);
    movement_settings_arrow(&editor, &settings, false, false);
    assert(settings.daily_reference == MOVEMENT_REFERENCE_MAX - 1);
    assert(settings.hourly_reference == 11);
}

static void test_heart_settings_selection_and_rate(void)
{
    movement_settings_t settings = MOVEMENT_SETTINGS_DEFAULT;
    movement_settings_editor_t editor = {.field = MOVEMENT_SETTING_HEART_ANALYSIS_RATE};
    assert(settings.heart_analysis_rate == 2);

    movement_settings_arrow(&editor, &settings, true, false);
    assert(editor.field == MOVEMENT_SETTING_HEART_CLEAR);
    assert(movement_settings_confirm(&editor, &settings) == MOVEMENT_SETTINGS_OPEN_CLEAR);
    movement_settings_arrow(&editor, &settings, true, false);
    assert(editor.field == MOVEMENT_SETTING_HEART_SAVE);
    assert(movement_settings_confirm(&editor, &settings) == MOVEMENT_SETTINGS_SAVE);
    movement_settings_arrow(&editor, &settings, false, false);
    assert(editor.field == MOVEMENT_SETTING_HEART_CLEAR);
    movement_settings_arrow(&editor, &settings, false, false);
    assert(editor.field == MOVEMENT_SETTING_HEART_ANALYSIS_RATE);
    assert(movement_settings_confirm(&editor, &settings) == MOVEMENT_SETTINGS_STAY && editor.editing);
    movement_settings_arrow(&editor, &settings, true, false);
    assert(settings.heart_analysis_rate == 3);
    movement_settings_arrow(&editor, &settings, true, false);
    assert(settings.heart_analysis_rate == 4);
    movement_settings_arrow(&editor, &settings, true, false);
    movement_settings_arrow(&editor, &settings, true, true);
    assert(settings.heart_analysis_rate == 5);
    movement_settings_arrow(&editor, &settings, false, false);
    assert(settings.heart_analysis_rate == 4);
    movement_settings_arrow(&editor, &settings, false, false);
    assert(settings.heart_analysis_rate == 3);
    movement_settings_arrow(&editor, &settings, false, false);
    assert(settings.heart_analysis_rate == 2);
    movement_settings_arrow(&editor, &settings, false, false);
    movement_settings_arrow(&editor, &settings, false, true);
    assert(settings.heart_analysis_rate == 1);
    movement_settings_cancel_field(&editor, &settings);
    assert(!editor.editing && settings.heart_analysis_rate == 2);
    movement_settings_arrow(&editor, &settings, false, false);
    assert(editor.field == MOVEMENT_SETTING_HEART_MOVEMENT_MIN_BPM);
    movement_settings_arrow(&editor, &settings, false, false);
    assert(editor.field == MOVEMENT_SETTING_HEART_MIN_COVERAGE);
    movement_settings_arrow(&editor, &settings, false, false);
    assert(editor.field == MOVEMENT_SETTING_HEART_SAVE);
    movement_settings_arrow(&editor, &settings, false, false);
    assert(editor.field == MOVEMENT_SETTING_HEART_CLEAR);
}

static void test_heart_movement_threshold(void)
{
    movement_settings_t settings = MOVEMENT_SETTINGS_DEFAULT;
    movement_settings_editor_t editor = {.field = MOVEMENT_SETTING_HEART_MOVEMENT_MIN_BPM};
    assert(movement_settings_confirm(&editor, &settings) == MOVEMENT_SETTINGS_STAY && editor.editing);
    movement_settings_arrow(&editor, &settings, false, false);
    assert(!settings.heart_movement_min_bpm);
    movement_settings_arrow(&editor, &settings, true, false);
    assert(settings.heart_movement_min_bpm == MOVEMENT_HEART_MIN_BPM);
    movement_settings_arrow(&editor, &settings, true, true);
    assert(settings.heart_movement_min_bpm == MOVEMENT_HEART_MIN_BPM + 10);
    movement_settings_cancel_field(&editor, &settings);
    assert(!editor.editing && !settings.heart_movement_min_bpm);

    settings.heart_movement_min_bpm = MOVEMENT_HEART_MAX_BPM - 1;
    assert(movement_settings_confirm(&editor, &settings) == MOVEMENT_SETTINGS_STAY && editor.editing);
    movement_settings_arrow(&editor, &settings, true, true);
    assert(settings.heart_movement_min_bpm == MOVEMENT_HEART_MAX_BPM);
    assert(movement_settings_confirm(&editor, &settings) == MOVEMENT_SETTINGS_STAY && !editor.editing);

    settings.heart_movement_min_bpm = MOVEMENT_HEART_MIN_BPM;
    assert(movement_settings_confirm(&editor, &settings) == MOVEMENT_SETTINGS_STAY && editor.editing);
    movement_settings_arrow(&editor, &settings, false, false);
    assert(!settings.heart_movement_min_bpm);
}

static void test_heart_min_coverage_settings(void)
{
    movement_settings_t settings = MOVEMENT_SETTINGS_DEFAULT;
    movement_settings_editor_t editor = {.field = MOVEMENT_SETTING_HEART_MIN_COVERAGE};
    assert(settings.heart_min_coverage_seconds == 10);
    assert(movement_settings_confirm(&editor, &settings) == MOVEMENT_SETTINGS_STAY && editor.editing);
    movement_settings_arrow(&editor, &settings, true, false);
    assert(settings.heart_min_coverage_seconds == 11);
    movement_settings_arrow(&editor, &settings, true, true);
    assert(settings.heart_min_coverage_seconds == 21);
    movement_settings_cancel_field(&editor, &settings);
    assert(!editor.editing && settings.heart_min_coverage_seconds == 10);

    assert(movement_settings_confirm(&editor, &settings) == MOVEMENT_SETTINGS_STAY && editor.editing);
    movement_settings_arrow(&editor, &settings, false, true);
    assert(settings.heart_min_coverage_seconds == MOVEMENT_HEART_COVERAGE_SECONDS_MIN);
    settings.heart_min_coverage_seconds = MOVEMENT_HEART_COVERAGE_SECONDS_MAX - 1;
    movement_settings_arrow(&editor, &settings, true, true);
    assert(settings.heart_min_coverage_seconds == MOVEMENT_HEART_COVERAGE_SECONDS_MAX);
    assert(movement_settings_confirm(&editor, &settings) == MOVEMENT_SETTINGS_STAY && !editor.editing);
}

int main(void)
{
    test_selection();
    test_confirm_and_cancel();
    test_values_and_actions();
    test_references();
    test_heart_settings_selection_and_rate();
    test_heart_movement_threshold();
    test_heart_min_coverage_settings();
    puts("Movement and heart settings navigation, edits, analysis rate and thresholds: PASS");
    return 0;
}
