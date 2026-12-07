#include "movement_settings.h"

enum { SETTING_COUNT = MOVEMENT_SETTING_CLEAR + 1 };

static uint8_t adjust_percent(uint8_t current, uint8_t minimum, int delta)
{
    int value = current + delta;
    if (value < minimum) {
        return minimum;
    }
    return value > 100 ? 100 : value;
}

void movement_settings_arrow(movement_settings_editor_t *editor, movement_settings_t *settings, bool up)
{
    if (!editor->editing) {
        unsigned step = up ? SETTING_COUNT - 1 : 1;
        editor->field = (editor->field + step) % SETTING_COUNT;
        return;
    }

    switch (editor->field) {
    case MOVEMENT_SETTING_THEME:
        settings->theme = settings->theme == MOVEMENT_THEME_DARK ? MOVEMENT_THEME_PINK : MOVEMENT_THEME_DARK;
        break;
    case MOVEMENT_SETTING_VOLUME:
        settings->volume = adjust_percent(settings->volume, 0, up ? 10 : -10);
        break;
    case MOVEMENT_SETTING_BRIGHTNESS:
        settings->brightness = adjust_percent(settings->brightness, MOVEMENT_BRIGHTNESS_MIN, up ? 5 : -5);
        break;
    case MOVEMENT_SETTING_RECORD_GUARD:
        settings->record_guard_disabled = !settings->record_guard_disabled;
        break;
    case MOVEMENT_SETTING_SAVE:
    case MOVEMENT_SETTING_CLEAR:
        break;
    }
}

movement_setting_action_t movement_settings_confirm(movement_settings_editor_t *editor, movement_settings_t *settings)
{
    if (editor->editing) {
        editor->editing = false;
        return MOVEMENT_SETTINGS_STAY;
    }
    if (editor->field == MOVEMENT_SETTING_SAVE) {
        return MOVEMENT_SETTINGS_SAVE;
    }
    if (editor->field == MOVEMENT_SETTING_CLEAR) {
        return MOVEMENT_SETTINGS_OPEN_CLEAR;
    }
    editor->before_field = *settings;
    editor->editing = true;
    return MOVEMENT_SETTINGS_STAY;
}

void movement_settings_cancel_field(movement_settings_editor_t *editor, movement_settings_t *settings)
{
    *settings = editor->before_field;
    editor->editing = false;
}
