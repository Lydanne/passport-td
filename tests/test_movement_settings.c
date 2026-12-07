#include "movement_settings.h"

#include <assert.h>
#include <stdio.h>

static void test_selection(void)
{
    movement_setting_field_t field = MOVEMENT_SETTING_THEME;
    const movement_setting_field_t down[] = {
        MOVEMENT_SETTING_VOLUME, MOVEMENT_SETTING_BRIGHTNESS, MOVEMENT_SETTING_SAVE,
        MOVEMENT_SETTING_CLEAR, MOVEMENT_SETTING_THEME,
    };
    const movement_setting_field_t up[] = {
        MOVEMENT_SETTING_CLEAR, MOVEMENT_SETTING_SAVE, MOVEMENT_SETTING_BRIGHTNESS,
        MOVEMENT_SETTING_VOLUME, MOVEMENT_SETTING_THEME,
    };
    for (unsigned i = 0; i < sizeof(down) / sizeof(down[0]); ++i) {
        field = movement_settings_move(field, false);
        assert(field == down[i]);
    }
    for (unsigned i = 0; i < sizeof(up) / sizeof(up[0]); ++i) {
        field = movement_settings_move(field, true);
        assert(field == up[i]);
    }
}

static void test_editing(void)
{
    movement_settings_t settings = MOVEMENT_SETTINGS_DEFAULT;
    assert(movement_settings_activate(&settings, MOVEMENT_SETTING_THEME) == MOVEMENT_SETTINGS_STAY);
    assert(settings.theme == MOVEMENT_THEME_DARK && settings.volume == 70 && settings.brightness == 65);
    assert(movement_settings_activate(&settings, MOVEMENT_SETTING_THEME) == MOVEMENT_SETTINGS_STAY);
    assert(settings.theme == MOVEMENT_THEME_PINK);

    settings.volume = 0;
    for (unsigned expected = 10; expected <= 100; expected += 10) {
        assert(movement_settings_activate(&settings, MOVEMENT_SETTING_VOLUME) == MOVEMENT_SETTINGS_STAY);
        assert(settings.volume == expected);
    }
    assert(movement_settings_activate(&settings, MOVEMENT_SETTING_VOLUME) == MOVEMENT_SETTINGS_STAY);
    assert(settings.volume == 0 && settings.brightness == 65);

    settings.brightness = MOVEMENT_BRIGHTNESS_MIN;
    for (unsigned expected = MOVEMENT_BRIGHTNESS_MIN + 5; expected <= 100; expected += 5) {
        assert(movement_settings_activate(&settings, MOVEMENT_SETTING_BRIGHTNESS) == MOVEMENT_SETTINGS_STAY);
        assert(settings.brightness == expected);
    }
    assert(movement_settings_activate(&settings, MOVEMENT_SETTING_BRIGHTNESS) == MOVEMENT_SETTINGS_STAY);
    assert(settings.brightness == MOVEMENT_BRIGHTNESS_MIN && settings.volume == 0);
}

static void test_saved_values_and_actions(void)
{
    movement_settings_t settings = { .theme = MOVEMENT_THEME_DARK, .volume = 97, .brightness = 98 };
    assert(movement_settings_activate(&settings, MOVEMENT_SETTING_SAVE) == MOVEMENT_SETTINGS_SAVE);
    assert(movement_settings_activate(&settings, MOVEMENT_SETTING_CLEAR) == MOVEMENT_SETTINGS_OPEN_CLEAR);
    assert(settings.theme == MOVEMENT_THEME_DARK && settings.volume == 97 && settings.brightness == 98);

    assert(movement_settings_activate(&settings, MOVEMENT_SETTING_VOLUME) == MOVEMENT_SETTINGS_STAY);
    assert(movement_settings_activate(&settings, MOVEMENT_SETTING_BRIGHTNESS) == MOVEMENT_SETTINGS_STAY);
    assert(settings.volume == 100 && settings.brightness == 100);
}

int main(void)
{
    test_selection();
    test_editing();
    test_saved_values_and_actions();
    puts("Movement settings navigation, value cycling and action selection: PASS");
    return 0;
}
