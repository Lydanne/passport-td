#pragma once

#include <stdbool.h>
#include <stdint.h>

typedef enum {
    MOVEMENT_THEME_PINK,
    MOVEMENT_THEME_DARK,
} movement_theme_t;

typedef struct {
    movement_theme_t theme;
    uint8_t volume;
    uint8_t brightness;
} movement_settings_t;

enum { MOVEMENT_BRIGHTNESS_MIN = 20 };

#define MOVEMENT_SETTINGS_DEFAULT { .theme = MOVEMENT_THEME_PINK, .volume = 70, .brightness = 65 }

typedef enum {
    MOVEMENT_SETTING_THEME, MOVEMENT_SETTING_VOLUME, MOVEMENT_SETTING_BRIGHTNESS,
    MOVEMENT_SETTING_SAVE, MOVEMENT_SETTING_CLEAR,
} movement_setting_field_t;

typedef enum {
    MOVEMENT_SETTINGS_STAY, MOVEMENT_SETTINGS_SAVE, MOVEMENT_SETTINGS_OPEN_CLEAR,
} movement_setting_action_t;

movement_setting_field_t movement_settings_move(movement_setting_field_t selected, bool up);
movement_setting_action_t movement_settings_activate(movement_settings_t *settings,
                                                      movement_setting_field_t selected);
