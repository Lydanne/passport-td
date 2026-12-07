#include "movement_settings.h"

enum { SETTING_COUNT = MOVEMENT_SETTING_CLEAR + 1 };

movement_setting_field_t movement_settings_move(movement_setting_field_t selected, bool up)
{
    unsigned step = up ? SETTING_COUNT - 1 : 1;
    return (selected + step) % SETTING_COUNT;
}

static uint8_t next_percent(uint8_t current, uint8_t minimum, unsigned step)
{
    if (current == 100) {
        return minimum;
    }
    unsigned next = current + step;
    return next > 100 ? 100 : next;
}

movement_setting_action_t movement_settings_activate(movement_settings_t *settings,
                                                      movement_setting_field_t selected)
{
    switch (selected) {
    case MOVEMENT_SETTING_THEME:
        settings->theme = settings->theme == MOVEMENT_THEME_DARK ? MOVEMENT_THEME_PINK : MOVEMENT_THEME_DARK;
        break;
    case MOVEMENT_SETTING_VOLUME:
        settings->volume = next_percent(settings->volume, 0, 10);
        break;
    case MOVEMENT_SETTING_BRIGHTNESS:
        settings->brightness = next_percent(settings->brightness, MOVEMENT_BRIGHTNESS_MIN, 5);
        break;
    case MOVEMENT_SETTING_SAVE:
        return MOVEMENT_SETTINGS_SAVE;
    case MOVEMENT_SETTING_CLEAR:
        return MOVEMENT_SETTINGS_OPEN_CLEAR;
    }
    return MOVEMENT_SETTINGS_STAY;
}
